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
#include <bitcoin/server/protocols/protocol_electrum.hpp>

#include <ranges>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

#define CLASS protocol_electrum

using namespace system;
using namespace network::rpc;
using namespace std::placeholders;
constexpr auto relaxed = std::memory_order_relaxed;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
BC_PUSH_WARNING(SMART_PTR_NOT_NEEDED)
BC_PUSH_WARNING(NO_VALUE_OR_CONST_REF_UNIQUE_PTR)

void protocol_electrum::handle_blockchain_utxo_get_address(const code& ec,
    rpc_interface::blockchain_utxo_get_address, const std::string& tx_hash,
    double index) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (at_least(electrum::version::v1_1))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    uint32_t offset{};
    hash_digest hash{};
    if (!to_integer(offset, index) || !decode_hash(hash, tx_hash))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    const auto& query = archive();
    const auto tx = query.to_tx(hash);
    if (tx.is_terminal())
    {
        ////send_code(error::not_found);
        send_result(null_t{});
        return;
    }

    const auto output = query.to_output(tx, offset);
    if (output.is_terminal())
    {
        send_result(null_t{});
        return;
    }

    const auto script = query.get_output_script(output);
    if (!script)
    {
        send_code(error::electrum::daemon_error);
        return;
    }

    const auto address = extract_address(*script);
    if (!address)
    {
        send_result(null_t{});
        return;
    }

    send_result(address.encoded());
}

void protocol_electrum::handle_blockchain_outpoint_get_status(const code& ec,
    rpc_interface::blockchain_outpoint_get_status, const std::string& tx_hash,
    double txout_idx, const std::string& spk_hint) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (!at_least(electrum::version::v1_7))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    uint32_t index{};
    hash_digest hash{};
    if (!to_integer(index, txout_idx) || !decode_hash(hash, tx_hash) ||
        !is_valid_hint(spk_hint))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    const auto pendings = to_shared<outpoint_pendings>();
    get_stranded_states(get_outpoint_history(*pendings, { hash, index }),
        options().conflicts,
        BIND(complete_outpoint_get_status, _1, _2, pendings, gate()));
}

void protocol_electrum::complete_outpoint_get_status(const code& ec,
    const node::pool_states_cptr& states,
    const outpoint_pendings_ptr& pendings, const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec)
    {
        using namespace error::electrum;
        send_code(translate(ec, daemon_error));
        return;
    }

    outpoint_subscription sub{};
    set_outpoint_history(sub, pendings->front(), *states);

    // Sends first spender only, empty if not found.
    send_result(to_outpoint_status(sub));
}

// subscribe
// ----------------------------------------------------------------------------

void protocol_electrum::handle_blockchain_outpoint_subscribe(const code& ec,
    rpc_interface::blockchain_outpoint_subscribe, const std::string& tx_hash,
    double txout_idx, const std::string& spk_hint) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (!at_least(electrum::version::v1_7))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    uint32_t index{};
    hash_digest hash{};
    if (!to_integer(index, txout_idx) || !decode_hash(hash, tx_hash) ||
        !is_valid_hint(spk_hint))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    POST_NOTIFY(do_outpoint_subscribe, point{ hash, index }, gate());
}

// Subscription response is idempotent.
void protocol_electrum::do_outpoint_subscribe(const point& prevout,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    if (!outpoint_subscriptions_.contains(prevout) &&
        outpoint_subscriptions_.size() >= options().maximum_subscriptions)
    {
        POST(complete_outpoint_subscribe,
            error::electrum::excessive_resource_usage, outpoint_subscription{},
            prevout, gate);
        return;
    }

    const auto added = outpoint_subscriptions_.try_emplace(prevout).second;
    subscribed_outpoint_.store(true, relaxed);

    const auto pendings = to_shared<outpoint_pendings>();
    get_pool_states(get_outpoint_history(*pendings, prevout),
        options().conflicts,
        BIND(handle_outpoint_subscribe_states, _1, _2, pendings, added, gate));
}

void protocol_electrum::handle_outpoint_subscribe_states(const code& ec,
    const node::pool_states_cptr& states,
    const outpoint_pendings_ptr& pendings, bool added,
    const gate_t::ptr& gate) NOEXCEPT
{
    POST_NOTIFY(finish_outpoint_subscribe, ec, states, pendings, added, gate);
}

