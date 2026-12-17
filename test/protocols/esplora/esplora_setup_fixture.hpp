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
#ifndef LIBBITCOIN_SERVER_TEST_PROTOCOLS_ESPLORA_ESPLORA_SETUP_FIXTURE
#define LIBBITCOIN_SERVER_TEST_PROTOCOLS_ESPLORA_ESPLORA_SETUP_FIXTURE

#include "../../test.hpp"
#include "../../mocks/blocks.hpp"

#define ESPLORA_ENDPOINT "127.0.0.1"
#define ESPLORA_TEST_CREDENTIAL "user:pass:tip_height"
#define ESPLORA_TEST_AUTHORIZATION "Basic dXNlcjpwYXNz"

struct esplora_setup_fixture
{
    using status = network::http::status;
    using initializer = std::function<bool(test::query_t&)>;
    using configurator = std::function<void(server::configuration&)>;

    DELETE_COPY_MOVE(esplora_setup_fixture);
    explicit esplora_setup_fixture(const initializer& setup,
        const configurator& configure={}, bool start=false);
    ~esplora_setup_fixture();

    std::pair<std::string, std::string> get_head(std::string_view target);
    status get_status(std::string_view target);
    status get_status(std::string_view target,
        network::http::field name, std::string_view value);

    // The full response, with an origin field.
    using string_response =
        network::http::message<false, network::http::string_body>;
    string_response get_response(std::string_view target,
        std::string_view origin);
    string_response get_response(std::string_view target,
        network::http::field name, std::string_view value);
    std::string get_text(std::string_view target);
    system::data_chunk get_data(std::string_view target);
    system::json::value get_json(std::string_view target);
    status post_status(std::string_view target, std::string_view body);
    status post_status(std::string_view target, std::string_view body,
        network::http::field name, std::string_view value);
    std::string post_untyped_text(std::string_view target,
        std::string_view body);
    std::string post_text(std::string_view target, std::string_view body);
    std::string post_text(std::string_view target, std::string_view body,
        network::http::field name, std::string_view value);

    network::code ws_upgrade();
    system::data_chunk ws_receive();
    std::string ws_get_text(std::string_view message);
    system::json::value ws_get_json(std::string_view message);

protected:
    server::configuration config_;
    test::store_t store_;
    test::query_t query_;

private:
    using string_body = network::http::string_body;
    using string_request = network::http::message<true, string_body>;
    static string_request create_request(std::string_view target);
    static string_request create_post(std::string_view target,
        std::string_view body);

    using tcp_stream = network::io::socket;
    using websocket_stream = network::ws::client<network::io::socket>;

    void teardown();

    network::logger log_;
    test::bound_server server_;
    network::io::context io{};
    network::io::socket socket_{ io };
    std::optional<websocket_stream> websocket_{};
};

// Configured with chasers started and no currency window -- for tests of
// transaction submission, which tx chaser refuses unless top is current.
struct esplora_submit_setup_fixture
  : esplora_setup_fixture
{
    inline esplora_submit_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](server::configuration& config)
        {
            config.node.currency_window_minutes = 0;
        }, true)
    {
    }
};

// Configured with relay disabled, so the pool is not maintained.
struct esplora_relay_disabled_setup_fixture
  : esplora_setup_fixture
{
    inline esplora_relay_disabled_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](server::configuration& config)
        {
            config.network.enable_relay = false;
        }, false)
    {
    }
};

struct esplora_broadcast_setup_fixture
  : esplora_setup_fixture
{
    inline esplora_broadcast_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            return test::setup_broadcast_store(query);
        }, [](server::configuration& config)
        {
            config.node.currency_window_minutes = 0;
        }, true)
    {
    }
};

struct esplora_header_setup_fixture
  : esplora_setup_fixture
{
    inline esplora_header_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query) &&
                query.set(test::mock_block10.header(),
                    database::context{ 0, 10, 0 }, {}, false);
        })
    {
    }
};

struct esplora_ten_block_setup_fixture
  : esplora_setup_fixture
{
    inline esplora_ten_block_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        })
    {
    }
};

struct esplora_witness_setup_fixture
  : esplora_setup_fixture
{
    inline esplora_witness_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            return test::setup_three_block_witness_store(query);
        })
    {
    }
};

struct esplora_unconfirmed_setup_fixture
  : esplora_setup_fixture
{
    inline esplora_unconfirmed_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            return test::setup_three_block_unconfirmed_address_store(query);
        })
    {
    }
};

struct esplora_pooled_address_setup_fixture
  : esplora_setup_fixture
{
    inline esplora_pooled_address_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_pooled_address_store(query);
        })
    {
    }
};

struct esplora_rival_address_setup_fixture
  : esplora_setup_fixture
{
    inline esplora_rival_address_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_rival_address_store(query);
        })
    {
    }
};

struct esplora_no_address_setup_fixture
  : esplora_setup_fixture
{
    inline esplora_no_address_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](server::configuration& config)
        {
            config.database.outs.buckets = 0;
        })
    {
    }
};

struct esplora_unassociated_setup_fixture
  : esplora_setup_fixture
{
    inline esplora_unassociated_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            return test::setup_unassociated_store(query);
        })
    {
    }
};

// A faulted store: block 1 is reassociated with the coinbase of block 2.
struct esplora_misassociated_setup_fixture
  : esplora_setup_fixture
{
    inline esplora_misassociated_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            const auto& tx = *test::block2.transactions_ptr()->front();
            const auto coinbase = tx.hash(false);
            if (!test::setup_ten_block_store(query))
                return false;

            const auto header = query.to_header(test::block1_hash);
            const database::tx_links links{ query.to_tx(coinbase) };
            return !query.set_code(header, links, false);
        })
    {
    }
};

// A faulted store: block 3 is archived at height 9 above its height 2 parent.
struct esplora_misheighted_setup_fixture
  : esplora_setup_fixture
{
    inline esplora_misheighted_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            const database::context context{ 0, 9, 0 };
            return test::setup_three_block_store(query) &&
                query.set(test::block3, context, {}, false, false);
        })
    {
    }
};

// Configured with a credential scoped to the tip_height method.
struct esplora_scoped_credential_setup_fixture
  : esplora_setup_fixture
{
    inline esplora_scoped_credential_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](server::configuration& config)
        {
            config.server.esplora.credentials = { { ESPLORA_TEST_CREDENTIAL } };
        })
    {
    }
};

struct esplora_compression_setup_fixture
  : esplora_setup_fixture
{
    inline esplora_compression_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](server::configuration& config)
        {
            config.server.esplora.compression = true;
        })
    {
    }
};

// Configured with v2.10 as the interface version.
struct esplora_v2_10_setup_fixture
  : esplora_setup_fixture
{
    inline esplora_v2_10_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](server::configuration& config)
        {
            config.server.esplora.protocol_version = 21000;
        })
    {
    }
};

struct esplora_pruned_setup_fixture
  : esplora_setup_fixture
{
    inline esplora_pruned_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_pruned_store(query);
        }, test::configure_pruned)
    {
    }
};

#endif
