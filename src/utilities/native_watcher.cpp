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

// Minimum elements per parallel task for single-read transforms.
constexpr size_t parallel_floor = 32;

// scan_branch
// ----------------------------------------------------------------------------

// A key of a scanned index, used if its walk finds an output, its walk kept
// unless limited.
struct key_probe
{
    hash_digest key{};
    bool used{};
    bool walked{};
    watched_walk walk{};
};

struct index_probe
{
    code ec{};
    std::vector<key_probe> keys{};
};

// A collision may exhaust the limit, so a limited key is taken as used.
static code probe_key(key_probe& out, const node::query& query,
    const std::atomic_bool& cancel, size_t limit) NOEXCEPT
{
    database::outs_link cursor{};
    const auto ec = query.to_address_outputs(cancel, cursor,
        out.walk.outputs, out.walk.parents, out.key, limit);

    if (ec == database::error::depth_limited)
    {
        out.used = true;
        out.walk = {};
        return error::success;
    }

    out.used = !out.walk.outputs.empty();
    out.walked = !ec;
    return ec;
}

static index_probe probe_index(const watched_branch& branch, uint32_t index,
    const node::query& query, const std::atomic_bool& cancel,
    size_t limit) NOEXCEPT
{
    index_probe out{};
    const auto keys = branch.descriptor.keys(index);
    if (keys.empty())
    {
        out.ec = error::invalid_argument;
        return out;
    }

    out.keys.reserve(keys.size());
    for (const auto& key: keys)
    {
        auto& probe = out.keys.emplace_back();
        probe.key = key;
        if ((out.ec = probe_key(probe, query, cancel, limit)))
            return out;
    }

    return out;
}

code scan_branch(watched_branch& branch, const node::query& query,
    const std::atomic_bool& cancel, size_t limit, uint32_t gap,
    bool turbo) NOEXCEPT
{
    watched_walks walks{};
    return scan_branch(walks, branch, query, cancel, limit, gap, turbo);
}

code scan_branch(watched_walks& walks, watched_branch& branch,
    const node::query& query, const std::atomic_bool& cancel, size_t limit,
    uint32_t gap, bool turbo) NOEXCEPT
{
    const auto ranged = branch.descriptor.ranged();
    const auto window = [&]() NOEXCEPT
    {
        const auto end = ceilinged_add(branch.next, gap);
        return ranged ? std::min(end, hd_first_hardened_key) : 1u;
    };

    const auto policy = poolstl::execution::par_if(turbo);
    while (branch.end < window())
    {
        std::vector<uint32_t> indexes(window() - branch.end);
        std::iota(indexes.begin(), indexes.end(), branch.end);

        std::vector<index_probe> probes(indexes.size());
        std::transform(policy, indexes.cbegin(), indexes.cend(),
            probes.begin(), [&](uint32_t index) NOEXCEPT
            {
                return probe_index(branch, index, query, cancel, limit);
            });

        for (size_t position{}; position < probes.size(); ++position)
        {
            auto& probe = probes.at(position);
            if (probe.ec)
                return probe.ec;

            const auto index = indexes.at(position);
            for (auto& key: probe.keys)
            {
                branch.keys.emplace(key.key, index);
                if (!key.used)
                    continue;

                branch.next = add1(index);
                branch.used.emplace_back(index, key.key);
                if (key.walked)
                    walks.emplace(key.key, std::move(key.walk));
            }
        }

        branch.end = add1(indexes.back());
    }

    return error::success;
}

// get_watched_links, get_watched_txs
// ----------------------------------------------------------------------------

// The outputs of the used scripts of an account, the parent tx of each and
// the position of its script key. A script has one key, so outputs of
// distinct keys are distinct.
struct found_outputs
{
    database::output_links outputs{};
    database::tx_links parents{};
    std::vector<uint32_t> keys{};
    std::vector<const hash_digest*> distinct{};
};

