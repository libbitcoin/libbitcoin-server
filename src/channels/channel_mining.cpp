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
#include <bitcoin/server/channels/channel_mining.hpp>

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/sessions/session.hpp>
#include <bitcoin/server/settings.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using namespace std::placeholders;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
BC_PUSH_WARNING(SMART_PTR_NOT_NEEDED)
BC_PUSH_WARNING(NO_VALUE_OR_CONST_REF_SHARED_PTR)

channel_mining::channel_mining(
    const std::shared_ptr<server::session>& session,
    const network::logger& log, network::channel& channel,
    const settings::mining_server& options) NOEXCEPT
  : session_(session),
    channel_(channel),
    options_(options),
    decay_timer_(emplace_shared<network::deadline>(log, channel.strand())),
    easy_timer_(emplace_shared<network::deadline>(log, channel.strand())),
    sign_timer_(emplace_shared<network::deadline>(log, channel.strand())),
    authorize_timer_(emplace_shared<network::deadline>(log, channel.strand(),
        network::seconds(options.authorize_timeout_seconds)))
{
}

// Start/stop.
// ----------------------------------------------------------------------------

void channel_mining::start_mining(notifier& sink) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    sink_ = &sink;
    session_->subscribe_chase(
        std::bind(&channel_mining::handle_chase, self(), _1, _2),
        std::bind(&channel_mining::handle_subscribe, self(), _1, _2));
}

void channel_mining::stop_mining() NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    rigs_.clear();
    stop_jobs();
    session_->unsubscribe_chase(key_);
    key_ = {};
    sink_ = nullptr;
}

// private
// The channel is held by its own handlers.
std::shared_ptr<channel_mining> channel_mining::self() NOEXCEPT
{
    return { channel_.shared_from_this(), this };
}

// private
// Utility for timer handlers, as a timer may be canceled while not stopped.
bool channel_mining::canceled(const code& ec) NOEXCEPT
{
    if (channel_.stopped() || ec == network::error::operation_canceled)
        return true;

    if (ec)
    {
        channel_.stop(ec);
        return true;
    }

    return false;
}

// private
// The rigs registered by the channel are deregistered at its stop.
void channel_mining::handle_stop(const code& ec) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    session_->deregister_rigs(registered_, ec);
    registered_.clear();
}

// Properties.
// ----------------------------------------------------------------------------

channel_mining::transport_t channel_mining::to_transport(bool noised,
    bool websocket, bool secure) NOEXCEPT
{
    if (noised)
        return transport_t::noise;

    if (websocket)
        return secure ? transport_t::wss : transport_t::ws;

    return secure ? transport_t::tls : transport_t::tcp;
}

bool channel_mining::is_signed() const NOEXCEPT
{
    return !session_->server_settings().signet.keys.empty();
}

bool channel_mining::is_common() const NOEXCEPT
{
    return false;
}

data_chunk channel_mining::job_prefix(const job& job) const NOEXCEPT
{
    if (!job.prefix.empty())
        return job.prefix;

    return coinbase_prefix(job.held->context.height, options_.coinbase_tag,
        extranonce_size());
}

const network::deadline::ptr& channel_mining::authorize_timer() const NOEXCEPT
{
    return authorize_timer_;
}

// Pool.
// ----------------------------------------------------------------------------

void channel_mining::identify(rig& rig, service_t service,
    transport_t transport, const std::string& client,
    data_chunk&& extranonce) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    constexpr auto width = database::schema::rig::client;
    rig.set_identity(
    {
        service, transport, channel_.address(), rig::truncate(client, width),
        std::move(extranonce), network::unix_time(), {}
    });
}

// The gate is held until the pool returns the ids, so the next request of
// the channel finds them set.
void channel_mining::credit_share(rig& rig, const std::string& name,
    const work& share) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    const auto& worker = rig.get_worker(name);
    if (worker.id)
    {
        session_->credit_share(*worker.id, share);
        return;
    }

    const node::mining_pool::worker row
    {
        worker.label, worker.payout
    };

    if (!rig.id())
        session_->register_rig(rig.identity(), row, share,
            std::bind(&channel_mining::handle_rig, self(), _1, _2, _3,
                rig.shared_from_this(), name, channel_.gate()));
    else
        session_->register_worker(*rig.id(), row, share,
            std::bind(&channel_mining::handle_worker, self(), _1, _2,
                rig.shared_from_this(), name, channel_.gate()));
}

