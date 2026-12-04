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
#ifndef LIBBITCOIN_SERVER_CHANNELS_CHANNEL_SUBMIT_HPP
#define LIBBITCOIN_SERVER_CHANNELS_CHANNEL_SUBMIT_HPP

#include <optional>
#include <unordered_map>
#include <vector>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

/// Blocks submitted on a channel, each held with its gate to its outcome.
/// Requires the channel strand.
class BCS_API channel_submit
{
public:
    /// A submitted block, its gate held until its outcome is reported.
    struct pending
    {
        system::hash_digest hash;
        network::channel::gate_t::ptr gate;
    };

    DELETE_COPY_MOVE_DESTRUCT(channel_submit);

    /// Hold the submitted block to its outcome, false if it is held.
    inline bool set_submitted(const database::header_link& link,
        const system::hash_digest& hash,
        const network::channel::gate_t::ptr& gate) NOEXCEPT
    {
        return submitted_.emplace(link.value, pending{ hash, gate }).second;
    }

    /// True if a submitted block is held.
    inline bool has_submitted() const NOEXCEPT
    {
        return !submitted_.empty();
    }

    /// The submitted blocks held.
    inline std::vector<database::header_link> get_submitted() const NOEXCEPT
    {
        std::vector<database::header_link> out{};
        out.reserve(submitted_.size());
        for (const auto& entry: submitted_)
            out.emplace_back(entry.first);

        return out;
    }

    /// Release the submitted block, empty if it is not held.
    inline std::optional<pending> take_submitted(
        const database::header_link& link) NOEXCEPT
    {
        const auto it = submitted_.find(link.value);
        if (it == submitted_.end())
            return {};

        const auto out = it->second;
        submitted_.erase(it);
        return out;
    }

    /// Release the submitted blocks.
    inline void clear_submitted() NOEXCEPT
    {
        submitted_.clear();
    }

protected:
    channel_submit() = default;

private:
    // This is protected by strand.
    std::unordered_map<database::header_link::integer, pending> submitted_{};
};

} // namespace server
} // namespace libbitcoin

#endif
