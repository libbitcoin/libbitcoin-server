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
#include "admin_setup_fixture.hpp"
#include <future>

using namespace system;
namespace http = network::http;
namespace ws = network::ws;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

admin_setup_fixture::admin_setup_fixture(const initializer& setup,
    const configurator& configure, bool start)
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
        auto& database_settings = config_.database;
        auto& network_settings = config_.network;
        auto& node_settings = config_.node;
        auto& server_settings = config_.server;
        auto& admin = server_settings.admin;

        admin.binds = { { ADMIN_ENDPOINT } };
        admin.connections = 1;
        admin.path = "unused";
        admin.inactivity_minutes = 1;
        database_settings.interval_depth = 2;
        node_settings.pool.minimum_fee_rate = 99.0;
        network_settings.inbound.connections = 0;
        network_settings.outbound.connections = 0;
        if (configure)
            configure(config_);

        // Create and populate the store.
        auto ec = store_.create([](auto, auto) {});
        BC_REQUIRE_MESSAGE(!ec, ec.message());

        // Settings files are read and derived values packed, as by the executor.
        ec = config_.initialize();
        BC_REQUIRE_MESSAGE(!ec, ec.message());
        test::ephemeral(config_);

        setup(query_);

        // Start the node (chasers), as the server does before running.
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

admin_setup_fixture::~admin_setup_fixture()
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

void admin_setup_fixture::teardown()
{
    server_.close();
    const auto ec = store_.close([](auto, auto){});
    BC_WARN_MESSAGE(!ec, ec.message());
    test::clear(test::directory);
}

BC_POP_WARNING()

admin_setup_fixture::string_request
admin_setup_fixture::create_request(std::string_view target)
{
    // Build HTTP/1.1 GET string request.
    string_request request{ http::verb::get, target, network::http::version_1_1 };
    request.set(http::field::host, "localhost");
    request.set(http::field::user_agent, "libbitcoin");
    request.keep_alive(true);
    return request;
}

bool admin_setup_fixture::expect_dropped(std::string_view target)
{
    test::write_http(socket_, create_request(target));

    http::flat_buffer buffer{};
    network::code ec{};
    http::message<false, http::string_body> response{};
    http::read(socket_, buffer, response, ec);
    return !!ec;
}

http::status admin_setup_fixture::get_status(std::string_view target)
{
    test::write_http(socket_, create_request(target));

    http::flat_buffer buffer{};
    network::code ec{};
    http::message<false, http::string_body> response{};
    http::read(socket_, buffer, response, ec);
    BC_CHECK_MESSAGE(!ec, ec.message());

    return response.result();
}

