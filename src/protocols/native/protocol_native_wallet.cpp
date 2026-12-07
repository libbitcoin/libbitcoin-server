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

// handle_get_wallet...
// ----------------------------------------------------------------------------

void protocol_native::handle_get_wallet(const code& ec, interface::wallet,
    uint8_t, uint8_t media, const std::string& descriptor, uint32_t gap) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    get_wallet_view(media, descriptor, gap, wallet_view::all);
}

void protocol_native::handle_get_wallet_confirmed(const code& ec,
    interface::wallet_confirmed, uint8_t, uint8_t media,
    const std::string& descriptor, uint32_t gap) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    get_wallet_view(media, descriptor, gap, wallet_view::confirmed);
}

void protocol_native::handle_get_wallet_unconfirmed(const code& ec,
    interface::wallet_unconfirmed, uint8_t, uint8_t media,
    const std::string& descriptor, uint32_t gap) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    get_wallet_view(media, descriptor, gap, wallet_view::unconfirmed);
}

void protocol_native::handle_get_wallet_balance(const code& ec,
    interface::wallet_balance, uint8_t, uint8_t media,
    const std::string& descriptor, uint32_t gap) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    get_wallet_view(media, descriptor, gap, wallet_view::balance);
}

void protocol_native::handle_get_wallet_subscribe(const code& ec,
    interface::wallet_subscribe, uint8_t, uint8_t media,
    const std::string& descriptor, uint32_t gap, bool stop) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    get_wallet_view(media, descriptor, gap, stop ? wallet_view::unsubscribe :
        wallet_view::subscribe);
}

// private
// ----------------------------------------------------------------------------

protocol_native::wallet_state::wallet_state(const std::string& expression,
    uint32_t gap, const system::wallet::context& context) NOEXCEPT
  : descriptor{ expression }, gap{ gap }
{
    const system::wallet::descriptor watched{ expression, context };
    account.branches.emplace_back(watched);
}

bool protocol_native::wallet_state::is_valid() const NOEXCEPT
{
    const auto& watched = account.branches.front().descriptor;
    return watched && !watched.has_private_keys();
}

void protocol_native::get_wallet_view(uint8_t media,
    const std::string& descriptor, uint32_t gap, wallet_view view) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (!archive().address_enabled())
    {
        send_not_implemented();
        return;
    }

    if (media != json && view != wallet_view::balance &&
        view != wallet_view::unsubscribe)
    {
        send_not_acceptable();
        return;
    }

    const auto wallet = emplace_shared<wallet_state>(descriptor, gap,
        server_settings().wallet.to_context());

    if (!wallet->is_valid())
    {
        send_bad_request();
        return;
    }

    if (view == wallet_view::unsubscribe)
    {
        const auto& watched = wallet->account.branches.front().descriptor;
        unsubscribe_wallet(watched.encoded());
        send_empty();
        return;
    }

    PARALLEL(do_get_wallet, media, wallet, view, gate());
}

void protocol_native::do_get_wallet(uint8_t media, const wallet_ptr& wallet,
    wallet_view view, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& query = archive();
    const auto limit = options().maximum_history;
    if (const auto ec = scan_branch(wallet->account.branches.front(), query,
        stopping_, limit, wallet->gap))
    {
        POST(complete_get_wallet, ec, media, wallet, view, gate);
        return;
    }

    database::tx_links links{};
    if (const auto ec = get_watched_links(links, query, stopping_,
        wallet->account, limit))
    {
        POST(complete_get_wallet, ec, media, wallet, view, gate);
        return;
    }

    wallet->height = query.get_top_confirmed();
    const auto pending = to_shared<database::tx_links>();
    for (const auto& link: links)
    {
        watched_tx tx{};
        if (!get_watched_tx(tx, query, link, wallet->account))
        {
            POST(complete_get_wallet, database::error::integrity, media,
                wallet, view, gate);
            return;
        }

        if (!tx.height.has_value())
            pending->push_back(link);

        wallet->txs.push_back(std::move(tx));
    }

    get_states(pending, true,
        BIND(handle_wallet_states, _1, _2, media, wallet, view, gate));
}

