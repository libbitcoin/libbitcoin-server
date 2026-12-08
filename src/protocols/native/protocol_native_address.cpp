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

namespace libbitcoin {
namespace server {

#define CLASS protocol_native

using namespace system;
using namespace std::placeholders;

constexpr auto relaxed = std::memory_order_relaxed;

BC_PUSH_WARNING(NO_INCOMPLETE_SWITCH)

// handle_get_address
// ----------------------------------------------------------------------------

void protocol_native::handle_get_address(const code& ec, interface::address,
    uint8_t, uint8_t media, const hash_cptr& hash, bool turbo, bool conflicts,
    uint8_t balance) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (!archive().address_enabled())
    {
        send_not_implemented();
        return;
    }

    PARALLEL(do_get_address, media, turbo && turbo_, conflicts,
        static_cast<database::pool_outcome>(balance), hash, gate());
}

// private
void protocol_native::do_get_address(uint8_t media, bool turbo, bool conflicts,
    database::pool_outcome outcome, const hash_cptr& hash,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto set = to_shared<database::outpoints>();
    const auto pending = to_shared<database::pending_outputs>();
    if (const auto ec = archive().get_address_outpoints(stopping_, *set,
        *pending, *hash, options().maximum_history, turbo))
    {
        POST(complete_get_address, ec, media, database::outpoints{}, gate);
        return;
    }

    get_address_states(to_shared(database::pending_output::to_txs(*pending)),
        stopping_, *hash, options().maximum_history, conflicts, outcome,
        BIND(finish_get_address, _1, _2, media, set, pending, gate));
}

// This is shared by the two get_address... methods that read the pool.
void protocol_native::finish_get_address(const code& ec,
    const node::pool_states_cptr& states, uint8_t media,
    const std::shared_ptr<database::outpoints>& set,
    const std::shared_ptr<database::pending_outputs>& pending,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    auto result = ec;
    if (!result && !node::query::filter_outpoints(*set, *pending, *states))
        result = database::error::integrity;

    POST(complete_get_address, result, media, std::move(*set), gate);
}

// This is shared by the three get_address... methods.
void protocol_native::complete_get_address(const code& ec, uint8_t media,
    const database::outpoints& set, const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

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
    POST(complete_get_address, ec, media, std::move(set), gate);
}

// handle_get_address_unconfirmed
// ----------------------------------------------------------------------------

void protocol_native::handle_get_address_unconfirmed(const code& ec,
    interface::address_unconfirmed, uint8_t, uint8_t media,
    const hash_cptr& hash, bool turbo, bool conflicts,
    uint8_t balance) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (!archive().address_enabled())
    {
        send_not_implemented();
        return;
    }

    PARALLEL(do_get_address_unconfirmed, media, turbo && turbo_, conflicts,
        static_cast<database::pool_outcome>(balance), hash, gate());
}

// private
void protocol_native::do_get_address_unconfirmed(uint8_t media, bool turbo,
    bool conflicts, database::pool_outcome outcome, const hash_cptr& hash,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto set = to_shared<database::outpoints>();
    const auto pending = to_shared<database::pending_outputs>();
    if (const auto ec = archive().get_unconfirmed_unspent_outpoints(stopping_,
        *set, *pending, *hash, options().maximum_history, turbo))
    {
        POST(complete_get_address, ec, media, database::outpoints{}, gate);
        return;
    }

    get_address_states(to_shared(database::pending_output::to_txs(*pending)),
        stopping_, *hash, options().maximum_history, conflicts, outcome,
        BIND(finish_get_address, _1, _2, media, set, pending, gate));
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
    interface::address_subscribe, uint8_t version, uint8_t media,
    const system::hash_cptr& hash, bool turbo, bool conflicts,
    uint8_t balance, bool stop) NOEXCEPT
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

    if (address_subscriptions_.insert(*hash).second)
        hold_address(*hash);

    address_subscribe_.store(static_cast<media_type>(media), relaxed);
    handle_get_address(ec, {}, version, media, hash, turbo, conflicts,
        balance);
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

    const auto media = address_subscribe_.load(relaxed);
    if (stopped() || media == media_type::unknown)
        return;

    if (!is_zero(touch_holders_))
        held_touches_.insert(held_touches_.end(), touches.cbegin(),
            touches.cend());

    const auto subscribed = [this](const hash_digest& key) NOEXCEPT
    {
        return address_subscriptions_.contains(key);
    };

    for (const auto& [hash, keys]: touches)
        if (std::any_of(keys.cbegin(), keys.cend(), subscribed))
            notify_touch(media, hash);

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
