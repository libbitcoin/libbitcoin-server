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
#include <bitcoin/server/protocols/protocol_html.hpp>

#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

#define CLASS protocol_html
    
using namespace system;
using namespace network::http;
using namespace std::placeholders;

// Shared pointers required in handler parameters so closures control lifetime.
BC_PUSH_WARNING(NO_VALUE_OR_CONST_REF_SHARED_PTR)
BC_PUSH_WARNING(SMART_PTR_NOT_NEEDED)
BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

void protocol_html::start() NOEXCEPT
{
    BC_ASSERT(stranded());

    if (started())
        return;

    allow("GET");
    allow("HEAD");
    protocol_http::start();
}

// Handle get method.
// ----------------------------------------------------------------------------

void protocol_html::handle_receive_get(const code& ec,
    const method::get::cptr& get) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    // Enforce http origin form for get.
    if (!is_origin_form(get->target()))
    {
        send_bad_target({}, *get);
        return;
    }

    // Enforce http origin policy (if any origins are configured).
    if (!is_allowed_origin(*get, get->version()))
    {
        send_forbidden(*get);
        return;
    }

    // Enforce http host header (if any hosts are configured).
    if (!is_allowed_host(*get, get->version()))
    {
        send_bad_host(*get);
        return;
    }

    // Senders respond to the cached request.
    set_request(get);

    // Always try API dispatch, false if unhandled.
    if (try_dispatch_object(*get))
        return;

    // Require file system dispatch if path is configured (always handles).
    if (!options_.path.empty())
    {
        dispatch_file(*get);
        return;
    }

    // Require embedded dispatch if site is configured (always handles).
    if (options_.pages.enabled())
    {
        dispatch_embedded(*get);
        return;
    }

    // Neither site is enabled and object dispatch doesn't support.
    send_not_implemented();
}

// The channel does not send the body of a response to head.
void protocol_html::handle_receive_head(const code& ec,
    const method::head::cptr& head) NOEXCEPT
{
    BC_ASSERT(stranded());
    handle_receive_get(ec, method::tag_request<verb::get>(head));
}

// Dispatch.
// ----------------------------------------------------------------------------

bool protocol_html::try_dispatch_object(const request&) NOEXCEPT
{
    return false;
}

// Entity tag matches If-None-Match list, by weak comparison (rfc9110 13.1.2).
static bool is_unmodified(const std::string_view& list,
    const std::string& tag) NOEXCEPT
{
    const auto opaque = [](const std::string_view& value) NOEXCEPT
    {
        return value.starts_with("W/") ? value.substr(two) : value;
    };

    if (tag.empty())
        return false;

    const auto tags = split(list, { "," }, http_whitespace);
    return std::any_of(tags.begin(), tags.end(), [&](const auto& item) NOEXCEPT
    {
        return item == "*" || opaque(item) == opaque(tag);
    });
}

// Accept field (RFC 7231) and ?format=<format> parameter are ignored.
// Return embedded page based on file extension only (defaulting to html).
// Content-type field is determined by requested file extension.
void protocol_html::dispatch_embedded(const request& request) NOEXCEPT
{
    const auto& pages = options_.pages;
    const auto& tags = options_.tags();
    const auto media = file_media_type(to_path(request.target()),
        media_type::text_html);

    span_value page{};
    const std::string* tag{};
    switch (media)
    {
        case media_type::text_html:
            page = pages.html();
            tag = &tags.html;
            break;
        case media_type::text_css:
            page = pages.css();
            tag = &tags.css;
            break;
        case media_type::application_javascript:
            page = pages.ecma();
            tag = &tags.ecma;
            break;
        case media_type::font_woff:
        case media_type::font_woff2:
            page = pages.font();
            tag = &tags.font;
            break;
        case media_type::image_png:
        case media_type::image_gif:
        case media_type::image_jpeg:
        case media_type::image_svg_xml:
        case media_type::image_x_icon:
            page = pages.icon();
            tag = &tags.icon;
            break;
        default:
            send_not_found();
            return;
    }

    if (is_unmodified(request[field::if_none_match], *tag))
    {
        send_not_modified(*tag);
        return;
    }

    send_page(std::move(page), media, *tag);
}

// Accept field (media type) and ?format=<format> parameter are ignored.
// Return requested page only if there is a path file extension (.*).
// Otherwise return sanitized home page (configured or default).
// Content-type field is determined by requested file extension.
void protocol_html::dispatch_file(const request& request) NOEXCEPT
{
    std::filesystem::path path{};

    // If no file extension it's REST on the single/default html page.
    if (!to_path(request.target()).has_extension())
    {
        path = to_local_path();

        // Default html page (e.g. index.html) is not configured.
        if (path.empty())
        {
            send_not_implemented();
            return;
        }
    }
    else
    {
        // Empty path implies malformed target (terminal).
        path = to_local_path(request.target());
        if (path.empty())
        {
            send_bad_target({}, *reset_request());
            return;
        }
    }

    // Get the single/default or explicitly requested page.
    auto file = get_file_body(path);
    if (!file.is_open())
    {
        send_not_found();
        return;
    }

    constexpr auto octet_stream = media_type::application_octet_stream;
    send_file(std::move(file), file_media_type(path, octet_stream));
}

// Notifiers (websocket).
// ----------------------------------------------------------------------------

void protocol_html::notify_json(const std::string& type,
    system::json::value&& model, const request& request) NOEXCEPT
{
    BC_ASSERT(stranded() && websocket());
    response response{ status::ok, request.version() };
    response.body() = json_value{ .model =
    {
        { "notify", type },
        { "data", std::move(model) }
    } };
    NOTIFY(std::move(response), handle_complete, _1, error::success);
}

void protocol_html::notify_text(std::string&& hexidecimal,
    const request& request) NOEXCEPT
{
    BC_ASSERT(stranded() && websocket());
    response response{ status::ok, request.version() };
    response.body() = std::move(hexidecimal);
    NOTIFY(std::move(response), handle_complete, _1, error::success);
}

void protocol_html::notify_chunk(system::data_chunk&& bytes,
    const request& request) NOEXCEPT
{
    BC_ASSERT(stranded() && websocket());
    response response{ status::ok, request.version() };
    response.body() = std::move(bytes);
    NOTIFY(std::move(response), handle_complete, _1, error::success);
}

// Utilities.
// ----------------------------------------------------------------------------

// The query of the target is not of its path.
std::filesystem::path protocol_html::to_path(
    const std::string& target) const NOEXCEPT
{
    const auto path = target.substr(zero, target.find('?'));
    return system::to_path(path == "/" ? path + options_.default_ : path);
}

std::filesystem::path protocol_html::to_local_path(
    const std::string& target) const NOEXCEPT
{
    return sanitize_origin(options_.path, from_path(to_path(target)));
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
