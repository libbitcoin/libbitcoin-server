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
#include <bitcoin/server/protocols/protocol_stratum_v2.hpp>

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

#define CLASS protocol_stratum_v2

using namespace system;
using namespace network::messages::sv2;
using namespace std::placeholders;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
BC_PUSH_WARNING(SMART_PTR_NOT_NEEDED)
BC_PUSH_WARNING(NO_VALUE_OR_CONST_REF_SHARED_PTR)

// Share sums are whole units of share difficulty, saturating.
static uint64_t to_shares_sum(double difficulty) NOEXCEPT
{
    constexpr auto maximum = static_cast<double>(max_uint64);
    return difficulty >= maximum ? max_uint64 :
        static_cast<uint64_t>(difficulty);
}

// Target of floor difficulty may exceed maximum.
static hash_digest to_bounded_target(double difficulty,
    const hash_digest& maximum) NOEXCEPT
{
    return from_uintx(std::min(to_share_target(difficulty), to_uintx(maximum)));
}

// Start.
// ----------------------------------------------------------------------------

void protocol_stratum_v2::start() NOEXCEPT
{
    BC_ASSERT(stranded());
    if (started())
        return;

    SUBSCRIBE_CHANNEL(open_standard_mining_channel,
        handle_receive_open_standard_mining_channel, _1, _2);
    SUBSCRIBE_CHANNEL(open_extended_mining_channel,
        handle_receive_open_extended_mining_channel, _1, _2);
    SUBSCRIBE_CHANNEL(update_channel, handle_receive_update_channel, _1, _2);
    SUBSCRIBE_CHANNEL(close_channel, handle_receive_close_channel, _1, _2);
    SUBSCRIBE_CHANNEL(submit_shares_standard,
        handle_receive_submit_shares_standard, _1, _2);
    SUBSCRIBE_CHANNEL(submit_shares_extended,
        handle_receive_submit_shares_extended, _1, _2);

    if (!is_zero(options_.authorize_timeout_seconds))
        channel_->authorize_timer()->start(BIND(handle_timeout, _1));

    mining_t::start();
}

void protocol_stratum_v2::stopping(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    channel_->authorize_timer()->stop();
    mining_t::stopping(ec);
}

void protocol_stratum_v2::handle_timeout(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (canceled(ec))
        return;

    stop(network::error::channel_timeout);
}

// Rigs.
// ----------------------------------------------------------------------------

bool protocol_stratum_v2::handle_receive_open_standard_mining_channel(
    const code& ec, const open_standard_mining_channel::cptr& message) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped(ec))
        return false;

    open_channel(message->request_id, message->user_identity,
        message->nominal_hash_rate, message->max_target, true);
    return true;
}

bool protocol_stratum_v2::handle_receive_open_extended_mining_channel(
    const code& ec, const open_extended_mining_channel::cptr& message) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped(ec))
        return false;

    if (message->min_extranonce_size > options_.extranonce_size)
    {
        open_failed(message->request_id, "min-extranonce-size-too-large");
        return true;
    }

    open_channel(message->request_id, message->user_identity,
        message->nominal_hash_rate, message->max_target, false);
    return true;
}

// Miner maximum target floors rig difficulty and bounds rig target.
bool protocol_stratum_v2::handle_receive_update_channel(const code& ec,
    const update_channel::cptr& message) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped(ec))
        return false;

    const auto id = message->channel_id;
    const auto rig = find(id);
    if (!rig)
    {
        const update_channel_error error{ id, "invalid-channel-id" };
        SEND(error, handle_send, _1);
        return true;
    }

    if (message->max_target == null_hash)
    {
        const update_channel_error error{ id, "max-target-out-of-range" };
        SEND(error, handle_send, _1);
        return true;
    }

    const auto rate = to_rate_difficulty(message->nominal_hash_rate,
        options_.share_interval_seconds);
    const auto automatic = !(options_.start_difficulty > 0.0);
    const auto difficulty = automatic && rate > 0.0 ? rate :
        rig->difficulty();

    rig->set_max_target(message->max_target);
    channel_->suggest(*rig, difficulty);

    // Maximum may lower target at unchanged difficulty.
    const auto bounded = to_bounded_target(rig->difficulty(),
        rig->max_target);
    if (bounded != rig->notified_target)
        channel_->refresh(*rig);

    return true;
}

bool protocol_stratum_v2::handle_receive_close_channel(const code& ec,
    const close_channel::cptr& message) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped(ec))
        return false;

    channel_->remove_rig(message->channel_id);
    return true;
}

