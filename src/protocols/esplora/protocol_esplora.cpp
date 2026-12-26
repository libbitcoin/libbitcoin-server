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
#include <bitcoin/server/protocols/protocol_esplora.hpp>

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/parsers/parsers.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using namespace system::json;
using namespace network;
using namespace network::http;
using namespace std::placeholders;

#define CLASS protocol_esplora
#define SUBSCRIBE_ESPLORA(method, ...) \
    subscribe<CLASS>(&CLASS::method, __VA_ARGS__)

// Shared pointers required in handler parameters so closures control lifetime.
BC_PUSH_WARNING(NO_VALUE_OR_CONST_REF_SHARED_PTR)
BC_PUSH_WARNING(SMART_PTR_NOT_NEEDED)
BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

// Start.
// ----------------------------------------------------------------------------

void protocol_esplora::start() NOEXCEPT
{
    BC_ASSERT(stranded());

    if (started())
        return;

    allow("GET");
    allow("POST");

    // Address methods.
    SUBSCRIBE_ESPLORA(handle_get_address, _1, _2, _3, _4, _5);
    SUBSCRIBE_ESPLORA(handle_get_address_txs, _1, _2, _3, _4, _5);
    SUBSCRIBE_ESPLORA(handle_get_address_txs_chain, _1, _2, _3, _4, _5, _6);
    SUBSCRIBE_ESPLORA(handle_get_address_txs_mempool, _1, _2, _3, _4, _5);
    SUBSCRIBE_ESPLORA(handle_get_address_utxo, _1, _2, _3, _4, _5);

    // Transaction methods.
    SUBSCRIBE_ESPLORA(handle_get_tx, _1, _2, _3, _4);
    SUBSCRIBE_ESPLORA(handle_get_tx_status, _1, _2, _3, _4);
    SUBSCRIBE_ESPLORA(handle_get_tx_merkleblock_proof, _1, _2, _3, _4);
    SUBSCRIBE_ESPLORA(handle_get_tx_merkle_proof, _1, _2, _3, _4);
    SUBSCRIBE_ESPLORA(handle_get_tx_outspend, _1, _2, _3, _4, _5);
    SUBSCRIBE_ESPLORA(handle_get_tx_outspends, _1, _2, _3, _4);
    SUBSCRIBE_ESPLORA(handle_broadcast, _1, _2, _3, _4);
    SUBSCRIBE_ESPLORA(handle_broadcast_package, _1, _2, _3, _4, _5, _6);

    // Block methods.
    SUBSCRIBE_ESPLORA(handle_get_block, _1, _2, _3, _4);
    SUBSCRIBE_ESPLORA(handle_get_block_txs, _1, _2, _3, _4, _5);
    SUBSCRIBE_ESPLORA(handle_get_block_header, _1, _2, _3, _4);
    SUBSCRIBE_ESPLORA(handle_get_block_status, _1, _2, _3, _4);
    SUBSCRIBE_ESPLORA(handle_get_block_txids, _1, _2, _3, _4);
    SUBSCRIBE_ESPLORA(handle_get_block_txid, _1, _2, _3, _4, _5);
    SUBSCRIBE_ESPLORA(handle_get_block_height, _1, _2, _3, _4);
    SUBSCRIBE_ESPLORA(handle_get_blocks, _1, _2, _3, _4);
    SUBSCRIBE_ESPLORA(handle_get_tip_height, _1, _2, _3);
    SUBSCRIBE_ESPLORA(handle_get_tip_hash, _1, _2, _3);

    // Mempool methods.
    SUBSCRIBE_ESPLORA(handle_get_mempool, _1, _2, _3);
    SUBSCRIBE_ESPLORA(handle_get_mempool_txids, _1, _2, _3);
    SUBSCRIBE_ESPLORA(handle_get_mempool_recent, _1, _2, _3);
    SUBSCRIBE_ESPLORA(handle_get_fee_estimates, _1, _2, _3);
    protocol_http::start();
}

void protocol_esplora::stopping(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    stopping_.store(true);
    dispatcher_.stop(ec);
    protocol_http::stopping(ec);
}

std::string protocol_esplora::allowed(
    const http::request& request) const NOEXCEPT
{
    rpc::request_t model{};
    if (parse_target(model, request.target()) || !is_active(model.method))
        return protocol_http::allowed(request);

    return takes_body(model.method) ? "POST" : "GET";
}

// Handle get method.
// ----------------------------------------------------------------------------

void protocol_esplora::handle_receive_get(const code& ec,
    const method::get::cptr& get) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (!is_origin_form(get->target()))
    {
        send_bad_target({}, *get);
        return;
    }

    if (!is_allowed_origin(*get, get->version()))
    {
        send_forbidden(*get);
        return;
    }

    if (!is_allowed_host(*get, get->version()))
    {
        send_bad_host(*get);
        return;
    }

    set_request(get);
    if (!try_dispatch_object(*get))
        send_not_found();
}

