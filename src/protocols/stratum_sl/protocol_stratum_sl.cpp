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

// Value below which a spendable miner output is dust.
constexpr uint64_t minimum_output_value = 546;

// Spec bounds on registration strings and miner extranonce (Appendix B.1).
constexpr size_t maximum_user_identity_size = 64;
constexpr size_t maximum_user_agent_size = 128;
constexpr size_t maximum_miner_extranonce_size = 16;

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

    const auto identity = message->user_identity.substr(zero,
        maximum_user_identity_size);
    const auto agent = message->user_agent.substr(zero,
        maximum_user_agent_size);

    channel_->set_handshaked();
    channel_->set_client(agent);
    authorize_timer_->stop();

    // Miner outputs allocate the reward, so the identity need not pay.
    chain::script payout{};
    const auto managed = open() && !is_zero(options_.miner_outputs);
    if (!managed && !to_payout(payout, identity))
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
        .workers = { identity }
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
        const auto reason = session->superseded(share.job_id) ?
            "stale-prevhash" : "stale-job";
        reject_share(*session, "stale");
        share_responded(share, share_status::stale, reason);
        return true;
    }

    // Spec Section 2.2: share.ntime must be >= job.ntime and <= adjustedTime + 7200.
    if (share.ntime < job->timestamp)
    {
        reject_share(*session, "time-too-old");
        share_responded(share, share_status::rejected, "time-too-old");
        return true;
    }

    const auto limit = add<uint64_t>(network::unix_time(),
        system_settings().timestamp_limit_seconds);
    if (share.ntime > limit)
    {
        reject_share(*session, "time-too-new");
        share_responded(share, share_status::rejected, "time-too-new");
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

    const auto& extranonce = share.miner_extranonce;
    const auto& prefix = session->extranonce();
    if (extranonce.size() < prefix.size() ||
        extranonce.size() > maximum_miner_extranonce_size ||
        !std::equal(prefix.begin(), prefix.end(), extranonce.begin()))
    {
        share_dropped(share, "invalid-extranonce-prefix",
            error::invalid_argument);
        return true;
    }

    if (open())
        submit_open(*session, *job, share);
    else
        submit_closed(*session, *job, share);

    return true;
}

// The closed coinbase is the job's, with the miner's extranonce of its size.
void protocol_stratum_sl::submit_closed(session_state& session,
    const job& job, const submit_share& share) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (!share.miner_graffiti.empty())
    {
        share_dropped(share, "graffiti-budget-exceeded",
            error::invalid_argument);
        return;
    }

    if (is_zero(share.miner_vout_count) && !share.miner_vouts.empty())
    {
        share_dropped(share, "unexpected-miner-vouts",
            error::invalid_argument);
        return;
    }

    if (!is_zero(share.miner_vout_count))
    {
        share_dropped(share, "coinbase-weight-exceeded",
            error::invalid_argument);
        return;
    }

    const auto& extranonce = share.miner_extranonce;
    if (extranonce.size() != extranonce_size())
    {
        share_dropped(share, "invalid-scriptsig-length",
            error::invalid_argument);
        return;
    }

    code failed{};
    chain::header header{};
    const auto start = std::next(extranonce.begin(),
        session.extranonce().size());
    const data_chunk rolled{ start, extranonce.end() };

    const auto outcome = check_share(session, job, share.version,
        share.ntime, share.nonce, rolled, header, failed);
    if (respond(session, job, share, outcome, header, failed))
        accept_share(session, job, header, rolled);
}

