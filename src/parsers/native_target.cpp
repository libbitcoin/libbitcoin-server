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
#include <bitcoin/server/parsers/native_target.hpp>

#include <charconv>
#include <ranges>
#include <optional>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using namespace network::rpc;

BC_PUSH_WARNING(NO_ARRAY_INDEXING)
BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

template <typename Number>
static bool to_number(Number& out, const std::string_view& token) NOEXCEPT
{
    if (token.empty() || (token.size() > one && token.starts_with('0')))
        return false;

    const auto end = std::next(token.data(), token.size());
    const auto result = std::from_chars(token.data(), end, out);
    return result.ec == std::errc{} && result.ptr == end;
}

static hash_cptr to_hash(const std::string_view& token) NOEXCEPT
{
    hash_digest out{};
    return decode_hash(out, token) ?
        emplace_shared<const hash_digest>(std::move(out)) : hash_cptr{};
}

static size_t to_descriptor_end(const std::string_view& text) NOEXCEPT
{
    size_t depth{};
    for (size_t index{}; index < text.size(); ++index)
    {
        if (text[index] == '(')
        {
            ++depth;
        }
        else if (text[index] == ')' && !is_zero(depth) && is_zero(--depth))
        {
            return add1(index);
        }
    }

    return zero;
}

code native_target(request_t& out, const std::string_view& path) NOEXCEPT
{
    const auto clean = split(path, "?", false, false).front();
    if (clean.empty())
        return error::empty_path;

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
    const auto segments = split(clean, "/", false, true);
    BC_ASSERT(!segments.empty());

    size_t segment{};
    uint8_t version{};
    if (!segments[segment].starts_with('v') ||
        !to_number(version, segments[segment++].substr(one)))
        return error::missing_version;

    params["version"] = version;
    if (segment == segments.size())
        return error::missing_target;

    const auto target = segments[segment++];
    if (target == "configuration")
    {
        method = "configuration";
    }
    else if (target == "top")
    {
        if (segment == segments.size())
        {
            method = "top";
        }
        else
        {
            const auto component = segments[segment++];
            if (component == "subscribe")
            {
                method = "top_subscribe";
            }
            else if (component == "confirmed" || component == "candidate")
            {
                if (component == "candidate")
                    params["candidate"] = true;

                if (segment == segments.size())
                {
                    method = "top_chain";
                }
                else
                {
                    const auto subcomponent = segments[segment++];
                    if (subcomponent == "height")
                        method = "top_height";
                    else
                        return error::invalid_subcomponent;
                }
            }
            else
            {
                return error::invalid_subcomponent;
            }
        }
    }
    else if (target == "address")
    {
        if (segment == segments.size())
            return error::missing_hash;

        const auto token = segments[segment++];
        if (const auto base16 = to_hash(token))
            params["hash"] = base16;
        else
            params["address"] = std::string{ token };

        if (segment == segments.size())
        {
            method = "address";
        }
        else
        {
            const auto subcomponent = segments[segment++];
            if (subcomponent == "confirmed")
                method = "address_confirmed";
            else if (subcomponent == "unconfirmed")
                method = "address_unconfirmed";
            else if (subcomponent == "balance")
                method = "address_balance";
            else if (subcomponent == "subscribe")
                method = "address_subscribe";
            else
                return error::invalid_subcomponent;
        }
    }
    else if (target == "account")
    {
        if (segment == segments.size())
            return error::missing_component;

        wallet::uri uri{};
        if (!uri.decode(std::string{ clean }))
            return error::invalid_component;

        constexpr std::string_view prefix{ "/account/" };
        const auto decoded = uri.path();
        const auto text = std::string_view{ decoded }.substr(
            decoded.find(prefix) + prefix.size());

        auto end = to_descriptor_end(text);
        if (is_zero(end))
            return error::invalid_component;

        if (end < text.size() && text[end] == '#')
            end = std::min(text.find('/', end), text.size());

        params["descriptor"] = std::string{ text.substr(zero, end) };
        const auto view = text.substr(end);
        if (view.empty())
            method = "account";
        else if (view == "/confirmed")
            method = "account_confirmed";
        else if (view == "/unconfirmed")
            method = "account_unconfirmed";
        else if (view == "/balance")
            method = "account_balance";
        else if (view == "/subscribe")
            method = "account_subscribe";
        else
            return error::invalid_subcomponent;

        segment = segments.size();
    }
    else if (target == "input")
    {
        if (segment == segments.size())
            return error::missing_hash;

        const auto hash = to_hash(segments[segment++]);
        if (!hash) return error::invalid_hash;

        params["hash"] = hash;
        if (segment == segments.size())
        {
            method = "inputs";
        }
        else
        {
            const auto component = segments[segment++];
            uint32_t index{};
            if (!to_number(index, component))
                return error::invalid_number;

            params["index"] = index;
            if (segment == segments.size())
            {
                method = "input";
            }
            else
            {
                const auto subcomponent = segments[segment++];
                if (subcomponent == "script")
                    method = "input_script";
                else if (subcomponent == "witness")
                    method = "input_witness";
                else
                    return error::invalid_subcomponent;
            }
        }
    }
    else if (target == "output")
    {
        if (segment == segments.size())
            return error::missing_hash;

        const auto hash = to_hash(segments[segment++]);
        if (!hash) return error::invalid_hash;

        params["hash"] = hash;
        if (segment == segments.size())
        {
            method = "outputs";
        }
        else
        {
            const auto component = segments[segment++];
            uint32_t index{};
            if (!to_number(index, component))
                return error::invalid_number;

            params["index"] = index;
            if (segment == segments.size())
            {
                method = "output";
            }
            else
            {
                const auto subcomponent = segments[segment++];
                if (subcomponent == "script")
                    method = "output_script";
                else if (subcomponent == "spender")
                    method = "output_spender";
                else if (subcomponent == "spenders")
                    method = "output_spenders";
                else if (subcomponent == "subscribe")
                    method = "output_subscribe";
                else
                    return error::invalid_subcomponent;
            }
        }
    }
    else if (target == "tx")
    {
        if (segment == segments.size())
        {
            method = "tx_broadcast";
        }
        else if (segments[segment] == "subscribe")
        {
            segment++;
            method = "tx_subscribe";
        }
        else if (segments[segment] == "test")
        {
            segment++;
            method = "tx_test";
        }
        else
        {
            const auto hash = to_hash(segments[segment++]);
            if (!hash) return error::invalid_hash;

            params["hash"] = hash;
            if (segment == segments.size())
            {
                method = "tx";
            }
            else
            {
                const auto component = segments[segment++];
                if (component == "header")
                    method = "tx_header";
                else if (component == "details")
                    method = "tx_details";
                else
                    return error::invalid_component;
            }
        }
    }
    else if (target == "block")
    {
        if (segment == segments.size())
            return error::missing_id_type;

        const auto by = segments[segment];
        if (by == "subscribe")
        {
            segment++;
            method = "block_subscribe";
        }
        else
        {
            segment++; // consume the identifier type
            if (by == "hash")
            {
                if (segment == segments.size())
                    return error::missing_hash;

                const auto hash = to_hash(segments[segment++]);
                if (!hash) return error::invalid_hash;

                params["hash"] = hash;
            }
            else if (by == "confirmed" || by == "candidate")
            {
                if (segment == segments.size())
                    return error::missing_height;

                uint32_t height{};
                if (!to_number(height, segments[segment++]))
                    return error::invalid_number;

                params["height"] = height;
                if (by == "candidate")
                    params["candidate"] = true;
            }
            else
            {
                return error::invalid_id_type;
            }

            if (segment == segments.size())
            {
                method = "block";
            }
            else
            {
                const auto component = segments[segment++];
                if (component == "tx")
                {
                    if (segment == segments.size())
                        return error::missing_position;

                    uint32_t position{};
                    if (!to_number(position, segments[segment++]))
                        return error::invalid_number;

                    params["position"] = position;
                    if (segment == segments.size())
                    {
                        method = "block_tx";
                    }
                    else
                    {
                        const auto subcomponent = segments[segment++];
                        if (subcomponent != "input" && subcomponent != "output")
                            return error::invalid_subcomponent;

                        if (segment == segments.size())
                            return error::missing_position;

                        uint32_t index{};
                        if (!to_number(index, segments[segment++]))
                            return error::invalid_number;

                        params["index"] = index;
                        if (segment == segments.size())
                            return error::missing_component;

                        if (segments[segment++] != "script")
                            return error::invalid_component;

                        method = "block_tx_output_script";
                        if (subcomponent == "input")
                            method = "block_tx_input_script";
                    }
                }
                else if (component == "header")
                {
                    if (segment == segments.size())
                    {
                        method = "block_header";
                    }
                    else
                    {
                        const auto subcomponent = segments[segment++];
                        if (subcomponent == "context")
                            method = "block_header_context";
                        else
                            return error::invalid_subcomponent;
                    }
                }
                else if (component == "txs")
                {
                    if (segment == segments.size())
                    {
                        method = "block_txs";
                    }
                    else
                    {
                        const auto subcomponent = segments[segment++];
                        if (subcomponent == "details")
                            method = "block_txs_details";
                        else
                            return error::invalid_subcomponent;
                    }
                }
                else if (component == "details")
                    method = "block_details";
                else if (component == "filter")
                {
                    if (segment == segments.size())
                        return error::missing_type_id;

                    uint8_t type{};
                    if (!to_number(type, segments[segment++]))
                        return error::invalid_number;

                    params["type"] = type;
                    if (segment == segments.size())
                    {
                        method = "block_filter";
                    }
                    else
                    {
                        const auto subcomponent = segments[segment++];
                        if (subcomponent == "hash")
                            method = "block_filter_hash";
                        else if (subcomponent == "header")
                            method = "block_filter_header";
                        else
                            return error::invalid_subcomponent;
                    }
                }
                else
                    return error::invalid_component;
            }
        }
    }
    else if (target == "template")
    {
        if (segment == segments.size())
            return error::missing_height;

        if (segments[segment] == "subscribe")
        {
            ++segment;
            method = "template_subscribe";
            return segment == segments.size() ? error::success :
                error::extra_segment;
        }

        uint32_t height{};
        if (!to_number(height, segments[segment++]))
            return error::invalid_number;

        params["height"] = height;
        if (segment == segments.size())
        {
            method = "template";
        }
        else
        {
            const auto component = segments[segment++];
            if (component != "txs")
                return error::invalid_component;

            if (segment == segments.size())
            {
                method = "template_txs";
            }
            else
            {
                const auto subcomponent = segments[segment++];
                if (subcomponent != "details")
                    return error::invalid_subcomponent;

                method = "template_txs_details";
            }
        }
    }
    else if (target == "fees")
    {
        if (segment == segments.size())
        {
            method = "fees";
        }
        else
        {
            const auto component = segments[segment++];
            if (component == "recommended")
                method = "fees_recommended";
            else
                return error::invalid_component;
        }
    }
    else if (target == "retarget")
    {
        method = "retarget";
    }
    else if (target == "headers")
    {
        if (segment == segments.size())
        {
            method = "headers";
        }
        else
        {
            const auto component = segments[segment++];
            if (component == "top")
            {
                method = "headers_top";
            }
            else if (component == "confirmed" || component == "candidate")
            {
                const auto candidate = (component == "candidate");
                if (segment == segments.size())
                {
                    method = candidate ? "headers_candidate" :
                        "headers_confirmed";
                }
                else if (segments[segment++] == "top")
                {
                    method = "top_chain";
                    if (candidate)
                        params["candidate"] = true;
                }
                else
                {
                    return error::invalid_subcomponent;
                }
            }
            else
            {
                return error::invalid_component;
            }
        }
    }
    else if (target == "txs")
    {
        std::string name{ "txs" };
        if (segment < segments.size())
        {
            const auto component = segments[segment];
            if (component == "confirmed" || component == "unconfirmed")
            {
                name += "_" + std::string{ component };
                ++segment;
            }
        }

        if (segment < segments.size())
        {
            if (segments[segment++] != "details")
                return error::invalid_component;

            name += "_details";
        }

        method = name;
    }
    else if (target == "faucet")
    {
        if (segment == segments.size())
        {
            method = "faucet_balance";
        }
        else
        {
            params["payee"] = std::string{ segments[segment++] };
            method = "faucet";
        }
    }
    else
    {
        return error::invalid_target;
    }

    return segment == segments.size() ? error::success : error::extra_segment;
}

BC_POP_WARNING()
BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
