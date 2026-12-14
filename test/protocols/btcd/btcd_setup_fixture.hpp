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
#ifndef LIBBITCOIN_SERVER_TEST_PROTOCOLS_BTCD_BTCD_SETUP_FIXTURE
#define LIBBITCOIN_SERVER_TEST_PROTOCOLS_BTCD_BTCD_SETUP_FIXTURE

#include "../../test.hpp"
#include "../fixture/rpc_client.hpp"
#include "../fixture/rpc_setup_fixture.hpp"
#include "../../mocks/blocks.hpp"

#define BTCD_ENDPOINT "127.0.0.1"
#define BTCD_TEST_USERNAME "user"
#define BTCD_TEST_PASSWORD "pass"
#define BTCD_TEST_SCOPED_METHOD "session"

struct btcd_setup_fixture
  : rpc_setup_fixture
{
    using initializer = std::function<bool(test::query_t&)>;
    using configurator = std::function<void(configuration&)>;

    DELETE_COPY_MOVE(btcd_setup_fixture);

    explicit btcd_setup_fixture(const initializer& setup,
        bool address_index=true, const configurator& configure={},
        bool start=false);
    ~btcd_setup_fixture();

    // JSON-RPC 1.0 over websocket. params is raw json array. Returns parsed
    // json-rpc response object (result/error).
    system::json::value rpc(std::string_view method,
        std::string_view params = "[]");

    // JSON-RPC 1.0 request over websocket, its response read as a frame.
    void send(std::string_view method, std::string_view params = "[]");

    // As rpc(), returning the response's error code (-1 if not an error).
    int64_t rpc_error(std::string_view method,
        std::string_view params = "[]");

    // Negotiate exactly the interface version, as the channel opener.
    bool negotiate(server::bitcoind::version version);

    // Authorize connection (btcd's in-band credential method), for tests that
    // require it as precondition -- mirrors electrum's handshake().
    bool authenticate(const std::string& username=BTCD_TEST_USERNAME,
        const std::string& password=BTCD_TEST_PASSWORD);

    // JSON-RPC 2.0 over plain HTTP POST to "/" (a separate connection from
    // the ws one rpc() uses).
    // JSON-RPC 2.0 over raw tcp (no http), which downgrades the connection.
    // Returns the parsed json-rpc response object, or {"dropped":true}.
    system::json::value tcp_rpc(std::string_view method,
        std::string_view params="[]");

    system::json::value http_rpc(std::string_view method,
        std::string_view params = "[]", bool checked=true);

    // As http_rpc(), returning only the http status.
    network::http::status http_rpc_status(std::string_view method,
        std::string_view params="[]");

    // JSON-RPC over HTTP POST to "/" with a raw body (e.g. a batch).
    system::json::value http_body(std::string_view body);

    // As http_body(), returning only the http status.
    network::http::status http_body_status(std::string_view body);

    // Write a raw frame to the websocket (no response is read).
    void ws_notify(std::string_view body);

    // As http_rpc(), with basic authorization.
    system::json::value http_rpc(std::string_view method,
        std::string_view params, const std::string& username,
        const std::string& password);

    // Read one further (unprompted) server push, e.g. blockconnected
    // notification. Returns parsed json-rpc notification object.
    system::json::value receive_notification(bool checked=true);

private:
    // The ws connection, plus the plain one used by http_rpc or tcp_rpc.
    rpc_client client_{ io_ };
    rpc_client other_{ io_ };
    int http_request_id_{};
    int request_id_{};
};

struct btcd_ten_block_setup_fixture
  : btcd_setup_fixture
{
    inline btcd_ten_block_setup_fixture()
      : btcd_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        })
    {
    }
};

// Started over a regtest genesis store.
struct btcd_regtest_setup_fixture
  : btcd_setup_fixture
{
    inline btcd_regtest_setup_fixture()
      : btcd_setup_fixture([](test::query_t& query)
        {
            using namespace system::chain;
            const system::settings regtest{ selection::regtest };
            return query.initialize(regtest.genesis_block);
        }, true, [](configuration& config)
        {
            using namespace system::chain;
            config.bitcoin = system::settings{ selection::regtest };
            config.node.currency_window_minutes = 0;
        }, true)
    {
    }
};

struct btcd_rival_setup_fixture
  : btcd_setup_fixture
{
    inline btcd_rival_setup_fixture()
      : btcd_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_rival_address_store(query);
        })
    {
    }
};

// Configured with unscoped credential -- for tests that exercise in-band
// 'authenticate' call itself (success, wrong-password rejection, calling
// another method before authenticating).
struct btcd_credentialed_setup_fixture
  : btcd_setup_fixture
{
    inline btcd_credentialed_setup_fixture()
      : btcd_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, true, [](configuration& config)
        {
            config.server.btcd.credentials =
            {
                { BTCD_TEST_USERNAME ":" BTCD_TEST_PASSWORD }
            };
        })
    {
    }
};

// As credentialed, with a one second authorize timeout.
struct btcd_authorize_timeout_setup_fixture
  : btcd_setup_fixture
{
    inline btcd_authorize_timeout_setup_fixture()
      : btcd_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, true, [](configuration& config)
        {
            config.server.btcd.authorize_timeout_seconds = 1;
            config.server.btcd.credentials =
            {
                { BTCD_TEST_USERNAME ":" BTCD_TEST_PASSWORD }
            };
        })
    {
    }
};

// Configured with credential scoped to single method -- for tests that
// verify channel_http::permitted() enforces per-method credential
// scoping over ws once authenticated.
struct btcd_scoped_credential_setup_fixture
  : btcd_setup_fixture
{
    inline btcd_scoped_credential_setup_fixture()
      : btcd_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, true, [](configuration& config)
        {
            config.server.btcd.credentials =
            {
                {
                    BTCD_TEST_USERNAME ":" BTCD_TEST_PASSWORD ":"
                    BTCD_TEST_SCOPED_METHOD
                }
            };
        })
    {
    }
};

// Configured with single-watch filter limit -- for tests that verify
// loadtxfilter enforces maximum_filters.
struct btcd_limited_filter_setup_fixture
  : btcd_setup_fixture
{
    inline btcd_limited_filter_setup_fixture()
      : btcd_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, true, [](configuration& config)
        {
            config.server.btcd.maximum_filters = 1;
        })
    {
    }
};

// Configured without address index -- for tests that verify address watching
// and rescan report not_implemented.
struct btcd_no_index_setup_fixture
  : btcd_setup_fixture
{
    inline btcd_no_index_setup_fixture()
      : btcd_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, false)
    {
    }
};

// Configured with taproot flagged in the top header context.
struct btcd_taproot_active_setup_fixture
  : btcd_setup_fixture
{
    inline btcd_taproot_active_setup_fixture()
      : btcd_setup_fixture([](test::query_t& query)
        {
            constexpr auto taproot = system::chain::flags::bip341_rule |
                system::chain::flags::bip342_rule;
            const auto stored = test::setup_ten_block_store(query, taproot);
            const auto link = query.to_header(test::block9_hash);
            return stored && query.set_activation(taproot, link);
        })
    {
    }
};

struct btcd_dangling_setup_fixture
  : btcd_setup_fixture
{
    inline btcd_dangling_setup_fixture()
      : btcd_setup_fixture([](test::query_t& query)
        {
            return test::setup_dangling_store(query);
        })
    {
    }
};

struct btcd_pruned_setup_fixture
  : btcd_setup_fixture
{
    inline btcd_pruned_setup_fixture()
      : btcd_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_pruned_store(query);
        }, true, test::configure_pruned)
    {
    }
};

#endif
