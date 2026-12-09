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
#ifndef LIBBITCOIN_SERVER_UTILITIES_MINING_VIEW_HPP
#define LIBBITCOIN_SERVER_UTILITIES_MINING_VIEW_HPP

#include <optional>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

/// The active rigs of the mining pool, their shares, hash rates and the
/// blocks found, read from the store for administration. Thread safe.
struct BCS_API mining_view
{
    /// Shares listed per rig, newest first.
    static constexpr size_t maximum_shares = 20;

    /// Minutes of hash rate history per rig.
    static constexpr size_t history_minutes = 30;

    /// Blocks listed, newest first.
    static constexpr size_t maximum_blocks = 10;

    /// Times are milliseconds since the epoch.
    struct share
    {
        uint64_t time{};
        size_t height{};
        double difficulty{};
        bool block{};
    };

    struct sample
    {
        uint64_t time{};
        double rate{};
    };

    struct rig
    {
        database::rig_link::integer link{};
        std::string service{};
        std::string transport{};
        std::string address{};
        std::string client{};
        system::string_list workers{};
        uint64_t connected{};
        double difficulty{};
        double hashrate{};
        uint64_t accepted{};
        uint64_t rejected{};
        uint64_t blocks{};
        std::optional<uint64_t> last_share{};
        std::vector<share> shares{};
        std::vector<sample> history{};
    };

    struct block
    {
        system::hash_digest hash{};
        size_t height{};
        uint64_t time{};
        database::rig_link::integer rig{};
    };

    /// A share (or block) row, with the rig and name of its worker.
    struct credit
    {
        database::rig_link::integer rig{};
        std::string worker{};
        system::hash_digest hash{};
        mining_view::share share{};
    };

    /// The current time, in milliseconds since the epoch.
    static uint64_t now() NOEXCEPT;

    /// The rigs active at or above the frontier, with their shares and the
    /// blocks found since the time (seconds), as of the time (milliseconds).
    static mining_view read(const node::query& query,
        const database::rig_link& frontier, uint64_t since,
        uint64_t time) NOEXCEPT;

    /// The rig of the link, with its workers and rejected shares.
    static rig read_rig(const node::query& query,
        const database::rig_link& link) NOEXCEPT;

    /// The share of the link, with the hash of its block if it is of one.
    static credit read_share(const node::query& query,
        const database::share_link& link) NOEXCEPT;

    std::vector<rig> rigs{};
    std::vector<block> blocks{};

    /// The link of the next share, those below it having been read.
    database::share_link::integer next{};
};

} // namespace server
} // namespace libbitcoin

#endif