void protocol_electrum::finish_outpoint_subscribe(const code& ec,
    const node::pool_states_cptr& states,
    const outpoint_pendings_ptr& pendings, bool added,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    outpoint_subscription sub{};
    auto& pending = pendings->front();
    const auto at = outpoint_subscriptions_.find(pending.prevout);
    if (!ec)
    {
        set_outpoint_history(sub, pending, *states);
        if (at != outpoint_subscriptions_.end())
            at->second = sub;
    }
    else if (added && at != outpoint_subscriptions_.end())
    {
        outpoint_subscriptions_.erase(at);
        if (outpoint_subscriptions_.empty())
            subscribed_outpoint_.store(false, relaxed);
    }

    // All current subscribers are cached and forwarded.
    POST(complete_outpoint_subscribe, ec, std::move(sub), pending.prevout,
        gate);
}

void protocol_electrum::complete_outpoint_subscribe(const code& ec,
    const outpoint_subscription& sub, const point& prevout,
    const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec)
    {
        using namespace error::electrum;
        send_code(translate(ec, daemon_error));
        return;
    }

    // Send first spender only.
    send_result(to_outpoint_status(sub));

    ////std::cout << "complete_outpoint_subscribe -> "
    ////    << std::to_string(sub.spenders.size()) << std::endl;

    // Send any remaining spenders as notifications.
    if (!sub.spenders.empty())
    {
        const auto height = sub.outpoint.tx.height();
        for (auto spender = std::next(sub.spenders.begin());
            spender != sub.spenders.end(); ++spender)
            outpoint_notify(make_status(height, *spender), prevout);
    }
}

// unsubscribe
// ----------------------------------------------------------------------------

void protocol_electrum::handle_blockchain_outpoint_unsubscribe(const code& ec,
    rpc_interface::blockchain_outpoint_unsubscribe, const std::string& tx_hash,
    double txout_idx) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (!at_least(electrum::version::v1_7))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    uint32_t index{};
    hash_digest hash{};
    if (!to_integer(index, txout_idx) || !decode_hash(hash, tx_hash))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    POST_NOTIFY(do_outpoint_unsubscribe, point{ hash, index }, gate());
}

void protocol_electrum::do_outpoint_unsubscribe(const point& prevout,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    const auto found = to_bool(outpoint_subscriptions_.erase(prevout));
    if (is_zero(outpoint_subscriptions_.size()))
        subscribed_outpoint_.store(false, relaxed);

    POST(complete_outpoint_unsubscribe, found, gate);
}

void protocol_electrum::complete_outpoint_unsubscribe(bool found,
    const gate_t::ptr&) NOEXCEPT
{
    send_result(found);
}

// notify
// ----------------------------------------------------------------------------

// Notifier for blockchain_outpoint_subscribe events.
void protocol_electrum::do_outpoint(node::header_t) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    queued_outpoint_.store(false);

    const auto links = to_shared<database::tx_links>();
    const auto pendings = to_shared<outpoint_pendings>();
    for (const auto& subscription: outpoint_subscriptions_)
    {
        if (stopping_)
            return;

        const auto part = get_outpoint_history(*pendings, subscription.first);
        links->insert(links->end(), part->cbegin(), part->cend());
    }

    if (!pendings->empty())
        get_pool_states(links, options().conflicts,
            BIND(handle_outpoint_states, _1, _2, pendings));
}

void protocol_electrum::handle_outpoint_states(const code& ec,
    const node::pool_states_cptr& states,
    const outpoint_pendings_ptr& pendings) NOEXCEPT
{
    POST_NOTIFY(finish_outpoint, ec, states, pendings);
}

// A subscription removed since the history was read is not notified.
void protocol_electrum::finish_outpoint(const code& ec,
    const node::pool_states_cptr& states,
    const outpoint_pendings_ptr& pendings) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    if (ec)
        return;

    for (auto& pending: *pendings)
    {
        if (stopping_)
            return;

        const auto at = outpoint_subscriptions_.find(pending.prevout);
        if (at == outpoint_subscriptions_.end())
            continue;

        auto& sub = at->second;
        const auto& prevout = pending.prevout;

        outpoint_subscription out{};
        if (!set_outpoint_history(out, pending, *states))
        {
            // Outpoint no longer found, send not found once.
            if (sub.outpoint.valid())
            {
                POST(outpoint_notify, std::make_unique<object_t>(), prevout);
            }

            sub = std::move(out);
            continue;
        }

        // There is no change.
        if (sub == out) continue;

        const auto height = out.outpoint.tx.height();
        if (!sub.outpoint.valid() || height != sub.outpoint.tx.height() ||
            is_lost(sub.spenders, out.spenders))
        {
            // Outpoint found, changed height or lost a spender, send all
            // current spenders.
            if (out.spenders.empty())
            {
                POST(outpoint_notify, make_status(height), prevout);
            }
            else for (const auto& spender: out.spenders)
            {
                POST(outpoint_notify, make_status(height, spender), prevout);
            }
        }
        else
        {
            // Outpoint unchanged, send only new or changed spenders.
            for (const auto& spender: difference(out.spenders, sub.spenders))
            {
                POST(outpoint_notify, make_status(height, spender), prevout);
            }
        }

        // Update subscription state.
        sub = std::move(out);
    }
}

