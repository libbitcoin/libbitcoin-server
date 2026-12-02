/**
 * Copyright (c) 2011-2026 libbitcoin developers
 *
 * This file is part of libbitcoin.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */
#include <bitcoin/server/protocols/protocol_stratum_sl.hpp>

#include <algorithm>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

#define CLASS protocol_stratum_sl

using namespace system;
using namespace network::messages::sl;
using namespace std::placeholders;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
BC_PUSH_WARNING(SMART_PTR_NOT_NEEDED)
BC_PUSH_WARNING(NO_VALUE_OR_CONST_REF_SHARED_PTR)

// Coinbase prefix: version, input count and null point precede the script.
constexpr size_t script_offset = sizeof(uint32_t) + 1u + hash_size +
    sizeof(uint32_t);

// The coinbase weight needed by a share is within the block weight.
constexpr uint32_t maximum_weight_need = 4'000'000;

// Weight units of a byte of the coinbase (not witness).
constexpr size_t weight_factor = chain::base_size_contribution +
    chain::total_size_contribution;

// Start.
// ----------------------------------------------------------------------------

void protocol_stratum_sl::start() NOEXCEPT
{
    BC_ASSERT(stranded());
    if (started())
        return;

    SUBSCRIBE_CHANNEL(register_request, handle_receive_register_request, _1, _2);
    SUBSCRIBE_CHANNEL(submit_share, handle_receive_submit_share, _1, _2);

    if (!is_zero(options_.authorize_timeout_seconds))
        authorize_timer_->start(BIND(handle_timeout, _1));

    mining_t::start();
}

void protocol_stratum_sl::stopping(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    authorize_timer_->stop();
    mining_t::stopping(ec);
}

void protocol_stratum_sl::handle_timeout(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (canceled(ec))
        return;

    stop(network::error::channel_timeout);
}

// Registration.
// ----------------------------------------------------------------------------

// The identity up to any dot is the payout address, unless one is configured.
bool protocol_stratum_sl::handle_receive_register_request(const code& ec,
    const register_request::cptr& message) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped(ec))
        return false;

    channel_->set_handshaked();
    channel_->set_client(message->user_agent);
    authorize_timer_->stop();

    chain::script payout{};
    if (!to_payout(payout, message->user_identity))
    {
        register_failed(register_status::rejected, "invalid-identity");
        return true;
    }

    // A signed job (signet) leaves the miner no extranonce.
    const auto prefix = allocate_prefix(is_signed() ?
        options_.coinbase_extranonce_size() : options_.extranonce_prefix_size);
    if (!prefix)
    {
        register_failed(register_status::rejected, "extranonce-exhausted");
        return true;
    }

    const auto difficulty = start_difficulty(static_cast<double>(
        message->nominal_hash_rate));
    const auto session = emplace_shared<session_state>(prefix, difficulty);
    session->set_payout(payout);
    add_channel(session_id, session,
    {
        .service = "stratum_sl",
        .transport = miners::to_transport(false, channel_->websocket(),
            channel_->secure()),
        .client = channel_->client(),
        .workers = { message->user_identity }
    });

    start_jobs();
    return true;
}

void protocol_stratum_sl::register_failed(register_status status,
    const std::string& reason) NOEXCEPT
{
    BC_ASSERT(stranded());
    const register_response response
    {
        .status = status,
        .network_magic = magic_,
        .reject_reason = reason
    };

    SEND(response, handle_dropped, _1, network::error::unauthorized);
}

void protocol_stratum_sl::send_registered() NOEXCEPT
{
    BC_ASSERT(stranded());
    const auto session = find();
    const register_response response
    {
        .status = register_status::accepted,
        .server_agent = agent_,
        .network_magic = magic_,
        .session_extranonce = session->extranonce()
    };

    SEND(response, handle_send, _1);
}

