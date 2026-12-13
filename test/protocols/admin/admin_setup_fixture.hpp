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
#ifndef LIBBITCOIN_SERVER_TEST_PROTOCOLS_ADMIN_ADMIN_SETUP_FIXTURE
#define LIBBITCOIN_SERVER_TEST_PROTOCOLS_ADMIN_ADMIN_SETUP_FIXTURE

#include "../../test.hpp"
#include "../../mocks/blocks.hpp"

#define ADMIN_ENDPOINT "127.0.0.1"
#define ADMIN_TEST_CREDENTIAL "user:pass:event_subscribe"
#define ADMIN_TEST_AUTHORIZATION "Basic dXNlcjpwYXNz"

struct admin_setup_fixture
{
    using status = network::http::status;
    using initializer = std::function<bool(test::query_t&)>;
    using configurator = std::function<void(server::configuration&)>;

    DELETE_COPY_MOVE(admin_setup_fixture);
    explicit admin_setup_fixture(const initializer& setup,
        const configurator& configure={}, bool start=false);
    ~admin_setup_fixture();

    bool expect_dropped(std::string_view target);
    status get_status(std::string_view target);
    status get_status(std::string_view target, network::http::field name,
        std::string_view value);

    std::string get_text(std::string_view target);
    system::data_chunk get_data(std::string_view target);
    system::json::value get_json(std::string_view target);

    network::code ws_upgrade();
    void ws_send(std::string_view message);
    system::data_chunk ws_receive();
    std::string ws_receive_text();
    system::json::value ws_receive_json();
    std::string ws_get_text(std::string_view message);
    system::json::value ws_get_json(std::string_view message);
    system::data_chunk ws_get_data(std::string_view message);

    // Fire logger message/event (admin stream sources).
    void write(uint8_t level, const std::string& message);
    void fire(uint8_t event_, uint64_t value=zero);
    void fire(uint8_t event_, const network::logger::object& value);

    // Write rig pool rows (admin mining sources), a rig with its worker
    // and their first share.
    database::rig_id add_rig(uint8_t outcome=0, uint32_t time=43);
    database::share_link add_share(database::worker_id worker,
        uint8_t outcome=0, uint32_t time=43);

    // Register a rig with the pool and credit its worker an accepted share
    // of difficulty one, a rejected share and a block, true if settled.
    bool mine();

    // Collect a metrics snapshot after a request round trip, true if
    // collected.
    bool collect();

    // Collect a metrics snapshot, true if collected.
    bool collect_metrics();

protected:
    server::configuration config_;
    test::store_t store_;
    test::query_t query_;

private:
    using string_body = network::http::string_body;
    using string_request = network::http::message<true, string_body>;
    static string_request create_request(std::string_view target);

    using tcp_stream = network::io::socket;
    using websocket_stream = network::ws::client<network::io::socket>;

    void teardown();

    network::logger log_;
    test::bound_server server_;
    network::io::context io{};
    network::io::socket socket_{ io };
    std::optional<websocket_stream> websocket_{};
};

struct admin_ten_block_setup_fixture
  : admin_setup_fixture
{
    inline admin_ten_block_setup_fixture()
      : admin_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        })
    {
    }
};

// Configured with metrics enabled.
struct admin_metrics_setup_fixture
  : admin_setup_fixture
{
    inline admin_metrics_setup_fixture()
      : admin_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](server::configuration& config)
        {
            config.node.metrics.enabled = true;
            config.node.currency_window_minutes = 0;
        }, true)
    {
    }
};

// Configured with the accounting service as the only service.
struct accounting_setup_fixture
  : admin_setup_fixture
{
    inline accounting_setup_fixture()
      : admin_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](server::configuration& config)
        {
            auto& server = config.server;
            server.admin.connections = 0;
            server.native.connections = 0;
            server.accounting.connections = 1;
            server.accounting.binds.emplace_back(
                system::ip::ipv4::loopback(), server.accounting.bind_port);
        })
    {
    }
};

// Configured with a credential scoped to the event_subscribe method.
struct admin_scoped_credential_setup_fixture
  : admin_setup_fixture
{
    inline admin_scoped_credential_setup_fixture()
      : admin_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](server::configuration& config)
        {
            config.server.admin.credentials = { { ADMIN_TEST_CREDENTIAL } };
        })
    {
    }
};

#endif