// Unconfirmed txs are kept only if confirmable, rivals included.
void protocol_native::handle_wallet_states(const code& ec,
    const node::pool_states_cptr& states, uint8_t media,
    const wallet_ptr& wallet, wallet_view view,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    if (!ec)
    {
        std::erase_if(wallet->txs, [&](watched_tx& tx) NOEXCEPT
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

    POST(complete_get_wallet, ec, media, wallet, view, gate);
}

void protocol_native::complete_get_wallet(const code& ec, uint8_t media,
    const wallet_ptr& wallet, wallet_view view,
    const gate_t::ptr& gate) NOEXCEPT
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

    switch (view)
    {
        case wallet_view::balance:
        {
            complete_get_address_balance(ec, media,
                get_confirmed_balance(wallet->txs), gate);
            return;
        }
        case wallet_view::subscribe:
        {
            if (!subscribe_wallet(*wallet, media))
            {
                send_bad_request();
                return;
            }

            break;
        }
        case wallet_view::confirmed:
        {
            std::erase_if(wallet->txs, [](const watched_tx& tx) NOEXCEPT
            {
                return !tx.height.has_value();
            });

            break;
        }
        case wallet_view::unconfirmed:
        {
            std::erase_if(wallet->txs, [](const watched_tx& tx) NOEXCEPT
            {
                return tx.height.has_value();
            });

            break;
        }
    }

    const auto& prefixes = server_settings().wallet;
    send_json(wallet_json(wallet->descriptor, wallet->height, wallet->account,
        wallet->txs, prefixes.p2kh_prefix, prefixes.p2sh_prefix,
        prefixes.witness_prefix));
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

    if (address_holders_.empty())
        address_subscribe_.store(media_type::unknown, relaxed);
}

bool protocol_native::subscribe_wallet(const wallet_state& wallet,
    uint8_t media) NOEXCEPT
{
    BC_ASSERT(stranded());

    const auto& branch = wallet.account.branches.front();
    const auto name = branch.descriptor.encoded();
    if (!wallets_.contains(name))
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

        wallets_.emplace(name, wallet_subscription{ branch, wallet.gap });
    }

    address_subscribe_.store(static_cast<media_type>(media), relaxed);
    return true;
}

void protocol_native::unsubscribe_wallet(const std::string& name) NOEXCEPT
{
    BC_ASSERT(stranded());

    const auto wallet = wallets_.find(name);
    if (wallet == wallets_.end())
        return;

    for (const auto& key: wallet->second.branch.keys)
        release_address(key.first);

    wallets_.erase(wallet);
}

// A touch at or past a wallet's next index extends its window.
void protocol_native::advance_wallets(
    const database::address_touches& touches) NOEXCEPT
{
    BC_ASSERT(stranded());

    for (const auto& [name, wallet]: wallets_)
    {
        auto next = wallet.branch.next;
        for (const auto& touch: touches)
        {
            for (const auto& key: touch.second)
            {
                const auto found = wallet.branch.keys.find(key);
                if (found != wallet.branch.keys.end())
                    next = std::max(next, add1(found->second));
            }
        }

        if (next > wallet.branch.next)
            expand_wallet(name, next);
    }
}

void protocol_native::expand_wallet(const std::string& name,
    uint32_t next) NOEXCEPT
{
    BC_ASSERT(stranded());

    auto& wallet = wallets_.at(name);
    wallet.pending = std::max(wallet.pending, next);
    if (wallet.expanding || wallet.pending <= wallet.branch.next)
        return;

    wallet.expanding = true;
    const auto& branch = wallet.branch;
    const auto delta = emplace_shared<watched_branch>(branch.descriptor,
        watched_scripts{}, wallet.pending, branch.end);

    PARALLEL(do_expand_wallet, name, delta, wallet.gap);
}

void protocol_native::do_expand_wallet(const std::string& name,
    const branch_ptr& delta, uint32_t gap) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& query = archive();
    const auto limit = options().maximum_history;
    const auto found = emplace_shared<hashes>();
    if (const auto ec = scan_branch(*delta, query, stopping_, limit, gap))
    {
        POST(complete_expand_wallet, ec, name, delta, found);
        return;
    }

    watched_account account{};
    account.branches.emplace_back(*delta);
    database::tx_links links{};
    const auto ec = get_watched_links(links, query, stopping_, account, limit);
    for (const auto& link: links)
        found->push_back(query.get_tx_key(link));

    POST(complete_expand_wallet, ec, name, delta, found);
}

void protocol_native::complete_expand_wallet(const code& ec,
    const std::string& name, const branch_ptr& delta,
    const hashes_ptr& found) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec)
    {
        stop(ec);
        return;
    }

    const auto subscription = wallets_.find(name);
    if (subscription == wallets_.end())
        return;

    auto& wallet = subscription->second;
    auto& branch = wallet.branch;
    wallet.expanding = false;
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

    expand_wallet(name, wallet.pending);
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
