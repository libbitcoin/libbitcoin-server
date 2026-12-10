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

// Outputs paying the receiver or its change label are indexed in the order
// found [bip352].
static code scan_silent(watched_walks& walks, watched_branch& branch,
    const node::query& query, const std::atomic_bool& cancel, size_t limit,
    const ec_secret& scan, const ec_compressed& spend) NOEXCEPT
{
    constexpr uint32_t change_label{};
    if (!query.silent_enabled())
        return error::not_implemented;

    const silent_payment scanner{ scan, spend, { change_label } };
    if (!scanner)
        return error::invalid_argument;

    const auto start = branch.descriptor.silent_height();
    if (!branch.cursor.has_value())
        branch.cursor = query.get_silent_floor(start, false);

    const auto first = branch.cursor.value();
    const auto last = query.get_silent_frontier(first);
    database::silent_matches matches{};
    database::tx_links unconfirmed{};
    if (!query.get_silent_matches(matches, unconfirmed, cancel,
        scanner.keys(), first, last, start, max_size_t, false))
        return database::error::query_canceled;

    branch.cursor = last;
    for (const auto& [height, hash, summary]: matches)
    {
        const auto tx = query.get_transaction(query.to_tx(hash), false);
        if (!tx)
            return database::error::integrity;

        silent_payment::scan_outputs outputs{};
        silent_payment::scan_matches found{};
        if (!silent_payment::get_outputs(outputs, *tx) ||
            !scanner.scan(found, summary, outputs))
            continue;

        for (const auto& match: found)
        {
            const auto& script = tx->outputs_ptr()->at(match.index)->script();
            const auto index = possible_narrow_cast<uint32_t>(
                branch.silent.size());

            key_probe probe{ script.hash() };
            if (!branch.keys.emplace(probe.key, index).second)
                continue;

            branch.silent.push_back(script);
            if (const auto ec = probe_key(probe, query, cancel, limit))
                return ec;

            branch.used.emplace_back(index, probe.key);
            if (probe.walked)
                walks.emplace(probe.key, std::move(probe.walk));
        }
    }

    branch.end = possible_narrow_cast<uint32_t>(branch.silent.size());
    branch.next = branch.end;
    return error::success;
}