static code find_outputs(found_outputs& out, const node::query& query,
    const std::atomic_bool& cancel, const watched_account& account,
    const watched_walks& walks, size_t limit) NOEXCEPT
{
    out = {};
    std::unordered_set<hash_digest> unique{};
    std::vector<watched_walk> walked{};
    std::vector<const watched_walk*> taken{};
    for (const auto& branch: account.branches)
    {
        for (const auto& script: branch.used)
        {
            if (!unique.insert(script.key).second)
                continue;

            if (const auto cached = walks.find(script.key);
                cached != walks.end())
            {
                taken.push_back(&cached->second);
            }
            else
            {
                auto& walk = walked.emplace_back();
                database::outs_link cursor{};
                if (const auto ec = query.to_address_outputs(cancel, cursor,
                    walk.outputs, walk.parents, script.key, limit))
                    return ec;

                taken.push_back(nullptr);
            }

            out.distinct.push_back(&script.key);
        }
    }

    size_t next{};
    for (auto& walk: taken)
        if (walk == nullptr)
            walk = &walked.at(next++);

    size_t total{};
    for (const auto walk: taken)
        total += walk->outputs.size();

    out.outputs.reserve(total);
    out.parents.reserve(total);
    out.keys.reserve(total);
    for (uint32_t key{}; key < taken.size(); ++key)
    {
        const auto& walk = *taken.at(key);
        out.outputs.insert(out.outputs.end(), walk.outputs.begin(),
            walk.outputs.end());
        out.parents.insert(out.parents.end(), walk.parents.begin(),
            walk.parents.end());
        out.keys.insert(out.keys.end(), walk.outputs.size(), key);
    }

    return error::success;
}

// The txs that spend an output, in spender order.
static bool to_spending_txs(database::tx_links& out, const node::query& query,
    const chain::point& point) NOEXCEPT
{
    const auto spenders = query.to_spenders(point);
    out.reserve(spenders.size());
    for (const auto& spender: spenders)
    {
        const auto tx = query.to_input_tx(spender);
        if (tx.is_terminal())
            return false;

        out.push_back(tx);
    }

    return true;
}

static bool set_confirmation(watched_tx& tx, const node::query& query) NOEXCEPT
{
    database::tx_link strong{};
    tx.coinbase = query.is_coinbase(tx.link);
    const auto block = query.find_strong(strong, tx.link);
    if (block.is_terminal())
        return true;

    size_t height{};
    if (!query.get_height(height, block) ||
        !query.get_tx_position(tx.position, strong, block) ||
        !query.get_timestamp(tx.time, block))
        return false;

    tx.height = height;
    return true;
}

code get_watched_links(database::tx_links& out, const node::query& query,
    const std::atomic_bool& cancel, const watched_account& account,
    size_t limit, bool turbo) NOEXCEPT
{
    return get_watched_links(out, query, cancel, account, {}, limit, turbo);
}

code get_watched_links(database::tx_links& out, const node::query& query,
    const std::atomic_bool& cancel, const watched_account& account,
    const watched_walks& walks, size_t limit, bool turbo) NOEXCEPT
{
    out.clear();
    found_outputs found{};
    if (const auto ec = find_outputs(found, query, cancel, account, walks,
        limit))
        return ec;

    database::tx_links touched{};
    if (const auto ec = query.to_touched_txs(cancel, touched, found.outputs,
        found.parents, turbo))
        return ec;

    std::unordered_set<database::tx_link::integer> unique{};
    unique.reserve(touched.size());
    out.reserve(touched.size());
    for (const auto& link: touched)
        if (unique.insert(link).second)
            out.push_back(link);

    return error::success;
}

