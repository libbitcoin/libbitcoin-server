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
#include <bitcoin/server/parsers/mempool_space_target.hpp>

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/parsers/esplora_target.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using namespace network::rpc;

BC_PUSH_WARNING(NO_ARRAY_INDEXING)
BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

code mempool_space_target(request_t& out, const std::string_view& path) NOEXCEPT
{
    constexpr auto json = network::http::media_type::application_json;
    constexpr std::string_view api{ "api" };

    const auto parts = split(path, "?", false, false);
    const auto& clean = parts.front();
    if (clean.empty())
        return error::empty_path;

    // mempool.space prefixes its targets, esplora targets included, with /api.
    auto segments = split(clean, "/", false, true);
    BC_ASSERT(!segments.empty());
    const auto prefixed = segments.front() == api;
    const auto rest = prefixed ?
        path.substr(path.find(api) + api.size()) : path;

    if (prefixed)
        segments.erase(segments.begin());

    if (segments.empty())
        return error::missing_target;

    if (segments.front() != "v1")
        return esplora_target(out, rest);

    // Avoid conflict with node type.
    using object_t = network::rpc::object_t;

    // Initialize json-rpc.v2 named params message.
    out = request_t
    {
        .jsonrpc = version::v2,
        .id = null_t{},
        .method = {},
        .params = object_t{}
    };

    auto& method = out.method;
    auto& params = std::get<object_t>(out.params.value());

    size_t segment{ one };
    if (segment == segments.size())
        return error::missing_component;

    const auto component = segments[segment++];
    if (component == "fees")
    {
        if (segment == segments.size())
            return error::missing_component;

        if (segments[segment++] != "recommended")
            return error::invalid_subcomponent;

        method = "fees_recommended";
    }
    else if (component == "difficulty-adjustment")
    {
        method = "difficulty_adjustment";
    }
    else
    {
        return error::invalid_component;
    }

    params["media"] = to_value(json);
    return segment == segments.size() ? error::success : error::extra_segment;
}

BC_POP_WARNING()
BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