// The open coinbase adds the miner's extranonce, graffiti and outputs, within
// the reserved weight and sigops, the outputs allocating the unallocated value.
void protocol_stratum_sl::submit_open(session_state& session,
    const job& job, const submit_share& share) NOEXCEPT
{
    BC_ASSERT(stranded());
    coinbase_template coinbase{};
    if (!to_template(coinbase, job))
    {
        stop(error::invalid_argument);
        return;
    }

    const auto& graffiti = share.miner_graffiti;
    if (graffiti.size() > options_.graffiti_budget)
    {
        share_dropped(share, "graffiti-budget-exceeded",
            error::invalid_argument);
        return;
    }

    if (is_zero(share.miner_vout_count) && !share.miner_vouts.empty())
    {
        share_dropped(share, "unexpected-miner-vouts",
            error::invalid_argument);
        return;
    }

    miner_outputs added{};
    auto reason = to_outputs(added, share.miner_vouts, share.miner_vout_count);
    if (!reason.empty())
    {
        share_dropped(share, reason, error::invalid_argument);
        return;
    }

    const auto unallocated = is_zero(options_.miner_outputs) ? zero :
        job.value;
    if (added.value > unallocated)
    {
        share_dropped(share, "reward-overclaim", error::invalid_argument);
        return;
    }

    if (added.value < unallocated)
    {
        share_dropped(share, "unallocated-funds-prohibited",
            error::invalid_argument);
        return;
    }

    const auto& extranonce = share.miner_extranonce;
    const auto script = coinbase.head.size() + extranonce.size() +
        graffiti.size();
    if (script < chain::min_coinbase_size ||
        script > chain::max_coinbase_size)
    {
        share_dropped(share, "invalid-scriptsig-length",
            error::invalid_argument);
        return;
    }

    const auto count = coinbase.outputs + share.miner_vout_count;
    const auto delta = variable_size(count) - variable_size(coinbase.outputs);
    const auto weight = (extranonce.size() + graffiti.size() +
        share.miner_vouts.size() + delta) * weight_factor;
    if (weight > weight_budget(coinbase, job))
    {
        share_dropped(share, "coinbase-weight-exceeded",
            error::invalid_argument);
        return;
    }

    miner_outputs base{};
    to_outputs(base, coinbase.vouts, coinbase.outputs);
    const auto sigops = node_settings().pool.coinbase_sigops;
    if (added.sigops > floored_subtract<size_t>(sigops, base.sigops))
    {
        share_dropped(share, "coinbase-sigops-exceeded",
            error::invalid_argument);
        return;
    }

    code failed{};
    chain::header header{};
    const auto tx = to_coinbase(coinbase, share);
    const auto outcome = check_coinbase(session, job, share.version,
        share.ntime, share.nonce, tx, header, failed);
    if (respond(session, job, share, outcome, header, failed))
        accept_coinbase(session, job, header, tx);
}

// A share is valid work, whatever the outcome of a block it mines.
bool protocol_stratum_sl::respond(session_state&, const job& job,
    const submit_share& share, share_outcome outcome,
    const chain::header& header, const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    switch (outcome)
    {
        case share_outcome::invalid:
        {
            if (ec == system::error::anachronistic_timestamp)
            {
                share_responded(share, share_status::rejected, "time-too-old");
                return false;
            }

            if (ec == system::error::futuristic_timestamp)
            {
                share_responded(share, share_status::rejected, "time-too-new");
                return false;
            }

            share_dropped(share, "consensus-invalid", ec);
            return false;
        }
        case share_outcome::low_difficulty:
        {
            share_responded(share, share_status::rejected, "low-difficulty");
            return false;
        }
        case share_outcome::duplicate:
        {
            share_responded(share, share_status::rejected, "duplicate");
            return false;
        }
        case share_outcome::accepted:
        {
            const auto found = to_uintx(header.hash()) <=
                chain::compact::expand(job.bits);

            share_responded(share, share_status::accepted, {}, found);
            return true;
        }
    }

    return false;
}

