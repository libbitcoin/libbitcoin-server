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
#ifndef LIBBITCOIN_SERVER_TEST_PROTOCOLS_ELECTRUM_ELECTRUM_SETUP_FIXTURE
#define LIBBITCOIN_SERVER_TEST_PROTOCOLS_ELECTRUM_ELECTRUM_SETUP_FIXTURE

#include "../../test.hpp"
#include "../../mocks/blocks.hpp"
#include "../fixture/rpc_client.hpp"
#include "../fixture/rpc_setup_fixture.hpp"

#define ELECTRUM_ENDPOINT "127.0.0.1"
#define SPARROW_ENDPOINT "127.0.0.1"
#define ELECTRUM_TEST_USERNAME "user"
#define ELECTRUM_TEST_PASSWORD "pass"
#define ELECTRUM_TEST_SCOPED_METHOD "server.version"

struct electrum_setup_fixture
  : rpc_setup_fixture
{
    DELETE_COPY_MOVE(electrum_setup_fixture);

    using initializer = std::function<bool(test::query_t&)>;
    using configurator = std::function<void(configuration&)>;
    /// The service configured and exercised (each has its own binding).
    enum class service { electrum, sparrow };

    explicit electrum_setup_fixture(const initializer& setup,
        bool address_index=true, const configurator& configure={},
        service which=service::electrum);
    ~electrum_setup_fixture();

    // json-rpc over the raw tcp stream (downgrades the connection).
    system::json::value receive();
    int64_t get_error(const std::string& request);
    system::json::value get(const std::string& request);
    bool handshake(electrum::version version,
        const std::string& name="test", network::rpc::code_t id={});

    // json-rpc over http POST to "/" (the connection remains http).
    system::json::value post(const std::string& request);
    bool post_handshake(electrum::version version,
        const std::string& name="test", network::rpc::code_t id={});

    // As post(), returning only the http status.
    rpc_client::status post_status(const std::string& request);

    // As post(), with an origin field unless empty, returning the response.
    rpc_client::response post_response(const std::string& request,
        std::string_view origin={},
        uint32_t version=network::http::version_1_1);

    // As post(), with basic authorization.
    system::json::value post_authorized(const std::string& request,
        const std::string& username, const std::string& password);

    // As post_authorized(), returning only the http status.
    rpc_client::status post_status_authorized(const std::string& request,
        const std::string& username, const std::string& password);

    // http GET to target, returning only the http status.
    rpc_client::status get_status(std::string_view target);

    // http OPTIONS to target, returning only the http status.
    rpc_client::status options_status(std::string_view target);

    // Upgrade the connection to websocket (no further http requests).
    network::code ws_upgrade();

    // As ws_upgrade(), with basic authorization on the upgrade request.
    network::code ws_upgrade(const std::string& username,
        const std::string& password);

    // json-rpc over the upgraded websocket connection.
    system::json::value ws_get(const std::string& request);
    bool ws_handshake(electrum::version version,
        const std::string& name="test", network::rpc::code_t id={});

    // Read one unsolicited frame (notification) from the websocket.
    system::json::value ws_receive();

private:
    // Verify the server.version response of any transport.
    bool verify(const system::json::value& response, electrum::version version,
        network::rpc::code_t id) const;

    // The settings of the configured service (electrum or sparrow).
    const server::settings::electrum_server& options() const;

    const service which_;
    rpc_client client_{ io_ };
};

struct electrum_ten_block_setup_fixture
  : electrum_setup_fixture
{
    inline electrum_ten_block_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        })
    {
    }
};

/// Sparrow service, which reuses this harness
/// (same transports, handshake and electrum interface).
struct sparrow_ten_block_setup_fixture
  : electrum_setup_fixture
{
    inline sparrow_ten_block_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, true, {}, service::sparrow)
    {
    }
};

struct electrum_three_block_confirmed_address_setup_fixture
  : electrum_setup_fixture
{
    inline electrum_three_block_confirmed_address_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_three_block_confirmed_address_store(query);
        })
    {
    }
};

// Configured with currency window -- test store is historical, so tx pool is
// closed and tx chaser refuses submission.
struct electrum_rival_address_setup_fixture
  : electrum_setup_fixture
{
    inline electrum_rival_address_setup_fixture()
      : electrum_setup_fixture([this](test::query_t& query)
        {
            return test::setup_ten_block_rival_address_store(query,
                config_.bitcoin);
        })
    {
    }
};

struct electrum_closed_setup_fixture
  : electrum_setup_fixture
{
    inline electrum_closed_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, true, [](configuration& config)
        {
            config.node.currency_window_minutes = 1;
        })
    {
    }
};

