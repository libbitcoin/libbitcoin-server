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
#include <bitcoin/server/protocols/protocol_native.hpp>

#include <atomic>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/serializers/serializers.hpp>

namespace libbitcoin {
namespace server {

#define CLASS protocol_native

using namespace system;
using namespace std::placeholders;

constexpr auto relaxed = std::memory_order_relaxed;

BC_PUSH_WARNING(NO_INCOMPLETE_SWITCH)

static bool is_unconfirmed(const database::pending_outputs& pending,
    const database::pool_states& states) NOEXCEPT
{
    return std::any_of(pending.cbegin(), pending.cend(),
        [&](const database::pending_output& output) NOEXCEPT
        {
            const auto found = states.find(output.tx);
            return found != states.cend() &&
                found->second.state == database::tx_state::confirmable;
        });
}

// handle_get_address
// ----------------------------------------------------------------------------

void protocol_native::handle_get_address(const code& ec, interface::address,
    uint8_t, uint8_t media, const hash_cptr& hash, bool turbo) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (!archive().address_enabled())
    {
        send_not_implemented();
        return;
    }

    PARALLEL(do_get_address, media, turbo && turbo_, hash, hash_cptr{},
        zero, gate());
}

// private
void protocol_native::do_get_address(uint8_t media, bool turbo,
    const hash_cptr& hash, const hash_cptr& subscribed, uint64_t id,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto set = to_shared<database::outpoints>();
    const auto pending = to_shared<database::pending_outputs>();
    if (const auto ec = archive().get_address_outpoints(stopping_, *set,
        *pending, *hash, options().maximum_history, turbo))
    {
        POST(complete_get_address, ec, media, database::outpoints{}, false,
            subscribed, id, gate);
        return;
    }

    get_states(to_shared(database::pending_output::to_txs(*pending)), true,
        BIND(finish_get_address, _1, _2, media, set, pending, subscribed, id,
            gate));
}

// This is shared by the two get_address... methods that read the pool.
void protocol_native::finish_get_address(const code& ec,
    const node::pool_states_cptr& states, uint8_t media,
    const std::shared_ptr<database::outpoints>& set,
    const std::shared_ptr<database::pending_outputs>& pending,
    const hash_cptr& subscribed, uint64_t id,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    auto result = ec;
    const auto unconfirmed = !result && is_unconfirmed(*pending, *states);
    if (!result && !node::query::filter_outpoints(*set, *pending, *states))
        result = database::error::integrity;

    POST(complete_get_address, result, media, std::move(*set), unconfirmed,
        subscribed, id, gate);
}

// This is shared by the three get_address... methods.
void protocol_native::complete_get_address(const code& ec, uint8_t media,
    const database::outpoints& set, bool unconfirmed,
    const hash_cptr& subscribed, uint64_t id,
    const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (subscribed)
        subscribed_address(ec, *subscribed, id, set, unconfirmed);

    if (ec == database::error::depth_limited)
    {
        send_bad_request();
        return;
    }

    if (ec)
    {
        send_internal_server_error(ec);
        return;
    }

    if (set.empty())
    {
        send_not_found();
        return;
    }

    const auto size = set.size() * chain::outpoint::serialized_size();
    switch (media)
    {
        case data:
            send_chunk(to_bin_array(set, size));
            return;
        case text:
            send_text(to_hex_array(set, size));
            return;
        case json:
            send_json(value_from(set));
            return;
    }

    send_not_found();
}


// handle_get_address_confirmed
// ----------------------------------------------------------------------------

void protocol_native::handle_get_address_confirmed(const code& ec,
    interface::address_confirmed, uint8_t, uint8_t media,
    const hash_cptr& hash, bool turbo) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (!archive().address_enabled())
    {
        send_not_implemented();
        return;
    }

    PARALLEL(do_get_address_confirmed, media, turbo && turbo_, hash, gate());
}

// private
void protocol_native::do_get_address_confirmed(uint8_t media, bool turbo,
    const hash_cptr& hash, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    database::outpoints set{};
    const auto& query = archive();
    auto ec = query.get_confirmed_unspent_outpoints(stopping_, set, *hash,
        options().maximum_history, turbo);
    POST(complete_get_address, ec, media, std::move(set), false, hash_cptr{},
        zero, gate);
}

// handle_get_address_unconfirmed
// ----------------------------------------------------------------------------

void protocol_native::handle_get_address_unconfirmed(const code& ec,
    interface::address_unconfirmed, uint8_t, uint8_t media,
    const hash_cptr& hash, bool turbo) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (!archive().address_enabled())
    {
        send_not_implemented();
        return;
    }

    PARALLEL(do_get_address_unconfirmed, media, turbo && turbo_, hash, gate());
}

