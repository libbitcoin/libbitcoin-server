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

static std::vector<hashes> to_hashes(
    const std::vector<watched_conflict>& conflicts) NOEXCEPT
{
    std::vector<hashes> out{};
    out.reserve(conflicts.size());
    for (const auto& conflict: conflicts)
    {
        auto& members = out.emplace_back();
        for (const auto& tx: conflict.txs)
            members.push_back(tx.hash);
    }

    return out;
}

BC_PUSH_WARNING(NO_INCOMPLETE_SWITCH)

// handle_get_account...
// ----------------------------------------------------------------------------

void protocol_native::handle_get_account(const code& ec, interface::account,
    uint8_t, uint8_t media, const std::string& descriptor, uint32_t gap,
    bool turbo) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    get_account_view(media, descriptor, gap, turbo, account_view::all);
}

void protocol_native::handle_get_account_confirmed(const code& ec,
    interface::account_confirmed, uint8_t, uint8_t media,
    const std::string& descriptor, uint32_t gap, bool turbo) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    get_account_view(media, descriptor, gap, turbo, account_view::confirmed);
}

void protocol_native::handle_get_account_unconfirmed(const code& ec,
    interface::account_unconfirmed, uint8_t, uint8_t media,
    const std::string& descriptor, uint32_t gap, bool turbo) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    get_account_view(media, descriptor, gap, turbo,
        account_view::unconfirmed);
}

void protocol_native::handle_get_account_balance(const code& ec,
    interface::account_balance, uint8_t, uint8_t media,
    const std::string& descriptor, uint32_t gap, bool turbo) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    get_account_view(media, descriptor, gap, turbo, account_view::balance);
}

void protocol_native::handle_get_account_subscribe(const code& ec,
    interface::account_subscribe, uint8_t, uint8_t media,
    const std::string& descriptor, uint32_t gap, bool turbo, bool stop) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    get_account_view(media, descriptor, gap, turbo, stop ?
        account_view::unsubscribe : account_view::subscribe);
}

// private
// ----------------------------------------------------------------------------

protocol_native::account_state::account_state(const std::string& expression,
    uint32_t gap, bool turbo, const system::wallet::context& context) NOEXCEPT
  : descriptor{ expression }, gap{ gap }, turbo{ turbo }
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
    const std::string& descriptor, uint32_t gap, bool turbo,
    account_view view) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (!archive().address_enabled())
    {
        send_not_implemented();
        return;
    }

    if (media != json && media != data && media != text)
    {
        send_not_acceptable();
        return;
    }

    if (gap > options().maximum_gap)
    {
        send_bad_request();
        return;
    }

    const auto state = emplace_shared<account_state>(descriptor, gap,
        turbo && turbo_, system_settings().prefix);

    if (!state->is_valid())
    {
        send_bad_request();
        return;
    }

    const auto& watched = state->account.branches.front().descriptor;
    if (!watched.silent_address().empty() && !archive().silent_enabled())
    {
        send_not_implemented();
        return;
    }

    if (view == account_view::unsubscribe)
    {
        pending_accounts_.erase(watched.encoded());
        unsubscribe_account(watched.encoded());
        send_empty();
        return;
    }

    if (view == account_view::subscribe)
    {
        state->id = ++subscription_id_;
        pending_accounts_.insert_or_assign(watched.encoded(), state->id);
        hold_touches();
        address_subscribe_.store(media_type::application_json, relaxed);
    }

    PARALLEL(do_get_account, media, state, view, gate());
}

