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

// Bytes of the registration identity.
constexpr size_t maximum_identity = 64;

// Targets retained for share submission, the oldest dropped first.
constexpr size_t maximum_targets = rig::maximum_jobs;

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
        channel_->authorize_timer()->start(BIND(handle_timeout, _1));

    mining_t::start();
}

void protocol_stratum_sl::stopping(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    channel_->authorize_timer()->stop();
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

bool protocol_stratum_sl::handle_receive_register_request(const code& ec,
    const register_request::cptr& message) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped(ec))
        return false;

    channel_->set_handshaked();
    channel_->set_client(message->user_agent);
    channel_->authorize_timer()->stop();

    if (message->user_identity.size() > maximum_identity)
    {
        register_failed(register_status::rejected, "invalid-identity",
            network::error::unauthorized);
        return true;
    }

    // A signed job (signet) leaves the miner no extranonce.
    const auto size = channel_->is_signed() ?
        options_.coinbase_extranonce_size() : options_.extranonce_prefix_size;

    const auto difficulty = channel_->start_difficulty(static_cast<double>(
        message->nominal_hash_rate));
    const auto session = emplace_shared<sl_rig>(difficulty);
    session->targets.emplace_back(uint8_t{}, difficulty);

    // Miner outputs allocate the reward, otherwise the configured address.
    const auto managed = open() && !is_zero(options_.miner_outputs);
    const auto& identity = message->user_identity;
    session->set_payout(managed ? chain::script{} : options_.payout,
        managed ? rig::party::miner : rig::party::pool);
    session->add_worker(identity, server::rig::to_worker(identity, {}));
    channel_->identify(*session, channel_t::service_t::stratum_sl,
        channel_t::to_transport(false, channel_->websocket(),
            channel_->secure()), channel_->client(),
        server::rig::to_extranonce(channel_->identifier(), size));

    channel_->add_rig(rig_id, session);
    channel_->start_jobs();
    return true;
}

void protocol_stratum_sl::register_failed(register_status status,
    const std::string& reason, const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    const register_response response
    {
        .status = status,
        .server_identity = {},
        .server_agent = {},
        .network_magic = magic_,
        .session_extranonce = {},
        .reject_reason = reason
    };

    SEND(response, handle_dropped, _1, ec);
}

void protocol_stratum_sl::send_registered() NOEXCEPT
{
    BC_ASSERT(stranded());
    const auto session = find();
    const register_response response
    {
        .status = register_status::accepted,
        .server_identity = {},
        .server_agent = agent_,
        .network_magic = magic_,
        .session_extranonce = session->extranonce(),
        .reject_reason = {}
    };

    SEND(response, handle_send, _1);
}

protocol_stratum_sl::sl_rig::ptr protocol_stratum_sl::find() const NOEXCEPT
{
    return std::static_pointer_cast<sl_rig>(channel_->find_rig(rig_id));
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
        const auto superseded = session->superseded(share.job_id);
        reject_share(*session, session->first_worker(),
            session->issued(share.job_id) ? rejection::stale :
                rejection::invalid);
        share_responded(share, share_status::stale, superseded ?
            "stale-prevhash" : "stale-job");
        return true;
    }

    if (share.ntime < job->timestamp)
    {
        reject_share(*session, session->first_worker(), rejection::time);
        share_responded(share, share_status::rejected, "time-too-old");
        return true;
    }

    const auto limit = add<uint64_t>(network::unix_time(),
        system_settings().timestamp_limit_seconds);
    if (share.ntime > limit)
    {
        reject_share(*session, session->first_worker(), rejection::time);
        share_responded(share, share_status::rejected, "time-too-new");
        return true;
    }

    // Shares are ordered, so a share supersedes the targets preceding its own.
    // A share of an unknown target is checked only against the block target.
    auto& targets = session->targets;
    const auto target = std::ranges::find_if(targets,
        [&](const auto& entry) NOEXCEPT
        {
            return entry.first == share.target_id;
        });

    const auto known = target != targets.end();
    const auto required = work_required(job->held->context, job->timestamp,
        system_settings());
    const auto block = to_share_difficulty(chain::compact::expand(required));
    const auto difficulty = known ? std::min(target->second, block) : block;
    if (known)
        targets.erase(targets.begin(), target);

    // Version bits are rolled only within the general purpose bits (bip320).
    const auto mask = channel_->is_signed() ? uint32_t{} : version_rolling_mask;
    const auto bits = bit_xor(share.version, job->held->context.version);
    if (!is_zero(bit_and(bits, bit_not(mask))))
    {
        share_dropped(share, "invalid-version-mask", error::invalid_argument);
        return true;
    }

    const auto& extranonce = share.miner_extranonce;
    const auto& prefix = session->extranonce();
    if (extranonce.size() < prefix.size() ||
        extranonce.size() > options_t::maximum_share_extranonce ||
        !std::equal(prefix.cbegin(), prefix.cend(), extranonce.cbegin()))
    {
        share_dropped(share, "invalid-extranonce-prefix",
            error::invalid_argument);
        return true;
    }

    if (open())
        submit_open(*session, *job, difficulty, known, share);
    else
        submit_closed(*session, *job, difficulty, known, share);

    return true;
}