// The identity up to any dot is the payout address, unless one is configured.
void protocol_stratum_v2::open_channel(uint32_t request_id,
    const std::string& identity, float hash_rate,
    const hash_digest& max_target, bool standard) NOEXCEPT
{
    BC_ASSERT(stranded());
    chain::script payout{};
    if (!to_payout(payout, identity))
    {
        open_failed(request_id, "unknown-user");
        return;
    }

    if (max_target == null_hash)
    {
        open_failed(request_id, "max-target-out-of-range");
        return;
    }

    if (channel_->rig_count() >= options_.maximum_channels)
    {
        open_failed(request_id, "too-many-channels");
        return;
    }

    // A signed job (signet) leaves an extended rig no extranonce.
    const auto whole = standard || channel_->is_signed();
    const auto rolled = whole ? uint8_t{} : options_.extranonce_size;
    const auto size = whole ? options_.coinbase_extranonce_size() :
        options_.extranonce_prefix_size;

    const auto id = channel_->next_rig();
    const auto floor = to_hash_difficulty(max_target);
    const auto start = channel_->start_difficulty(hash_rate);
    const auto difficulty = std::max(floor, start);
    const auto payee = options_.payout_address.empty() ? rig::party::miner :
        rig::party::pool;
    const auto rig = emplace_shared<v2_rig>(difficulty, id, standard);

    // The worker's own address, none if its account is not one (pooled).
    chain::script own{};
    const auto account = identity.substr(zero, identity.find('.'));
    if (options_.payout_address.empty())
        own = payout;
    else if (output_script(own, account, p2kh_, p2sh_, witness_))
        own = {};

    rig->set_max_target(max_target);
    rig->set_payout(payout, payee);
    rig->opening = request_id;
    rig->rolled = rolled;
    rig->add_worker(identity, server::rig::to_worker(identity, own));
    channel_->register_rig(rig, channel_t::service_t::stratum_v2,
        channel_t::to_transport(channel_->noised(), channel_->websocket(),
            channel_->secure()), channel_->client(), size,
        BIND(handle_registered, _1, rig, identity));
}

// The rig is opened with the extranonce the pool assigned.
void protocol_stratum_v2::handle_registered(const code& ec,
    const v2_rig::ptr& rig, const std::string& identity) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped())
        return;

    if (ec)
    {
        stop(ec);
        return;
    }

    channel_->add_rig(rig->id, rig,
    {
        .service = "stratum_v2",
        .transport = miners::to_transport(channel_->noised(),
            channel_->websocket(), channel_->secure()),
        .client = channel_->client(),
        .workers = { identity }
    });
    channel_->authorize_timer()->stop();
    channel_->start_jobs();
}

void protocol_stratum_v2::send_opened(v2_rig& rig,
    const hash_digest& target) NOEXCEPT
{
    BC_ASSERT(stranded());
    const auto request_id = rig.opening.value();
    rig.opening.reset();
    if (rig.standard)
    {
        const open_standard_mining_channel_success success
        {
            request_id, rig.id, target, rig.extranonce(), {}
        };

        SEND(success, handle_send, _1);
    }
    else
    {
        const open_extended_mining_channel_success success
        {
            request_id, rig.id, target, rig.rolled,
            rig.extranonce(), {}
        };

        SEND(success, handle_send, _1);
    }
}

void protocol_stratum_v2::open_failed(uint32_t request_id,
    const std::string& reason) NOEXCEPT
{
    BC_ASSERT(stranded());
    const open_mining_channel_error error{ request_id, reason };
    SEND(error, handle_send, _1);
}

bool protocol_stratum_v2::to_payout(chain::script& out,
    const std::string& identity) const NOEXCEPT
{
    const auto& address = options_.payout_address;
    const auto name = address.empty() ?
        identity.substr(zero, identity.find('.')) : address;

    return !output_script(out, name, p2kh_, p2sh_, witness_) &&
        out.serialized_size(false) <= max_address_script;
}

protocol_stratum_v2::v2_rig::ptr protocol_stratum_v2::find(
    uint32_t id) const NOEXCEPT
{
    return std::static_pointer_cast<v2_rig>(channel_->find_rig(id));
}

// Shares.
// ----------------------------------------------------------------------------

bool protocol_stratum_v2::handle_receive_submit_shares_standard(
    const code& ec, const submit_shares_standard::cptr& message) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped(ec))
        return false;

    static const data_chunk none{};
    submit_share(
    {
        message->channel_id,
        message->sequence_number,
        message->job_id,
        message->nonce,
        message->ntime,
        message->version,
        none
    }, true);

    return true;
}

bool protocol_stratum_v2::handle_receive_submit_shares_extended(
    const code& ec, const submit_shares_extended::cptr& message) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped(ec))
        return false;

    submit_share(
    {
        message->channel_id,
        message->sequence_number,
        message->job_id,
        message->nonce,
        message->ntime,
        message->version,
        message->extranonce
    }, false);

    return true;
}

