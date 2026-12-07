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
#include <bitcoin/server/parsers/native_query.hpp>

#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using namespace network;
using namespace network::http;

BC_PUSH_WARNING(NO_ARRAY_INDEXING)
BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

inline bool is_true(const std::string& value) NOEXCEPT
{
    return value == native::token::true_;
}

inline bool is_false(const std::string& value) NOEXCEPT
{
    return value == native::token::false_;
}

template <typename Number>
static bool to_number(Number& out, const std::string_view& token) NOEXCEPT
{
    return !token.empty() && is_ascii_numeric(token) && (is_one(token.size()) ||
        token.front() != '0') && deserialize(out, token);
}

inline void set_media(rpc::object_t& params, media_type media) NOEXCEPT
{
    params["media"] = to_value(media);
}

bool native_query(rpc::request_t& out, const request& request) NOEXCEPT
{
    const auto accepts = to_media_types((request)[field::accept]);
    return native_query(out, request.target(), accepts);
}

bool native_query(rpc::request_t& out, const std::string& target,
    const media_types& accepts) NOEXCEPT
{
    wallet::uri uri{};
    if (!uri.decode(target))
        return false;

    constexpr auto html = media_type::text_html;
    constexpr auto text = media_type::text_plain;
    constexpr auto json = media_type::application_json;
    constexpr auto data = media_type::application_octet_stream;

    // Caller must have provided a request.params object.
    if (!out.params.has_value() ||
        !std::holds_alternative<rpc::object_t>(out.params.value()))
        return false;

    using namespace server::native;
    auto query = uri.decode_query();
    auto& params = std::get<rpc::object_t>(out.params.value());

    // Witness is optional<true> (where applicable), so only set if false.
    if (const auto witness = query.find(token::witness); witness != query.cend())
    {
        if (is_false(witness->second))
            params[token::witness] = false;
        else if (!is_true(witness->second))
            return false;
    }

    // Turbo is optional<true> (where applicable), so only set if false.
    if (const auto turbo = query.find(token::turbo); turbo != query.cend())
    {
        if (is_false(turbo->second))
            params[token::turbo] = false;
        else if (!is_true(turbo->second))
            return false;
    }

    // Stop is optional<false> (where applicable), so only set if true.
    if (const auto stop = query.find(token::stop); stop != query.cend())
    {
        if (is_true(stop->second))
            params[token::stop] = true;
        else if (!is_false(stop->second))
            return false;
    }

    // Conflicts is optional<true> (where applicable), so only set if false.
    if (const auto conflicts = query.find(token::conflicts);
        conflicts != query.cend())
    {
        if (is_false(conflicts->second))
            params[token::conflicts] = false;
        else if (!is_true(conflicts->second))
            return false;
    }

    // Balance is optional<expected> (where applicable), so only set if not.
    if (const auto balance = query.find(token::balance);
        balance != query.cend())
    {
        using outcome = database::pool_outcome;
        if (balance->second == token::balances::pessimistic)
            params[token::balance] = to_value(outcome::pessimistic);
        else if (balance->second == token::balances::optimistic)
            params[token::balance] = to_value(outcome::optimistic);
        else if (balance->second != token::balances::expected)
            return false;
    }

    if (const auto gap = query.find(token::gap); gap != query.cend())
    {
        uint32_t value{};
        if (!to_number(value, gap->second))
            return false;

        params[token::gap] = value;
    }


    const auto format = query[token::format];

    // Prioritize query string format over http headers.
    if (format == token::formats::json)
        set_media(params, json);
    else if (format == token::formats::text)
        set_media(params, text);
    else if (format == token::formats::data)
        set_media(params, data);
    else if (format == token::formats::html)
        set_media(params, html);
    else if (!format.empty())
        return false;

    // Prioritize: json, html, text, data (ignores accept priorities).
    else if (contains(accepts, json))
        set_media(params, json);
    else if (contains(accepts, html))
        set_media(params, html);
    else if (contains(accepts, text))
        set_media(params, text);
    else if (contains(accepts, data))
        set_media(params, data);
    //else no media type is set, which results in not acceptable.

    // Parse successful, media type not acceptable if not set.
    return true;
}

media_type get_media(const rpc::request_t& model) NOEXCEPT
{
    if (model.params.has_value())
    {
        const auto& params = std::get<rpc::object_t>(model.params.value());
        const auto& media = params.find("media");
        if (media != params.end() && std::holds_alternative<uint8_t>(
            media->second.value()))
        {
            switch (const auto value = static_cast<media_type>(
                std::get<uint8_t>(media->second.value())))
            {
                case media_type::text_html:
                case media_type::text_plain:
                case media_type::application_json:
                case media_type::application_octet_stream:
                    return value;
                default:
                    return media_type::unknown;
            }
        }
    }

    return media_type::unknown;
}

BC_POP_WARNING()
BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