http::status admin_setup_fixture::get_status(std::string_view target,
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

std::string admin_setup_fixture::get_text(std::string_view target)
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

system::data_chunk admin_setup_fixture::get_data(std::string_view target)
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
system::json::value admin_setup_fixture::get_json(std::string_view target)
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

network::code admin_setup_fixture::ws_upgrade()
{
    network::code ec{};
    BC_CHECK(!websocket_.has_value());

    websocket_.emplace(socket_);
    ec = websocket_.value().handshake("localhost", "/");
    return ec;
}

void admin_setup_fixture::ws_send(std::string_view message)
{
    network::code ec{};
    BC_CHECK(websocket_.has_value());

    ec = websocket_.value().write(message);
    BC_CHECK_MESSAGE(!ec, ec.message());
}

data_chunk admin_setup_fixture::ws_receive()
{
    http::flat_buffer buffer{};
    network::code ec{};
    BC_CHECK(websocket_.has_value());

    ec = websocket_.value().read(buffer);
    BC_CHECK_MESSAGE(!ec, ec.message());

    const auto data = pointer_cast<uint8_t>(buffer.data().data());
    return { data, std::next(data, buffer.data().size()) };
}

std::string admin_setup_fixture::ws_receive_text()
{
    return to_string(ws_receive());
}

system::json::value admin_setup_fixture::ws_receive_json()
{
    return test::parse_json(ws_receive_text());
}

std::string admin_setup_fixture::ws_get_text(std::string_view message)
{
    network::code ec{};
    BC_CHECK(websocket_.has_value());

    ec = websocket_.value().write(message);
    BC_CHECK_MESSAGE(!ec, ec.message());

    return to_string(ws_receive());
}

system::json::value admin_setup_fixture::ws_get_json(
    std::string_view message)
{
    return test::parse_json(ws_get_text(message));
}

data_chunk admin_setup_fixture::ws_get_data(std::string_view message)
{
    network::code ec{};
    BC_CHECK(websocket_.has_value());

    ec = websocket_.value().write(message);
    BC_CHECK_MESSAGE(!ec, ec.message());

    return ws_receive();
}

void admin_setup_fixture::write(uint8_t level, const std::string& message)
{
    log_.write(level) << message;
}

void admin_setup_fixture::fire(uint8_t event_, uint64_t value)
{
    log_.fire(event_, value);
}

void admin_setup_fixture::fire(uint8_t event_,
    const network::logger::object& value)
{
    log_.fire(event_, value);
}

// A share of difficulty one at the time, of (or over) the top block.
static database::table::share::record to_share(test::query_t& query,
    uint8_t outcome, uint32_t time)
{
    database::table::share::record row{};
    row.target = 0x1d00ffff;
    row.time = time;
    row.outcome_ = outcome;
    row.header_fk = query.to_confirmed(9).value;
    return row;
}

// An active stratum v1 rig over tcp, with its worker (of the same id) and
// their first share.
database::rig_id admin_setup_fixture::add_rig(uint8_t outcome,
    uint32_t time)
{
    const network::config::address address{ "1.2.3.4:5" };
    const std::string client{ "client" };
    const std::string name{ "worker" };
    database::table::rig::record rig{};
    rig.connected = 42;
    rig.service_ = database::table::rig::service::stratum_v1;
    rig.transport_ = database::table::rig::transport::tcp;
    rig.address = address.ip();
    rig.port = address.port();
    std::copy_n(client.begin(), client.size(), rig.client.begin());
    database::table::worker::record worker{};
    std::copy_n(name.begin(), name.size(), worker.name.begin());

    database::share_link share{};
    const auto id = system::possible_narrow_cast<database::rig_id>(
        query_.rig_records());
    query_.rig.set_rig(share, id, id, rig, worker,
        to_share(query_, outcome, time));
    return id;
}

database::share_link admin_setup_fixture::add_share(
    database::worker_id worker, uint8_t outcome, uint32_t time)
{
    return query_.rig.set_share(worker, to_share(query_, outcome, time));
}

// Mainnet block 10 (the next block of the store), as the miner's block.
static node::mining_pool::work to_block10(test::query_t& query)
{
    using pool = node::mining_pool;
    auto data = base16_chunk(
        "010000000508085c47cc849eb80ea905cc7800a3be674ffc57263cf210c59d8d"
        "00000000112ba175a1e04b14ba9e7ea5f76ab640affeef5ec98173ac9799a852"
        "fa39add320cd6649ffff001d1e2de565"
        "01"
        "01000000010000000000000000000000000000000000000000000000000000"
        "000000000000ffffffff0704ffff001d0136ffffffff0100f2052a0100000043"
        "4104fcc2888ca91cf0103d8c5797c256bf976e81f280205d002d85b9b622ed1a"
        "6f820866c7b5fe12285cfa78c035355d752fc94a398b67597dc4fbb5b3868164"
        "25ddac00000000");

    const auto header = std::make_shared<const chain::header>(data);
    return
    {
        header->bits(), query.to_confirmed(9), true, false,
        std::make_shared<const pool::solution>(pool::solution
        {
            header, std::make_shared<const chain::view::block>(
                std::move(data), true), {}, {}
        })
    };
}

// A rig registered with the share of a block found, and a share rejected.
bool admin_setup_fixture::mine()
{
    using pool = node::mining_pool;

    using ids = std::pair<database::rig_id, database::worker_id>;
    std::promise<ids> registered{};
    const pool::registration identity
    {
        pool::service_t::stratum_v1, pool::transport_t::tcp,
        network::config::address{ "1.2.3.4:5" }, "client", {}, 42, 0
    };

    server_.register_rig(identity, { "worker", null_hash }, to_block10(query_),
        [&](const code&, database::rig_id link,
            database::worker_id worker) NOEXCEPT
        {
            registered.set_value({ link, worker });
        });

    const auto [rig, worker] = registered.get_future().get();
    server_.reject_share(rig, worker, node::mining_pool::rejection::stale);

    std::promise<code> settled{};
    server_.get_tally([&](const code& ec, const pool::tally&) NOEXCEPT
    {
        settled.set_value(ec);
    });

    return !settled.get_future().get();
}

// The round trip completes the accept of the admin channel.
bool admin_setup_fixture::collect()
{
    get_status("/v1/metrics?format=text");
    return collect_metrics();
}

bool admin_setup_fixture::collect_metrics()
{
    using snapshot = node::chaser_metrics::snapshot_cptr;
    std::promise<bool> collected{};
    server_.collect_metrics([&](const code& ec,
        const snapshot& value) NOEXCEPT
    {
        collected.set_value(!ec && value);
    });

    return collected.get_future().get();
}