// A miner that sends a share that cannot be valid is dropped.
void protocol_stratum_v2::submit_share(const share& share,
    bool standard) NOEXCEPT
{
    BC_ASSERT(stranded());
    const auto rig = find(share.channel_id);
    if (!rig || rig->standard != standard)
    {
        share_failed(share, "invalid-channel-id");
        return;
    }

    const auto job = rig->find(share.job_id);
    if (!job)
    {
        const auto stale = rig->issued(share.job_id);
        reject_share(*rig, stale ? "stale" : "job_not_found");
        share_failed(share, stale ? "stale-share" : "invalid-job-id");
        return;
    }

    const size_t rolled = standard || channel_->is_signed() ? zero :
        options_.extranonce_size;
    if (share.extranonce.size() != rolled)
    {
        share_dropped(share, "invalid-extranonce-size",
            error::invalid_argument);
        return;
    }

    // Version bits are rolled only within the general purpose bits (bip320).
    const auto bits = bit_xor(share.version, job->held->context.version);
    if (!is_zero(bit_and(bits, bit_not(version_rolling_mask))))
    {
        share_dropped(share, "invalid-version", error::invalid_argument);
        return;
    }

    code failed{};
    chain::header header{};
    switch (check_share(*rig, *job, job->difficulty, share.version,
        share.ntime, share.nonce, share.extranonce, header, failed))
    {
        case share_outcome::invalid:
        {
            share_dropped(share, "invalid-share", failed);
            return;
        }
        case share_outcome::low_difficulty:
        {
            share_failed(share, "difficulty-too-low");
            return;
        }
        case share_outcome::duplicate:
        {
            share_failed(share, "duplicate-share");
            return;
        }
        case share_outcome::accepted:
        {
            // A share is valid work, whatever the outcome of a block it mines.
            const submit_shares_success success
            {
                share.channel_id, share.sequence_number, 1,
                to_shares_sum(job->difficulty)
            };

            SEND(success, handle_send, _1);
            accept_share(*rig, *job, header, share.extranonce);
            return;
        }
    }
}

void protocol_stratum_v2::share_failed(const share& share,
    const std::string& reason) NOEXCEPT
{
    BC_ASSERT(stranded());
    const submit_shares_error error
    {
        share.channel_id, share.sequence_number, reason
    };

    SEND(error, handle_send, _1);
}

void protocol_stratum_v2::share_dropped(const share& share,
    const std::string& reason, const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    const submit_shares_error error
    {
        share.channel_id, share.sequence_number, reason
    };

    SEND(error, handle_dropped, _1, ec);
}

void protocol_stratum_v2::handle_dropped(const code& ec,
    const code& reason) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped(ec))
        return;

    stop(reason);
}

// Jobs.
// ----------------------------------------------------------------------------

// A clean job is a future job, activated by its previous block.
void protocol_stratum_v2::send_job(rig& rig,
    const job::cptr& job, bool clean) NOEXCEPT
{
    BC_ASSERT(stranded());
    auto& state = static_cast<v2_rig&>(rig);
    const auto bounded = to_bounded_target(job->difficulty, state.max_target);
    if (state.opening.has_value())
    {
        state.notified_target = bounded;
        send_opened(state, bounded);
    }
    else if (bounded != state.notified_target)
    {
        state.notified_target = bounded;
        const set_target target{ state.id, bounded };
        SEND(target, handle_send, _1);
    }

    const auto id = rig.issue(job, clean);
    const auto& held = *job->held;
    const auto prefix = channel_->job_prefix(*job);
    const auto start = clean ? std::optional<uint32_t>{} :
        std::optional<uint32_t>{ job->timestamp };

    if (state.standard)
    {
        const auto coinbase = coinbase_unwitnessed(prefix, rig.extranonce(),
            job->suffix);

        const new_mining_job standard
        {
            state.id, id, start, held.context.version,
            coinbase_root(bitcoin_hash(coinbase), held.branch)
        };

        SEND(standard, handle_send, _1);
    }
    else
    {
        const auto rolling = !channel_->is_signed();
        const new_extended_mining_job extended
        {
            state.id, id, start, held.context.version, rolling, held.branch,
            prefix, job->suffix
        };

        SEND(extended, handle_send, _1);
    }

    if (clean)
    {
        const auto bits = work_required(held.context, job->timestamp,
            system_settings());

        const set_new_prev_hash previous
        {
            state.id, id, held.previous, job->timestamp, bits
        };

        SEND(previous, handle_send, _1);
    }
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

#undef CLASS

} // namespace server
} // namespace libbitcoin