void protocol_native::do_get_account(uint8_t media, const account_ptr& state,
    account_view view, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& query = archive();
    const auto limit = options().maximum_history;
    watched_walks walks{};
    if (const auto ec = scan_branch(walks, state->account.branches.front(),
        query, stopping_, limit, state->gap, state->turbo))
    {
        POST(complete_get_account, ec, media, state, view, gate);
        return;
    }

    if (view == account_view::balance)
    {
        const auto ec = get_watched_balance(state->balance, query, stopping_,
            state->account, walks, limit, state->turbo);

        POST(complete_get_account, ec, media, state, view, gate);
        return;
    }

    const auto ec = view == account_view::unconfirmed ?
        get_unconfirmed_txs(state->txs, query, stopping_, state->account,
            walks, limit, state->turbo) :
        get_watched_txs(state->txs, query, stopping_, state->account, walks,
            limit, state->turbo);

    if (ec)
    {
        POST(complete_get_account, ec, media, state, view, gate);
        return;
    }

    state->height = query.get_top_confirmed();
    const auto pending = to_shared<database::tx_links>();
    for (const auto& tx: state->txs)
        if (!tx.height.has_value())
            pending->push_back(tx.link);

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

    if (ec)
    {
        POST(complete_get_account, ec, media, state, view, gate);
        return;
    }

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

    if (view == account_view::subscribe)
    {
        if (const auto fault = get_watched_spends(state->spends, archive(),
            stopping_, state->txs, *states))
        {
            POST(complete_get_account, fault, media, state, view, gate);
            return;
        }
    }

    const auto receipts = to_shared(get_watched_receipts(state->txs, *states));
    get_components(receipts, BIND(handle_account_components, _1, _2, media,
        state, view, gate));
}

void protocol_native::handle_account_components(const code& ec,
    const node::pool_components_cptr& components, uint8_t media,
    const account_ptr& state, account_view view,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    if (ec)
    {
        POST(complete_get_account, ec, media, state, view, gate);
        return;
    }

    const auto result = get_watched_conflicts(state->conflicts, archive(),
        stopping_, *components);

    POST(complete_get_account, result, media, state, view, gate);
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

    // A subscription stopped or superseded during its scan is dropped.
    if (subscribing)
    {
        const auto& name = state->account.branches.front().descriptor;
        const auto pending = pending_accounts_.find(name.encoded());
        if (pending == pending_accounts_.end() ||
            pending->second != state->id)
        {
            send_empty();
            return;
        }

        pending_accounts_.erase(pending);
    }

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
            complete_get_address_balance(ec, media, state->balance, gate);
            return;
        }
        case account_view::subscribe:
        {
            if (!subscribe_account(*state))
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
        case account_view::all:
        case account_view::unsubscribe:
        {
            break;
        }
    }

    const auto& prefixes = system_settings().prefix;
    if (media == json)
    {
        send_json(account_json(state->descriptor, state->height,
            state->account, state->txs, state->conflicts, prefixes.p2kh,
            prefixes.p2sh, prefixes.p2w));
    }
    else
    {
        auto out = account_data(state->descriptor, state->height,
            state->account, state->txs, state->conflicts, prefixes.p2kh,
            prefixes.p2sh, prefixes.p2w);

        if (media == data)
            send_chunk(std::move(out));
        else
            send_text(encode_base16(out));
    }

    if (subscribing)
    {
        const auto& branch = state->account.branches.front();
        replay_touches(branch.descriptor.encoded(), touches, branch);
    }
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

// Touches held over a scan update the account for the keys it found.
void protocol_native::replay_touches(const std::string& name,
    const database::address_touches& touches,
    const watched_branch& branch) NOEXCEPT
{
    BC_ASSERT(stranded());

    const auto found = [&](const hash_digest& key) NOEXCEPT
    {
        return branch.keys.contains(key);
    };

    hashes touched{};
    for (const auto& touch: touches)
        if (std::any_of(touch.keys.cbegin(), touch.keys.cend(), found))
            touched.push_back(touch.hash);

    if (!touched.empty())
        update_account(name, touched);

    advance_accounts(touches);
}