code get_watched_count(size_t& confirmed, database::tx_links& pending,
    const node::query& query, const std::atomic_bool& cancel,
    const watched_account& account, const watched_walks& walks, size_t limit,
    bool turbo) NOEXCEPT
{
    confirmed = zero;
    pending.clear();
    database::tx_links links{};
    if (const auto ec = get_watched_links(links, query, cancel, account, walks,
        limit, turbo))
        return ec;

    const auto policy = poolstl::execution::par_if(turbo, parallel_floor);
    std::vector<uint8_t> strong(links.size());
    std::transform(policy, links.cbegin(), links.cend(), strong.begin(),
        [&](const database::tx_link& link) NOEXCEPT
        {
            return cancel ? uint8_t{} :
                static_cast<uint8_t>(query.is_confirmed_tx(link));
        });

    if (cancel)
        return database::error::query_canceled;

    for (size_t index{}; index < links.size(); ++index)
    {
        if (is_zero(strong.at(index)))
            pending.push_back(links.at(index));
        else
            ++confirmed;
    }

    return error::success;
}

// An output of a used script, with its outpoint, whether its parent tx is
// taken and the spending txs taken.
struct resolved_output
{
    chain::outpoint outpoint{};
    database::tx_links spenders{};
    bool parent{};
};

code get_watched_txs(std::vector<watched_tx>& out, const node::query& query,
    const std::atomic_bool& cancel, const watched_account& account,
    size_t limit, bool turbo) NOEXCEPT
{
    return get_watched_txs(out, query, cancel, account, {}, limit, turbo);
}

// Unconfirmed only takes unconfirmed parents and spenders.
static code get_txs(std::vector<watched_tx>& out, const node::query& query,
    const std::atomic_bool& cancel, const watched_account& account,
    const watched_walks& walks, size_t limit, bool turbo,
    bool unconfirmed) NOEXCEPT
{
    out.clear();
    found_outputs found{};
    if (const auto ec = find_outputs(found, query, cancel, account, walks,
        limit))
        return ec;

    const auto policy = poolstl::execution::par_if(turbo, parallel_floor);
    std::atomic_bool fail{};
    const auto& outputs = found.outputs;
    std::vector<resolved_output> resolved(outputs.size());
    std::transform(policy, outputs.cbegin(), outputs.cend(),
        found.parents.cbegin(), resolved.begin(),
        [&](const database::output_link& output,
            const database::tx_link& parent) NOEXCEPT
        {
            resolved_output item{};
            if (cancel || fail)
                return item;

            item.outpoint = query.get_outpoint(output);
            if (!item.outpoint.point().is_valid() ||
                !to_spending_txs(item.spenders, query, item.outpoint.point()))
            {
                fail = true;
                return item;
            }

            item.parent = !unconfirmed || !query.is_confirmed_tx(parent);
            if (unconfirmed)
                std::erase_if(item.spenders,
                    [&](const database::tx_link& spender) NOEXCEPT
                    {
                        return query.is_confirmed_tx(spender);
                    });

            return item;
        });

    if (fail)
        return database::error::integrity;

    if (cancel)
        return database::error::query_canceled;

    size_t parents{}, spends{};
    for (const auto& item: resolved)
    {
        parents += item.parent ? one : zero;
        spends += item.spenders.size();
    }

    std::unordered_map<database::tx_link::integer, size_t> positions{};
    positions.reserve(parents + spends);
    out.reserve(parents + spends);
    const auto at = [&](database::tx_link::integer link) NOEXCEPT
        -> watched_tx&
    {
        const auto [it, added] = positions.try_emplace(link, out.size());
        if (added)
            out.emplace_back().link = link;

        return out.at(it->second);
    };

    for (size_t index{}; index < outputs.size(); ++index)
    {
        const auto& item = resolved.at(index);
        const auto& point = item.outpoint.point();
        const auto value = item.outpoint.value();
        const auto& key = *found.distinct.at(found.keys.at(index));
        if (item.parent)
        {
            auto& parent = at(found.parents.at(index));
            parent.hash = point.hash();
            parent.outputs.emplace_back(point.index(), value, key);
        }

        for (const auto& spender: item.spenders)
            at(spender).inputs.emplace_back(point, value, key);
    }

    resolved = {};
    std::for_each(policy, out.begin(), out.end(),
        [&](watched_tx& tx) NOEXCEPT
        {
            if (cancel || fail)
                return;

            if (tx.outputs.empty())
                tx.hash = query.get_tx_key(tx.link);

            if (!set_confirmation(tx, query))
                fail = true;

            std::ranges::sort(tx.outputs, {}, &watched_output::index);
        });

    if (fail)
        return database::error::integrity;

    if (cancel)
        return database::error::query_canceled;

    return error::success;
}