// The closed coinbase is the job's, with the miner's extranonce of its size.
void protocol_stratum_sl::submit_closed(sl_rig& session,
    const job& job, double difficulty, bool known,
    const submit_share& share) NOEXCEPT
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
    if (extranonce.size() != channel_->extranonce_size())
    {
        share_dropped(share, "invalid-scriptsig-length",
            error::invalid_argument);
        return;
    }

    code failed{};
    chain::header header{};
    const auto offset = session.extranonce().size();
    const auto start = std::next(extranonce.cbegin(), offset);
    const data_chunk rolled{ start, extranonce.cend() };

    const auto worker = session.first_worker();
    const auto outcome = check_share(session, worker, job, difficulty, known,
        share.version, share.ntime, share.nonce, rolled, header, failed);
    if (respond(session, share, outcome, known, header, failed))
        retarget(session);
}

// The open coinbase adds the miner's extranonce, graffiti and outputs, within
// the reserved weight and sigops, the outputs allocating the unallocated value.
void protocol_stratum_sl::submit_open(sl_rig& session,
    const job& job, double difficulty, bool known,
    const submit_share& share) NOEXCEPT
{
    BC_ASSERT(stranded());
    coinbase_template coinbase{};
    if (!to_template(coinbase, job))
    {
        stop(error::invalid_argument);
        return;
    }

    const auto& graffiti = share.miner_graffiti;
    if (graffiti.size() > graffiti_budget(coinbase))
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
        coinbase_value(*job.held, system_settings());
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
        coinbase.graffiti.size() + graffiti.size();
    if (script < chain::min_coinbase_size ||
        script > chain::max_coinbase_size)
    {
        share_dropped(share, "invalid-scriptsig-length",
            error::invalid_argument);
        return;
    }

    const auto count = coinbase.outputs + share.miner_vout_count;
    if (is_zero(count))
    {
        share_dropped(share, "empty-coinbase-vouts", error::invalid_argument);
        return;
    }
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
    const auto sigops = node_settings().mine.coinbase_sigops;
    if (added.sigops > floored_subtract<size_t>(sigops, base.sigops))
    {
        share_dropped(share, "coinbase-sigops-exceeded",
            error::invalid_argument);
        return;
    }

    code failed{};
    chain::header header{};
    const auto tx = to_coinbase(coinbase, share);
    const auto worker = session.first_worker();
    const auto outcome = check_coinbase(session, worker, job, difficulty,
        known, share.version, share.ntime, share.nonce, tx, header, failed);
    if (respond(session, share, outcome, known, header, failed))
        retarget(session);
}

