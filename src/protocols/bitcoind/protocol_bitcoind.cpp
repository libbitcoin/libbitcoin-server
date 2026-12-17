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
#include <bitcoin/server/protocols/protocol_bitcoind.hpp>

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/interfaces.hpp>
#include <bitcoin/server/parsers/parsers.hpp>
#include <bitcoin/server/serializers/serializers.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

#define CLASS protocol_bitcoind

using namespace system;
using namespace network;
using namespace network::rpc;
using namespace network::messages;
using namespace std::placeholders;
using namespace system::json;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
BC_PUSH_WARNING(SMART_PTR_NOT_NEEDED)
BC_PUSH_WARNING(NO_VALUE_OR_CONST_REF_SHARED_PTR)

void protocol_bitcoind::start() NOEXCEPT
{
    BC_ASSERT(stranded());

    if (started())
        return;

    allow("OPTIONS");
    allow("POST");
    protocol_http::start();
}

// Terminal dispatch.
// ----------------------------------------------------------------------------
// Attached to channel after subgroup protocols, which claim requests defined by
// their interfaces. Defaults are sent here exactly once and only when no
// subgroup has claimed request.

// Claimed by rest (when attached), otherwise disallowed.
void protocol_bitcoind::handle_receive_get(const code& ec,
    const http::method::get::cptr& get) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (claimed())
        return;

    send_method_not_allowed(*get);
}

void protocol_bitcoind::handle_receive_head(const code& ec,
    const http::method::head::cptr& head) NOEXCEPT
{
    BC_ASSERT(stranded());
    handle_receive_get(ec, http::method::tag_request<http::verb::get>(head));
}

// Handled here for rpc and derived rest protocol.
void protocol_bitcoind::handle_receive_options(const code& ec,
    const options_verb::cptr& options) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    // Enforce http host header (if any hosts are configured).
    if (!is_allowed_host(*options, options->version()))
    {
        send_bad_host(*options);
        return;
    }

    // Enforce http origin policy (if any origins are configured).
    if (!is_allowed_origin(*options, options->version()))
    {
        send_forbidden(*options);
        return;
    }

    send_ok(*options);
}

// The subgroup protocols handle claimed posts.
void protocol_bitcoind::handle_receive_post(const code& ec,
    const post::cptr& post) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    // A subgroup protocol has claimed (and responds to) the request.
    if (claimed())
        return;

    // Enforce http host header (if any hosts are configured).
    if (!is_allowed_host(*post, post->version()))
    {
        send_bad_host(*post);
        return;
    }

    // Enforce http origin policy (if any origins are configured).
    if (!is_allowed_origin(*post, post->version()))
    {
        send_forbidden(*post);
        return;
    }

    // Endpoint accepts only json-rpc posts.
    if (!post->body().contains<request>())
    {
        send_bad_request(*post);
        return;
    }

    // Get parsed json-rpc request object (v1 or v2, singleton or batch).
    // v2 missing id is a notification (no response object is sent).
    // v1 null id is also a notification, but bitcoind answers (non-compliant).
    const auto& message = post->body().get<request>().message;

    // Cache request context for response building (version + id).
    set_rpc_request(message.jsonrpc, message.id, post);

    // The credential may be restricted to a subset of interface methods.
    if (!permitted(message.method))
    {
        send_forbidden();
        return;
    }

    // No subgroup interface defines the method.
    send_error(error::bitcoind::method_not_found);
}

// Websocket transport of interface: subgroup protocols handle claimed frames,
// all others are answered here.
void protocol_bitcoind::dispatch_websocket(
    const network::http::request& request) NOEXCEPT
{
    BC_ASSERT(stranded());

    // A subgroup protocol has claimed (and responds to) the request.
    if (claimed())
        return;

    // Websocket frames are parsed as json-rpc requests (channel body type).
    if (!request.body().contains<rpc::request>())
    {
        stop(error::invalid_argument);
        return;
    }

    const auto& message = request.body().get<rpc::request>().message;

    // Cache request context for response building (version + id).
    set_rpc_request(message);

    // ws frames carry no headers, so ws authorization is enforced here, not by
    // channel (established by basic auth on upgrade request). Credential may be
    // restricted to a subset of interface methods.
    if (!authorized() || !permitted(message.method))
    {
        const code unauthorized{ network::error::unauthorized };
        send_error(unauthorized, unauthorized);
        return;
    }

    // No subgroup interface defines the method.
    send_error(error::bitcoind::method_not_found);
}

// Help.
// ----------------------------------------------------------------------------

// Protocols register their served names with the channel upon start.
std::string protocol_bitcoind::help_names() const NOEXCEPT
{
    return methods();
}

// Senders.
// ----------------------------------------------------------------------------

