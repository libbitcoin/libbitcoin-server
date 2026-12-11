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
#ifndef LIBBITCOIN_SERVER_UTILITIES_STATSD_HPP
#define LIBBITCOIN_SERVER_UTILITIES_STATSD_HPP

#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

/// Statsd lines of metric families, packed into datagrams. Gauges are sent
/// as gauges, and counters (with summary and histogram sums and counts) as
/// increments since prior families. Histogram buckets are not sent.
struct BCS_API statsd
{
    using lines = std::vector<std::string>;

    /// The largest datagram payload (ethernet frame less ip and udp headers).
    static constexpr size_t maximum_datagram = 1'432;

    /// The family name and suffix, the first underscore a dot, followed by
    /// each label value as a segment (reserved characters replaced).
    static std::string to_name(const node::metric& family,
        const node::metric::sample& sample) NOEXCEPT;

    /// Gauge lines of the families, names under the prefix if not empty.
    static lines to_lines(const node::metric_families& latest,
        const std::string& prefix={}) NOEXCEPT;

    /// Gauge lines, and nonzero counter increments since the prior families,
    /// names under the prefix if not empty.
    static lines to_lines(const node::metric_families& latest,
        const node::metric_families& prior,
        const std::string& prefix={}) NOEXCEPT;

    /// Lines joined by newline into datagrams of at most maximum bytes, a
    /// longer line alone.
    static lines to_datagrams(const lines& values,
        size_t maximum=maximum_datagram) NOEXCEPT;
};

} // namespace server
} // namespace libbitcoin

#endif