void channel_mining::reject_share(rig& rig, const std::string& worker,
    rejection reason) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    if (!rig.id())
    {
        rig.reject();
        return;
    }

    const auto& id = rig.get_worker(worker).id;
    if (id)
        session_->reject_share(*rig.id(), *id, reason);
    else
        session_->reject_share(*rig.id());
}

// private
void channel_mining::handle_rig(const code& ec, database::rig_id id,
    database::worker_id worker, const rig::ptr& rig, const std::string& name,
    const gate_ptr& gate) NOEXCEPT
{
    network::io::post(channel_.strand(),
        std::bind(&channel_mining::do_rig, self(), ec, id, worker, rig,
            name, gate));
}

// private
void channel_mining::do_rig(const code& ec, database::rig_id id,
    database::worker_id worker, const rig::ptr& rig, const std::string& name,
    const gate_ptr&) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    if (ec)
    {
        channel_.stop(ec);
        return;
    }

    if (channel_.stopped())
    {
        session_->deregister_rigs({ id }, network::error::channel_stopped);
        return;
    }

    if (!watching_)
    {
        watching_ = true;
        channel_.subscribe_stop(
            std::bind(&channel_mining::handle_stop, self(), _1));
    }

    rig->set_id(id);
    registered_.push_back(id);
    set_worker(*rig, name, worker);
}

// private
void channel_mining::handle_worker(const code& ec,
    database::worker_id worker, const rig::ptr& rig, const std::string& name,
    const gate_ptr& gate) NOEXCEPT
{
    network::io::post(channel_.strand(),
        std::bind(&channel_mining::do_worker, self(), ec, worker, rig, name,
            gate));
}

// private
void channel_mining::do_worker(const code& ec, database::worker_id worker,
    const rig::ptr& rig, const std::string& name, const gate_ptr&) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    if (ec)
    {
        channel_.stop(ec);
        return;
    }

    set_worker(*rig, name, worker);
}

// private
void channel_mining::set_worker(rig& rig, const std::string& name,
    database::worker_id id) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    rig.get_worker(name).id = id;
}

// Rigs.
// ----------------------------------------------------------------------------

void channel_mining::add_rig(uint32_t id, const rig::ptr& rig) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    rigs_.emplace(id, rig);
}

void channel_mining::remove_rig(uint32_t id) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    const auto it = rigs_.find(id);
    if (it == rigs_.end())
        return;

    if (const auto& rig = it->second->id())
    {
        session_->deregister_rigs({ *rig }, network::error::peer_disconnect);
        std::erase(registered_, *rig);
    }

    rigs_.erase(it);
    if (rigs_.empty())
        stop_jobs();
}

rig::ptr channel_mining::find_rig(uint32_t id) const NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    const auto it = rigs_.find(id);
    return it == rigs_.end() ? rig::ptr{} : it->second;
}

size_t channel_mining::rig_count() const NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    return rigs_.size();
}

// Events.
// ----------------------------------------------------------------------------

// private
bool channel_mining::handle_chase(const code&,
    node::event_value value) NOEXCEPT
{
    // Do not pass ec to stopped, it is not a call status.
    if (channel_.stopped())
        return false;

    if (node::to_chase(value) == node::chase::template_ &&
        active_.load(std::memory_order_relaxed))
        network::io::post(channel_.strand(),
            std::bind(&channel_mining::get_template, self(), gate_ptr{}));

    return true;
}

// private
void channel_mining::handle_subscribe(const code& ec,
    node::object_key key) NOEXCEPT
{
    network::io::post(channel_.strand(),
        std::bind(&channel_mining::do_subscribe, self(), ec, key));
}

// private
void channel_mining::do_subscribe(const code& ec,
    node::object_key key) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    if (ec)
    {
        channel_.stop(ec);
        return;
    }

    // Mining stopped before the subscription completed.
    if (sink_ == nullptr)
    {
        session_->unsubscribe_chase(key);
        return;
    }

    key_ = key;
}

// Jobs.
// ----------------------------------------------------------------------------

void channel_mining::start_jobs() NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    if (!active_.exchange(true))
    {
        session_->demand_template(true);
        start_decay();
        start_signing();
    }

    get_template(channel_.gate());
}

// private
void channel_mining::stop_jobs() NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    if (active_.exchange(false))
        session_->demand_template(false);

    decay_timer_->stop();
    easy_timer_->stop();
    sign_timer_->stop();
}