void protocol_bitcoind::send_error(const code& ec) NOEXCEPT
{
    send_error(ec, value_option{});
}

void protocol_bitcoind::send_error(const code& ec,
    const code& close_reason) NOEXCEPT
{
    BC_ASSERT(stranded());
    send_rpc(
    {
        .jsonrpc = version_,
        .id = id_,
        .error = result_t
        {
            .code = ec.value(),
            .message = ec.message()
        }
    }, close_reason);
}

void protocol_bitcoind::send_error(const code& ec,
    value_option&& error) NOEXCEPT
{
    BC_ASSERT(stranded());
    send_rpc(
    {
        .jsonrpc = version_,
        .id = id_,
        .error = result_t
        {
            .code = ec.value(),
            .message = ec.message(),
            .data = std::move(error)
        }
    });
}

void protocol_bitcoind::send_error_message(const code& ec,
    std::string&& message) NOEXCEPT
{
    BC_ASSERT(stranded());
    send_rpc(
    {
        .jsonrpc = version_,
        .id = id_,
        .error = result_t
        {
            .code = ec.value(),
            .message = std::move(message)
        }
    });
}

void protocol_bitcoind::send_text(std::string&& hexidecimal) NOEXCEPT
{
    BC_ASSERT(stranded());
    send_result(std::move(hexidecimal));
}

// The result is the final member of the response text.
constexpr std::string_view result_tail{ "\"}" };

// Hex is written into its place in response text, which is written into socket
// buffer. Responses framed by model receive hex as a string result.
bool protocol_bitcoind::send_hex(size_t size, hex_writer&& writer) NOEXCEPT
{
    BC_ASSERT(stranded());
    std::string head{};
    if (!text_envelope(head))
    {
        std::string out(size, '\0');
        if (!writer(out))
            return false;

        send_text(std::move(out));
        return true;
    }

    const auto total = head.size() + size + result_tail.size();
    reset_rpc_context();
    send_stream(total, [head = std::move(head), size,
        writer = std::move(writer)](const data_slab& out) NOEXCEPT
    {
        const auto hex = std::copy(head.begin(), head.end(), out.begin());
        const auto end = std::next(hex, size);
        std::copy(result_tail.begin(), result_tail.end(), end);
        return writer({ hex, end });
    }, http::media_type::application_json);

    return true;
}

// private
// Batch parts, notifications, ws frames and tcp messages are framed by model.
bool protocol_bitcoind::text_envelope(std::string& head) const NOEXCEPT
{
    BC_ASSERT(stranded());
    const auto& request = get_request();
    if (websocket() || downgraded() || !request ||
        ((version_ == version::v2) && !id_.has_value()) ||
        !request->body().contains<rpc::request>())
        return false;

    const auto& body = request->body().get<rpc::request>();
    if (body.batch || body.changed)
        return false;

    // The result is serialized here as an empty string.
    auto envelope = serialize(value_from(response_t
    {
        .jsonrpc = version_,
        .id = id_,
        .result = std::string{}
    }));

    if (!envelope.ends_with("\"\"}"))
        return false;

    envelope.resize(envelope.size() - result_tail.size());
    head = std::move(envelope);
    return true;
}

void protocol_bitcoind::send_result(value_option&& result) NOEXCEPT
{
    BC_ASSERT(stranded());
    send_rpc(
    {
        .jsonrpc = version_,
        .id = id_,
        .result = std::move(result)
    });
}

// private
void protocol_bitcoind::send_rpc(response_t&& model) NOEXCEPT
{
    send_rpc(std::move(model), error::success);
}

void protocol_bitcoind::send_rpc(response_t&& model,
    const code& close_reason) NOEXCEPT
{
    BC_ASSERT(stranded());
    using namespace http;
    static const auto json = from_media_type(media_type::application_json);

    // A v2 request without an id is a notification (no response object).
    const auto notification = (model.jsonrpc == version::v2) &&
        !model.id.has_value();

    // ws frames and a tcp downgrade carry no http envelope.
    if (websocket() || downgraded())
    {
        reset_rpc_context();
        if (notification)
        {
            if (close_reason)
                stop(close_reason);

            return;
        }

        http::response message{ status::ok, 11 };
        message.set(field::content_type, json);
        message.body() = rpc::response{ {}, std::move(model) };
        message.prepare_payload();
        SEND(std::move(message), handle_complete, _1, close_reason);
        return;
    }

    const auto& body = get_request()->body().get<rpc::request>();
    const auto batched = body.batch || body.changed;
    reset_rpc_context();

    // A batched notification is sent unwritten (response parts are sequenced).
    if (notification && !batched)
    {
        auto message = to_response(status::no_content);
        SEND(std::move(message), handle_complete, _1, close_reason);
        return;
    }

    const auto statused = options().error_status && !batched;
    const auto code = statused ? channel_t::to_status(model) : status::ok;
    auto message = to_response(code);
    message.set(field::content_type, json);
    message.body() = rpc::response{ {}, std::move(model) };
    message.prepare_payload();
    SEND(std::move(message), handle_complete, _1, close_reason);
}

