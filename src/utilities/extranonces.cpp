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
#include <bitcoin/server/utilities/extranonces.hpp>

#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

using namespace system;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
BC_PUSH_WARNING(NO_NEW_OR_DELETE)

// Value begins with start (or is equal to it).
static bool begins(const data_chunk& value, const data_chunk& start) NOEXCEPT
{
    return value.size() >= start.size() &&
        std::equal(start.begin(), start.end(), value.begin());
}

extranonces::prefix extranonces::allocate(size_t size) NOEXCEPT
{
    if (is_zero(size))
        return {};

    std::lock_guard lock(mutex_);
    prune_quarantine(network::steady_clock::now());

    for (size_t attempt{}; attempt < maximum_attempts; ++attempt)
    {
        data_chunk candidate(size);
        maybe_random::fill(candidate);
        if (overlaps(candidate))
            continue;

        used_.insert(candidate);
        const auto self = shared_from_this();
        return prefix(new data_chunk(std::move(candidate)),
            [self](const data_chunk* value) NOEXCEPT
            {
                self->release(*value);
                delete value;
            });
    }

    return {};
}

size_t extranonces::size() const NOEXCEPT
{
    std::lock_guard lock(mutex_);
    return used_.size();
}

// private
// Prefixes in a set do not overlap, so only the neighbors of a candidate in
// order can be its start or begin with it.
bool extranonces::overlaps_set(const std::set<data_chunk>& set,
    const data_chunk& candidate) NOEXCEPT
{
    const auto next = set.lower_bound(candidate);
    if (next != set.end() && begins(*next, candidate))
        return true;

    return next != set.begin() && begins(candidate, *std::prev(next));
}

// private
bool extranonces::overlaps(const data_chunk& candidate) const NOEXCEPT
{
    return overlaps_set(used_, candidate) ||
        overlaps_set(quarantined_, candidate);
}

// private
void extranonces::prune_quarantine(
    network::steady_clock::time_point now) NOEXCEPT
{
    while (!quarantine_queue_.empty() &&
        now - quarantine_queue_.front().first >= quarantine_duration)
    {
        quarantined_.erase(quarantine_queue_.front().second);
        quarantine_queue_.pop_front();
    }
}

// private
void extranonces::release(const data_chunk& value) NOEXCEPT
{
    std::lock_guard lock(mutex_);
    if (used_.erase(value) > zero)
    {
        const auto now = network::steady_clock::now();
        prune_quarantine(now);
        if (quarantined_.insert(value).second)
            quarantine_queue_.emplace_back(now, value);
    }
}

BC_POP_WARNING()
BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
