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
#ifndef LIBBITCOIN_SERVER_UTILITIES_METERS_HPP
#define LIBBITCOIN_SERVER_UTILITIES_METERS_HPP

#include <atomic>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

/// Cumulative measures of node events, for administration. Rendered in the
/// Prometheus text exposition format (0.0.4). Thread safe.
class BCS_API meters
{
public:
    typedef std::shared_ptr<meters> ptr;

    /// Measures are accumulated and rendered once enabled.
    void enable() NOEXCEPT;
    bool enabled() const NOEXCEPT;

    /// Accumulate an event of the value.
    void accumulate(uint8_t event, uint64_t value) NOEXCEPT;

    /// The measures in text exposition format.
    std::string render() const NOEXCEPT;

private:
    static constexpr size_t events = node::events::unknown;
    static constexpr size_t buckets = 14;
    using counter = std::atomic<uint64_t>;
    using histogram = std::array<counter, buckets>;

    void render_height(std::string& out, size_t event) const NOEXCEPT;
    void render_count(std::string& out, size_t event) const NOEXCEPT;
    void render_gauge(std::string& out, size_t event) const NOEXCEPT;
    void render_reasons(std::string& out, size_t event) const NOEXCEPT;
    void render_directions(std::string& out, size_t event) const NOEXCEPT;
    void render_histogram(std::string& out, size_t event) const NOEXCEPT;

    // These are thread safe.
    std::atomic_bool enabled_{};
    std::array<counter, events> counts_{};
    std::array<counter, events> sums_{};
    std::array<histogram, events> histograms_{};
};

} // namespace server
} // namespace libbitcoin

#endif
