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

// Stop.
// ----------------------------------------------------------------------------

TEMPLATE
void CLASS::stopping(const code& ec) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    if (active_.exchange(false))
        this->demand_template(false);

    for (const auto& entry: channels_)
        this->mining()->remove(entry.second->key());

    channels_.clear();
    decay_timer_->stop();
    easy_timer_->stop();
    sign_timer_->stop();
    base::stopping(ec);
}

// Channels.
// ----------------------------------------------------------------------------

TEMPLATE
void CLASS::add_channel(uint32_t id, const mining_channel::ptr& channel,
    miners::channel&& entry) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    entry.id = miners::to_id(this->identifier(), id);
    entry.address = this->opposite().to_string();
    entry.connected = miners::now();
    entry.difficulty = channel->difficulty();
    channel->set_key(entry.id);
    this->mining()->add(std::move(entry));
    channels_.emplace(id, channel);
}

TEMPLATE
void CLASS::remove_channel(uint32_t id) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    const auto it = channels_.find(id);
    if (it == channels_.end())
        return;

    this->mining()->remove(it->second->key());
    channels_.erase(it);
}

TEMPLATE
mining_channel::ptr CLASS::find_channel(uint32_t id) const NOEXCEPT
{
    BC_ASSERT(this->stranded());
    const auto it = channels_.find(id);
    return it == channels_.end() ? mining_channel::ptr{} : it->second;
}

TEMPLATE
size_t CLASS::mining_channel_count() const NOEXCEPT
{
    BC_ASSERT(this->stranded());
    return channels_.size();
}

// Events.
// ----------------------------------------------------------------------------

TEMPLATE
bool CLASS::handle_chase(const code& ec, node::event_value value) NOEXCEPT
{
    using namespace std::placeholders;

    // Do not pass ec to stopped, it is not a call status.
    if (this->stopped())
        return false;

    if (node::to_chase(value) == node::chase::template_ &&
        active_.load(std::memory_order_relaxed))
        this->get_template(this->template bind<CLASS>(&CLASS::handle_template,
            _1, _2));

    return base::handle_chase(ec, value);
}

// Jobs.
// ----------------------------------------------------------------------------

TEMPLATE
void CLASS::start_jobs() NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace std::placeholders;

    if (!active_.exchange(true))
    {
        this->demand_template(true);
        start_decay();
        start_signing();
    }

    this->get_template(this->template bind<CLASS>(&CLASS::handle_template,
        _1, _2));
}

TEMPLATE
void CLASS::handle_template(const code& ec,
    const node::block_template::cptr& held) NOEXCEPT
{
    if (this->stopped())
        return;

    POST(do_template, ec, held);
}

TEMPLATE
void CLASS::do_template(const code& ec,
    const node::block_template::cptr& held) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace system;
    using namespace system::chain;
    using namespace std::placeholders;

    if (this->stopped() || ec)
        return;

    if (held->previous != this->archive().get_top_confirmed_hash())
    {
        this->get_template(this->template bind<CLASS>(&CLASS::handle_template,
            _1, _2));
        return;
    }

    const auto& ctx = held->context;
    const auto& bitcoin = this->system_settings();
    const auto height = ctx.height;
    const auto minimum = minimum_timestamp(ctx, bitcoin);
    const auto timestamp = std::max(network::unix_time(), minimum);
    const auto bits = work_required(ctx, timestamp, bitcoin);
    const auto subsidy = block::subsidy(height,
        bitcoin.subsidy_interval_blocks,
        bitcoin.initial_subsidy(),
        bitcoin.forks.bip42);

    const auto value = ceilinged_add(subsidy, held->fees);
    const auto prefix = coinbase_prefix(height, options_.coinbase_tag,
        extranonce_size());

    for (const auto& entry: channels_)
    {
        auto& channel = *entry.second;
        const auto current = channel.current();
        if (current && current->held == held)
            continue;

        job next
        {
            held,
            prefix,
            {},
            held->previous,
            ctx.version,
            bits,
            timestamp,
            job_difficulty(channel.difficulty(), bits),
            value
        };

        if (!set_suffix(channel, next))
        {
            this->stop(system::error::invalid_signet_solution);
            return;
        }

        const auto clean = !current || current->previous != held->previous;
        send_job(channel, to_shared(std::move(next)), clean);
    }

    start_easy(ctx, timestamp);
}