void protocol_electrum::outpoint_notify(const std::unique_ptr<object_t>& status,
    const point& prevout) NOEXCEPT
{
    BC_ASSERT(stranded());

    ////std::cout << "outpoint_notify -> " << encode_hash(prevout.hash()) << std::endl;

    send_notification(network::rpc::version::v2,
        "blockchain.outpoint.subscribe", array_t
        {
            encode_hash(prevout.hash()), prevout.index(), std::move(*status)
        });
}

// utility
// ----------------------------------------------------------------------------

// private/static
object_t protocol_electrum::to_outpoint_status(size_t output_height) NOEXCEPT
{
    return
    {
        { "funder_height", to64(to_signed(output_height)) }
    };
}

// private/static
object_t protocol_electrum::to_outpoint_status(size_t output_height,
    const history& history) NOEXCEPT
{
    return
    {
        { "funder_height", to64(to_signed(output_height)) },
        { "spender_txhash", encode_hash(history.tx.hash()) },
        { "spender_height", to64(to_signed(history.tx.height())) }
    };
}

// private/static
object_t protocol_electrum::to_outpoint_status(
    const outpoint_subscription& sub) NOEXCEPT
{
    // Return empty object for not found.
    if (!sub.outpoint.valid())
        return {};

    // Converts only the first (if any).
    const auto output_height = sub.outpoint.tx.height();
    return sub.spenders.empty() ?
        to_outpoint_status(output_height) :
        to_outpoint_status(output_height, sub.spenders.front());
}

// private/static
// True if any tx of from is absent from to (at any height).
bool protocol_electrum::is_lost(const histories& from,
    const histories& to) NOEXCEPT
{
    return std::any_of(from.begin(), from.end(), [&](const history& left)
    {
        return std::none_of(to.begin(), to.end(), [&](const history& right)
        {
            return left.tx.hash() == right.tx.hash();
        });
    });
}

// protected
// Appends pending history of the outpoint, returns its txs not confirmed.
node::tx_links_cptr protocol_electrum::get_outpoint_history(
    outpoint_pendings& out, const point& prevout) const NOEXCEPT
{
    const auto& query = archive();
    auto& pending = out.emplace_back();
    pending.prevout = prevout;
    pending.outpoint.push_back(query.get_tx_history(
        pending.outpoint_unconfirmed, query.to_tx(prevout.hash())));
    pending.spenders = query.get_spenders_history(
        pending.spenders_unconfirmed, prevout);

    const auto links = to_shared<database::tx_links>();
    links->insert(links->end(), pending.outpoint_unconfirmed.cbegin(),
        pending.outpoint_unconfirmed.cend());
    links->insert(links->end(), pending.spenders_unconfirmed.cbegin(),
        pending.spenders_unconfirmed.cend());

    return links;
}

// protected/static
// False if the outpoint tx is neither confirmed nor confirmable.
bool protocol_electrum::set_outpoint_history(outpoint_subscription& out,
    outpoint_pending& pending, const database::pool_states& states) NOEXCEPT
{
    out = {};
    history::filter_sort_and_dedup(pending.outpoint,
        pending.outpoint_unconfirmed, states);

    if (pending.outpoint.empty())
        return false;

    out.outpoint = pending.outpoint.front();
    history::filter_sort_and_dedup(pending.spenders,
        pending.spenders_unconfirmed, states);

    out.spenders = std::move(pending.spenders);
    return true;
}

// private/static
bool protocol_electrum::is_valid_hint(const std::string& hint) NOEXCEPT
{
    if (!hint.empty())
    {
        data_chunk bytes{};
        if (!decode_base16(bytes, hint))
            return false;

        chain::script script{ std::move(bytes), false };
        if (!script.is_valid())
            return false;
    }

    return true;
}

// private
std::unique_ptr<protocol_electrum::object_t> protocol_electrum::make_status(
    size_t output_height) const NOEXCEPT
{
    return std::make_unique<object_t>(to_outpoint_status(output_height));
}

// private
std::unique_ptr<protocol_electrum::object_t> protocol_electrum::make_status(
    size_t output_height, const history& history) const NOEXCEPT
{
    return std::make_unique<object_t>(to_outpoint_status(output_height,
        history));
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
