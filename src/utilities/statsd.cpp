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
#include <bitcoin/server/utilities/statsd.hpp>

#include <format>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using metric = node::metric;
using number = metric::number;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

enum class role
{
    gauge,
    counter,
    none
};

static role to_role(const metric& family,
    const metric::sample& sample) NOEXCEPT
{
    switch (family.kind)
    {
        case metric::type::gauge:
            return role::gauge;
        case metric::type::counter:
            return role::counter;
        default:
            return (sample.suffix == "_sum" || sample.suffix == "_count") ?
                role::counter : role::none;
    }
}

static bool is_reserved(char character) NOEXCEPT
{
    switch (character)
    {
        case ':':
        case '|':
        case '@':
        case '#':
        case ',':
        case ' ':
        case '\n':
        case '\r':
            return true;
        default:
            return false;
    }
}

static std::string to_segment(const std::string& value) NOEXCEPT
{
    if (value.empty())
        return "_";

    auto out = value;
    std::replace_if(out.begin(), out.end(), is_reserved, '_');
    return out;
}

static std::string to_string(const number& value) NOEXCEPT
{
    return std::visit([](auto value) NOEXCEPT
    {
        return std::format("{}", value);
    }, value);
}

static bool is_negative(const number& value) NOEXCEPT
{
    return std::visit([](auto value) NOEXCEPT
    {
        if constexpr (std::is_unsigned_v<decltype(value)>)
            return false;
        else
            return value < decltype(value){};
    }, value);
}

// The increment of a cumulative value, none if not an increase.
static std::optional<number> to_increment(const number& latest,
    const number& prior) NOEXCEPT
{
    if (latest.index() != prior.index())
        return {};

    return std::visit([&](auto value) NOEXCEPT -> std::optional<number>
    {
        const auto before = std::get<decltype(value)>(prior);
        if (value <= before)
            return {};

        return number{ value - before };
    }, latest);
}

static std::string to_head(const std::string& prefix) NOEXCEPT
{
    return prefix.empty() ? std::string{} : to_segment(prefix) + ".";
}

// A negative gauge is set from zero, as a signed value is a delta.
static void add_gauge(statsd::lines& out, const std::string& name,
    const number& value) NOEXCEPT
{
    if (is_negative(value))
        out.push_back(name + ":0|g");

    out.push_back(name + ":" + to_string(value) + "|g");
}

std::string statsd::to_name(const metric& family,
    const metric::sample& sample) NOEXCEPT
{
    auto out = family.name + sample.suffix;
    const auto separator = out.find('_');
    if (separator != std::string::npos)
        out.at(separator) = '.';

    for (const auto& tag: sample.tags)
        out += "." + to_segment(tag.second);

    return out;
}

statsd::lines statsd::to_lines(const node::metric_families& latest,
    const std::string& prefix) NOEXCEPT
{
    const auto head = to_head(prefix);
    lines out{};
    for (const auto& family: latest)
        for (const auto& sample: family.samples)
            if (to_role(family, sample) == role::gauge)
                add_gauge(out, head + to_name(family, sample),
                    sample.value);

    return out;
}

statsd::lines statsd::to_lines(const node::metric_families& latest,
    const node::metric_families& prior, const std::string& prefix) NOEXCEPT
{
    const auto head = to_head(prefix);
    std::map<std::string, number> before{};
    for (const auto& family: prior)
        for (const auto& sample: family.samples)
            if (to_role(family, sample) == role::counter)
                before.emplace(to_name(family, sample), sample.value);

    lines out{};
    for (const auto& family: latest)
    {
        for (const auto& sample: family.samples)
        {
            const auto name = to_name(family, sample);
            const auto full = head + name;
            switch (to_role(family, sample))
            {
                case role::gauge:
                {
                    add_gauge(out, full, sample.value);
                    break;
                }
                case role::counter:
                {
                    const auto it = before.find(name);
                    if (it == before.end())
                        break;

                    const auto increment = to_increment(sample.value,
                        it->second);
                    if (increment.has_value())
                        out.push_back(full + ":" +
                            to_string(increment.value()) + "|c");

                    break;
                }
                default:
                    break;
            }
        }
    }

    return out;
}

statsd::lines statsd::to_datagrams(const lines& values,
    size_t maximum) NOEXCEPT
{
    lines out{};
    std::string datagram{};
    for (const auto& line: values)
    {
        if (!datagram.empty() &&
            ceilinged_add(add1(datagram.size()), line.size()) > maximum)
            out.push_back(std::exchange(datagram, {}));

        if (!datagram.empty())
            datagram += '\n';

        datagram += line;
    }

    if (!datagram.empty())
        out.push_back(std::move(datagram));

    return out;
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