// The current job is issued again at the channel difficulty and a later time,
// clean if the work required of that time differs.
TEMPLATE
void CLASS::refresh(mining_channel& channel) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    this->mining()->set_difficulty(channel.key(), channel.difficulty());
    const auto current = channel.current();
    if (!current)
        return;

    auto copy = *current;
    copy.timestamp = std::max(network::unix_time(), add1(current->timestamp));
    copy.bits = work_required(current->held->context, copy.timestamp,
        this->system_settings());
    copy.difficulty = job_difficulty(channel.difficulty(), copy.bits);
    if (is_signed() && !set_suffix(channel, copy))
    {
        this->stop(system::error::invalid_signet_solution);
        return;
    }

    const auto clean = copy.bits != current->bits;
    send_job(channel, system::to_shared(std::move(copy)), clean);
}

// Signing.
// ----------------------------------------------------------------------------

TEMPLATE
bool CLASS::is_signed() const NOEXCEPT
{
    return !this->server_settings().signet.secrets.empty();
}

// A signed job carries the solution of the channel's coinbase, so the miner
// rolls only the nonce. It is issued again each second, with a later time.
TEMPLATE
void CLASS::start_signing() NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace std::placeholders;

    if (this->stopped() || !is_signed())
        return;

    sign_timer_->start(this->template bind<CLASS>(&CLASS::handle_signing,
        _1), network::seconds(1));
}

TEMPLATE
void CLASS::handle_signing(const code& ec) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    if (this->canceled(ec))
        return;

    for (const auto& entry: channels_)
        refresh(*entry.second);

    start_signing();
}

TEMPLATE
bool CLASS::set_suffix(const mining_channel& channel, job& job) const NOEXCEPT
{
    using namespace system;
    const auto& held = *job.held;
    const auto& ctx = held.context;
    if (!is_signed())
    {
        job.suffix = coinbase_suffix(ctx, job.value, channel.payout(),
            held.commitment);
        return true;
    }

    const auto bare = coinbase_suffix(ctx.height, job.value, channel.payout(),
        held.commitment, {});
    const chain::transaction coinbase
    {
        coinbase_unwitnessed(job.prefix, channel.extranonce(), bare), false
    };

    hashes txids{ coinbase.hash(false) };
    txids.reserve(add1(held.txs.size()));
    for (const auto& tx: held.txs)
        txids.push_back(tx.txid);

    data_chunk solution{};
    const chain::header header
    {
        job.version, job.previous, {}, job.timestamp, job.bits, {}
    };

    if (!signet_solution(solution, header, coinbase, std::move(txids),
        this->system_settings().signet_challenge,
        this->server_settings().signet.secrets))
        return false;

    job.suffix = coinbase_suffix(ctx.height, job.value, channel.payout(),
        held.commitment, solution);
    return true;
}

// Jobs are issued again when minimum difficulty is first allowed (testnet).
TEMPLATE
void CLASS::start_easy(const system::chain::context& ctx,
    uint32_t timestamp) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace system;
    using namespace std::placeholders;

    easy_timer_->stop();
    const auto easy = easy_timestamp(ctx, this->system_settings());
    if (this->stopped() || !easy || (timestamp >= easy.value()))
        return;

    const auto wait = floored_subtract(easy.value(), network::unix_time());
    easy_timer_->start(this->template bind<CLASS>(&CLASS::handle_easy, _1),
        network::seconds(wait));
}

TEMPLATE
void CLASS::handle_easy(const code& ec) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    if (this->canceled(ec))
        return;

    for (const auto& entry: channels_)
        refresh(*entry.second);
}