bool protocol_stratum_sl::to_payout(chain::script& out,
    const std::string& identity) const NOEXCEPT
{
    const auto& address = options_.payout_address;
    const auto name = address.empty() ?
        identity.substr(zero, identity.find('.')) : address;

    return !output_script(out, name, p2kh_, p2sh_, witness_) &&
        out.serialized_size(false) <= max_address_script;
}

protocol_stratum_sl::session_state::ptr protocol_stratum_sl::find() const NOEXCEPT
{
    return std::static_pointer_cast<session_state>(find_channel(session_id));
}

// Shares.
// ----------------------------------------------------------------------------

// A miner that sends a share that cannot be valid is dropped.
bool protocol_stratum_sl::handle_receive_submit_share(const code& ec,
    const submit_share::cptr& message) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped(ec))
        return false;

    const auto& share = *message;
    const auto session = find();
    if (!session)
    {
        share_dropped(share, "invalid-session", network::error::unauthorized);
        return true;
    }

    if (is_zero(share.coinbase_weight_need) ||
        share.coinbase_weight_need > maximum_weight_need)
    {
        stop(error::invalid_argument);
        return true;
    }

    const auto job = session->find(share.job_id);
    if (!job)
    {
        reject_share(*session, "stale");
        share_responded(share, share_status::stale, "stale-job");
        return true;
    }

    if (!share.miner_graffiti.empty())
    {
        share_dropped(share, "graffiti-budget-exceeded",
            error::invalid_argument);
        return true;
    }

    if (is_zero(share.miner_vout_count) && !share.miner_vouts.empty())
    {
        share_dropped(share, "unexpected-miner-vouts",
            error::invalid_argument);
        return true;
    }

    if (!is_zero(share.miner_vout_count))
    {
        share_dropped(share, "coinbase-weight-exceeded",
            error::invalid_argument);
        return true;
    }

    const auto& extranonce = share.miner_extranonce;
    if (extranonce.size() != extranonce_size())
    {
        share_dropped(share, "invalid-scriptsig-length",
            error::invalid_argument);
        return true;
    }

    const auto& prefix = session->extranonce();
    if (!std::equal(prefix.begin(), prefix.end(), extranonce.begin()))
    {
        share_dropped(share, "invalid-extranonce-prefix",
            error::invalid_argument);
        return true;
    }

    // Version bits are rolled only within the general purpose bits (bip320).
    const auto mask = is_signed() ? uint32_t{} : version_rolling_mask;
    const auto bits = bit_xor(share.version, job->version);
    if (!is_zero(bit_and(bits, bit_not(mask))))
    {
        share_dropped(share, "invalid-version-mask", error::invalid_argument);
        return true;
    }

    code failed{};
    chain::header header{};
    const data_chunk rolled{ std::next(extranonce.begin(), prefix.size()),
        extranonce.end() };

    switch (check_share(*session, *job, share.version, share.ntime,
        share.nonce, rolled, header, failed))
    {
        case share_outcome::invalid:
        {
            share_dropped(share, "consensus-invalid", failed);
            return true;
        }
        case share_outcome::low_difficulty:
        {
            share_responded(share, share_status::rejected, "low-difficulty");
            return true;
        }
        case share_outcome::duplicate:
        {
            share_responded(share, share_status::rejected, "duplicate");
            return true;
        }
        case share_outcome::accepted:
        {
            // A share is valid work, whatever the outcome of a block it mines.
            const auto found = to_uintx(header.hash()) <=
                chain::compact::expand(job->bits);

            share_responded(share, share_status::accepted, {}, found);
            accept_share(*session, *job, header, rolled);
            return true;
        }
    }

    return true;
}

void protocol_stratum_sl::share_responded(const submit_share& share,
    share_status status, const std::string& reason, bool found) NOEXCEPT
{
    BC_ASSERT(stranded());
    const share_response response
    {
        .share_id = share.share_id,
        .job_id = share.job_id,
        .status = status,
        .block_found = found,
        .reason = reason
    };

    SEND(response, handle_send, _1);
}