bool protocol_native::subscribe_account(const account_state& state) NOEXCEPT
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

        account_subscription subscription
        {
            state.descriptor, branch, state.gap, state.turbo, state.id
        };

        for (const auto& tx: state.txs)
            if (!tx.height.has_value())
                subscription.unconfirmed.insert(tx.link.value);

        subscription.conflicts = to_hashes(state.conflicts);
        subscription.spends = state.spends;

        accounts_.emplace(name, std::move(subscription));
        if (branch.cursor.has_value())
            silent_subscribe_.store(true, relaxed);
    }

    address_subscribe_.store(media_type::application_json, relaxed);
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
    silent_subscribe_.store(std::any_of(accounts_.cbegin(), accounts_.cend(),
        [](const auto& account) NOEXCEPT
        {
            return account.second.branch.cursor.has_value();
        }), relaxed);
}

void protocol_native::do_settled() NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    for (const auto& [name, state]: accounts_)
        if (!state.unconfirmed.empty())
            update_account(name, {});

    if (address_subscribe_.load(relaxed) != media_type::application_json)
        return;

    for (const auto& [key, state]: address_subscriptions_)
        if (state.unconfirmed)
            update_address(key);
}

void protocol_native::update_accounts(
    const database::address_touches& touches) NOEXCEPT
{
    BC_ASSERT(stranded());

    for (const auto& [name, state]: accounts_)
    {
        const auto found = [&](const hash_digest& key) NOEXCEPT
        {
            return state.branch.keys.contains(key);
        };

        const auto spent = [&](database::output_link::integer output) NOEXCEPT
        {
            return state.spends.contains(output);
        };

        hashes touched{};
        auto conflicted = false;
        for (const auto& touch: touches)
        {
            if (std::any_of(touch.keys.cbegin(), touch.keys.cend(), found))
                touched.push_back(touch.hash);
            else if (std::any_of(touch.spends.cbegin(), touch.spends.cend(),
                spent))
                conflicted = true;
        }

        if (!touched.empty() || conflicted)
            update_account(name, touched);
    }
}

// Updates of an account are sequential, with its unconfirmed txs rechecked.
void protocol_native::update_account(const std::string& name,
    const hashes& touched) NOEXCEPT
{
    BC_ASSERT(stranded());

    auto& state = accounts_.at(name);
    state.touched.insert(state.touched.end(), touched.cbegin(),
        touched.cend());

    if (state.updating)
    {
        state.queued = true;
        return;
    }

    state.updating = true;
    const auto update = emplace_shared<account_update>();
    update->name = name;
    update->id = state.id;
    update->turbo = state.turbo;
    update->account.branches.push_back(state.branch);
    update->touched = std::move(state.touched);
    state.touched.clear();
    for (const auto link: state.unconfirmed)
        update->unconfirmed.emplace_back(link);

    PARALLEL(do_update_account, update);
}

void protocol_native::do_update_account(const update_ptr& update) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& query = archive();
    database::tx_links links{};
    std::unordered_set<database::tx_link::integer> unique{};
    for (const auto& hash: update->touched)
    {
        const auto link = query.to_tx(hash);
        if (!link.is_terminal() && unique.insert(link.value).second)
            links.push_back(link);
    }

    update->touches = links.size();
    for (const auto& link: update->unconfirmed)
        if (unique.insert(link).second)
            links.push_back(link);

    if (const auto ec = get_watched_txs(update->txs, query, stopping_,
        update->account, links, update->turbo))
    {
        POST(complete_update_account, ec, node::pool_states_cptr{}, update);
        return;
    }

    update->height = query.get_top_confirmed();
    const auto pending = to_shared<database::tx_links>();
    for (const auto& tx: update->txs)
        if (!tx.height.has_value())
            pending->push_back(tx.link);

    get_states(pending, true, BIND(handle_update_states, _1, _2, update));
}

void protocol_native::handle_update_states(const code& ec,
    const node::pool_states_cptr& states, const update_ptr& update) NOEXCEPT
{
    BC_ASSERT(!stranded());

    if (ec)
    {
        POST(complete_update_account, ec, states, update);
        return;
    }

    if (const auto fault = get_watched_spends(update->spends, archive(),
        stopping_, update->txs, *states))
    {
        POST(complete_update_account, fault, states, update);
        return;
    }

    const auto receipts = to_shared(get_watched_receipts(update->txs, *states));
    get_components(receipts, BIND(handle_update_components, _1, _2, states,
        update));
}