// A share is valid work, whatever the outcome of a block it mines.
bool protocol_stratum_sl::respond(sl_rig&, const submit_share& share,
    share_outcome outcome, bool known, const chain::header& header,
    const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    switch (outcome)
    {
        case share_outcome::invalid:
        {
            share_dropped(share, "consensus-invalid", ec);
            return false;
        }
        case share_outcome::low_difficulty:
        {
            if (!known)
            {
                share_responded(share, share_status::stale, "stale-target");
                return false;
            }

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
                chain::compact::expand(header.bits());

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
        if (!source)
            return "malformed-payout-output";

        const auto size = source.read_size();
        if (!source)
            return "malformed-payout-script";

        const auto data = source.read_bytes(size);
        if (!source)
            return "malformed-payout-output";

        if (data.empty())
            return "script0-prohibited";

        // An op_return payload is push only.
        const chain::script script{ data, false };
        const auto& ops = script.ops();
        if (script.is_underflow())
            return "malformed-payout-script";

        if (chain::script::is_pay_op_return_pattern(ops))
        {
            const auto first = std::next(ops.cbegin());
            const chain::operations pushes{ first, ops.cend() };
            if (!chain::script::is_push_only_pattern(pushes))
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
        .block_found = false,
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

// A signed coinbase (signet) cannot carry the miner's additions.
bool protocol_stratum_sl::open() const NOEXCEPT
{
    return options_.open() && !channel_->is_signed();
}

void protocol_stratum_sl::refuse_rig(rig& rig, const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    auto& state = static_cast<sl_rig&>(rig);
    if (!state.registering)
    {
        stop(ec);
        return;
    }

    state.registering = false;
    register_failed(register_status::rejected, "not-current", ec);
}

// The registration is answered with the first job, then the target if changed.
void protocol_stratum_sl::send_job(rig& rig,
    const job::cptr& job, bool clean) NOEXCEPT
{
    BC_ASSERT(stranded());
    auto& state = static_cast<sl_rig&>(rig);
    if (state.registering)
    {
        state.registering = false;
        send_registered();
    }

    const auto target = from_uintx(to_share_target(job->difficulty));
    if (target != state.notified_target)
    {
        if (state.targets.size() == maximum_targets)
            state.targets.pop_front();

        const auto id = state.next_target;
        state.next_target = id == max_uint8 ? uint8_t{ 1 } : add1(id);
        state.targets.emplace_back(id, job->difficulty);
        state.notified_target = target;
        const set_target notify{ target, id };
        SEND(notify, handle_send, _1);
    }

    mining_job out{};
    if (!to_job(out, *job, rig.issue(job, clean)))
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
    const auto prefix = channel_->job_prefix(job);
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

    const auto first = std::next(suffix.cbegin(), start);
    const auto last = std::next(suffix.cbegin(), end);
    const auto script = std::next(prefix.cbegin(), add1(script_offset));

    out.version = version;
    out.sequence = sequence;
    out.lock_time = from_little_endian<uint32_t>(data_chunk
    {
        last, suffix.cend()
    });

    out.outputs = possible_narrow_cast<size_t>(outputs);
    out.vouts = { first, last };

    if (!open())
    {
        out.head = { script, prefix.cend() };
        out.script_size = script_size;
        return true;
    }

    const auto& held = *job.held;
    out.head = coinbase_head(held.context.height);
    out.graffiti = to_chunk(options_.coinbase_tag);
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
    const auto script = coinbase.head.size() + coinbase.graffiti.size();
    const auto size = fixed + variable_size(script) + script +
        variable_size(coinbase.outputs) + coinbase.vouts.size();
    const auto weight = size * weight_factor +
        (witnessed ? coinbase_witness_size : zero);

    return floored_subtract<size_t>(node_settings().mine.coinbase_weight,
        weight);
}

// The script tail is empty.
data_chunk protocol_stratum_sl::to_coinbase(const coinbase_template& coinbase,
    const submit_share& share) NOEXCEPT
{
    const auto& extranonce = share.miner_extranonce;
    const auto& graffiti = share.miner_graffiti;
    const auto script = coinbase.head.size() + extranonce.size() +
        coinbase.graffiti.size() + graffiti.size();

    data_chunk out{};
    write::bytes::data sink{ out };
    sink.write_4_bytes_little_endian(coinbase.version);
    sink.write_variable(one);
    sink.write_bytes(null_hash);
    sink.write_4_bytes_little_endian(chain::point::null_index);
    sink.write_variable(script);
    sink.write_bytes(coinbase.head);
    sink.write_bytes(extranonce);
    sink.write_bytes(coinbase.graffiti);
    sink.write_bytes(graffiti);
    sink.write_4_bytes_little_endian(coinbase.sequence);
    sink.write_variable(coinbase.outputs + share.miner_vout_count);
    sink.write_bytes(share.miner_vouts);
    sink.write_bytes(coinbase.vouts);
    sink.write_4_bytes_little_endian(coinbase.lock_time);
    sink.flush();
    return out;
}

// Open mode graffiti budget is bounded by the 100-byte coinbase scriptSig
// ceiling after reserving worst-case miner extranonce (16 bytes).
uint8_t protocol_stratum_sl::graffiti_budget(
    const coinbase_template& coinbase) const NOEXCEPT
{
    const auto fixed = coinbase.head.size() +
        options_t::maximum_share_extranonce + coinbase.graffiti.size();
    const auto headroom = floored_subtract<size_t>(
        chain::max_coinbase_size, fixed);
    return possible_narrow_cast<uint8_t>(
        std::min<size_t>(options_.graffiti_budget, headroom));
}

bool protocol_stratum_sl::to_job(mining_job& out, const job& job,
    uint32_t id) const NOEXCEPT
{
    coinbase_template coinbase{};
    if (!to_template(coinbase, job))
        return false;

    const auto& held = *job.held;
    const auto& bitcoin = system_settings();
    const auto value = coinbase_value(held, bitcoin);
    const auto opened = open();
    const auto txs = std::min<size_t>(add1(held.links.size()), max_uint16);
    const auto budget = opened ? weight_budget(coinbase, job) :
        channel_->extranonce_size() * weight_factor;
    const auto managed = opened && !is_zero(options_.miner_outputs);
    const auto rolling = !channel_->is_signed();

    out.job_id = id;
    out.version_rolling_mask = rolling ? version_rolling_mask : uint32_t{};
    out.coinbase_version = coinbase.version;
    out.coinbase_sequence = coinbase.sequence;
    out.coinbase_lock_time = coinbase.lock_time;
    out.script_sig_head = coinbase.head;
    out.template_graffiti = coinbase.graffiti;
    out.template_vout_count = possible_narrow_cast<uint16_t>(coinbase.outputs);
    out.template_vouts = coinbase.vouts;
    out.merkle_path = held.branch;
    out.version = held.context.version;
    out.prev_hash = held.previous;
    out.ntime = job.timestamp;
    out.nbits = work_required(held.context, job.timestamp, bitcoin);
    out.height = possible_narrow_cast<uint32_t>(held.context.height);
    out.total_sats = value;
    out.unallocated_sats = managed ? value : zero;
    out.tx_count = possible_narrow_cast<uint16_t>(txs);
    out.coinbase_weight_budget = possible_narrow_cast<uint32_t>(
        std::min<size_t>(budget, max_uint32));
    out.graffiti_budget = opened ? graffiti_budget(coinbase) : uint8_t{};
    out.script_sig_len = coinbase.script_size;
    return true;
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

#undef CLASS

} // namespace server
} // namespace libbitcoin