// private
void protocol_native::do_get_address_unconfirmed(uint8_t media, bool turbo,
    const hash_cptr& hash, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto set = to_shared<database::outpoints>();
    const auto pending = to_shared<database::pending_outputs>();
    if (const auto ec = archive().get_unconfirmed_unspent_outpoints(stopping_,
        *set, *pending, *hash, options().maximum_history, turbo))
    {
        POST(complete_get_address, ec, media, database::outpoints{}, false,
            hash_cptr{}, zero, gate);
        return;
    }

    get_states(to_shared(database::pending_output::to_txs(*pending)), true,
        BIND(finish_get_address, _1, _2, media, set, pending, hash_cptr{},
            zero, gate));
}

// handle_get_address_balance
// ----------------------------------------------------------------------------

void protocol_native::handle_get_address_balance(const code& ec,
    interface::address_balance, uint8_t, uint8_t media,
    const hash_cptr& hash, bool turbo) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    const auto& query = archive();
    if (!query.address_enabled())
    {
        send_not_implemented();
        return;
    }

    PARALLEL(do_get_address_balance, media, turbo && turbo_, hash, gate());
}

void protocol_native::do_get_address_balance(uint8_t media, bool turbo,
    const hash_cptr& hash, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    uint64_t balance{};
    const auto& query = archive();
    auto ec = query.get_confirmed_balance(stopping_, balance, *hash,
        options().maximum_history, turbo);
    POST(complete_get_address_balance, ec, media, balance, gate);
}

void protocol_native::complete_get_address_balance(const code& ec,
    uint8_t media, uint64_t balance, const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    // Suppresses cancelation error response.
    if (stopped())
        return;

    if (ec == database::error::depth_limited)
    {
        send_bad_request();
        return;
    }

    if (ec)
    {
        send_internal_server_error(ec);
        return;
    }

    switch (media)
    {
        case data:
            send_chunk(to_bin(balance));
            return;
        case text:
            send_text(encode_base16(to_bin(balance)));
            return;
        case json:
            send_json(balance);
            return;
    }

    send_not_found();
}

void protocol_native::handle_get_address_subscribe(const code& ec,
    interface::address_subscribe, uint8_t, uint8_t media,
    const system::hash_cptr& hash, bool turbo, bool stop) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (stop)
    {
        if (is_one(address_subscriptions_.erase(*hash)))
            release_address(*hash);

        send_empty();
        return;
    }

    if (!archive().address_enabled())
    {
        send_not_implemented();
        return;
    }

    if (!address_holders_.contains(*hash) &&
        address_holders_.size() >= options().maximum_subscriptions)
    {
        send_bad_request();
        return;
    }

    const auto [subscription, added] = address_subscriptions_.try_emplace(*hash);
    if (added)
        hold_address(*hash);

    auto& state = subscription->second;
    state.id = ++subscription_id_;
    state.media = static_cast<media_type>(media);
    state.turbo = turbo && turbo_;
    state.scanning = true;
    state.queued = false;

    address_subscribe_.store(static_cast<media_type>(media), relaxed);
    PARALLEL(do_get_address, media, state.turbo, hash, hash, state.id,
        gate());
}

// The outpoints of a subscribed address, its touches during the scan queued.
void protocol_native::subscribed_address(const code& ec,
    const hash_digest& key, uint64_t id, const database::outpoints& set,
    bool unconfirmed) NOEXCEPT
{
    BC_ASSERT(stranded());

    const auto subscription = address_subscriptions_.find(key);
    if (subscription == address_subscriptions_.end() ||
        subscription->second.id != id)
        return;

    if (ec)
    {
        address_subscriptions_.erase(subscription);
        release_address(key);
        return;
    }

    auto& state = subscription->second;
    state.outpoints = set;
    state.unconfirmed = unconfirmed;
    state.scanning = false;
    if (state.queued)
    {
        state.queued = false;
        update_address(key);
    }
}

// Updates of an address are sequential, each a scan of its outpoints.
void protocol_native::update_address(const hash_digest& key) NOEXCEPT
{
    BC_ASSERT(stranded());

    auto& state = address_subscriptions_.at(key);
    if (state.scanning)
    {
        state.queued = true;
        return;
    }

    state.scanning = true;
    PARALLEL(do_update_address, to_shared(key), state.id, state.turbo);
}

void protocol_native::do_update_address(const hash_cptr& key, uint64_t id,
    bool turbo) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto set = to_shared<database::outpoints>();
    const auto pending = to_shared<database::pending_outputs>();
    if (const auto ec = archive().get_address_outpoints(stopping_, *set,
        *pending, *key, options().maximum_history, turbo))
    {
        POST(complete_update_address, ec, key, id, database::outpoints{},
            std::vector<address_removal>{}, false);
        return;
    }

    get_states(to_shared(database::pending_output::to_txs(*pending)), true,
        BIND(finish_update_address, _1, _2, key, id, set, pending));
}