// private
// A rig without a job awaits its reply, which is the refusal.
void channel_mining::refuse_rigs(const code& ec) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    const auto it = std::ranges::find_if(rigs_, [](const auto& entry) NOEXCEPT
    {
        return !entry.second->current();
    });

    if (it == rigs_.end())
        channel_.stop(ec);
    else
        sink_->refuse_rig(*it->second, ec);
}

// private
void channel_mining::get_template(const gate_ptr& gate) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    session_->get_template(false,
        std::bind(&channel_mining::handle_template, self(), _1, _2, gate));
}

// private
void channel_mining::handle_template(const code& ec,
    const node::block_template::cptr& held, const gate_ptr& gate) NOEXCEPT
{
    if (channel_.stopped())
        return;

    network::io::post(channel_.strand(),
        std::bind(&channel_mining::do_template, self(), ec, held, gate));
}

// private
// The node is not current, so rigs are stopped and new rigs are refused.
void channel_mining::do_template(const code& ec,
    const node::block_template::cptr& held, const gate_ptr&) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    using namespace system::chain;

    if (channel_.stopped())
        return;

    if (ec == node::error::pooling_disabled)
    {
        refuse_rigs(ec);
        return;
    }

    if (ec)
        return;

    // A template not over the confirmed top is replaced when announced.
    if (held->previous != session_->archive().get_top_confirmed_hash())
        return;

    const auto& ctx = held->context;
    const auto& bitcoin = session_->system_settings();
    const auto timestamp = to_timestamp(*held);
    const auto bits = work_required(ctx, timestamp, bitcoin);

    for (const auto& entry: rigs_)
    {
        auto& rig = *entry.second;
        const auto current = rig.current();
        if (current && current->held == held)
            continue;

        job next
        {
            .held = held,
            .timestamp = timestamp,
            .difficulty = job_difficulty(rig.difficulty(), bits),
            .builder = rig::party::pool,
            .payee = rig.payee()
        };

        if (!set_suffix(rig, next))
        {
            channel_.stop(system::error::invalid_signet_solution);
            return;
        }

        const auto clean = !current ||
            current->held->previous != held->previous;
        sink_->send_job(rig, to_shared(std::move(next)), clean);
    }

    start_easy(ctx, timestamp);
}

// private
uint32_t channel_mining::to_timestamp(
    const node::block_template& held) const NOEXCEPT
{
    const auto now = network::unix_time();
    const auto& bitcoin = session_->system_settings();
    return is_common() ? job_timestamp(held, now, bitcoin) :
        std::max(now, minimum_timestamp(held.context, bitcoin));
}

// The current job is issued again at the rig difficulty and a later time,
// clean if the work required of that time differs. The time of a common job is
// later only once that allows minimum difficulty (testnet).
void channel_mining::refresh(rig& rig) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    const auto current = rig.current();
    if (!current)
        return;

    const auto& ctx = current->held->context;
    const auto& bitcoin = session_->system_settings();
    const auto prior = work_required(ctx, current->timestamp, bitcoin);

    auto copy = *current;
    const auto later = add1(current->timestamp);
    copy.timestamp = is_common() ?
        std::max(to_timestamp(*current->held), current->timestamp) :
        std::max(network::unix_time(), later);
    const auto bits = work_required(ctx, copy.timestamp, bitcoin);
    copy.difficulty = job_difficulty(rig.difficulty(), bits);
    if (is_signed() && !set_suffix(rig, copy))
    {
        channel_.stop(system::error::invalid_signet_solution);
        return;
    }

    const auto clean = bits != prior;
    sink_->send_job(rig, to_shared(std::move(copy)), clean);
}

// Signing.
// ----------------------------------------------------------------------------

// private
// A signed job carries the solution of the rig's coinbase, so the miner
// rolls only the nonce. It is issued again each second, with a later time.
void channel_mining::start_signing() NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    if (channel_.stopped() || !is_signed())
        return;

    sign_timer_->start(
        std::bind(&channel_mining::handle_signing, self(), _1),
        network::seconds(1));
}

// private
void channel_mining::handle_signing(const code& ec) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    if (canceled(ec))
        return;

    for (const auto& entry: rigs_)
        refresh(*entry.second);

    start_signing();
}