// protected
void protocol_bitcoind::set_rpc_request(version version,
    const id_option& id, const http::request_cptr& request) NOEXCEPT
{
    BC_ASSERT(stranded());
    id_ = id;
    version_ = version;
    set_request(request);
}

// protected
void protocol_bitcoind::set_rpc_request(const request_t& message) NOEXCEPT
{
    BC_ASSERT(stranded());
    id_ = message.id;
    version_ = message.jsonrpc;
}

// private
void protocol_bitcoind::reset_rpc_context() NOEXCEPT
{
    BC_ASSERT(stranded());
    id_.reset();
    version_ = version::undefined;
}

// Utility (redundant with protocol_electrum).
// ----------------------------------------------------------------------------

system::json::value protocol_bitcoind::script_public_key(
    const chain::script& script) const NOEXCEPT
{
    return to_script_public_key(script, p2kh_, p2sh_, witness_, flags_);
}

void protocol_bitcoind::inject_scripts(system::json::object& out,
    const chain::transaction& tx) const NOEXCEPT
{
    inject_tx_scripts(out, tx, p2kh_, p2sh_, witness_);
}

void protocol_bitcoind::inject_context(system::json::object& out,
    const database::tx_link& link) const NOEXCEPT
{
    inject_tx_context(out, archive(), link);
}

// Diagnostic row capture.
// ----------------------------------------------------------------------------

diagnostics::collector protocol_bitcoind::to_collector(
    const diagnostics::rows_ptr& captured) NOEXCEPT
{
    return BIND(handle_row, _1, captured);
}

void protocol_bitcoind::handle_row(diagnostics::row&& value,
    const diagnostics::rows_ptr& captured) NOEXCEPT
{
    POST(do_add_row, std::move(value), captured);
}

void protocol_bitcoind::do_add_row(const diagnostics::row& value,
    const diagnostics::rows_ptr& captured) NOEXCEPT
{
    BC_ASSERT(stranded());

    BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
    captured->push_back(value);
    BC_POP_WARNING()
}

// Totals capture.
// ----------------------------------------------------------------------------

network::net::channel_notifier protocol_bitcoind::to_once() NOEXCEPT
{
    return [](const code&, const network::channel::ptr& channel) NOEXCEPT
    {
        return !is_null(channel);
    };
}

code protocol_bitcoind::to_parameter_error(const code& ec) const NOEXCEPT
{
    return error::bitcoind::parameter_error(ec);
}

code protocol_bitcoind::to_hex_error(const code& ec) const NOEXCEPT
{
    return ec;
}

void protocol_bitcoind::handle_dispatch_fault(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (const auto answer = to_parameter_error(ec))
        send_error(answer);
    else
        stop(ec);
}

void protocol_bitcoind::capture_totals(totals_handler&& handler) NOEXCEPT
{
    const auto captured = to_shared<diagnostics::rows>();
    const auto complete = emplace_shared<diagnostics::race>(
        BIND(handle_captured_totals, _1, captured, std::move(handler)));

    BROADCAST(diagnostics, to_shared<diagnostics>(complete,
        to_collector(captured), diagnostics::target::all));
}

void protocol_bitcoind::handle_captured_totals(const code&,
    const diagnostics::rows_ptr& captured,
    const totals_handler& handler) NOEXCEPT
{
    if (stopped())
        return;

    fetch_totals(BIND(handle_fetch_totals, _1, _2, captured, handler));
}

void protocol_bitcoind::handle_fetch_totals(const code& ec,
    const net::totals::cptr& totals, const diagnostics::rows_ptr& captured,
    const totals_handler& handler) NOEXCEPT
{
    if (stopped())
        return;

    POST(do_invoke_totals, ec, totals, captured, handler);
}

// Active channel is counted by its captured row, closed channel by accumulated
// totals, which are read with active identifiers.
void protocol_bitcoind::do_invoke_totals(const code& ec,
    const net::totals::cptr& totals, const diagnostics::rows_ptr& captured,
    const totals_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        handler(ec, zero, zero);
        return;
    }

    auto sent = totals->sent;
    auto received = totals->received;

    for (const auto& row: *captured)
    {
        if (contains(totals->actives, row.identifier))
        {
            sent = ceilinged_add(sent, row.bytes_sent);
            received = ceilinged_add(received, row.bytes_received);
        }
    }

    handler(error::success, sent, received);
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
