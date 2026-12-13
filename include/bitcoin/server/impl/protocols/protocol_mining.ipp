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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_MINING_IPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_MINING_IPP

#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

#define TEMPLATE template <typename Base>
#define CLASS protocol_mining<Base>

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
BC_PUSH_WARNING(SMART_PTR_NOT_NEEDED)
BC_PUSH_WARNING(NO_VALUE_OR_CONST_REF_SHARED_PTR)

// Start/stop.
// ----------------------------------------------------------------------------

TEMPLATE
void CLASS::start() NOEXCEPT
{
    BC_ASSERT(this->stranded());
    if (this->started())
        return;

    mining_->start_mining(*this);
    base::start();
}

TEMPLATE
void CLASS::stopping(const code& ec) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    mining_->stop_mining();
    base::stopping(ec);
}

TEMPLATE
void CLASS::refuse_rig(rig&, const code& ec) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    this->stop(ec);
}

// Shares.
// ----------------------------------------------------------------------------

TEMPLATE
share_outcome CLASS::check_share(rig& rig,
    const std::string& worker, const job& job, double difficulty, bool known,
    uint32_t version, uint32_t timestamp, uint32_t nonce,
    const system::data_chunk& rolled, system::chain::header& out,
    code& ec) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace system;

    // A signed job is valid only with its own version, time and extranonce.
    if (mining_->is_signed() && (version != job.held->context.version ||
        timestamp != job.timestamp || !rolled.empty()))
    {
        ec = system::error::invalid_signet_solution;
        mining_->reject_share(rig, worker, rejection::invalid);
        return share_outcome::invalid;
    }

    return check_coinbase(rig, worker, job, difficulty, known, version,
        timestamp, nonce, coinbase_unwitnessed(mining_->job_prefix(job),
            splice(rig.extranonce(), rolled), job.suffix), out, ec);
}

TEMPLATE
share_outcome CLASS::check_coinbase(rig& rig,
    const std::string& worker, const job& job, double difficulty, bool known,
    uint32_t version, uint32_t timestamp, uint32_t nonce,
    const system::data_chunk& coinbase, system::chain::header& out,
    code& ec) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    const auto outcome = to_outcome(rig, job, difficulty, version,
        timestamp, nonce, coinbase, out, ec);

    if (outcome == share_outcome::accepted)
        credit_share(rig, worker, job, difficulty, out, coinbase);
    else
        mining_->reject_share(rig, worker, to_rejection(outcome, ec, known));

    return outcome;
}

// The miner sets header fields and any coinbase additions within the reserved
// weight and sigops, so a valid header is a valid block.
TEMPLATE
share_outcome CLASS::to_outcome(rig& rig, const job& job,
    double difficulty, uint32_t version, uint32_t timestamp, uint32_t nonce,
    const system::data_chunk& coinbase, system::chain::header& out,
    code& ec) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace system;

    const auto& bitcoin = this->system_settings();
    const auto& held = *job.held;
    out = chain::header
    {
        version,
        held.previous,
        coinbase_root(bitcoin_hash(coinbase), held.branch),
        timestamp,
        work_required(held.context, job.timestamp, bitcoin),
        nonce
    };

    const auto limit = add<uint64_t>(network::unix_time(),
        bitcoin.timestamp_limit_seconds);

    auto ctx = held.context;
    ctx.work_required = work_required(ctx, timestamp, bitcoin);
    ec = out.accept(ctx, bitcoin.retargeting_interval());
    if (ec)
        return share_outcome::invalid;

    if (timestamp < minimum_timestamp(ctx, bitcoin))
    {
        ec = system::error::anachronistic_timestamp;
        return share_outcome::invalid;
    }

    if (timestamp > limit)
    {
        ec = system::error::futuristic_timestamp;
        return share_outcome::invalid;
    }

    const auto hash = out.hash();
    const auto value = to_uintx(hash);
    if (value > to_share_target(difficulty) &&
        value > chain::compact::expand(out.bits()))
        return share_outcome::low_difficulty;

    if (!rig.accept(hash))
        return share_outcome::duplicate;

    return share_outcome::accepted;
}

TEMPLATE
void CLASS::retarget(rig& rig) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    mining_->retarget(rig);
}

TEMPLATE
void CLASS::reject_share(rig& rig, const std::string& worker,
    rejection reason) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    mining_->reject_share(rig, worker, reason);
}

TEMPLATE
bool CLASS::is_untimely(const code& ec) NOEXCEPT
{
    using namespace system::error;
    return ec == futuristic_timestamp || ec == anachronistic_timestamp ||
        ec == early_timestamp || ec == negative_timespan;
}

// A low difficulty share of an unknown target is stale.
TEMPLATE
typename CLASS::rejection CLASS::to_rejection(share_outcome outcome,
    const code& ec, bool known) NOEXCEPT
{
    switch (outcome)
    {
        case share_outcome::duplicate:
            return rejection::duplicate;
        case share_outcome::low_difficulty:
            return known ? rejection::difficulty : rejection::stale;
        default:
            return is_untimely(ec) ? rejection::time : rejection::invalid;
    }
}

// The pool builds the coinbase, which pays the pool if its payout is
// configured and the rig is paid by it, otherwise the miner.
TEMPLATE
typename CLASS::work CLASS::to_work(const rig& rig, uint32_t target,
    const database::header_link& header) const NOEXCEPT
{
    const auto pooled = options_.payout_address &&
        !rig.payout().ops().empty();

    return { target, header, false, pooled };
}

// The target of a share is the easier of its job and its block.
TEMPLATE
void CLASS::credit_share(rig& rig, const std::string& worker,
    const job& job, double difficulty, const system::chain::header& header,
    const system::data_chunk& coinbase) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace system;

    const auto bits = work_required(job.held->context, job.timestamp,
        this->system_settings());
    const auto target = std::max(to_share_target(difficulty),
        chain::compact::expand(bits));
    auto share = to_work(rig, chain::compact::compress(target),
        job.held->parent);
    share.hash = header.hash();

    if (to_uintx(header.hash()) <= chain::compact::expand(header.bits()))
        share.found = to_shared(node::mining_pool::solution
        {
            to_shared<chain::header>(header), {}, job.held,
            coinbase_wire(job.held->context, coinbase)
        });

    mining_->credit_share(rig, worker, share);
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

#undef CLASS
#undef TEMPLATE

} // namespace server
} // namespace libbitcoin

#endif
