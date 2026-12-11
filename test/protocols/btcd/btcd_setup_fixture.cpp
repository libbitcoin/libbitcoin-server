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
#include "../../test.hpp"
#include "../../mocks/blocks.hpp"
#include "btcd_setup_fixture.hpp"
#include <future>
#include <sstream>

using namespace system;
namespace http = network::http;
namespace ws = network::ws;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

btcd_setup_fixture::btcd_setup_fixture(const initializer& setup,
    bool address_index, const configurator& configure, bool start)
  : rpc_setup_fixture(setup,
        [configure](configuration& config) NOEXCEPT
        {
            auto& btcd = config.server.btcd;
            btcd.binds = { { BTCD_ENDPOINT } };

            // 2: ws connection, plus plain one used by http_rpc or tcp_rpc.
            btcd.connections = 2;
            btcd.inactivity_minutes = 1;

            if (configure)
                configure(config);
        }, address_index, start)
{
    const auto endpoint = binding();
    client_.connect(endpoint);
    const auto ec = client_.upgrade();
    BC_REQUIRE_MESSAGE(!ec, ec.message());

    other_.connect(endpoint);
}

btcd_setup_fixture::~btcd_setup_fixture()
{
    client_.close();
    other_.close();
}

BC_POP_WARNING()

static std::string body_of(int id, std::string_view method,
    std::string_view params)
{
    std::ostringstream body{};
    body << R"({"jsonrpc":"1.0","id":)" << id
         << R"(,"method":")" << method
         << R"(","params":)" << params << "}";
    return body.str();
}

system::json::value btcd_setup_fixture::rpc(std::string_view method,
    std::string_view params)
{
    return client_.frame(body_of(request_id_++, method, params), true);
}

void btcd_setup_fixture::send(std::string_view method,
    std::string_view params)
{
    client_.write_frame(body_of(request_id_++, method, params));
}

// The params of a negotiateversion request for exactly the version.
static std::string negotiation(server::bitcoind::version version)
{
    const auto value = std::to_string(to_value(version));
    return "[" + value + "," + value + "]";
}

// The negotiateversion response negotiated exactly the version.
static bool negotiated(const system::json::value& response,
    server::bitcoind::version version)
{
    try
    {
        return response.at("result").as_int64() == to_value(version);
    }
    catch (...)
    {
        return false;
    }
}

bool btcd_setup_fixture::negotiate(
    server::bitcoind::version version)
{
    return negotiated(rpc("negotiateversion", negotiation(version)), version);
}

int64_t btcd_setup_fixture::rpc_error(std::string_view method,
    std::string_view params)
{
    try
    {
        return rpc(method, params).at("error").as_object().at("code")
            .as_int64();
    }
    catch (const system::json::exception&)
    {
        return -1;
    }
}

bool btcd_setup_fixture::authenticate(const std::string& username,
    const std::string& password)
{
    constexpr auto request = R"(["{}","{}"])";
    const auto response = rpc("authenticate",
        std::format(request, username, password));

    try
    {
        return response.at("error").is_null();
    }
    catch (const system::json::exception&)
    {
        return false;
    }
}

system::json::value btcd_setup_fixture::receive_notification(bool checked)
{
    return client_.read_frame(checked);
}

// Raw json on plain socket, which server detects and downgrades to
// newline-delimited json-rpc stream. Mutually exclusive with http_rpc, as
// detection is latched on first read of connection.
system::json::value btcd_setup_fixture::tcp_rpc(std::string_view method,
    std::string_view params)
{
    return other_.send(body_of(http_request_id_++, method, params) + "\n");
}

system::json::value btcd_setup_fixture::http_rpc(std::string_view method,
    std::string_view params, bool checked)
{
    return other_.post(body_of(http_request_id_++, method, params), "/",
        checked);
}

network::http::status btcd_setup_fixture::http_rpc_status(
    std::string_view method, std::string_view params)
{
    return other_.post_status(body_of(http_request_id_++, method, params));
}

system::json::value btcd_setup_fixture::http_body(std::string_view body)
{
    return other_.post(std::string{ body });
}

network::http::status btcd_setup_fixture::http_body_status(
    std::string_view body)
{
    return other_.post_status(std::string{ body });
}

void btcd_setup_fixture::ws_notify(std::string_view body)
{
    client_.write_frame(body);
}

system::json::value btcd_setup_fixture::http_rpc(std::string_view method,
    std::string_view params, const std::string& username,
    const std::string& password)
{
    return other_.post_authorized(body_of(http_request_id_++, method, params),
        username, password);
}