struct electrum_broadcast_setup_fixture
  : electrum_setup_fixture
{
    inline electrum_broadcast_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_broadcast_store(query);
        })
    {
    }
};

struct electrum_disabled_address_index_setup_fixture
  : electrum_setup_fixture
{
    inline electrum_disabled_address_index_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_three_block_confirmed_address_store(query);
        }, false)
    {
    }
};

struct electrum_restricted_version_setup_fixture
  : electrum_setup_fixture
{
    inline electrum_restricted_version_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, true, [](configuration& config)
        {
            // Restricted bounds, maximum is intentionally undefined (1.5).
            config.server.electrum.protocol_minimum = { 1, 2 };
            config.server.electrum.protocol_maximum = { 1, 5 };
        })
    {
    }
};

// Minimum requiring server.version, with a one second handshake timeout.
struct electrum_required_version_setup_fixture
  : electrum_setup_fixture
{
    inline electrum_required_version_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, true, [](configuration& config)
        {
            config.server.electrum.protocol_minimum = { 1, 6 };
            config.server.electrum.handshake_timeout_seconds = 1;
        })
    {
    }
};

// As electrum_required_version_setup_fixture, for the sparrow service.
struct sparrow_required_version_setup_fixture
  : electrum_setup_fixture
{
    inline sparrow_required_version_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, true, [](configuration& config)
        {
            config.server.sparrow.protocol_minimum = { 1, 6 };
            config.server.sparrow.handshake_timeout_seconds = 1;
        }, service::sparrow)
    {
    }
};

struct electrum_default_version_setup_fixture
  : electrum_setup_fixture
{
    inline electrum_default_version_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, true, [](configuration& config)
        {
            config.server.electrum.protocol_minimum =
                server::settings::electrum_server{ "electrum" }.protocol_minimum;
        })
    {
    }
};

struct electrum_legacy_version_setup_fixture
  : electrum_setup_fixture
{
    inline electrum_legacy_version_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, true, [](configuration& config)
        {
            config.server.electrum.protocol_minimum = { 0, 6 };
        })
    {
    }
};

// Configured with an allowed host that the test client does not send.
struct electrum_hosted_setup_fixture
  : electrum_setup_fixture
{
    inline electrum_hosted_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, true, [](configuration& config)
        {
            config.server.electrum.hosts = { { "example.com" } };
        })
    {
    }
};

// Configured with a server ping interval (v1.7 websocket and downgraded tcp).
struct electrum_ping_setup_fixture
  : electrum_setup_fixture
{
    inline electrum_ping_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, true, [](configuration& config)
        {
            config.server.electrum.ping_interval_seconds = 1;
            config.server.electrum.ping_size = 4;
        })
    {
    }
};

struct electrum_scoped_credential_setup_fixture
  : electrum_setup_fixture
{
    inline electrum_scoped_credential_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, true, [](configuration& config)
        {
            config.server.electrum.credentials =
            {
                {
                    ELECTRUM_TEST_USERNAME ":" ELECTRUM_TEST_PASSWORD ":"
                    ELECTRUM_TEST_SCOPED_METHOD
                }
            };
        })
    {
    }
};

struct electrum_unassociated_setup_fixture
  : electrum_setup_fixture
{
    inline electrum_unassociated_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_unassociated_store(query);
        })
    {
    }
};

struct electrum_dangling_setup_fixture
  : electrum_setup_fixture
{
    inline electrum_dangling_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_dangling_store(query);
        })
    {
    }
};

// A block 10 tx archived again, outside of the block.
struct electrum_duplicate_setup_fixture
  : electrum_setup_fixture
{
    inline electrum_duplicate_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            const database::context context{ 0, 10, 0 };
            return test::setup_ten_block_store(query) &&
                query.set(test::mock_block10, context, {}, false, false) &&
                query.set(*test::mock_block10.transactions_ptr()->at(1));
        })
    {
    }
};

/// The sparrow service configured with a credential scoped to a method.
struct sparrow_scoped_credential_setup_fixture
  : electrum_setup_fixture
{
    inline sparrow_scoped_credential_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, true, [](configuration& config)
        {
            config.server.sparrow.credentials =
            {
                {
                    ELECTRUM_TEST_USERNAME ":" ELECTRUM_TEST_PASSWORD ":"
                    ELECTRUM_TEST_SCOPED_METHOD
                }
            };
        }, service::sparrow)
    {
    }
};

struct electrum_pruned_setup_fixture
  : electrum_setup_fixture
{
    inline electrum_pruned_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_pruned_store(query);
        }, true, test::configure_pruned)
    {
    }
};

#endif