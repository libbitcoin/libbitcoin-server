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

// handle_get_account...
// ----------------------------------------------------------------------------

void protocol_native::handle_get_account(const code& ec, interface::account,
    uint8_t, uint8_t media, const std::string& descriptor, uint32_t gap) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    get_account_view(media, descriptor, gap, account_view::all);
}

void protocol_native::handle_get_account_confirmed(const code& ec,
    interface::account_confirmed, uint8_t, uint8_t media,
    const std::string& descriptor, uint32_t gap) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    get_account_view(media, descriptor, gap, account_view::confirmed);
}

void protocol_native::handle_get_account_unconfirmed(const code& ec,
    interface::account_unconfirmed, uint8_t, uint8_t media,
    const std::string& descriptor, uint32_t gap) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    get_account_view(media, descriptor, gap, account_view::unconfirmed);
}

void protocol_native::handle_get_account_balance(const code& ec,
    interface::account_balance, uint8_t, uint8_t media,
    const std::string& descriptor, uint32_t gap) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    get_account_view(media, descriptor, gap, account_view::balance);
}

void protocol_native::handle_get_account_subscribe(const code& ec,
    interface::account_subscribe, uint8_t, uint8_t media,
    const std::string& descriptor, uint32_t gap, bool stop) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    get_account_view(media, descriptor, gap, stop ? account_view::unsubscribe :
        account_view::subscribe);
}

// private
// ----------------------------------------------------------------------------

protocol_native::account_state::account_state(const std::string& expression,
    uint32_t gap, const system::wallet::context& context) NOEXCEPT
  : descriptor{ expression }, gap{ gap }
{
    const system::wallet::descriptor watched{ expression, context };
    account.branches.emplace_back(watched);
}

bool protocol_native::account_state::is_valid() const NOEXCEPT
{
    const auto& watched = account.branches.front().descriptor;
    return watched && !watched.has_private_keys();
}

void protocol_native::get_account_view(uint8_t media,
    const std::string& descriptor, uint32_t gap, account_view view) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (!archive().address_enabled())
    {
        send_not_implemented();
        return;
    }

    if (media != json && view != account_view::balance &&
        view != account_view::unsubscribe)
    {
        send_not_acceptable();
        return;
    }

    const auto state = emplace_shared<account_state>(descriptor, gap,
        server_settings().wallet.to_context());

    if (!state->is_valid())
    {
        send_bad_request();
        return;
    }

    if (view == account_view::unsubscribe)
    {
        const auto& watched = state->account.branches.front().descriptor;
        unsubscribe_account(watched.encoded());
        send_empty();
        return;
    }

    if (view == account_view::subscribe)
    {
        hold_touches();
        address_subscribe_.store(static_cast<media_type>(media), relaxed);
    }

    PARALLEL(do_get_account, media, state, view, gate());
}

void protocol_native::do_get_account(uint8_t media, const account_ptr& state,
    account_view view, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& query = archive();
    const auto limit = options().maximum_history;
    if (const auto ec = scan_branch(state->account.branches.front(), query,
        stopping_, limit, state->gap))
    {
        POST(complete_get_account, ec, media, state, view, gate);
        return;
    }

    database::tx_links links{};
    if (const auto ec = get_watched_links(links, query, stopping_,
        state->account, limit))
    {
        POST(complete_get_account, ec, media, state, view, gate);
        return;
    }

    state->height = query.get_top_confirmed();
    const auto pending = to_shared<database::tx_links>();
    for (const auto& link: links)
    {
        watched_tx tx{};
        if (!get_watched_tx(tx, query, link, state->account))
        {
            POST(complete_get_account, database::error::integrity, media,
                state, view, gate);
            return;
        }

        if (!tx.height.has_value())
            pending->push_back(link);

        state->txs.push_back(std::move(tx));
    }

    get_states(pending, true,
        BIND(handle_account_states, _1, _2, media, state, view, gate));
}

// Unconfirmed txs are kept only if confirmable, rivals included.
void protocol_native::handle_account_states(const code& ec,
    const node::pool_states_cptr& states, uint8_t media,
    const account_ptr& state, account_view view,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    if (!ec)
    {
        std::erase_if(state->txs, [&](watched_tx& tx) NOEXCEPT
        {
            if (tx.height.has_value())
                return false;

            const auto state = states->find(tx.link.value);
            if (state == states->end() ||
                state->second.state != database::tx_state::confirmable)
                return true;

            tx.time = state->second.time;
            return false;
        });
    }

    POST(complete_get_account, ec, media, state, view, gate);
}

void protocol_native::complete_get_account(const code& ec, uint8_t media,
    const account_ptr& state, account_view view,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    const auto subscribing = view == account_view::subscribe;
    const auto touches = subscribing ? release_touches() :
        database::address_touches{};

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

    switch (view)
    {
        case account_view::balance:
        {
            complete_get_address_balance(ec, media,
                get_confirmed_balance(state->txs), gate);
            return;
        }
        case account_view::subscribe:
        {
            if (!subscribe_account(*state, media))
            {
                send_bad_request();
                return;
            }

            break;
        }
        case account_view::confirmed:
        {
            std::erase_if(state->txs, [](const watched_tx& tx) NOEXCEPT
            {
                return !tx.height.has_value();
            });

            break;
        }
        case account_view::unconfirmed:
        {
            std::erase_if(state->txs, [](const watched_tx& tx) NOEXCEPT
            {
                return tx.height.has_value();
            });

            break;
        }
    }

    const auto& prefixes = server_settings().wallet;
    send_json(account_json(state->descriptor, state->height, state->account,
        state->txs, prefixes.p2kh_prefix, prefixes.p2sh_prefix,
        prefixes.witness_prefix));

    if (subscribing)
        replay_touches(touches, state->account.branches.front());
}

