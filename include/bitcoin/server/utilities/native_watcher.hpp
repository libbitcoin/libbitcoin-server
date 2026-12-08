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
#ifndef LIBBITCOIN_SERVER_UTILITIES_NATIVE_WATCHER_HPP
#define LIBBITCOIN_SERVER_UTILITIES_NATIVE_WATCHER_HPP

#include <atomic>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

/// A script of a watched descriptor, by its address index key.
struct watched_script
{
    uint32_t index{};
    system::hash_digest key{};
};

using watched_scripts = std::vector<watched_script>;

/// A watched descriptor, its used scripts, the index following them, the
/// index following those scanned and the index of each scanned key.
struct watched_branch
{
    system::wallet::descriptor descriptor{};
    watched_scripts used{};
    uint32_t next{};
    uint32_t end{};
    std::unordered_map<system::hash_digest, uint32_t> keys{};
};

using watched_branches = std::vector<watched_branch>;

/// The scanned branches of an account.
struct watched_account
{
    watched_branches branches{};
};

/// Consecutive unused scripts that end a scan.
constexpr uint32_t watch_gap = 20;


/// Scan a branch from its end through a gap of unused scripts past its next.
BCS_API code scan_branch(watched_branch& branch, const node::query& query,
    const std::atomic_bool& cancel, size_t limit,
    uint32_t gap=watch_gap) NOEXCEPT;


/// A tx output paying a watched script.
struct watched_output
{
    uint32_t index{};
    uint64_t value{};
    system::chain::script script{};
    system::hash_digest key{};
};

/// A tx input spending an output of a watched script.
struct watched_input
{
    system::chain::point prevout{};
    uint64_t value{};
    system::hash_digest key{};
};

/// A tx funding or spending watched scripts, with its confirmation if any.
struct watched_tx
{
    database::tx_link link{};
    system::hash_digest hash{};
    std::optional<size_t> height{};
    size_t position{};
    uint32_t time{};
    bool coinbase{};
    std::vector<watched_output> outputs{};
    std::vector<watched_input> inputs{};
};

/// Each distinct tx that funds or spends a used script of an account.
BCS_API code get_watched_links(database::tx_links& out,
    const node::query& query, const std::atomic_bool& cancel,
    const watched_account& account, size_t limit) NOEXCEPT;

/// Each distinct tx that funds or spends a used script of an account, with
/// its outputs and inputs of those scripts.
BCS_API code get_watched_txs(std::vector<watched_tx>& out,
    const node::query& query, const std::atomic_bool& cancel,
    const watched_account& account, size_t limit) NOEXCEPT;

/// Each given tx, with its outputs and inputs of the scanned scripts of an
/// account.
BCS_API code get_watched_txs(std::vector<watched_tx>& out,
    const node::query& query, const std::atomic_bool& cancel,
    const watched_account& account, const database::tx_links& links) NOEXCEPT;

/// A tx dropped from an account, with the state that drops it.
struct watched_removal
{
    system::hash_digest hash{};
    database::tx_state state{};
};

/// An outpoint left out of an address resource, with the state of its tx.
using address_removal = std::pair<system::chain::outpoint, database::tx_state>;

/// Confirmed heights of address outpoints, by position, none if pooled.
using address_heights = std::vector<std::optional<size_t>>;

/// An output and each of its spenders, with the confirmed height of each tx,
/// none if pooled.
struct output_snapshot
{
    struct spender
    {
        system::chain::point point{};
        database::tx_link::integer tx{};
        std::optional<size_t> height{};
    };

    database::tx_link::integer tx{};
    std::optional<size_t> height{};
    std::vector<spender> spenders{};
};

/// Outputs, any of which spent by another tx may conflict an account.
using watched_spends = std::unordered_set<database::output_link::integer>;

/// A pooled tx of a conflict component, with the outputs it spends.
struct conflict_tx
{
    system::hash_digest hash{};
    std::vector<system::chain::outpoint> spends{};
};

/// The pooled txs of a conflict component, complete if within its limit,
/// with the members of its outcomes of least and greatest value to receipts,
/// exact if every outcome is weighed, and of the outcome chosen by template.
struct watched_conflict
{
    std::vector<conflict_tx> txs{};
    bool complete{};
    bool exact{};
    system::hashes pessimistic{};
    system::hashes optimistic{};
    system::hashes expected{};
};

/// Each component with its txs and the outputs each spends.
BCS_API code get_watched_conflicts(std::vector<watched_conflict>& out,
    const node::query& query, const std::atomic_bool& cancel,
    const database::pool_components& components) NOEXCEPT;

/// Receipts of the confirmable pending txs: their outputs and the outputs
/// they spend, each with its pending spenders.
BCS_API database::pool_receipts get_watched_receipts(
    const std::vector<watched_tx>& txs,
    const database::pool_states& states) NOEXCEPT;

/// Outputs spent by the confirmable pending txs and their confirmable
/// ancestors.
BCS_API code get_watched_spends(watched_spends& out,
    const node::query& query, const std::atomic_bool& cancel,
    const std::vector<watched_tx>& txs,
    const database::pool_states& states) NOEXCEPT;

/// The value of confirmed outputs not spent by a confirmed tx.
BCS_API uint64_t get_confirmed_balance(
    const std::vector<watched_tx>& txs) NOEXCEPT;

} // namespace server
} // namespace libbitcoin

#endif
