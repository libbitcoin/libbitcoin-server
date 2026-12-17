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
#ifndef LIBBITCOIN_SERVER_SERIALIZERS_BITCOIND_JSON_HPP
#define LIBBITCOIN_SERVER_SERIALIZERS_BITCOIND_JSON_HPP

#include <unordered_set>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

/// The bitcoind error message for a transaction of a pruned block.
constexpr auto tx_pruned = "Transaction not available (pruned data)";

/// Clamped ratio of validated blocks to chain height.
BCS_API double progress(size_t blocks, size_t headers) NOEXCEPT;

/// Satoshis as bitcoin, written with eight decimal places as bitcoind does.
BCS_API system::json::value to_btc(uint64_t satoshis) NOEXCEPT;

/// A getchainstates entry for candidate or confirmed at the link (top).
BCS_API network::rpc::object_t chain_states_entry(const node::query& query,
    const database::header_link& link, double progress,
    bool validated) NOEXCEPT;

/// Block confirmation context (height, confirmations, siblings).
BCS_API void inject_block_context(system::json::object& out,
    const node::query& query, const system::settings& settings,
    const database::header_link& link,
    const system::chain::header& header) NOEXCEPT;

/// Transaction confirmation context (blockhash, confirmations, time).
BCS_API void inject_tx_context(system::json::object& out,
    const node::query& query, const database::tx_link& link) NOEXCEPT;

/// Per-input prevout context (requires populate_with_metadata).
BCS_API void inject_tx_prevouts(system::json::object& out,
    const node::query& query, const system::chain::transaction& tx,
    uint8_t p2kh, uint8_t p2sh, const std::string& witness,
    uint32_t flags) NOEXCEPT;

/// The network context (desc, address) of a scriptPubKey object.
BCS_API void inject_script_context(system::json::object& out,
    const system::chain::script& script, uint8_t p2kh, uint8_t p2sh,
    const std::string& witness) NOEXCEPT;

/// The network context of each vout scriptPubKey object.
BCS_API void inject_tx_scripts(system::json::object& out,
    const system::chain::transaction& tx, uint8_t p2kh, uint8_t p2sh,
    const std::string& witness) NOEXCEPT;

/// The bitcoind scriptPubKey object (asm, hex, type, desc, address).
BCS_API system::json::value to_script_public_key(
    const system::chain::script& script, uint8_t p2kh, uint8_t p2sh,
    const std::string& witness, uint32_t flags) NOEXCEPT;

/// Append block's receive/spend activity on watched scripts (hex encoded),
/// from outputs and points, so pruned is allowed (getdescriptoractivity).
/// False if store is inconsistent, caller sends error.
BCS_API bool inject_activity(network::rpc::array_t& out,
    const node::query& query, const database::header_link& link,
    const std::unordered_set<std::string>& watch, uint8_t p2kh,
    uint8_t p2sh, const std::string& witness, uint32_t flags) NOEXCEPT;

/// As above for one tx, with its block location (empty if unconfirmed),
/// requires populate_without_metadata.
BCS_API void inject_activity(network::rpc::array_t& out,
    const system::chain::transaction& tx,
    const network::rpc::object_t& location,
    const std::unordered_set<std::string>& watch, uint8_t p2kh,
    uint8_t p2sh, const std::string& witness, uint32_t flags) NOEXCEPT;

/// Tx links of a submitted package, empty if the package failed.
BCS_API database::tx_links package_links(const node::query& query,
    const code& ec, const system::chain::transaction_cptrs& txs) NOEXCEPT;

/// submitpackage result of a submitted package, with failing tx at index. False
/// if store is inconsistent, caller sends error.
BCS_API bool package_result(system::json::object& out,
    const node::query& query, const code& ec, size_t index,
    const system::chain::transaction_cptrs& txs,
    const database::pool_states& states) NOEXCEPT;

/// The getmempoolentry result of a pool entry.
BCS_API bool mempool_entry(system::json::object& out,
    const node::query& query, const database::pool_entry& entry) NOEXCEPT;

/// The txids of the txs.
BCS_API bool mempool_txs(system::json::value& out, const node::query& query,
    const database::tx_links& links) NOEXCEPT;

/// The entries keyed by txid.
BCS_API bool mempool_txs(system::json::value& out, const node::query& query,
    const database::pool_entries& entries) NOEXCEPT;

/// The getrawmempool result of the txs, with a constant mempool sequence.
BCS_API bool raw_mempool(system::json::value& out, const node::query& query,
    const database::tx_links& links, bool sequence) NOEXCEPT;

/// getmempoolinfo result of fee rates, with usage and maximum as store sizes.
BCS_API bool mempool_info(system::json::object& out,
    const node::query& query, const database::fee_rates& rates,
    const std::filesystem::path& store, uint64_t minimum, uint64_t relay,
    uint64_t increment) NOEXCEPT;

/// The bitcoind chain name of the genesis network.
BCS_API std::string chain_name(const system::settings& settings) NOEXCEPT;

/// The bitcoind pruneheight (first unpruned) of a pruned height, zero if none.
BCS_API size_t prune_height(size_t pruned_height) NOEXCEPT;

/// getblockchaininfo result, including bip9_softforks (required by lnd).
/// False if store is inconsistent, caller sends error.
BCS_API bool chain_info(network::rpc::object_t& out,
    const node::query& query, const system::settings& settings,
    bool pruned, size_t pruned_height, bool current) NOEXCEPT;

} // namespace server
} // namespace libbitcoin

#endif
