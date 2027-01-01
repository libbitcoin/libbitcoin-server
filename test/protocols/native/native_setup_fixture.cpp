/**
 * Copyright (c) 2011-2027 libbitcoin developers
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
#include "native_setup_fixture.hpp"
#include <future>

using namespace system;
namespace http = network::http;
namespace ws = network::ws;

BC_PUSH_WARNING(NO_CONST_CAST)
BC_PUSH_WARNING(NO_REINTERPRET_CAST)

static server::span_value to_span(const std::string_view& text) NOEXCEPT
{
    return
    {
        const_cast<uint8_t*>(reinterpret_cast<const uint8_t*>(text.data())),
        text.size()
    };
}

BC_POP_WARNING()
BC_POP_WARNING()

server::span_value native_pages::css() const NOEXCEPT
{
    return to_span("body{}");
}

server::span_value native_pages::html() const NOEXCEPT
{
    return to_span("<html></html>");
}

server::span_value native_pages::ecma() const NOEXCEPT
{
    return to_span("var x;");
}

server::span_value native_pages::font() const NOEXCEPT
{
    return to_span("font");
}

server::span_value native_pages::icon() const NOEXCEPT
{
    return to_span("icon");
}

const native_pages test_pages{};

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

native_setup_fixture::native_setup_fixture(const initializer& setup,
    const configurator& configure,
    const server::settings::embedded_pages& pages, bool start)
  : config_
    {
        system::chain::selection::mainnet,
        pages,
        test::web_pages
    },
    store_
    {
        [&]() NOEXCEPT -> const database::settings&
        {
            test::configure(config_);
            auto& native = config_.server.native;
            native.binds = { { NATIVE_ENDPOINT } };
            native.connections = 1;
            native.path = "unused";
            native.inactivity_minutes = 1;
            config_.node.delay_inbound = false;
            config_.node.pool.minimum_fee_rate = 99.0;
            config_.database.path = TEST_DIRECTORY;
            if (configure)
                configure(config_);

            config_.database.initialize(config_.bitcoin,
                config_.node.limited_blocks,
                config_.database.envelope.provide_filters,
                config_.node.require_witness,
                config_.node.silent_start_height);
            return config_.database;
        }()
    },
    query_{ store_ }, log_{},
    server_{ query_, config_, log_ }
{
    try
    {
        test::clear(test::directory);
        auto& database_settings = config_.database;
        auto& network_settings = config_.network;

        database_settings.interval_depth = 2;
        network_settings.inbound.connections = 0;
        network_settings.outbound.connections = 0;

        // Create and populate the store.
        auto ec = store_.create([](auto, auto) {});
        BC_REQUIRE_MESSAGE(!ec, ec.message());

        // Settings files are read and derived values packed, as by the executor.
        ec = config_.initialize();
        BC_REQUIRE_MESSAGE(!ec, ec.message());
        test::ephemeral(config_);

        BC_REQUIRE(setup(query_));

        // The node (chasers and address pool), bypassed by default.
        if (start)
        {
            std::promise<code> started{};
            server_.start([&](const code& ec) NOEXCEPT
            {
                started.set_value(ec);
            });

            ec = started.get_future().get();
            BC_REQUIRE_MESSAGE(!ec, ec.message());
        }

        // Run the server.
        std::promise<code> running{};
        server_.run([&](const code& ec) NOEXCEPT
        {
            running.set_value(ec);
        });

        // Block until server is running.
        ec = running.get_future().get();
        BC_REQUIRE_MESSAGE(!ec, ec.message());
        REQUIRE_SUCCESS(socket_, connect, server_.binding());
    }
    catch (...)
    {
        teardown();
        throw;
    }
}

native_setup_fixture::~native_setup_fixture()
{
    network::code ec{};
    if (websocket_.has_value())
    {
        ec = websocket_.value().close(network::ws::close_code::normal);

        // Expected and harmless during fixture teardown:
        // websocket_closed   : normal (graceful handshake).
        // peer_disconnect    : dropped by the server (invalid request test).
        if (ec &&
            ec != network::error::websocket_closed &&
            ec != network::error::peer_disconnect)
        {
            BC_WARN_MESSAGE(false, ec.message());
        }
    }
    else
    {
        socket_.close();
    }

    teardown();
}

void native_setup_fixture::teardown()
{
    server_.close();
    const auto ec = store_.close([](auto, auto){});
    BC_WARN_MESSAGE(!ec, ec.message());
    test::clear(test::directory);
}

BC_POP_WARNING()

native_setup_fixture::string_request
native_setup_fixture::create_request(std::string_view target)
{
    // Build HTTP/1.1 GET string request.
    string_request request{ http::verb::get, target, network::http::version_1_1 };
    request.set(http::field::host, "localhost");
    request.set(http::field::user_agent, "libbitcoin");
    request.keep_alive(true);
    return request;
}

native_setup_fixture::string_request
native_setup_fixture::create_post(std::string_view target,
    std::string_view body, std::string_view type)
{
    string_request request{ http::verb::post, target, network::http::version_1_1 };
    request.set(http::field::host, "localhost");
    request.set(http::field::user_agent, "libbitcoin");
    if (!type.empty())
        request.set(http::field::content_type, type);

    request.body() = std::string{ body };
    request.prepare_payload();
    request.keep_alive(true);
    return request;
}

bool native_setup_fixture::expect_dropped(std::string_view target)
{
    test::write_http(socket_, create_request(target));

    http::flat_buffer buffer{};
    network::code ec{};
    http::message<false, http::string_body> response{};
    http::read(socket_, buffer, response, ec);
    return !!ec;
}

std::pair<std::string, std::string> native_setup_fixture::get_head(
    std::string_view target)
{
    return test::get_head(socket_, target);
}

http::status native_setup_fixture::get_status(std::string_view target)
{
    test::write_http(socket_, create_request(target));

    http::flat_buffer buffer{};
    network::code ec{};
    http::message<false, http::string_body> response{};
    http::read(socket_, buffer, response, ec);
    BC_CHECK_MESSAGE(!ec, ec.message());

    return response.result();
}

http::status native_setup_fixture::get_status(std::string_view target,
    http::field name, std::string_view value)
{
    auto request = create_request(target);
    request.set(name, value);
    test::write_http(socket_, request);

    http::flat_buffer buffer{};
    network::code ec{};
    http::message<false, http::string_body> response{};
    http::read(socket_, buffer, response, ec);
    BC_CHECK_MESSAGE(!ec, ec.message());

    return response.result();
}

native_setup_fixture::string_response native_setup_fixture::get_response(
    std::string_view target, std::string_view origin, uint32_t version)
{
    auto request = create_request(target);
    request.version(version);
    request.keep_alive(true);
    if (!origin.empty())
        request.set(http::field::origin, origin);

    test::write_http(socket_, request);

    http::flat_buffer buffer{};
    network::code ec{};
    string_response response{};
    http::read(socket_, buffer, response, ec);
    BC_CHECK_MESSAGE(!ec, ec.message());
    return response;
}

native_setup_fixture::string_response native_setup_fixture::get_response(
    std::string_view target, http::field name, std::string_view value)
{
    auto request = create_request(target);
    request.set(name, value);
    test::write_http(socket_, request);

    http::flat_buffer buffer{};
    network::code ec{};
    string_response response{};
    http::read(socket_, buffer, response, ec);
    BC_CHECK_MESSAGE(!ec, ec.message());
    return response;
}

std::string native_setup_fixture::get_text(std::string_view target)
{
    test::write_http(socket_, create_request(target));

    http::flat_buffer buffer{};
    network::code ec{};
    http::message<false, http::string_body> response{};
    http::read(socket_, buffer, response, ec);
    BC_CHECK_MESSAGE(!ec, ec.message());
    BC_CHECK_EQUAL(response.result(), http::status::ok);

    return response.body();
}

system::data_chunk native_setup_fixture::get_data(std::string_view target)
{
    test::write_http(socket_, create_request(target));

    http::flat_buffer buffer{};
    network::code ec{};
    http::message<false, http::chunk_body> response{};
    http::read(socket_, buffer, response, ec);
    BC_CHECK_MESSAGE(!ec, ec.message());
    BC_CHECK_EQUAL(response.result(), http::status::ok);

    return system::data_chunk(response.body().cbegin(), response.body().cend());
}

// Network json body does not support reading document of only top-level
// primitive, as it supports streaming and non-streaming,
// so use string buffer and parse explicitly.
system::json::value native_setup_fixture::get_json(std::string_view target)
{
    test::write_http(socket_, create_request(target));

    http::flat_buffer buffer{};
    network::code ec{};
    http::message<false, http::string_body> response{};
    http::read(socket_, buffer, response, ec);
    BC_CHECK_MESSAGE(!ec, ec.message());
    BC_CHECK_EQUAL(response.result(), http::status::ok);

    return test::parse_json(response.body());
}

native_setup_fixture::string_response native_setup_fixture::post_response(
    std::string_view target, std::string_view body, std::string_view type)
{
    test::write_http(socket_, create_post(target, body, type));

    http::flat_buffer buffer{};
    network::code ec{};
    string_response response{};
    http::read(socket_, buffer, response, ec);
    BC_CHECK_MESSAGE(!ec, ec.message());
    return response;
}

network::code native_setup_fixture::ws_upgrade()
{
    network::code ec{};
    BC_CHECK(!websocket_.has_value());

    websocket_.emplace(socket_);
    ec = websocket_.value().handshake("localhost", "/");
    return ec;
}

void native_setup_fixture::ws_send(std::string_view message)
{
    network::code ec{};
    BC_CHECK(websocket_.has_value());

    ec = websocket_.value().write(message);
    BC_CHECK_MESSAGE(!ec, ec.message());
}

data_chunk native_setup_fixture::ws_receive()
{
    http::flat_buffer buffer{};
    network::code ec{};
    BC_CHECK(websocket_.has_value());

    ec = websocket_.value().read(buffer);
    BC_CHECK_MESSAGE(!ec, ec.message());

    const auto data = pointer_cast<uint8_t>(buffer.data().data());
    return { data, std::next(data, buffer.data().size()) };
}

std::string native_setup_fixture::ws_get_text(std::string_view message)
{
    network::code ec{};
    BC_CHECK(websocket_.has_value());

    ec = websocket_.value().write(message);
    BC_CHECK_MESSAGE(!ec, ec.message());

    return to_string(ws_receive());
}

system::json::value native_setup_fixture::ws_get_json(
    std::string_view message)
{
    return test::parse_json(ws_get_text(message));
}

data_chunk native_setup_fixture::ws_get_data(std::string_view message)
{
    network::code ec{};
    BC_CHECK(websocket_.has_value());

    ec = websocket_.value().write(message);
    BC_CHECK_MESSAGE(!ec, ec.message());

    return ws_receive();
}

void native_setup_fixture::notify(node::event_value value)
{
    server_.notify(node::error::success, value);
}

// Events and binding request are ordered by node strand.
void native_setup_fixture::deliver(node::event_value value)
{
    notify(value);
    server_.binding();
}

code native_setup_fixture::submit(const chain::transaction& tx)
{
    std::promise<code> submitted{};
    const auto txs = to_shared(chain::transaction_cptrs{ to_shared(tx) });
    server_.submit(txs, false, [&](const code& ec, size_t) NOEXCEPT
    {
        submitted.set_value(ec);
    });

    return submitted.get_future().get();
}

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

server_node_setup_fixture::server_node_setup_fixture()
  : config_
    {
        system::chain::selection::mainnet,
        test::web_pages,
        test::web_pages
    },
    store_
    {
        [&]() NOEXCEPT -> const database::settings&
        {
            test::configure(config_);
            config_.database.path = TEST_DIRECTORY;
            return config_.database;
        }()
    },
    query_{ store_ }, log_{},
    server_{ query_, config_, log_ }
{
    try
    {
        test::clear(test::directory);
        config_.database.interval_depth = 2;
        config_.node.pool.minimum_fee_rate = 99.0;
        config_.network.inbound.connections = 0;
        config_.network.outbound.connections = 0;

        const auto ec = store_.create([](auto, auto) {});
        BC_REQUIRE_MESSAGE(!ec, ec.message());
    }
    catch (...)
    {
        teardown();
        throw;
    }
}

server_node_setup_fixture::~server_node_setup_fixture()
{
    teardown();
}

void server_node_setup_fixture::teardown()
{
    server_.close();
    const auto ec = store_.close([](auto, auto){});
    BC_WARN_MESSAGE(!ec, ec.message());
    test::clear(test::directory);
}

code server_node_setup_fixture::run(const configurator& configure)
{
    configure(config_);

    const auto ec = config_.initialize();
    BC_REQUIRE_MESSAGE(!ec, ec.message());
    test::ephemeral(config_);
    BC_REQUIRE(test::setup_ten_block_store(query_));

    std::promise<code> running{};
    server_.run([&](const code& ec) NOEXCEPT
    {
        running.set_value(ec);
    });

    return running.get_future().get();
}

BC_POP_WARNING()