code get_watched_txs(std::vector<watched_tx>& out, const node::query& query,
    const std::atomic_bool& cancel, const watched_account& account,
    const watched_walks& walks, size_t limit, bool turbo) NOEXCEPT
{
    return get_txs(out, query, cancel, account, walks, limit, turbo, false);
}

code get_unconfirmed_txs(std::vector<watched_tx>& out,
    const node::query& query, const std::atomic_bool& cancel,
    const watched_account& account, const watched_walks& walks, size_t limit,
    bool turbo) NOEXCEPT
{
    return get_txs(out, query, cancel, account, walks, limit, turbo, true);
}

code get_watched_balance(uint64_t& out, const node::query& query,
    const std::atomic_bool& cancel, const watched_account& account,
    const watched_walks& walks, size_t limit, bool turbo) NOEXCEPT
{
    out = zero;
    std::unordered_set<hash_digest> unique{};
    for (const auto& branch: account.branches)
    {
        for (const auto& script: branch.used)
        {
            if (!unique.insert(script.key).second)
                continue;

            uint64_t value{};
            const auto walk = walks.find(script.key);
            const auto ec = walk == walks.end() ?
                query.get_confirmed_balance(cancel, value, script.key, limit,
                    turbo) :
                query.get_confirmed_balance(cancel, value,
                    walk->second.outputs, turbo);

            if (ec)
                return ec;

            out = ceilinged_add(out, value);
        }
    }

    return error::success;
}

code get_watched_txs(std::vector<watched_tx>& out, const node::query& query,
    const std::atomic_bool& cancel, const watched_account& account,
    const database::tx_links& links, bool turbo) NOEXCEPT
{
    const auto watched = [&](const hash_digest& key) NOEXCEPT
    {
        return std::ranges::any_of(account.branches,
            [&](const watched_branch& branch) NOEXCEPT
            {
                return branch.keys.contains(key);
            });
    };

    const auto policy = poolstl::execution::par_if(turbo, parallel_floor);
    std::atomic_bool fail{};
    out.clear();
    out.resize(links.size());
    std::transform(policy, links.cbegin(), links.cend(), out.begin(),
        [&](const database::tx_link& link) NOEXCEPT
        {
            watched_tx tx{};
            tx.link = link;
            if (cancel || fail)
                return tx;

            for (const auto& output: query.to_outputs(link))
            {
                const auto script = query.get_output_script(output);
                if (!script)
                {
                    fail = true;
                    return tx;
                }

                const auto key = script->hash();
                if (!watched(key))
                    continue;

                const auto outpoint = query.get_outpoint(output);
                tx.outputs.emplace_back(outpoint.point().index(),
                    outpoint.value(), key);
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
                tx.inputs.emplace_back(outpoint.point(), outpoint.value(),
                    key);
            }

            tx.hash = query.get_tx_key(link);
            if (!set_confirmation(tx, query))
                fail = true;

            return tx;
        });

    if (fail)
        return database::error::integrity;

    if (cancel)
        return database::error::query_canceled;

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

chain::script get_watched_script(const watched_branch& branch,
    const hash_digest& key) NOEXCEPT
{
    const auto index = branch.keys.find(key);
    if (index == branch.keys.end())
        return {};

    for (const auto& script: branch.descriptor.scripts(index->second))
        if (script.hash() == key)
            return script;

    return {};
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
