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

#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

#define CLASS protocol_electrum

using namespace system;
using namespace network::rpc;
using namespace std::placeholders;
constexpr auto relaxed = std::memory_order_relaxed;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

// subscribe
// ----------------------------------------------------------------------------
// Post to independent strand on network threadpool. Protects
// subscriptions and ensures channel remains both cancellable and
// responsive. Channel listener remains paused during call, which
// guards against call backlogging (DoS) and requires monitor to allow
// socket cancellation and server stop to interrupt expensive query.

void protocol_electrum::handle_blockchain_scripthash_subscribe(const code& ec,
    rpc_interface::blockchain_scripthash_subscribe,
    const std::string& scripthash) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (!at_least(electrum::version::v1_1) ||
         at_least(electrum::version::v1_7))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    hash_digest hash{};
    if (!decode_hash(hash, scripthash))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    scripthash_subscribe(hash, notify_t::scripthash);
}

// common
void protocol_electrum::scripthash_subscribe(const hash_digest& hash,
    notify_t type, const std::string& address) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (!archive().address_enabled())
    {
        send_code(error::electrum::method_not_found);
        return;
    }

    POST_NOTIFY(do_scripthash_subscribe, hash, type, address, gate());
}

void protocol_electrum::do_scripthash_subscribe(const hash_digest& hash,
    notify_t type, const std::string& address,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    code ec{ error::electrum::excessive_resource_usage };
    if (address_subscriptions_.size() < options().maximum_subscriptions)
    {
        const auto at = address_subscriptions_.try_emplace(hash,
            address_subscription{ type, address });

        if (at.second)
            at.first->second.id = ++address_subscription_id_;

        subscribed_address_.store(true, relaxed);

        // Initial subscription is limited by configured maximum history.
        const auto limit = at.second ? options().maximum_history : max_size_t;
        const auto pendings = to_shared<address_pendings>();
        auto& pending = pendings->emplace_back();
        ec = get_scripthash_history(pending, at.first->second, at.first->first,
            limit);

        const auto conflicts = options().conflicts;
        const database::pool_outcome outcome{ options().balance };
        const auto receipts = to_shared<database::pool_receipts>();
        if (!ec)
            ec = get_receipts(*receipts, stopping_, hash, limit, conflicts,
                outcome);

        if (!ec)
        {
            const auto links = std::make_shared<database::tx_links>(
                pending.unconfirmed);

            get_presented_states(links, receipts, conflicts, outcome,
                BIND(handle_scripthash_subscribe_states, _1, _2, pendings,
                    gate));
            return;
        }

        if (at.second)
            address_subscriptions_.erase(at.first);

        if (address_subscriptions_.empty())
            subscribed_address_.store(false, relaxed);
    }

    POST(complete_scripthash_subscribe, ec, hash_digest{}, gate);
}

void protocol_electrum::handle_scripthash_subscribe_states(const code& ec,
    const node::pool_states_cptr& states, const address_pendings_ptr& pendings,
    const gate_t::ptr& gate) NOEXCEPT
{
    POST_NOTIFY(finish_scripthash_subscribe, ec, states, pendings, gate);
}

// A subscription removed or replaced since the history was read is not set.
void protocol_electrum::finish_scripthash_subscribe(const code& ec,
    const node::pool_states_cptr& states, const address_pendings_ptr& pendings,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    auto result = ec;
    hash_digest status{};
    auto& pending = pendings->front();
    const auto at = address_subscriptions_.find(pending.key);
    if (!result && at != address_subscriptions_.end() &&
        at->second.id == pending.id)
    {
        if (set_scripthash_status(at->second, pending, *states))
        {
            status = at->second.status;
        }
        else
        {
            result = database::error::integrity;
        }
    }

    POST(complete_scripthash_subscribe, result, std::move(status), gate);
}

void protocol_electrum::complete_scripthash_subscribe(const code& ec,
    const hash_digest& status, const gate_t::ptr&) NOEXCEPT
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

    send_result(status == null_hash ? value_t{} :
        value_t{ encode_base16(status) });
}

// unsubscribe
// ----------------------------------------------------------------------------

void protocol_electrum::handle_blockchain_scripthash_unsubscribe(const code& ec,
    rpc_interface::blockchain_scripthash_unsubscribe,
    const std::string& scripthash) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (!at_least(electrum::version::v1_4_2) ||
         at_least(electrum::version::v1_7))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    hash_digest hash{};
    if (!decode_hash(hash, scripthash))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    scripthash_unsubscribe(hash);
}

// common
void protocol_electrum::scripthash_unsubscribe(
    const hash_digest& hash) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (!archive().address_enabled())
    {
        send_code(error::electrum::method_not_found);
        return;
    }

    POST_NOTIFY(do_scripthash_unsubscribe, hash, gate());
}

void protocol_electrum::do_scripthash_unsubscribe(
    const hash_digest& hash, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    const auto found = to_bool(address_subscriptions_.erase(hash));
    if (is_zero(address_subscriptions_.size()))
        subscribed_address_.store(false, relaxed);

    POST(complete_scripthash_unsubscribe, found, gate);
}

void protocol_electrum::complete_scripthash_unsubscribe(bool found,
    const gate_t::ptr&) NOEXCEPT
{
    send_result(found);
}

// notify
// ----------------------------------------------------------------------------