// Shares.
// ----------------------------------------------------------------------------

TEMPLATE
share_outcome CLASS::check_share(mining_channel& channel, const job& job,
    double difficulty, uint32_t version, uint32_t timestamp, uint32_t nonce,
    const system::data_chunk& rolled, system::chain::header& out,
    code& ec) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace system;

    // A signed job is valid only with its own version, time and extranonce.
    if (is_signed() && (version != job.version ||
        timestamp != job.timestamp || !rolled.empty()))
    {
        ec = system::error::invalid_signet_solution;
        record_share(channel, job, difficulty, out, share_outcome::invalid);
        return share_outcome::invalid;
    }

    return check_coinbase(channel, job, difficulty, version, timestamp, nonce,
        coinbase_unwitnessed(job.prefix, splice(channel.extranonce(), rolled),
            job.suffix), out, ec);
}

TEMPLATE
share_outcome CLASS::check_coinbase(mining_channel& channel, const job& job,
    double difficulty, uint32_t version, uint32_t timestamp, uint32_t nonce,
    const system::data_chunk& coinbase, system::chain::header& out,
    code& ec) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    const auto outcome = to_outcome(channel, job, difficulty, version,
        timestamp, nonce, coinbase, out, ec);

    record_share(channel, job, difficulty, out, outcome);
    return outcome;
}

// The miner sets header fields and any coinbase additions within the reserved
// weight and sigops, so a valid header is a valid block.
TEMPLATE
share_outcome CLASS::to_outcome(mining_channel& channel, const job& job,
    double difficulty, uint32_t version, uint32_t timestamp, uint32_t nonce,
    const system::data_chunk& coinbase, system::chain::header& out,
    code& ec) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace system;

    out = chain::header
    {
        version,
        job.previous,
        coinbase_root(bitcoin_hash(coinbase), job.held->branch),
        timestamp,
        job.bits,
        nonce
    };

    const auto& bitcoin = this->system_settings();
    const auto limit = add<uint64_t>(network::unix_time(),
        bitcoin.timestamp_limit_seconds);

    auto ctx = job.held->context;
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
        value > chain::compact::expand(job.bits))
        return share_outcome::low_difficulty;

    if (!channel.accept(hash))
        return share_outcome::duplicate;

    return share_outcome::accepted;
}

TEMPLATE
void CLASS::accept_share(mining_channel& channel, const job& job,
    const system::chain::header& header,
    const system::data_chunk& rolled) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace system;
    accept_coinbase(channel, job, header, coinbase_unwitnessed(job.prefix,
        splice(channel.extranonce(), rolled), job.suffix));
}

TEMPLATE
void CLASS::accept_coinbase(mining_channel& channel, const job& job,
    const system::chain::header& header,
    const system::data_chunk& coinbase) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace system;

    if (to_uintx(header.hash()) <= chain::compact::expand(job.bits))
        submit_mined(channel, header, job, coinbase);

    retarget(channel);
}

TEMPLATE
void CLASS::reject_share(const mining_channel& channel,
    const std::string& result) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    const auto current = channel.current();
    const auto height = current ? current->held->context.height : zero;
    this->mining()->add_share(channel.key(),
    {
        miners::now(), height, channel.difficulty(), result
    }, false);
}

TEMPLATE
void CLASS::record_share(const mining_channel& channel, const job& job,
    double difficulty, const system::chain::header& header,
    share_outcome outcome) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace system;

    std::string result{};
    switch (outcome)
    {
        case share_outcome::accepted:
            result = to_uintx(header.hash()) <= chain::compact::expand(job.bits) ?
                "submitted" : "accepted";
            break;
        case share_outcome::duplicate:
            result = "duplicate";
            break;
        case share_outcome::low_difficulty:
            result = "low_difficulty";
            break;
        case share_outcome::invalid:
            result = "invalid";
            break;
    }

    this->mining()->add_share(channel.key(),
    {
        miners::now(), job.held->context.height, difficulty, result
    }, outcome == share_outcome::accepted);
}