code scan_branch(watched_walks& walks, watched_branch& branch,
    const node::query& query, const std::atomic_bool& cancel, size_t limit,
    uint32_t gap, bool turbo) NOEXCEPT
{
    ec_secret scan{};
    ec_compressed spend{};
    if (branch.descriptor.silent_keys(scan, spend))
        return scan_silent(walks, branch, query, cancel, limit, scan, spend);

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

code get_watched_txs(std::vector<watched_tx>& out, const node::query& query,
    const std::atomic_bool& cancel, const watched_account& account,
    size_t limit, bool turbo) NOEXCEPT
{
    return get_watched_txs(out, query, cancel, account, {}, limit, turbo);
}

// The found outputs of one parent tx, by their positions in the found outputs,
// with the hash of the parent, whether it is taken, and the index, value and
// spending txs taken of each output.
struct resolved_parent
{
    database::tx_link link{};
    hash_digest hash{};
    bool taken{};
    std::vector<size_t> positions{};
    std::vector<uint32_t> indexes{};
    std::vector<uint64_t> values{};
    std::vector<database::tx_links> spenders{};
};

static bool resolve_parent(resolved_parent& out, const node::query& query,
    const found_outputs& found, bool unconfirmed) NOEXCEPT
{
    const auto count = out.positions.size();
    out.indexes.resize(count);
    out.values.resize(count);
    out.spenders.resize(count);
    out.hash = query.get_tx_key(out.link);
    out.taken = !unconfirmed || !query.is_confirmed_tx(out.link);

    std::unordered_map<database::output_link::integer, size_t> wanted{};
    wanted.reserve(count);
    for (size_t at{}; at < count; ++at)
        wanted.emplace(found.outputs.at(out.positions.at(at)), at);

    size_t matched{};
    const auto outputs = query.to_outputs(out.link);
    for (size_t index{}; index < outputs.size(); ++index)
    {
        const auto it = wanted.find(outputs.at(index));
        if (it == wanted.end())
            continue;

        const auto at = it->second;
        const auto point = possible_narrow_cast<uint32_t>(index);
        auto& spenders = out.spenders.at(at);
        if (!query.get_value(out.values.at(at), outputs.at(index)) ||
            !to_spending_txs(spenders, query, { out.hash, point }))
            return false;

        if (unconfirmed)
            std::erase_if(spenders,
                [&](const database::tx_link& spender) NOEXCEPT
                {
                    return query.is_confirmed_tx(spender);
                });

        out.indexes.at(at) = point;
        ++matched;
    }

    return matched == count;
}

// The block of each confirmed tx, then each block read once for the height,
// time and positions of its txs.
static bool set_confirmations(std::vector<watched_tx>& txs,
    const node::query& query, const std::atomic_bool& cancel,
    bool turbo) NOEXCEPT
{
    const auto policy = poolstl::execution::par_if(turbo, parallel_floor);
    std::atomic_bool fail{};
    std::vector<database::header_link> blocks(txs.size());
    std::vector<database::tx_link> strongs(txs.size());
    std::vector<size_t> indexes(txs.size());
    std::iota(indexes.begin(), indexes.end(), zero);
    std::for_each(policy, indexes.begin(), indexes.end(),
        [&](size_t index) NOEXCEPT
        {
            if (cancel)
                return;

            auto& tx = txs.at(index);
            if (tx.outputs.empty())
                tx.hash = query.get_tx_key(tx.link);

            tx.coinbase = query.is_coinbase(tx.link);
            blocks.at(index) = query.find_strong(strongs.at(index), tx.link);
            std::ranges::sort(tx.outputs, {}, &watched_output::index);
        });

    using block_txs = std::pair<const database::header_link::integer,
        std::vector<size_t>>;
    std::unordered_map<database::header_link::integer, std::vector<size_t>>
        grouped{};
    for (size_t index{}; index < txs.size(); ++index)
        if (const auto& block = blocks.at(index); !block.is_terminal())
            grouped[block.value].push_back(index);

    std::vector<block_txs*> groups{};
    groups.reserve(grouped.size());
    for (auto& group: grouped)
        groups.push_back(&group);

    std::for_each(policy, groups.begin(), groups.end(),
        [&](block_txs* group) NOEXCEPT
        {
            if (cancel || fail)
                return;

            size_t height{};
            uint32_t time{};
            const database::header_link block{ group->first };
            if (!query.get_height(height, block) ||
                !query.get_timestamp(time, block))
            {
                fail = true;
                return;
            }

            const auto& members = group->second;
            std::unordered_map<database::tx_link::integer, size_t> wanted{};
            wanted.reserve(members.size());
            for (const auto index: members)
                wanted.emplace(strongs.at(index).value, index);

            size_t matched{};
            const auto links = query.to_transactions(block);
            for (size_t position{}; position < links.size() &&
                matched < members.size(); ++position)
            {
                const auto it = wanted.find(links.at(position));
                if (it == wanted.end())
                    continue;

                auto& tx = txs.at(it->second);
                tx.height = height;
                tx.position = position;
                tx.time = time;
                ++matched;
            }

            if (matched != members.size())
                fail = true;
        });

    return !fail;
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

    // The parent of each found output, and its position in that parent.
    struct place
    {
        size_t parent{};
        size_t at{};
    };

    const auto count = found.outputs.size();
    std::vector<place> places(count);
    std::vector<resolved_parent> parents{};
    std::unordered_map<database::tx_link::integer, size_t> known{};
    for (size_t position{}; position < count; ++position)
    {
        const auto& link = found.parents.at(position);
        const auto [it, added] = known.try_emplace(link, parents.size());
        if (added)
            parents.emplace_back().link = link;

        auto& parent = parents.at(it->second);
        places.at(position) = { it->second, parent.positions.size() };
        parent.positions.push_back(position);
    }

    const auto policy = poolstl::execution::par_if(turbo, parallel_floor);
    std::atomic_bool fail{};
    std::for_each(policy, parents.begin(), parents.end(),
        [&](resolved_parent& parent) NOEXCEPT
        {
            if (cancel || fail)
                return;

            if (!resolve_parent(parent, query, found, unconfirmed))
                fail = true;
        });

    if (fail)
        return database::error::integrity;

    if (cancel)
        return database::error::query_canceled;

    size_t taken{}, spends{};
    for (const auto& parent: parents)
    {
        taken += parent.taken ? parent.positions.size() : zero;
        for (const auto& spenders: parent.spenders)
            spends += spenders.size();
    }

    std::unordered_map<database::tx_link::integer, size_t> positions{};
    positions.reserve(taken + spends);
    out.reserve(taken + spends);
    const auto at = [&](database::tx_link::integer link) NOEXCEPT
        -> watched_tx&
    {
        const auto [it, added] = positions.try_emplace(link, out.size());
        if (added)
            out.emplace_back().link = link;

        return out.at(it->second);
    };

    for (size_t position{}; position < count; ++position)
    {
        const auto& [index, member] = places.at(position);
        const auto& parent = parents.at(index);
        const chain::point point{ parent.hash, parent.indexes.at(member) };
        const auto value = parent.values.at(member);
        const auto& key = *found.distinct.at(found.keys.at(position));
        if (parent.taken)
        {
            auto& tx = at(parent.link.value);
            tx.hash = parent.hash;
            tx.outputs.emplace_back(point.index(), value, key);
        }

        for (const auto& spender: parent.spenders.at(member))
            at(spender).inputs.emplace_back(point, value, key);
    }

    parents = {};
    if (!set_confirmations(out, query, cancel, turbo))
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

    if (index->second < branch.silent.size())
        return branch.silent.at(index->second);

    for (const auto& script: branch.descriptor.scripts(index->second))
        if (script.hash() == key)
            return script;

    return {};
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