// private
bool channel_mining::set_suffix(const rig& rig, job& job) const NOEXCEPT
{
    const auto& held = *job.held;
    const auto& ctx = held.context;
    const auto& bitcoin = session_->system_settings();
    const auto value = coinbase_value(held, bitcoin);
    if (!is_signed())
    {
        job.suffix = coinbase_suffix(ctx, value, rig.payout(), held.commitment);
        return true;
    }

    const auto bare = coinbase_suffix(ctx.height, value, rig.payout(),
        held.commitment, {});
    const chain::transaction coinbase
    {
        coinbase_unwitnessed(job_prefix(job), rig.extranonce(), bare), false
    };

    auto txids = session_->archive().get_merkle_leaves(held.links);
    txids.front() = coinbase.hash(false);

    data_chunk solution{};
    const auto bits = work_required(ctx, job.timestamp, bitcoin);
    const chain::header header
    {
        ctx.version, held.previous, {}, job.timestamp, bits, {}
    };

    if (!signet_solution(solution, header, coinbase, std::move(txids),
        session_->system_settings().signet_challenge,
        session_->server_settings().signet.keys))
        return false;

    job.suffix = coinbase_suffix(ctx.height, value, rig.payout(),
        held.commitment, solution);
    return true;
}

// private
// Jobs are issued again when minimum difficulty is first allowed (testnet).
void channel_mining::start_easy(const chain::context& ctx,
    uint32_t timestamp) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    easy_timer_->stop();
    const auto easy = easy_timestamp(ctx, session_->system_settings());
    if (channel_.stopped() || !easy || (timestamp >= easy.value()))
        return;

    const auto wait = floored_subtract(easy.value(), network::unix_time());
    easy_timer_->start(std::bind(&channel_mining::handle_easy, self(), _1),
        network::seconds(wait));
}

// private
void channel_mining::handle_easy(const code& ec) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    if (canceled(ec))
        return;

    for (const auto& entry: rigs_)
        refresh(*entry.second);
}

// Difficulty.
// ----------------------------------------------------------------------------

double channel_mining::start_difficulty(double hash_rate) const NOEXCEPT
{
    return options_.initial_difficulty(hash_rate);
}

// private
// A share is never harder than the block of its job.
double channel_mining::job_difficulty(double difficulty,
    uint32_t bits) NOEXCEPT
{
    const auto block = to_share_difficulty(chain::compact::expand(bits));
    return std::min(difficulty, block);
}

// private
double channel_mining::floor(const rig& rig) const NOEXCEPT
{
    return std::max(options_.minimum_difficulty, rig.floor());
}

// The difficulty moves toward the configured share interval (vardiff).
void channel_mining::retarget(rig& rig) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    const auto interval = options_.share_interval_seconds;
    if (is_zero(interval))
        return;

    // Shares of a capped job are not of the rig difficulty.
    const auto current = rig.current();
    if (current && current->difficulty < rig.difficulty())
    {
        rig.reset_window();
        return;
    }

    const auto count = rig.shares();
    const auto elapsed = rig.elapsed();
    const auto target = to_floating(interval);
    if (count < retarget_shares &&
        elapsed < target * to_floating(retarget_shares))
        return;

    rig.reset_window();
    const auto observed = elapsed / to_floating(count);
    const auto ratio = observed > 0.0 ?
        std::clamp(target / observed, minimum_ratio, maximum_ratio) :
        maximum_ratio;

    if (ratio > lower_dead_band && ratio < upper_dead_band)
        return;

    const auto difficulty = std::max(floor(rig),
        rig.difficulty() * ratio);

    if (difficulty == rig.difficulty())
        return;

    rig.set_difficulty(difficulty);
    refresh(rig);
}

// private
// Without shares the difficulty cannot retarget, so it decays by the timer.
void channel_mining::start_decay() NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    const auto interval = options_.share_interval_seconds;
    if (channel_.stopped() || is_zero(interval))
        return;

    const auto span = network::seconds(interval * decay_intervals);
    decay_timer_->start(std::bind(&channel_mining::handle_decay, self(), _1),
        span);
}

// private
void channel_mining::handle_decay(const code& ec) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    if (canceled(ec))
        return;

    for (const auto& entry: rigs_)
    {
        auto& rig = *entry.second;
        if (!is_zero(rig.shares()))
            continue;

        const auto difficulty = std::max(floor(rig),
            rig.difficulty() * minimum_ratio);

        if (difficulty != rig.difficulty())
        {
            rig.set_difficulty(difficulty);
            rig.reset_window();
            refresh(rig);
        }
    }

    start_decay();
}

void channel_mining::suggest(rig& rig, double difficulty) NOEXCEPT
{
    BC_ASSERT(channel_.stranded());
    if (rig.suggest(difficulty, options_.minimum_difficulty))
        refresh(rig);
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