// Dispatch.
// ----------------------------------------------------------------------------

code protocol_esplora::parse_target(rpc::request_t& out,
    const std::string_view& target) const NOEXCEPT
{
    return esplora_target(out, target);
}

code protocol_esplora::notify_request(const rpc::request_t& model) NOEXCEPT
{
    BC_ASSERT(stranded());
    return dispatcher_.notify(model);
}

bool protocol_esplora::try_dispatch_object(const http::request& request) NOEXCEPT
{
    BC_ASSERT(stranded());

    BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
    const auto target = request.target();
    BC_POP_WARNING()

    rpc::request_t model{};
    if (parse_target(model, target) || !is_active(model.method))
        return false;

    if (takes_body(model.method))
    {
        send_method_not_allowed();
        return true;
    }

    // The credential may be restricted to a subset of interface methods.
    if (!permitted(model.method))
    {
        send_forbidden();
        return true;
    }

    if (notify_request(model))
        send_bad_request();

    return true;
}

void protocol_esplora::handle_receive_post(const code& ec,
    const method::post::cptr& post) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (!is_origin_form(post->target()))
    {
        send_bad_target({}, *post);
        return;
    }

    if (!is_allowed_origin(*post, post->version()))
    {
        send_forbidden(*post);
        return;
    }

    if (!is_allowed_host(*post, post->version()))
    {
        send_bad_host(*post);
        return;
    }

    set_request(post);
    rpc::request_t model{};
    if (parse_target(model, post->target()) || !is_active(model.method))
    {
        send_not_found();
        return;
    }

    if (!takes_body(model.method))
    {
        send_method_not_allowed();
        return;
    }

    const auto& body = post->body();
    if (body.contains<http::string_value>())
    {
        set_body(model, body.get<http::string_value>());
    }
    else if (body.contains<http::json_value>())
    {
        set_body(model, body.get<http::json_value>().model);
    }
    else
    {
        send_bad_request();
        return;
    }

    // The credential may be restricted to a subset of interface methods.
    if (!permitted(model.method))
    {
        send_forbidden();
        return;
    }

    if (notify_request(model))
        send_bad_request();
}

void protocol_esplora::dispatch_websocket(const http::request& request) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (!authorized())
    {
        send_unauthorized(request);
        return;
    }

    if (!request.body().contains<http::string_value>())
    {
        send_not_acceptable(request);
        return;
    }

    // A body-bearing target is delimited from its body by the first newline.
    const auto frame = request.body().get<http::string_value>();
    const auto split = frame.find('\n');

    rpc::request_t model{};
    const auto target = frame.substr(zero, split);
    if (parse_target(model, target) || !is_active(model.method))
    {
        send_not_found(request);
        return;
    }

    if (takes_body(model.method))
    {
        if (split == std::string::npos)
        {
            send_bad_request(request);
            return;
        }

        set_body(model, frame.substr(add1(split)));
    }

    // The credential may be restricted to a subset of interface methods.
    if (!permitted(model.method))
    {
        send_forbidden(request);
        return;
    }

    if (notify_request(model))
        send_bad_request(request);
}

bool protocol_esplora::takes_body(const std::string& method) NOEXCEPT
{
    return
        method == interface::broadcast::name ||
        method == interface::broadcast_package::name;
}

void protocol_esplora::set_body(rpc::request_t& model,
    const std::string& body) NOEXCEPT
{
    using object_t = network::rpc::object_t;
    if (model.method == interface::broadcast::name)
    {
        std::get<object_t>(model.params.value())["transaction"] = body;
        return;
    }

    code ec{};
    const auto parsed = system::json::parse(body, ec);
    set_body(model, ec ? system::json::value{} : parsed);
}

// A transaction body is text, so a json body is presented as an empty
// transaction, and a malformed package body as an empty package.
void protocol_esplora::set_body(rpc::request_t& model,
    const system::json::value& body) NOEXCEPT
{
    using object_t = network::rpc::object_t;
    auto& params = std::get<object_t>(model.params.value());
    if (model.method == interface::broadcast::name)
    {
        params["transaction"] = std::string{};
        return;
    }

    network::rpc::array_t transactions{};
    if (body.is_array())
    {
        for (const auto& item: body.as_array())
        {
            if (!item.is_string())
            {
                transactions.clear();
                break;
            }

            transactions.emplace_back(std::string{ item.as_string() });
        }
    }

    params["transactions"] = std::move(transactions);
}

// Senders.
// ----------------------------------------------------------------------------

void protocol_esplora::send_rejected(const code& reason) NOEXCEPT
{
    BC_ASSERT(stranded());
    auto response = to_response(status::bad_request);
    const auto media = from_media_type(media_type::text_plain);
    response.set(field::content_type, media);
    response.body() = reason.message();
    response.prepare_payload();
    SEND(std::move(response), handle_complete, _1, error::success);
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