// Outputs are the count of serialized outputs, each of a script, spendable
// outputs not dust, empty if valid, otherwise the reason.
std::string protocol_stratum_sl::to_outputs(miner_outputs& out,
    const data_chunk& vouts, size_t count) NOEXCEPT
{
    out = {};
    read::bytes::copy source{ vouts };
    for (size_t index{}; index < count; ++index)
    {
        const auto value = source.read_8_bytes_little_endian();
        const auto data = source.read_bytes(source.read_size());
        if (!source)
            return "malformed-payout-output";

        if (data.empty())
            return "script0-prohibited";

        const chain::script script{ data, false };
        if (!script.is_valid())
            return "malformed-payout-script";

        if (chain::script::is_pay_op_return_pattern(script.ops()))
        {
            const auto& ops = script.ops();
            const auto push_only = std::all_of(std::next(ops.cbegin()),
                ops.cend(), [](const chain::operation& op) NOEXCEPT
            {
                return chain::operation::is_push(op.code());
            });

            if (!push_only)
                return "malformed-payout-script";
        }

        const chain::output output{ value, script };
        if (output.is_dust(minimum_output_value))
            return "dust-output";

        out.value = ceilinged_add(out.value, value);
        out.sigops = ceilinged_add(out.sigops,
            output.signature_operations(true));
    }

    return source.is_exhausted() ? std::string{} :
        "payout-output-size-mismatch";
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

// A signed coinbase (signet) cannot carry the miner's additions.
bool protocol_stratum_sl::open() const NOEXCEPT
{
    return options_.open() && !is_signed();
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

// The job's coinbase is its prefix (version, input and the script through the
// extranonce push) and suffix (sequence, outputs and locktime). The closed
// template is the job's. The open template head pushes the remaining script
// (sigops of the miner's bytes not counted), and with miner outputs only the
// witness commitment is the server's.
bool protocol_stratum_sl::to_template(coinbase_template& out,
    const job& job) const NOEXCEPT
{
    const auto& prefix = job.prefix;
    const auto& suffix = job.suffix;
    if (prefix.size() <= add1(script_offset) ||
        suffix.size() < two * sizeof(uint32_t))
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

    const auto first = std::next(suffix.begin(), start);
    const auto last = std::next(suffix.begin(), end);
    const auto script = std::next(prefix.begin(), add1(script_offset));

    out.version = version;
    out.sequence = sequence;
    out.lock_time = from_little_endian<uint32_t>(data_chunk
    {
        last, suffix.end()
    });

    out.outputs = possible_narrow_cast<size_t>(outputs);
    out.vouts = { first, last };

    if (!open())
    {
        out.head = { script, prefix.end() };
        out.script_size = script_size;
        return true;
    }

    const auto& held = *job.held;
    out.head = coinbase_head(held.context.height, options_.coinbase_tag);
    out.script_size = zero;
    if (is_zero(options_.miner_outputs))
        return true;

    const auto witnessed = held.context.is_enabled(chain::flags::bip141_rule);
    out.outputs = witnessed ? one : zero;
    out.vouts = witnessed ? coinbase_commitment(held.commitment) :
        data_chunk{};

    return true;
}

// The reserved coinbase weight less that of the coinbase without additions.
size_t protocol_stratum_sl::weight_budget(const coinbase_template& coinbase,
    const job& job) const NOEXCEPT
{
    constexpr auto fixed = sizeof(uint32_t) + one +
        chain::point::serialized_size() + two * sizeof(uint32_t);
    const auto witnessed = job.held->context.is_enabled(
        chain::flags::bip141_rule);
    const auto size = fixed + variable_size(coinbase.head.size()) +
        coinbase.head.size() + variable_size(coinbase.outputs) +
        coinbase.vouts.size();
    const auto weight = size * weight_factor +
        (witnessed ? coinbase_witness_size : zero);

    return floored_subtract<size_t>(node_settings().pool.coinbase_weight,
        weight);
}

// The template graffiti and script tail are empty.
data_chunk protocol_stratum_sl::to_coinbase(const coinbase_template& coinbase,
    const submit_share& share) NOEXCEPT
{
    const auto& extranonce = share.miner_extranonce;
    const auto& graffiti = share.miner_graffiti;
    const auto script = coinbase.head.size() + extranonce.size() +
        graffiti.size();

    data_chunk out{};
    write::bytes::data sink{ out };
    sink.write_4_bytes_little_endian(coinbase.version);
    sink.write_variable(one);
    sink.write_bytes(null_hash);
    sink.write_4_bytes_little_endian(chain::point::null_index);
    sink.write_variable(script);
    sink.write_bytes(coinbase.head);
    sink.write_bytes(extranonce);
    sink.write_bytes(graffiti);
    sink.write_4_bytes_little_endian(coinbase.sequence);
    sink.write_variable(coinbase.outputs + share.miner_vout_count);
    sink.write_bytes(share.miner_vouts);
    sink.write_bytes(coinbase.vouts);
    sink.write_4_bytes_little_endian(coinbase.lock_time);
    sink.flush();
    return out;
}

bool protocol_stratum_sl::to_job(mining_job& out, const job& job,
    uint32_t id) const NOEXCEPT
{
    coinbase_template coinbase{};
    if (!to_template(coinbase, job))
        return false;

    const auto opened = open();
    const auto txs = std::min<size_t>(add1(job.held->links.size()),
        max_uint16);
    const auto budget = opened ? weight_budget(coinbase, job) :
        extranonce_size() * weight_factor;
    const auto managed = opened && !is_zero(options_.miner_outputs);

    out.job_id = id;
    out.version_rolling_mask = is_signed() ? uint32_t{} : version_rolling_mask;
    out.coinbase_version = coinbase.version;
    out.coinbase_sequence = coinbase.sequence;
    out.coinbase_lock_time = coinbase.lock_time;
    out.script_sig_head = coinbase.head;
    out.template_vout_count = possible_narrow_cast<uint16_t>(coinbase.outputs);
    out.template_vouts = coinbase.vouts;
    out.merkle_path = job.held->branch;
    out.version = job.version;
    out.prev_hash = job.previous;
    out.ntime = job.timestamp;
    out.nbits = job.bits;
    out.height = possible_narrow_cast<uint32_t>(job.held->context.height);
    out.total_sats = job.value;
    out.unallocated_sats = managed ? job.value : zero;
    out.tx_count = possible_narrow_cast<uint16_t>(txs);
    out.coinbase_weight_budget = possible_narrow_cast<uint32_t>(
        std::min<size_t>(budget, max_uint32));
    out.graffiti_budget = opened ? options_.graffiti_budget : uint8_t{};
    out.script_sig_len = coinbase.script_size;
    return true;
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

#undef CLASS

} // namespace server
} // namespace libbitcoin
