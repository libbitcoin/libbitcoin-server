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
#include <bitcoin/server/utilities/native_watcher.hpp>

#include <atomic>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using namespace system::wallet;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

// scan_branch
// ----------------------------------------------------------------------------

// A collision may exhaust the limit, so a limited key is taken as used.
static code is_used(bool& out, const node::query& query,
    const std::atomic_bool& cancel, const hash_digest& key,
    size_t limit) NOEXCEPT
{
    database::outs_link cursor{};
    database::output_links outputs{};
    const auto ec = query.to_address_outputs(cancel, cursor, outputs, key,
        limit);

    if (ec == database::error::depth_limited)
    {
        out = true;
        return error::success;
    }

    out = !outputs.empty();
    return ec;
}

code scan_branch(watched_branch& branch, const node::query& query,
    const std::atomic_bool& cancel, size_t limit, uint32_t gap) NOEXCEPT
{
    const auto ranged = branch.descriptor.ranged();
    const auto window = [&]() NOEXCEPT
    {
        const auto end = ceilinged_add(branch.next, gap);
        return ranged ? std::min(end, hd_first_hardened_key) : 1u;
    };

    for (; branch.end < window(); ++branch.end)
    {
        const auto index = branch.end;
        const auto keys = branch.descriptor.keys(index);
        if (keys.empty())
            return error::invalid_argument;

        for (const auto& key: keys)
        {
            auto hit = false;
            if (const auto ec = is_used(hit, query, cancel, key, limit))
                return ec;

            branch.keys.emplace(key, index);
            if (hit)
            {
                branch.next = add1(index);
                branch.used.emplace_back(index, key);
            }
        }
    }

    return error::success;
}

// get_watched_links, get_watched_txs
// ----------------------------------------------------------------------------

static bool set_confirmation(watched_tx& tx, const node::query& query) NOEXCEPT
{
    tx.hash = query.get_tx_key(tx.link);
    tx.coinbase = query.is_coinbase(tx.link);

    size_t height{};
    if (!query.get_tx_height(height, tx.link))
        return true;

    tx.height = height;
    return query.get_tx_position(tx.position, tx.link) &&
        query.get_timestamp(tx.time, query.to_confirmed(height));
}

code get_watched_links(database::tx_links& out, const node::query& query,
    const std::atomic_bool& cancel, const watched_account& account,
    size_t limit) NOEXCEPT
{
    out.clear();
    std::unordered_set<database::tx_link::integer> unique{};
    const auto add = [&](const database::tx_link& link) NOEXCEPT
    {
        if (unique.insert(link.value).second)
            out.push_back(link);
    };

    for (const auto& branch: account.branches)
    {
        for (const auto& script: branch.used)
        {
            database::outs_link cursor{};
            database::output_links outputs{};
            database::tx_links parents{};
            if (const auto ec = query.to_address_outputs(cancel, cursor,
                outputs, parents, script.key, limit))
                return ec;

            for (size_t index{}; index < outputs.size(); ++index)
            {
                if (cancel)
                    return database::error::query_canceled;

                add(parents.at(index));
                for (const auto& spender: query.to_spenders(outputs.at(index)))
                    add(query.to_input_tx(spender));
            }
        }
    }

    return error::success;
}

code get_watched_txs(std::vector<watched_tx>& out, const node::query& query,
    const std::atomic_bool& cancel, const watched_account& account,
    size_t limit) NOEXCEPT
{
    out.clear();
    std::unordered_set<database::output_link::integer> unique{};
    std::unordered_map<database::tx_link::integer, size_t> positions{};
    const auto at = [&](const database::tx_link& link) NOEXCEPT -> watched_tx&
    {
        const auto [it, added] = positions.try_emplace(link.value, out.size());
        if (added)
            out.emplace_back().link = link;

        return out.at(it->second);
    };

    for (const auto& branch: account.branches)
    {
        for (const auto& script: branch.used)
        {
            database::outs_link cursor{};
            database::output_links outputs{};
            database::tx_links parents{};
            if (const auto ec = query.to_address_outputs(cancel, cursor,
                outputs, parents, script.key, limit))
                return ec;

            for (size_t index{}; index < outputs.size(); ++index)
            {
                if (cancel)
                    return database::error::query_canceled;

                const auto output = outputs.at(index);
                if (!unique.insert(output).second)
                    continue;

                const auto outpoint = query.get_outpoint(output);
                const auto& prevout = outpoint.point();
                const auto paid = query.get_output_script(output);
                if (prevout.index() == chain::point::null_index || !paid)
                    return database::error::integrity;

                at(parents.at(index)).outputs.emplace_back(prevout.index(),
                    outpoint.value(), *paid, script.key);

                for (const auto& spender: query.to_spenders(output))
                    at(query.to_input_tx(spender)).inputs.emplace_back(prevout,
                        outpoint.value(), script.key);
            }
        }
    }

    for (auto& tx: out)
    {
        if (cancel)
            return database::error::query_canceled;

        if (!set_confirmation(tx, query))
            return database::error::integrity;

        std::ranges::sort(tx.outputs, {}, &watched_output::index);
    }

    return error::success;
}