// Notifier for blockchain_scripthash_subscribe events.
void protocol_electrum::do_scripthash(node::header_t) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    queued_address_.store(false);

    // An outcome valued by receipts is of one address.
    const auto conflicts = options().conflicts;
    const database::pool_outcome outcome{ options().balance };
    const auto each = !conflicts &&
        outcome != database::pool_outcome::expected;

    auto links = to_shared<database::tx_links>();
    auto pendings = to_shared<address_pendings>();
    auto receipts = to_shared<database::pool_receipts>();
    for (auto& [key, sub]: address_subscriptions_)
    {
        address_pending pending{};
        auto ec = get_scripthash_history(pending, sub, key, max_size_t);
        if (!ec)
            ec = get_receipts(*receipts, stopping_, key, max_size_t,
                conflicts, outcome);

        if (ec)
        {
            if (ec == database::error::query_canceled)
                return;

            if (ec != error::not_found)
            {
                LOGF("Electrum scripthash, " << ec.message());
            }

            continue;
        }

        links->insert(links->end(), pending.unconfirmed.cbegin(),
            pending.unconfirmed.cend());

        pendings->push_back(std::move(pending));
        if (!each)
            continue;

        get_presented_states(links, receipts, conflicts, outcome,
            BIND(handle_scripthash_states, _1, _2, pendings));

        links = to_shared<database::tx_links>();
        pendings = to_shared<address_pendings>();
        receipts = to_shared<database::pool_receipts>();
    }

    if (!pendings->empty())
        get_presented_states(links, receipts, conflicts, outcome,
            BIND(handle_scripthash_states, _1, _2, pendings));
}

void protocol_electrum::handle_scripthash_states(const code& ec,
    const node::pool_states_cptr& states,
    const address_pendings_ptr& pendings) NOEXCEPT
{
    POST_NOTIFY(finish_scripthash, ec, states, pendings);
}

// A subscription removed or replaced since the history was read is not set.
void protocol_electrum::finish_scripthash(const code& ec,
    const node::pool_states_cptr& states,
    const address_pendings_ptr& pendings) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    if (ec)
        return;

    for (auto& pending: *pendings)
    {
        const auto at = address_subscriptions_.find(pending.key);
        if (at == address_subscriptions_.end() ||
            at->second.id != pending.id)
            continue;

        auto& sub = at->second;
        const auto previous = sub.status;
        if (!set_scripthash_status(sub, pending, *states))
        {
            LOGF("Electrum scripthash, pool states do not correspond.");
            continue;
        }

        if (sub.status != previous)
        {
            const auto key = sub.type == notify_t::address ? sub.address :
                encode_hash(pending.key);

            POST(scripthash_notify, sub.status, key, sub.type);
        }
    }
}

void protocol_electrum::scripthash_notify(const hash_digest& status,
    const std::string& key, notify_t type) NOEXCEPT
{
    BC_ASSERT(stranded());

    send_notification(network::rpc::version::v2,
        to_method_name(type), array_t
        {
            key,
            status == null_hash ? value_t{} : value_t{ encode_base16(status) }
        });
}

// utility
// ----------------------------------------------------------------------------

// private/static
std::string protocol_electrum::to_method_name(notify_t type) NOEXCEPT
{
    switch (type)
    {
        case notify_t::address:
            return "blockchain.address.subscribe";
        case notify_t::scripthash:
            return "blockchain.scripthash.subscribe";
        default:
        case notify_t::scriptpubkey:
            return "blockchain.scriptpubkey.subscribe";
    }
}

// private/static
void protocol_electrum::write_status(midstate& accumulator,
    const history& history) NOEXCEPT
{
    // Height is zero (rooted) or max_size_t for unconfirmed history txs.
    accumulator.write(encode_hash(history.tx.hash()));
    accumulator.write(":");
    accumulator.write(std::to_string(to_signed(history.tx.height())));
    accumulator.write(":");
}

// protected
// Confirmed history is accumulated, that not confirmed is out pending.
code protocol_electrum::get_scripthash_history(address_pending& out,
    address_subscription& sub, const hash_digest& hash, size_t limit) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    histories all{};
    const auto& query = archive();
    if (const auto ec = query.get_history(stopping_, sub.cursor, all,
        out.unconfirmed, hash, limit, turbo_))
        return ec;

    histories confirmed{};
    for (auto& item: all)
    {
        if (!item.valid())
            continue;

        auto& to = item.confirmed() ? confirmed : out.history;
        to.push_back(std::move(item));
    }

    history::filter_sort_and_dedup(confirmed);
    for (const auto& item: confirmed)
        write_status(sub.accumulator, item);

    sub.confirmed = sub.confirmed || !confirmed.empty();
    out.key = hash;
    out.id = sub.id;
    out.confirmed = sub.confirmed;
    out.accumulator = sub.accumulator;
    return error::success;
}

// protected
// Status is null if there is neither confirmed nor confirmable history.
bool protocol_electrum::set_scripthash_status(address_subscription& sub,
    address_pending& pending, const database::pool_states& states) NOEXCEPT
{
    if (!history::filter_sort_and_dedup(pending.history, pending.unconfirmed,
        states))
        return false;

    if (!pending.confirmed && pending.history.empty())
    {
        sub.status = null_hash;
        return true;
    }

    for (const auto& item: pending.history)
        write_status(pending.accumulator, item);

    sub.status = pending.accumulator.flush();
    return true;
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
