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
#ifndef LIBBITCOIN_SERVER_SERIALIZERS_NATIVE_ACCOUNT_HPP
#define LIBBITCOIN_SERVER_SERIALIZERS_NATIVE_ACCOUNT_HPP

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/utilities/native_watcher.hpp>

namespace libbitcoin {
namespace server {

/// Outpoints of an address, each with its confirmed height.
BCS_API system::json::value outpoints_json(const database::outpoints& set,
    const address_heights& heights) NOEXCEPT;

/// The output resource of a point, its height and spenders.
BCS_API system::json::value output_json(const system::chain::point& point,
    const output_snapshot& output) NOEXCEPT;

/// The output resource of a point removed, with the state of its tx.
BCS_API system::json::value output_json(const system::chain::point& point,
    database::tx_state state) NOEXCEPT;

/// The address resource of a script hash, its added and removed outpoints.
BCS_API system::json::value address_json(const system::hash_digest& key,
    const database::outpoints& added, const address_heights& heights,
    const std::vector<address_removal>& removed) NOEXCEPT;

/// The account resource of a descriptor, its branches, watched txs and the
/// conflict components of its unconfirmed txs.
BCS_API system::json::value account_json(const std::string& descriptor,
    size_t height, const watched_account& account,
    const std::vector<watched_tx>& txs,
    const std::vector<watched_conflict>& conflicts, uint8_t p2kh,
    uint8_t p2sh, const std::string& witness) NOEXCEPT;

/// The account resource of account_json, serialized with each key and each
/// input's in-set prevout tx by index.
BCS_API system::data_chunk account_data(const std::string& descriptor,
    size_t height, const watched_account& account,
    const std::vector<watched_tx>& txs,
    const std::vector<watched_conflict>& conflicts, uint8_t p2kh,
    uint8_t p2sh, const std::string& witness) NOEXCEPT;

/// The account resource of the changed and removed txs of a descriptor.
BCS_API system::json::value account_json(const std::string& descriptor,
    size_t height, const watched_account& account,
    const std::vector<watched_tx>& txs,
    const std::vector<watched_conflict>& conflicts,
    const std::vector<watched_removal>& removed, uint8_t p2kh, uint8_t p2sh,
    const std::string& witness) NOEXCEPT;

} // namespace server
} // namespace libbitcoin

#endif
