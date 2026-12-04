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

// Shares.
// ----------------------------------------------------------------------------

TEMPLATE
share_outcome CLASS::check_share(rig& rig,
    const database::worker_link& worker, const job& job, double difficulty,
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
        credit_share(rig, worker, job, difficulty, share_outcome::invalid);
        return share_outcome::invalid;
    }

    return check_coinbase(rig, worker, job, difficulty, version, timestamp,
        nonce, coinbase_unwitnessed(mining_->job_prefix(job),
            splice(rig.extranonce(), rolled), job.suffix), out, ec);
}

TEMPLATE
share_outcome CLASS::check_coinbase(rig& rig,
    const database::worker_link& worker, const job& job, double difficulty,
    uint32_t version, uint32_t timestamp, uint32_t nonce,
    const system::data_chunk& coinbase, system::chain::header& out,
    code& ec) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    const auto outcome = to_outcome(rig, job, difficulty, version,
        timestamp, nonce, coinbase, out, ec);

    credit_share(rig, worker, job, difficulty, outcome);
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
void CLASS::accept_share(rig& rig, const database::worker_link& worker,
    const job& job, const system::chain::header& header,
    const system::data_chunk& rolled) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace system;
    accept_coinbase(rig, worker, job, header, coinbase_unwitnessed(
        mining_->job_prefix(job), splice(rig.extranonce(), rolled),
        job.suffix));
}

TEMPLATE
void CLASS::accept_coinbase(rig& rig, const database::worker_link& worker,
    const job& job, const system::chain::header& header,
    const system::data_chunk& coinbase) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace system;

    if (to_uintx(header.hash()) <= chain::compact::expand(header.bits()))
        submit_mined(rig, worker, header, job, coinbase);

    mining_->retarget(rig);
}

TEMPLATE
void CLASS::reject_share(const database::worker_link& worker) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    mining_->credit_share(worker, false, {});
}

// The pool builds the coinbase, which pays the pool if its payout is
// configured and the rig is paid by it, otherwise the miner.
TEMPLATE
typename CLASS::work CLASS::to_work(const rig& rig, uint32_t target,
    const database::header_link& header) const NOEXCEPT
{
    const auto pooled = !options_.payout_address.empty() &&
        !rig.payout().ops().empty();

    return { target, header, false, pooled };
}

// The target of a share is the easier of its job and its block.
TEMPLATE
void CLASS::credit_share(const rig& rig, const database::worker_link& worker,
    const job& job, double difficulty, share_outcome outcome) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace system;

    if (outcome != share_outcome::accepted)
    {
        mining_->credit_share(worker, false, {});
        return;
    }

    const auto bits = work_required(job.held->context, job.timestamp,
        this->system_settings());
    const auto target = std::max(to_share_target(difficulty),
        chain::compact::expand(bits));
    mining_->credit_share(worker, true, to_work(rig,
        chain::compact::compress(target), job.held->parent));
}

// Blocks.
// ----------------------------------------------------------------------------

TEMPLATE
void CLASS::submit_mined(const rig& rig, const database::worker_link& worker,
    const system::chain::header& header, const job& job,
    const system::data_chunk& unwitnessed) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace system;

    const auto& query = this->archive();
    const auto& links = job.held->links;
    const auto coinbase = coinbase_wire(job.held->context, unwitnessed);

    const auto hash = header.hash();
    mining_->set_mined(hash, { job.held->context.height, worker,
        to_work(rig, header.bits(), {}) });

    data_chunk data{};
    write::bytes::data sink{ data };
    header.to_data(sink);
    sink.write_variable(add1(links.size()));
    sink.write_bytes(coinbase);

    for (const auto& link: links)
    {
        const auto tx = query.get_wire_tx(link, true);
        if (tx.empty())
        {
            handle_submitted(hash, submission::failed,
                database::error::integrity);
            return;
        }

        sink.write_bytes(tx);
    }

    sink.flush();
    const auto block = to_shared<chain::view::block>(std::move(data), true);
    if (!block->is_valid())
    {
        handle_submitted(hash, submission::failed, database::error::integrity);
        return;
    }

    this->submit_block(to_shared<chain::header>(header), block,
        !options_.check_blocks, this->gate());
}

// The block is the template with the miner's valid header, so a block that
// is not valid is a store integrity fault. One not confirmed is not a fault.
TEMPLATE
void CLASS::handle_submitted(const system::hash_digest& hash,
    submission outcome, const code& ec) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    auto mined = mining_->take_mined(hash);
    const auto block = "[" + system::encode_hash(hash) + ":" +
        std::to_string(mined.height) + "]";

    switch (outcome)
    {
        case submission::accepted:
        case submission::duplicate:
        {
            LOGN("Stratum block accepted " << block);
            mined.block.header = this->archive().to_header(hash);
            mining_->found_block(mined.worker, mined.block);
            break;
        }
        case submission::inconclusive:
        case submission::duplicate_inconclusive:
        {
            LOGN("Stratum block inconclusive " << block);
            break;
        }
        case submission::duplicate_invalid:
        case submission::bad_parent:
        case submission::rejected:
        case submission::failed:
        {
            LOGF("Stratum block invalid " << block << ", " << ec.message());
            this->fault(database::error::integrity);
            break;
        }
    }
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

#undef CLASS
#undef TEMPLATE

} // namespace server
} // namespace libbitcoin

#endif