void protocol_native::finish_update_address(const code& ec,
    const node::pool_states_cptr& states, const hash_cptr& key, uint64_t id,
    const std::shared_ptr<database::outpoints>& set,
    const std::shared_ptr<database::pending_outputs>& pending) NOEXCEPT
{
    BC_ASSERT(!stranded());

    auto result = ec;
    std::vector<address_removal> pooled{};
    if (!result)
    {
        for (const auto& output: *pending)
        {
            if (output.index >= set->size())
            {
                result = database::error::integrity;
                break;
            }

            const auto found = states->find(output.tx);
            pooled.emplace_back(set->at(output.index), found == states->end() ?
                database::tx_state::unknown : found->second.state);
        }
    }

    const auto unconfirmed = !result && is_unconfirmed(*pending, *states);
    if (!result && !node::query::filter_outpoints(*set, *pending, *states))
        result = database::error::integrity;

    POST(complete_update_address, result, key, id, std::move(*set),
        std::move(pooled), unconfirmed);
}

// Outpoints added to or removed from a subscribed address are notified.
void protocol_native::complete_update_address(const code& ec,
    const hash_cptr& key, uint64_t id, const database::outpoints& set,
    const std::vector<address_removal>& states, bool unconfirmed) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    const auto subscription = address_subscriptions_.find(*key);
    if (subscription == address_subscriptions_.end() ||
        subscription->second.id != id)
        return;

    auto& state = subscription->second;
    state.scanning = false;
    if (ec)
    {
        stop(ec);
        return;
    }

    database::outpoints added{};
    database::outpoints dropped{};
    std::set_difference(set.cbegin(), set.cend(), state.outpoints.cbegin(),
        state.outpoints.cend(), std::back_inserter(added));
    std::set_difference(state.outpoints.cbegin(), state.outpoints.cend(),
        set.cbegin(), set.cend(), std::back_inserter(dropped));

    std::vector<address_removal> removed{};
    for (const auto& outpoint: dropped)
    {
        const auto found = std::find_if(states.cbegin(), states.cend(),
            [&](const address_removal& pooled) NOEXCEPT
            {
                return pooled.first.point() == outpoint.point();
            });

        removed.emplace_back(outpoint, found == states.cend() ?
            database::tx_state::unknown : found->second);
    }

    state.outpoints = set;
    state.unconfirmed = unconfirmed;
    if (!added.empty() || !removed.empty())
        notify_json("address", address_json(*key, added, removed));

    if (state.queued)
    {
        state.queued = false;
        update_address(*key);
    }
}

// notify
// ----------------------------------------------------------------------------

void protocol_native::do_address_block(node::header_t link) NOEXCEPT
{
    BC_ASSERT(!stranded());
    do_address(archive().to_transactions(link));
}

void protocol_native::do_address(const database::tx_links& txs) NOEXCEPT
{
    BC_ASSERT(!stranded());

    database::address_touches touches{};
    if (archive().get_address_touches(stopping_, touches, txs))
        return;

    POST(notify_address, std::move(touches));
}

void protocol_native::notify_address(
    const database::address_touches& touches) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped() || address_subscribe_.load(relaxed) == media_type::unknown)
        return;

    if (!is_zero(touch_holders_))
        held_touches_.insert(held_touches_.end(), touches.cbegin(),
            touches.cend());

    // Each subscription is notified in its own media type, a touch once in
    // each of data and text.
    std::unordered_set<hash_digest> touched{};
    for (const auto& touch: touches)
    {
        std::set<media_type> medias{};
        for (const auto& key: touch.keys)
        {
            const auto subscription = address_subscriptions_.find(key);
            if (subscription == address_subscriptions_.end())
                continue;

            const auto media = subscription->second.media;
            if (media == media_type::application_json)
                touched.insert(key);
            else
                medias.insert(media);
        }

        for (const auto media: medias)
            notify_touch(media, touch.hash);
    }

    for (const auto& key: touched)
        update_address(key);

    update_accounts(touches);
    advance_accounts(touches);
}

void protocol_native::notify_touch(media_type media,
    const hash_digest& hash) NOEXCEPT
{
    BC_ASSERT(stranded());

    switch (to_value(media))
    {
        case data:
            notify_chunk(to_chunk(hash));
            return;
        case text:
            notify_text(encode_base16(hash));
            return;
        case json:
            notify_json("address", value_from(encode_hash(hash)));
            return;
    }
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
