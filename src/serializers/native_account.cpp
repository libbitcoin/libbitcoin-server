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
#include <bitcoin/server/serializers/native_account.hpp>

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/utilities/address.hpp>

namespace libbitcoin {
namespace server {

using namespace system;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

json::value account_json(const std::string& descriptor, size_t height,
    const watched_account& account, const std::vector<watched_tx>& txs,
    const std::vector<watched_conflict>& conflicts, uint8_t p2kh,
    uint8_t p2sh, const std::string& witness) NOEXCEPT
{
    const auto address = [&](const chain::scripts& scripts) NOEXCEPT
    {
        const auto text = scripts.empty() ? std::string{} :
            to_address(scripts.front(), p2kh, p2sh, witness);

        return text.empty() ? json::value{} : json::value(text);
    };

    json::array branches{};
    for (const auto& branch: account.branches)
    {
        branches.push_back(json::object
        {
            { "descriptor", branch.descriptor.encoded() },
            { "next_index", branch.next },
            { "next_address", address(branch.descriptor.scripts(branch.next)) },
            { "used", branch.used.size() }
        });
    }

    json::array transactions{};
    transactions.reserve(txs.size());
    for (const auto& tx: txs)
    {
        json::array outputs{};
        outputs.reserve(tx.outputs.size());
        for (const auto& output: tx.outputs)
        {
            outputs.push_back(json::object
            {
                { "index", output.index },
                { "value", output.value },
                { "address", encode_hash(output.key) }
            });
        }

        json::array inputs{};
        inputs.reserve(tx.inputs.size());
        for (const auto& input: tx.inputs)
        {
            inputs.push_back(json::object
            {
                { "hash", encode_hash(input.prevout.hash()) },
                { "index", input.prevout.index() },
                { "value", input.value },
                { "address", encode_hash(input.key) }
            });
        }

        const auto tx_height = tx.height.has_value() ?
            json::value(tx.height.value()) : json::value{};

        transactions.push_back(json::object
        {
            { "hash", encode_hash(tx.hash) },
            { "height", tx_height },
            { "position", tx.position },
            { "time", tx.time },
            { "coinbase", tx.coinbase },
            { "outputs", std::move(outputs) },
            { "inputs", std::move(inputs) }
        });
    }

    json::array components{};
    for (const auto& conflict: conflicts)
    {
        json::array members{};
        for (const auto& tx: conflict.txs)
        {
            json::array spends{};
            for (const auto& spend: tx.spends)
            {
                spends.push_back(json::object
                {
                    { "hash", encode_hash(spend.point().hash()) },
                    { "index", spend.point().index() },
                    { "value", spend.value() }
                });
            }

            members.push_back(json::object
            {
                { "hash", encode_hash(tx.hash) },
                { "inputs", std::move(spends) }
            });
        }

        const auto to_array = [](const hashes& values) NOEXCEPT
        {
            json::array out{};
            for (const auto& hash: values)
                out.push_back(json::value(encode_hash(hash)));

            return out;
        };

        components.push_back(json::object
        {
            { "complete", conflict.complete },
            { "exact", conflict.exact },
            { "pessimistic", to_array(conflict.pessimistic) },
            { "optimistic", to_array(conflict.optimistic) },
            { "expected", to_array(conflict.expected) },
            { "txs", std::move(members) }
        });
    }

    return json::object
    {
        { "descriptor", descriptor },
        { "height", height },
        { "branches", std::move(branches) },
        { "txs", std::move(transactions) },
        { "conflicts", std::move(components) }
    };
}

static std::string to_reason(database::tx_state state) NOEXCEPT
{
    switch (state)
    {
        case database::tx_state::confirmed:
            return "confirmed";
        case database::tx_state::confirmable:
            return "confirmable";
        case database::tx_state::unconfirmable:
            return "unconfirmable";
        case database::tx_state::unknown:
        default:
            return "unknown";
    }
}

static json::value height_json(const std::optional<size_t>& height) NOEXCEPT
{
    return height.has_value() ? json::value(height.value()) : json::value{};
}

json::value output_json(const chain::point& point,
    const output_snapshot& output) NOEXCEPT
{
    json::array spenders{};
    for (const auto& spender: output.spenders)
    {
        spenders.push_back(json::object
        {
            { "hash", encode_hash(spender.point.hash()) },
            { "index", spender.point.index() },
            { "height", height_json(spender.height) }
        });
    }

    return json::object
    {
        { "hash", encode_hash(point.hash()) },
        { "index", point.index() },
        { "height", height_json(output.height) },
        { "spenders", std::move(spenders) }
    };
}

json::value output_json(const chain::point& point,
    database::tx_state state) NOEXCEPT
{
    return json::object
    {
        { "hash", encode_hash(point.hash()) },
        { "index", point.index() },
        { "removed", to_reason(state) }
    };
}

json::value outpoints_json(const database::outpoints& set,
    const address_heights& heights) NOEXCEPT
{
    json::array outpoints{};
    for (size_t index{}; index < set.size(); ++index)
    {
        auto outpoint = value_from(set.at(index));
        outpoint.as_object()["height"] = height_json(heights.at(index));
        outpoints.push_back(std::move(outpoint));
    }

    return outpoints;
}

json::value address_json(const hash_digest& key,
    const database::outpoints& added, const address_heights& heights,
    const std::vector<address_removal>& removed) NOEXCEPT
{
    json::array removals{};
    for (const auto& [outpoint, state]: removed)
    {
        auto removal = value_from(outpoint);
        removal.as_object()["reason"] = to_reason(state);
        removals.push_back(std::move(removal));
    }

    return json::object
    {
        { "address", encode_hash(key) },
        { "outpoints", outpoints_json(added, heights) },
        { "removed", std::move(removals) }
    };
}

json::value account_json(const std::string& descriptor, size_t height,
    const watched_account& account, const std::vector<watched_tx>& txs,
    const std::vector<watched_conflict>& conflicts,
    const std::vector<watched_removal>& removed, uint8_t p2kh, uint8_t p2sh,
    const std::string& witness) NOEXCEPT
{
    json::array removals{};
    for (const auto& removal: removed)
    {
        removals.push_back(json::object
        {
            { "hash", encode_hash(removal.hash) },
            { "reason", to_reason(removal.state) }
        });
    }

    auto model = account_json(descriptor, height, account, txs, conflicts,
        p2kh, p2sh, witness);

    model.as_object()["removed"] = std::move(removals);
    return model;
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
