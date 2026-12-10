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
#include "electrum_setup_fixture.hpp"
#include <future>

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

electrum_setup_fixture::electrum_setup_fixture(const initializer& setup,
    bool address_index, const configurator& configure, service which)
  : rpc_setup_fixture(setup,
        [which, configure](configuration& config) NOEXCEPT
        {
            // Only the configured service binds.
            const auto sparrow = (which == service::sparrow);
            using electrum_server = server::settings::electrum_server;
            electrum_server& sparrow_base = config.server.sparrow;
            auto& electrum = sparrow ? sparrow_base : config.server.electrum;

            electrum.binds =
            {
                { sparrow ? SPARROW_ENDPOINT : ELECTRUM_ENDPOINT }
            };

            electrum.server_name = "server_name";
            electrum.banner_message = "banner_message";
            config.server.wallet.donate_address_ = "1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa";
            electrum.maximum_subscriptions = 2;
            electrum.maximum_history = 5;
            electrum.maximum_headers = 5;
            electrum.connections = 1;
            electrum.inactivity_minutes = 1;
            electrum.protocol_minimum = { 1, 0 };
            config.node.currency_window_minutes = 0;

            if (configure)
                configure(config);
        }, address_index, true),
    which_{ which }
{
    client_.connect(binding());
}

electrum_setup_fixture::~electrum_setup_fixture()
{
    client_.close();
}

BC_POP_WARNING()

int64_t electrum_setup_fixture::get_error(const std::string& request)
{
    try
    {
        return get(request).at("error").as_object().at("code").as_int64();
    }
    catch (const system::json::exception&)
    {
        return -1;
    }
}

system::json::value electrum_setup_fixture::get(const std::string& request)
{
    return client_.send(request);
}

system::json::value electrum_setup_fixture::receive()
{
    return client_.receive();
}

const server::settings::electrum_server&
electrum_setup_fixture::options() const
{
    using electrum_server = server::settings::electrum_server;
    const electrum_server& sparrow = config_.server.sparrow;
    return which_ == service::sparrow ? sparrow : config_.server.electrum;
}

bool electrum_setup_fixture::verify(const system::json::value& response,
    electrum::version version, network::rpc::code_t id) const
{
    try
    {
        if (response.at("id").as_int64() != id)
            return false;

        // The 1.0 result is the server software string alone.
        if (version == electrum::version::v1_0)
            return response.at("result").is_string() &&
                (response.at("result").as_string() == options().server_name);

        // Assumes server always accepts proposed version.
        const auto& result = response.at("result").as_array();
        return (result.size() == two) &&
            (result.at(0).is_string() && result.at(1).is_string()) &&
            (result.at(0).as_string() == options().server_name) &&
            (result.at(1).as_string() == electrum::version_to_string(version));

    }
    catch (...)
    {
        return false;
    }
}

static std::string version_request(electrum::version version,
    const std::string& name, network::rpc::code_t id)
{
    return std::format(
        R"({{"id":{},"method":"server.version","params":["{}","{}"]}})",
        id, name, electrum::version_to_string(version));
}

bool electrum_setup_fixture::handshake(electrum::version version,
    const std::string& name, network::rpc::code_t id)
{
    return verify(get(version_request(version, name, id) + "\n"), version, id);
}

// http POST.
// ----------------------------------------------------------------------------

system::json::value electrum_setup_fixture::post(const std::string& request)
{
    return client_.post(request);
}

bool electrum_setup_fixture::post_handshake(electrum::version version,
    const std::string& name, network::rpc::code_t id)
{
    return verify(post(version_request(version, name, id)), version, id);
}

rpc_client::status electrum_setup_fixture::post_status(const std::string& request)
{
    return client_.post_status(request);
}

rpc_client::response electrum_setup_fixture::post_response(
    const std::string& request, std::string_view origin, uint32_t version)
{
    return client_.post_response(request, origin, version);
}

system::json::value electrum_setup_fixture::post_authorized(
    const std::string& request, const std::string& username,
    const std::string& password)
{
    return client_.post_authorized(request, username, password);
}

rpc_client::status electrum_setup_fixture::post_status_authorized(
    const std::string& request, const std::string& username,
    const std::string& password)
{
    return client_.post_status_authorized(request, username, password);
}

rpc_client::status electrum_setup_fixture::get_status(std::string_view target)
{
    return client_.get(target).result();
}

rpc_client::status electrum_setup_fixture::options_status(
    std::string_view target)
{
    return client_.options_status(target);
}

// websocket.
// ----------------------------------------------------------------------------

network::code electrum_setup_fixture::ws_upgrade()
{
    return client_.upgrade();
}

network::code electrum_setup_fixture::ws_upgrade(
    const std::string& username, const std::string& password)
{
    return client_.upgrade(username, password);
}

system::json::value electrum_setup_fixture::ws_receive()
{
    return client_.read_frame();
}

system::json::value electrum_setup_fixture::ws_get(const std::string& request)
{
    return client_.frame(request);
}

bool electrum_setup_fixture::ws_handshake(electrum::version version,
    const std::string& name, network::rpc::code_t id)
{
    return verify(ws_get(version_request(version, name, id)), version, id);
}