void protocol_stratum_sl::share_dropped(const submit_share& share,
    const std::string& reason, const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    const share_response response
    {
        .share_id = share.share_id,
        .job_id = share.job_id,
        .status = share_status::rejected,
        .reason = reason
    };

    SEND(response, handle_dropped, _1, ec);
}

void protocol_stratum_sl::handle_dropped(const code& ec,
    const code& reason) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped(ec))
        return;

    stop(reason);
}

// Jobs.
// ----------------------------------------------------------------------------

size_t protocol_stratum_sl::extranonce_size() const NOEXCEPT
{
    return options_.coinbase_extranonce_size();
}

// The registration is answered with the first job, then the target if changed.
void protocol_stratum_sl::send_job(mining_channel& channel,
    const job::cptr& job, bool clean) NOEXCEPT
{
    BC_ASSERT(stranded());
    auto& state = static_cast<session_state&>(channel);
    if (state.registering)
    {
        state.registering = false;
        send_registered();
    }

    const auto target = from_uintx(to_share_target(job->difficulty));
    if (target != state.notified_target)
    {
        state.notified_target = target;
        const set_target notify{ target };
        SEND(notify, handle_send, _1);
    }

    mining_job out{};
    if (!to_job(out, *job, channel.issue(job, clean)))
    {
        stop(error::invalid_argument);
        return;
    }

    SEND(out, handle_send, _1);
}

// The coinbase is closed: the script length is fixed, the extranonce of the
// session and the miner following the head (prefix script) and preceding the
// suffix (sequence, outputs and locktime), with neither tail nor graffiti.
bool protocol_stratum_sl::to_job(mining_job& out, const job& job,
    uint32_t id) const NOEXCEPT
{
    const auto& prefix = job.prefix;
    const auto& suffix = job.suffix;
    if (prefix.size() <= add1(script_offset) ||
        suffix.size() < 2u * sizeof(uint32_t))
        return false;

    read::bytes::copy head{ prefix };
    const auto version = head.read_4_bytes_little_endian();
    head.skip_bytes(script_offset - sizeof(uint32_t));
    const auto script_size = head.read_byte();

    read::bytes::copy tail{ suffix };
    const auto sequence = tail.read_4_bytes_little_endian();
    const auto outputs = tail.read_variable();
    const auto start = tail.get_read_position();
    const auto end = suffix.size() - sizeof(uint32_t);
    if (!head || !tail || start > end || outputs > max_uint16)
        return false;

    const auto lock_time = from_little_endian<uint32_t>(data_chunk
    {
        std::next(suffix.begin(), end), suffix.end()
    });

    const auto txs = std::min<size_t>(add1(job.held->links.size()),
        max_uint16);

    out.job_id = id;
    out.version_rolling_mask = is_signed() ? uint32_t{} : version_rolling_mask;
    out.coinbase_version = version;
    out.coinbase_sequence = sequence;
    out.coinbase_lock_time = lock_time;
    out.script_sig_head = { std::next(prefix.begin(), add1(script_offset)),
        prefix.end() };
    out.template_vout_count = narrow_cast<uint16_t>(outputs);
    out.template_vouts = { std::next(suffix.begin(), start),
        std::next(suffix.begin(), end) };
    out.merkle_path = job.held->branch;
    out.version = job.version;
    out.prev_hash = job.previous;
    out.ntime = job.timestamp;
    out.nbits = job.bits;
    out.height = possible_narrow_cast<uint32_t>(job.held->context.height);
    out.total_sats = job.value;
    out.unallocated_sats = zero;
    out.tx_count = possible_narrow_cast<uint16_t>(txs);
    out.coinbase_weight_budget = possible_narrow_cast<uint32_t>(
        extranonce_size() * weight_factor);
    out.graffiti_budget = zero;
    out.script_sig_len = script_size;
    return true;
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

#undef CLASS

} // namespace server
} // namespace libbitcoin
