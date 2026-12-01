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
#include <bitcoin/server/utilities/meters.hpp>

#include <format>
#include <span>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
constexpr auto relaxed = std::memory_order_relaxed;
constexpr size_t events = node::events::unknown;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

enum class kind { height, count, gauge, rate, timespan, reason, direction };

struct limit
{
    double value;
    std::string_view label;
};

// Bucket limits of timespans, in seconds.
constexpr std::array<limit, 8> timespans
{
    limit{ 0.00001, "1e-05" },
    limit{ 0.0001, "0.0001" },
    limit{ 0.001, "0.001" },
    limit{ 0.01, "0.01" },
    limit{ 0.1, "0.1" },
    limit{ 1.0, "1" },
    limit{ 10.0, "10" },
    limit{ 100.0, "100" }
};

// Bucket limits of fee rates, in satoshis per virtual kilobyte.
constexpr std::array<limit, 13> rates
{
    limit{ 100.0, "100" },
    limit{ 200.0, "200" },
    limit{ 500.0, "500" },
    limit{ 1'000.0, "1000" },
    limit{ 2'000.0, "2000" },
    limit{ 5'000.0, "5000" },
    limit{ 10'000.0, "10000" },
    limit{ 20'000.0, "20000" },
    limit{ 50'000.0, "50000" },
    limit{ 100'000.0, "100000" },
    limit{ 200'000.0, "200000" },
    limit{ 500'000.0, "500000" },
    limit{ 1'000'000.0, "1000000" }
};

// Units per second of a timespan event name, zero if not a timespan.
constexpr double to_scale(std::string_view name) NOEXCEPT
{
    if (name.ends_with("_usecs"))
        return 1'000'000.0;

    if (name.ends_with("_msecs"))
        return 1'000.0;

    if (name.ends_with("_secs"))
        return 1.0;

    return 0.0;
}

static std::string_view to_event_name(size_t event) NOEXCEPT
{
    return node::to_string(static_cast<node::events>(event));
}

static kind to_kind(size_t event) NOEXCEPT
{
    switch (event)
    {
        case node::events::pool_rows:
            return kind::gauge;
        case node::events::tx_archived:
            return kind::rate;
        case node::events::template_issued:
        case node::events::tx_dropped:
        case node::events::tx_refused:
        case node::events::tx_unserved:
            return kind::count;
        case node::events::channel_closed:
            return kind::reason;
        case node::events::channel_opened:
            return kind::direction;
        default:
            return to_scale(to_event_name(event)) == 0.0 ?
                kind::height : kind::timespan;
    }
}

static const auto kinds = []() NOEXCEPT
{
    std::array<kind, events> out{};
    for (size_t event{}; event < events; ++event)
        out.at(event) = to_kind(event);

    return out;
}();

// Values per bucket limit unit.
static const auto scales = []() NOEXCEPT
{
    std::array<double, events> out{};
    for (size_t event{}; event < events; ++event)
        out.at(event) = (kinds.at(event) == kind::timespan) ?
            to_scale(to_event_name(event)) : 1.0;

    return out;
}();

static std::span<const limit> to_limits(size_t event) NOEXCEPT
{
    if (kinds.at(event) == kind::rate)
        return rates;

    return timespans;
}

// Timespans are named in seconds, replacing the unit of the event name.
static std::string to_name(size_t event) NOEXCEPT
{
    const auto name = to_event_name(event);
    switch (kinds.at(event))
    {
        case kind::height:
        case kind::reason:
        case kind::direction:
            return std::format("bs_{}_total", name);
        case kind::rate:
            return std::format("bs_{}_fee_rate", name);
        case kind::timespan:
            return std::format("bs_{}_seconds", name.substr(zero,
                name.rfind('_')));
        default:
            return std::format("bs_{}", name);
    }
}

// Properties.
// ----------------------------------------------------------------------------

void meters::enable() NOEXCEPT
{
    enabled_.store(true, relaxed);
}

bool meters::enabled() const NOEXCEPT
{
    return enabled_.load(relaxed);
}

// Methods.
// ----------------------------------------------------------------------------

void meters::accumulate(uint8_t event, uint64_t value) NOEXCEPT
{
    BC_ASSERT(event < events);

    switch (kinds.at(event))
    {
        case kind::height:
        {
            counts_.at(event).fetch_add(one, relaxed);
            return;
        }
        case kind::count:
        {
            counts_.at(event).fetch_add(one, relaxed);
            sums_.at(event).fetch_add(value, relaxed);
            return;
        }
        case kind::gauge:
        {
            sums_.at(event).store(value, relaxed);
            return;
        }
        case kind::reason:
        case kind::direction:
        {
            BC_ASSERT(value < buckets);
            histograms_.at(event).at(value).fetch_add(one, relaxed);
            return;
        }
        case kind::rate:
        case kind::timespan:
        {
            const auto limits = to_limits(event);
            const auto measure = to_floating(value) / scales.at(event);

            size_t bucket{};
            while (bucket < limits.size() && measure > limits[bucket].value)
                ++bucket;

            histograms_.at(event).at(bucket).fetch_add(one, relaxed);
            sums_.at(event).fetch_add(value, relaxed);
            return;
        }
    }
}

std::string meters::render() const NOEXCEPT
{
    std::string out{};
    for (size_t event{}; event < events; ++event)
    {
        switch (kinds.at(event))
        {
            case kind::height:
                render_height(out, event);
                break;
            case kind::count:
                render_count(out, event);
                break;
            case kind::gauge:
                render_gauge(out, event);
                break;
            case kind::reason:
                render_reasons(out, event);
                break;
            case kind::direction:
                render_directions(out, event);
                break;
            case kind::rate:
            case kind::timespan:
                render_histogram(out, event);
                break;
        }
    }

    return out;
}

// private
// ----------------------------------------------------------------------------

void meters::render_height(std::string& out, size_t event) const NOEXCEPT
{
    const auto name = to_name(event);
    const auto count = counts_.at(event).load(relaxed);
    out += std::format("# TYPE {} counter\n", name);
    out += std::format("{} {}\n", name, count);
}

// A summary without quantiles, of the event count and the sum of its values.
void meters::render_count(std::string& out, size_t event) const NOEXCEPT
{
    const auto name = to_name(event);
    const auto count = counts_.at(event).load(relaxed);
    const auto sum = sums_.at(event).load(relaxed);
    out += std::format("# TYPE {} summary\n", name);
    out += std::format("{}_sum {}\n", name, sum);
    out += std::format("{}_count {}\n", name, count);
}

void meters::render_gauge(std::string& out, size_t event) const NOEXCEPT
{
    const auto name = to_name(event);
    const auto value = sums_.at(event).load(relaxed);
    out += std::format("# TYPE {} gauge\n", name);
    out += std::format("{} {}\n", name, value);
}

// A counter per channel direction (diagnostics target).
void meters::render_directions(std::string& out, size_t event) const NOEXCEPT
{
    using target = network::diagnostics::target;
    constexpr std::array directions
    {
        std::pair{ target::inbound, "inbound" },
        std::pair{ target::outbound, "outbound" },
        std::pair{ target::manual, "manual" }
    };

    const auto name = to_name(event);
    const auto& slots = histograms_.at(event);
    out += std::format("# TYPE {} counter\n", name);

    for (const auto& [direction, label]: directions)
    {
        const auto index = static_cast<size_t>(direction);
        const auto count = slots.at(index).load(relaxed);
        out += std::format("{}{{direction=\"{}\"}} {}\n", name, label,
            count);
    }
}

// A counter per closure reason, labeled by its published name.
void meters::render_reasons(std::string& out, size_t event) const NOEXCEPT
{
    using reason = network::reasons::reason;
    static_assert(add1(reason::other) <= buckets);

    const auto name = to_name(event);
    const auto& slots = histograms_.at(event);
    out += std::format("# TYPE {} counter\n", name);

    for (size_t value{}; value <= reason::other; ++value)
    {
        const auto label = network::reasons::to_string(
            static_cast<reason>(value));
        const auto count = slots.at(value).load(relaxed);
        out += std::format("{}{{reason=\"{}\"}} {}\n", name, label, count);
    }
}

// The count is the sum of the buckets, so the +Inf bucket always equals it.
void meters::render_histogram(std::string& out, size_t event) const NOEXCEPT
{
    static_assert(add1(rates.size()) <= buckets);
    static_assert(add1(timespans.size()) <= buckets);

    const auto name = to_name(event);
    const auto limits = to_limits(event);
    const auto& slots = histograms_.at(event);
    out += std::format("# TYPE {} histogram\n", name);

    uint64_t count{};
    for (size_t bucket{}; bucket < limits.size(); ++bucket)
    {
        count += slots.at(bucket).load(relaxed);
        out += std::format("{}_bucket{{le=\"{}\"}} {}\n", name,
            limits[bucket].label, count);
    }

    count += slots.at(limits.size()).load(relaxed);
    const auto value = sums_.at(event).load(relaxed);
    const auto sum = to_floating(value) / scales.at(event);
    out += std::format("{}_bucket{{le=\"+Inf\"}} {}\n", name, count);
    out += std::format("{}_sum {}\n", name, sum);
    out += std::format("{}_count {}\n", name, count);
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