void protocol_native::handle_update_components(const code& ec,
    const node::pool_components_cptr& components,
    const node::pool_states_cptr& states, const update_ptr& update) NOEXCEPT
{
    BC_ASSERT(!stranded());

    if (ec)
    {
        POST(complete_update_account, ec, states, update);
        return;
    }

    const auto result = get_watched_conflicts(update->conflicts, archive(),
        stopping_, *components);

    POST(complete_update_account, result, states, update);
}

static void set_used(watched_branch& branch, const hash_digest& key) NOEXCEPT
{
    const auto found = branch.keys.find(key);
    if (found == branch.keys.end())
        return;

    const auto used = [&](const watched_script& script) NOEXCEPT
    {
        return script.key == key;
    };

    if (std::any_of(branch.used.cbegin(), branch.used.cend(), used))
        return;

    const auto index = found->second;
    branch.used.emplace_back(index, key);
    branch.next = std::max(branch.next, add1(index));
}

// A touched tx is notified, as is an unconfirmed tx that changes state.
void protocol_native::complete_update_account(const code& ec,
    const node::pool_states_cptr& states, const update_ptr& update) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    const auto subscription = accounts_.find(update->name);
    if (subscription == accounts_.end() ||
        subscription->second.id != update->id)
        return;

    auto& state = subscription->second;
    state.updating = false;
    if (ec)
    {
        stop(ec);
        return;
    }

    std::vector<watched_tx> changed{};
    std::vector<watched_removal> removed{};
    for (size_t index{}; index < update->txs.size(); ++index)
    {
        auto& tx = update->txs.at(index);
        const auto key = tx.link.value;
        const auto touched = index < update->touches;
        if (tx.height.has_value())
        {
            state.unconfirmed.erase(key);
            changed.push_back(std::move(tx));
            continue;
        }

        const auto found = states->find(key);
        const auto status = found == states->end() ?
            database::tx_state::unknown : found->second.state;

        if (status == database::tx_state::confirmable)
        {
            tx.time = found->second.time;
            if (state.unconfirmed.insert(key).second || touched)
                changed.push_back(std::move(tx));
        }
        else if (status != database::tx_state::confirmed)
        {
            if (is_nonzero(state.unconfirmed.erase(key)) || touched)
                removed.emplace_back(tx.hash, status);
        }
    }

    for (const auto& tx: changed)
    {
        for (const auto& output: tx.outputs)
            set_used(state.branch, output.key);

        for (const auto& input: tx.inputs)
            set_used(state.branch, input.key);
    }

    auto conflicts = to_hashes(update->conflicts);
    const auto conflicted = conflicts != state.conflicts;
    state.conflicts = std::move(conflicts);
    state.spends = std::move(update->spends);

    if (!changed.empty() || !removed.empty() || conflicted)
    {
        const auto& prefixes = system_settings().prefix;
        update->account.branches.front() = state.branch;
        notify_json("account", account_json(state.descriptor, update->height,
            update->account, changed, update->conflicts, removed,
            prefixes.p2kh, prefixes.p2sh,
            prefixes.p2w));
    }

    if (state.queued)
    {
        state.queued = false;
        update_account(update->name, {});
    }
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
            for (const auto& key: touch.keys)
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
    PARALLEL(do_expand_account, name, state.id, delta, state.gap,
        state.turbo);
}

void protocol_native::do_expand_account(const std::string& name, uint64_t id,
    const branch_ptr& delta, uint32_t gap, bool turbo) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& query = archive();
    const auto limit = options().maximum_history;
    const auto found = emplace_shared<hashes>();
    watched_walks walks{};
    if (const auto ec = scan_branch(walks, *delta, query, stopping_, limit,
        gap, turbo))
    {
        POST(complete_expand_account, ec, name, id, delta, found);
        return;
    }

    watched_account account{};
    account.branches.emplace_back(*delta);
    database::tx_links links{};
    const auto ec = get_watched_links(links, query, stopping_, account, walks,
        limit, turbo);
    for (const auto& link: links)
        found->push_back(query.get_tx_key(link));

    POST(complete_expand_account, ec, name, id, delta, found);
}

