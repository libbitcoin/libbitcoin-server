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
        const auto scripts = branch.descriptor.scripts(index);
        if (scripts.empty())
            return error::invalid_argument;

        for (const auto& script: scripts)
        {
            auto hit = false;
            const auto key = script.hash();
            if (const auto ec = is_used(hit, query, cancel, key, limit))
                return ec;

            branch.keys.emplace(key, index);
            if (hit)
            {
                branch.next = add1(index);
                branch.used.emplace_back(index, script, key);
            }
        }
    }

    return error::success;
}

// get_watched_links, get_watched_tx
// ----------------------------------------------------------------------------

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
bool get_watched_tx(watched_tx& out, const node::query& query,
    const database::tx_link& link, const watched_account& account) NOEXCEPT
{
    std::unordered_set<hash_digest> keys{};
    for (const auto& branch: account.branches)
        for (const auto& script: branch.used)
            keys.insert(script.key);

    const auto tx = query.get_transaction(link, false);
    if (!tx)
        return false;

    out = {};
    out.link = link;
    out.hash = tx->hash(false);
    out.coinbase = tx->is_coinbase();

    size_t height{};
    if (query.get_tx_height(height, link))
    {
        out.height = height;
        if (!query.get_tx_position(out.position, link) ||
            !query.get_timestamp(out.time, query.to_confirmed(height)))
            return false;
    }

    uint32_t index{};
    for (const auto& output: *tx->outputs_ptr())
    {
        const auto& script = output->script();
        const auto key = script.hash();
        if (keys.contains(key))
            out.outputs.emplace_back(index, output->value(), script, key);

        ++index;
    }

    if (out.coinbase)
        return true;

    for (const auto& input: *tx->inputs_ptr())
    {
        const auto& point = input->point();
        const auto prevout = query.get_output(query.to_tx(point.hash()),
            point.index());
        if (!prevout)
            continue;

        const auto key = prevout->script().hash();
        if (keys.contains(key))
            out.inputs.emplace_back(point, prevout->value(), key);
    }

    return true;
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