code get_watched_txs(std::vector<watched_tx>& out, const node::query& query,
    const std::atomic_bool& cancel, const watched_account& account,
    const database::tx_links& links) NOEXCEPT
{
    out.clear();
    out.reserve(links.size());
    const auto watched = [&](const hash_digest& key) NOEXCEPT
    {
        return std::ranges::any_of(account.branches,
            [&](const watched_branch& branch) NOEXCEPT
            {
                return branch.keys.contains(key);
            });
    };

    for (const auto& link: links)
    {
        if (cancel)
            return database::error::query_canceled;

        auto& tx = out.emplace_back();
        tx.link = link;
        for (const auto& output: query.to_outputs(link))
        {
            const auto script = query.get_output_script(output);
            if (!script)
                return database::error::integrity;

            const auto key = script->hash();
            if (!watched(key))
                continue;

            const auto outpoint = query.get_outpoint(output);
            tx.outputs.emplace_back(outpoint.point().index(),
                outpoint.value(), *script, key);
        }

        // A coinbase has no prevout script.
        for (const auto& prevout: query.to_prevouts(link))
        {
            const auto script = query.get_output_script(prevout);
            if (!script)
                continue;

            const auto key = script->hash();
            if (!watched(key))
                continue;

            const auto outpoint = query.get_outpoint(prevout);
            tx.inputs.emplace_back(outpoint.point(), outpoint.value(), key);
        }

        if (!set_confirmation(tx, query))
            return database::error::integrity;
    }

    return error::success;
}

code get_watched_conflicts(std::vector<watched_conflict>& out,
    const node::query& query, const std::atomic_bool& cancel,
    const database::pool_components& components) NOEXCEPT
{
    out.clear();
    out.reserve(components.size());
    for (const auto& component: components)
    {
        auto& conflict = out.emplace_back();
        conflict.complete = component.complete;
        conflict.exact = component.exact;
        const auto to_hashes = [&](hashes& target,
            const database::tx_links& links) NOEXCEPT
        {
            target.reserve(links.size());
            for (const auto& link: links)
                target.push_back(query.get_tx_key(link));
        };

        to_hashes(conflict.pessimistic, component.pessimistic);
        to_hashes(conflict.optimistic, component.optimistic);
        to_hashes(conflict.expected, component.expected);
        for (const database::tx_link link: component.txs)
        {
            if (cancel)
                return database::error::query_canceled;

            auto& tx = conflict.txs.emplace_back();
            tx.hash = query.get_tx_key(link);
            for (const auto& prevout: query.to_prevouts(link))
                tx.spends.push_back(query.get_outpoint(prevout));
        }
    }

    return error::success;
}

database::pool_receipts get_watched_receipts(
    const std::vector<watched_tx>& txs,
    const database::pool_states& states) NOEXCEPT
{
    const auto pending = [&](const watched_tx& tx) NOEXCEPT
    {
        if (tx.height.has_value())
            return false;

        const auto found = states.find(tx.link.value);
        return found != states.end() &&
            found->second.state == database::tx_state::confirmable;
    };

    using point = std::pair<hash_digest, uint32_t>;
    std::map<point, database::pool_receipt> spent{};
    for (const auto& tx: txs)
    {
        if (!pending(tx))
            continue;

        for (const auto& input: tx.inputs)
        {
            const point key{ input.prevout.hash(), input.prevout.index() };
            auto& receipt = spent[key];
            receipt.tx = database::tx_link::terminal;
            receipt.value = input.value;
            receipt.spenders.push_back(tx.link);
        }
    }

    database::pool_receipts out{};
    for (const auto& tx: txs)
    {
        if (!pending(tx))
            continue;

        for (const auto& output: tx.outputs)
        {
            database::pool_receipt receipt{ tx.link.value, output.value, {} };
            const auto found = spent.find({ tx.hash, output.index });
            if (found != spent.end())
            {
                receipt.spenders = std::move(found->second.spenders);
                spent.erase(found);
            }

            out.push_back(std::move(receipt));
        }
    }

    for (auto& receipt: spent)
        out.push_back(std::move(receipt.second));

    return out;
}

code get_watched_spends(watched_spends& out, const node::query& query,
    const std::atomic_bool& cancel, const std::vector<watched_tx>& txs,
    const database::pool_states& states) NOEXCEPT
{
    out.clear();
    std::unordered_set<database::tx_link::integer> spenders{};
    for (const auto& tx: txs)
    {
        if (cancel)
            return database::error::query_canceled;

        if (tx.height.has_value())
            continue;

        const auto found = states.find(tx.link.value);
        if (found == states.end() ||
            found->second.state != database::tx_state::confirmable)
            continue;

        database::tx_links ancestors{};
        if (!query.pool.get_confirmable_ancestors(ancestors, tx.link, true))
            return database::error::integrity;

        spenders.insert(tx.link.value);
        spenders.insert(ancestors.cbegin(), ancestors.cend());
    }

    for (const auto spender: spenders)
    {
        const database::tx_link link{ spender };
        for (const auto output: query.to_prevouts(link))
            if (output != database::output_link::terminal)
                out.insert(output);
    }

    return error::success;
}

uint64_t get_confirmed_balance(const std::vector<watched_tx>& txs) NOEXCEPT
{
    std::set<std::pair<hash_digest, uint32_t>> spent{};
    for (const auto& tx: txs)
        if (tx.height.has_value())
            for (const auto& input: tx.inputs)
                spent.emplace(input.prevout.hash(), input.prevout.index());

    uint64_t balance{};
    for (const auto& tx: txs)
        if (tx.height.has_value())
            for (const auto& output: tx.outputs)
                if (!spent.contains({ tx.hash, output.index }))
                    balance = ceilinged_add(balance, output.value);

    return balance;
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