void protocol_native::complete_expand_account(const code& ec,
    const std::string& name, uint64_t id, const branch_ptr& delta,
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
    if (subscription == accounts_.end() || subscription->second.id != id)
        return;

    auto& state = subscription->second;
    auto& branch = state.branch;
    state.expanding = false;
    for (const auto& key: delta->keys)
        if (branch.keys.insert(key).second)
            hold_address(key.first);

    branch.used.insert(branch.used.end(), delta->used.cbegin(),
        delta->used.cend());

    branch.next = std::max(branch.next, delta->next);
    branch.end = std::max(branch.end, delta->end);
    if (address_holders_.size() > options().maximum_subscriptions)
    {
        stop(network::error::oversubscribed);
        return;
    }

    if (!found->empty())
        update_account(name, *found);

    replay_touches(name, touches, *delta);
    expand_account(name, state.pending);
}

// Silent rows written since a scan may pay an account new outputs, whose
// scripts are then held as those of any account.
void protocol_native::do_silent_accounts() NOEXCEPT
{
    BC_ASSERT(stranded());

    silent_queued_.store(false);
    if (stopped())
        return;

    for (const auto& [name, state]: accounts_)
        if (state.branch.cursor.has_value())
            rescan_account(name);
}

void protocol_native::rescan_account(const std::string& name) NOEXCEPT
{
    BC_ASSERT(stranded());

    auto& state = accounts_.at(name);
    if (state.expanding)
    {
        state.rescan = true;
        return;
    }

    state.expanding = true;
    const auto delta = emplace_shared<watched_branch>(state.branch);
    delta->used.clear();

    hold_touches();
    PARALLEL(do_rescan_account, name, state.id, delta, state.turbo);
}

void protocol_native::do_rescan_account(const std::string& name, uint64_t id,
    const branch_ptr& delta, bool turbo) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& query = archive();
    const auto limit = options().maximum_history;
    const auto found = emplace_shared<hashes>();
    watched_walks walks{};
    if (const auto ec = scan_branch(walks, *delta, query, stopping_, limit,
        zero, turbo))
    {
        POST(complete_rescan_account, ec, name, id, delta, found);
        return;
    }

    watched_account account{};
    account.branches.emplace_back(*delta);
    database::tx_links links{};
    const auto ec = get_watched_links(links, query, stopping_, account, walks,
        limit, turbo);
    for (const auto& link: links)
        found->push_back(query.get_tx_key(link));

    POST(complete_rescan_account, ec, name, id, delta, found);
}

void protocol_native::complete_rescan_account(const code& ec,
    const std::string& name, uint64_t id, const branch_ptr& delta,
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
    if (subscription == accounts_.end() || subscription->second.id != id)
        return;

    auto& state = subscription->second;
    auto& branch = state.branch;
    state.expanding = false;
    watched_branch added{};
    for (const auto& key: delta->keys)
    {
        if (branch.keys.insert(key).second)
        {
            hold_address(key.first);
            added.keys.insert(key);
        }
    }

    branch.used.insert(branch.used.end(), delta->used.cbegin(),
        delta->used.cend());

    branch.silent = std::move(delta->silent);
    branch.cursor = delta->cursor;
    branch.next = delta->next;
    branch.end = delta->end;
    if (address_holders_.size() > options().maximum_subscriptions)
    {
        stop(network::error::oversubscribed);
        return;
    }

    if (!found->empty())
        update_account(name, *found);

    replay_touches(name, touches, added);
    if (state.rescan)
    {
        state.rescan = false;
        rescan_account(name);
    }
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