// subscriptions
// ----------------------------------------------------------------------------

void protocol_native::hold_address(const hash_digest& key) NOEXCEPT
{
    BC_ASSERT(stranded());
    ++address_holders_[key];
}

void protocol_native::release_address(const hash_digest& key) NOEXCEPT
{
    BC_ASSERT(stranded());

    const auto holder = address_holders_.find(key);
    if (holder != address_holders_.end() && is_zero(--holder->second))
        address_holders_.erase(holder);

    if (address_holders_.empty() && is_zero(touch_holders_))
        address_subscribe_.store(media_type::unknown, relaxed);
}

void protocol_native::hold_touches() NOEXCEPT
{
    BC_ASSERT(stranded());
    ++touch_holders_;
}

database::address_touches protocol_native::release_touches() NOEXCEPT
{
    BC_ASSERT(stranded());

    auto touches = held_touches_;
    if (is_zero(--touch_holders_))
        held_touches_.clear();

    if (address_holders_.empty() && is_zero(touch_holders_))
        address_subscribe_.store(media_type::unknown, relaxed);

    return touches;
}

// Touches held over a scan are notified for the keys it found.
void protocol_native::replay_touches(const database::address_touches& touches,
    const watched_branch& branch) NOEXCEPT
{
    BC_ASSERT(stranded());

    const auto found = [&](const hash_digest& key) NOEXCEPT
    {
        return branch.keys.contains(key);
    };

    const auto media = address_subscribe_.load(relaxed);
    for (const auto& [hash, keys]: touches)
        if (std::any_of(keys.cbegin(), keys.cend(), found))
            notify_touch(media, hash);

    advance_accounts(touches);
}

bool protocol_native::subscribe_account(const account_state& state,
    uint8_t media) NOEXCEPT
{
    BC_ASSERT(stranded());

    const auto& branch = state.account.branches.front();
    const auto name = branch.descriptor.encoded();
    if (!accounts_.contains(name))
    {
        const auto added = std::count_if(branch.keys.begin(),
            branch.keys.end(), [&](const auto& key) NOEXCEPT
            {
                return !address_holders_.contains(key.first);
            });

        const auto count = address_holders_.size() + sign_cast<size_t>(added);
        if (count > options().maximum_subscriptions)
            return false;

        for (const auto& key: branch.keys)
            hold_address(key.first);

        accounts_.emplace(name, account_subscription{ branch, state.gap });
    }

    address_subscribe_.store(static_cast<media_type>(media), relaxed);
    return true;
}

void protocol_native::unsubscribe_account(const std::string& name) NOEXCEPT
{
    BC_ASSERT(stranded());

    const auto state = accounts_.find(name);
    if (state == accounts_.end())
        return;

    for (const auto& key: state->second.branch.keys)
        release_address(key.first);

    accounts_.erase(state);
}

// A touch at or past an account's next index extends its window.
void protocol_native::advance_accounts(
    const database::address_touches& touches) NOEXCEPT
{
    BC_ASSERT(stranded());

    for (const auto& [name, state]: accounts_)
    {
        auto next = state.branch.next;
        for (const auto& touch: touches)
        {
            for (const auto& key: touch.second)
            {
                const auto found = state.branch.keys.find(key);
                if (found != state.branch.keys.end())
                    next = std::max(next, add1(found->second));
            }
        }

        if (next > state.branch.next)
            expand_account(name, next);
    }
}

void protocol_native::expand_account(const std::string& name,
    uint32_t next) NOEXCEPT
{
    BC_ASSERT(stranded());

    auto& state = accounts_.at(name);
    state.pending = std::max(state.pending, next);
    if (state.expanding || state.pending <= state.branch.next)
        return;

    state.expanding = true;
    const auto& branch = state.branch;
    const auto delta = emplace_shared<watched_branch>(branch.descriptor,
        watched_scripts{}, state.pending, branch.end);

    hold_touches();
    PARALLEL(do_expand_account, name, delta, state.gap);
}

void protocol_native::do_expand_account(const std::string& name,
    const branch_ptr& delta, uint32_t gap) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& query = archive();
    const auto limit = options().maximum_history;
    const auto found = emplace_shared<hashes>();
    if (const auto ec = scan_branch(*delta, query, stopping_, limit, gap))
    {
        POST(complete_expand_account, ec, name, delta, found);
        return;
    }

    watched_account account{};
    account.branches.emplace_back(*delta);
    database::tx_links links{};
    const auto ec = get_watched_links(links, query, stopping_, account, limit);
    for (const auto& link: links)
        found->push_back(query.get_tx_key(link));

    POST(complete_expand_account, ec, name, delta, found);
}

void protocol_native::complete_expand_account(const code& ec,
    const std::string& name, const branch_ptr& delta,
    const hashes_ptr& found) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    const auto touches = release_touches();
    if (ec)
    {
        stop(ec);
        return;
    }

    const auto subscription = accounts_.find(name);
    if (subscription == accounts_.end())
        return;

    auto& state = subscription->second;
    auto& branch = state.branch;
    state.expanding = false;
    for (const auto& key: delta->keys)
        if (branch.keys.insert(key).second)
            hold_address(key.first);

    branch.next = std::max(branch.next, delta->next);
    branch.end = std::max(branch.end, delta->end);
    if (address_holders_.size() > options().maximum_subscriptions)
    {
        stop(network::error::oversubscribed);
        return;
    }

    const auto media = address_subscribe_.load(relaxed);
    for (const auto& hash: *found)
        notify_touch(media, hash);

    replay_touches(touches, *delta);
    expand_account(name, state.pending);
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