// Difficulty.
// ----------------------------------------------------------------------------

TEMPLATE
double CLASS::start_difficulty(double hash_rate) const NOEXCEPT
{
    return options_.initial_difficulty(hash_rate);
}

// A share is never harder than the block of its job.
TEMPLATE
double CLASS::job_difficulty(double difficulty, uint32_t bits) NOEXCEPT
{
    const auto block = to_share_difficulty(system::chain::compact::expand(bits));
    return std::min(difficulty, block);
}

TEMPLATE
double CLASS::floor(const mining_channel& channel) const NOEXCEPT
{
    return std::max(options_.minimum_difficulty, channel.floor());
}

// The difficulty moves toward the configured share interval (vardiff).
TEMPLATE
void CLASS::retarget(mining_channel& channel) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace system;

    const auto interval = options_.share_interval_seconds;
    if (is_zero(interval))
        return;

    // Shares of a capped job are not of the channel difficulty.
    const auto current = channel.current();
    if (current && current->difficulty < channel.difficulty())
    {
        channel.reset_window();
        return;
    }

    const auto count = channel.shares();
    const auto elapsed = channel.elapsed();
    const auto target = to_floating(interval);
    if (count < retarget_shares &&
        elapsed < target * to_floating(retarget_shares))
        return;

    channel.reset_window();
    const auto observed = elapsed / to_floating(count);
    const auto ratio = observed > 0.0 ?
        std::clamp(target / observed, minimum_ratio, maximum_ratio) :
        maximum_ratio;

    if (ratio > lower_dead_band && ratio < upper_dead_band)
        return;

    const auto difficulty = std::max(floor(channel),
        channel.difficulty() * ratio);

    if (difficulty == channel.difficulty())
        return;

    channel.set_difficulty(difficulty);
    refresh(channel);
}

// Without shares the difficulty cannot retarget, so it decays by the timer.
TEMPLATE
void CLASS::start_decay() NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace std::placeholders;

    const auto interval = options_.share_interval_seconds;
    if (this->stopped() || is_zero(interval))
        return;

    const auto span = network::seconds(interval * decay_intervals);
    decay_timer_->start(this->template bind<CLASS>(&CLASS::handle_decay, _1),
        span);
}

TEMPLATE
void CLASS::handle_decay(const code& ec) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    if (this->canceled(ec))
        return;

    for (const auto& entry: channels_)
    {
        auto& channel = *entry.second;
        if (!is_zero(channel.shares()))
            continue;

        const auto difficulty = std::max(floor(channel),
            channel.difficulty() * minimum_ratio);

        if (difficulty != channel.difficulty())
        {
            channel.set_difficulty(difficulty);
            channel.reset_window();
            refresh(channel);
        }
    }

    start_decay();
}

TEMPLATE
void CLASS::suggest(mining_channel& channel, double difficulty) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    if (channel.suggest(difficulty, options_.minimum_difficulty))
        refresh(channel);
}

// Blocks.
// ----------------------------------------------------------------------------

TEMPLATE
void CLASS::submit_mined(const mining_channel& channel,
    const system::chain::header& header, const job& job,
    const system::data_chunk& unwitnessed) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace system;

    const auto& query = this->archive();
    const auto& links = job.held->links;
    const auto coinbase = coinbase_wire(job.held->context, unwitnessed);

    const auto hash = header.hash();
    mined_.emplace(hash, std::pair{ job.held->context.height,
        channel.key() });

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
    std::string key{};
    size_t height{};
    if (const auto it = mined_.find(hash); it != mined_.end())
    {
        height = it->second.first;
        key = std::move(it->second.second);
        mined_.erase(it);
    }

    const auto block = "[" + system::encode_hash(hash) + ":" +
        std::to_string(height) + "]";

    switch (outcome)
    {
        case submission::accepted:
        case submission::duplicate:
        {
            LOGN("Stratum block accepted " << block);
            this->mining()->add_block({ hash, height, miners::now(),
                std::move(key) });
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
