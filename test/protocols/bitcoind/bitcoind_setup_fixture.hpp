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
#ifndef LIBBITCOIN_SERVER_TEST_PROTOCOLS_BITCOIND_BITCOIND_SETUP_FIXTURE
#define LIBBITCOIN_SERVER_TEST_PROTOCOLS_BITCOIND_BITCOIND_SETUP_FIXTURE

#include "../../test.hpp"
#include "../fixture/rpc_client.hpp"
#include "../fixture/rpc_setup_fixture.hpp"
#include "../../mocks/blocks.hpp"

#define BITCOIND_ENDPOINT "127.0.0.1"
#define BITCOIND_TEST_USERNAME "user"
#define BITCOIND_TEST_PASSWORD "pass"
#define BITCOIND_TEST_SCOPED_METHOD "getblockcount"
#define BITCOIND_TEST_REST_METHOD "chain_information"

struct bitcoind_setup_fixture
  : rpc_setup_fixture
{
    using status = network::http::status;
    using initializer = std::function<bool(test::query_t&)>;
    using configurator = std::function<void(configuration&)>;

    DELETE_COPY_MOVE(bitcoind_setup_fixture);
    explicit bitcoind_setup_fixture(const initializer& setup,
        const configurator& configure={}, bool start=false);
    ~bitcoind_setup_fixture();

    // JSON-RPC 2.0 over HTTP POST to "/". params is raw json value (array or
    // object). Returns parsed json-rpc response object (with result/error).
    system::json::value rpc(std::string_view method, std::string_view params="[]");

    // As rpc(), to the wallet endpoint "/wallet/<name>".
    system::json::value wallet_rpc(std::string_view name,
        std::string_view method, std::string_view params="[]");

    // JSON-RPC over HTTP POST to "/" with raw body (e.g. batch). Returns parsed
    // json response, or {"dropped":true} if channel dropped.
    system::json::value rpc_body(std::string_view body);

    // As rpc_body(), returning only the http status.
    status rpc_body_status(std::string_view body);

    // As rpc_body(), with the given content type (empty omits the field).
    system::json::value rpc_typed(std::string_view body,
        std::string_view content_type);

    // JSON-RPC 2.0 over raw tcp (no http), which downgrades connection. Returns
    // parsed json-rpc response object, or {"dropped":true}.
    system::json::value tcp_rpc(std::string_view method,
        std::string_view params="[]");

    // Negotiate exactly the interface version, as the channel opener.
    bool negotiate(server::bitcoind::version version);

    // As negotiate(), over raw tcp (downgrades the connection).
    bool tcp_negotiate(server::bitcoind::version version);

    // As rpc(), with basic authorization, returning only the http status.
    status rpc_status(std::string_view method, const std::string& username,
        const std::string& password);

    // Upgrade the connection to websocket (no further http requests).
    network::code ws_upgrade();

    // As ws_upgrade(), with basic authorization on the upgrade request.
    network::code ws_upgrade(const std::string& username,
        const std::string& password);

    // As rpc(), over the upgraded websocket connection.
    system::json::value ws_rpc(std::string_view method,
        std::string_view params="[]");

    // As negotiate(), over the upgraded websocket connection.
    bool ws_negotiate(server::bitcoind::version version);

    // Write a raw frame over the upgraded websocket without reading.
    void ws_notify(std::string_view body);

    // Read the next frame over the upgraded websocket without writing.
    system::json::value ws_read();

    // As rpc(), with an origin header, returning only the http status.
    status rpc_origin_status(std::string_view method, std::string_view origin);

    // As options_status(), with an origin header.
    status options_origin_status(std::string_view target,
        std::string_view origin);


    // bitcoind REST over HTTP GET (target under "/rest/...").
    std::pair<std::string, std::string> rest_head(std::string_view target);
    status rest_status(std::string_view target);
    status rest_status(std::string_view target, const std::string& username,
        const std::string& password);
    status rest_hosts_status(std::string_view target, std::string_view host,
        std::string_view other);
    system::json::value rest_json(std::string_view target);
    std::string rest_text(std::string_view target);
    system::data_chunk rest_data(std::string_view target);

    // http OPTIONS (preflight), returning only the http status.
    status options_status(std::string_view target);

private:
    rpc_client client_{ io_ };
};

struct bitcoind_ten_block_setup_fixture
    : bitcoind_setup_fixture
{
    inline bitcoind_ten_block_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        })
    {
    }
};

struct bitcoind_utxo_disabled_setup_fixture
    : bitcoind_setup_fixture
{
    inline bitcoind_utxo_disabled_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.server.bitcoind.enable_utxo = false;
        })
    {
    }
};

// Configured with credential -- for tests that verify authorization is
// established by upgrade request, as ws frames carry no headers.
struct bitcoind_credentialed_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_credentialed_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.server.bitcoind.credentials =
            {
                { BITCOIND_TEST_USERNAME ":" BITCOIND_TEST_PASSWORD }
            };
        })
    {
    }
};

// Configured with credential scoped to single method -- for tests that verify
// permitted() refuses at transport (post 403, websocket stop).
struct bitcoind_scoped_credential_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_scoped_credential_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.server.bitcoind.credentials =
            {
                {
                    BITCOIND_TEST_USERNAME ":" BITCOIND_TEST_PASSWORD ":"
                    BITCOIND_TEST_SCOPED_METHOD
                }
            };
        })
    {
    }
};

// Configured with no currency window -- for tests of state requiring confirmed
// top to be current (test store is historical).
struct bitcoind_current_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_current_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.node.currency_window_minutes = 0;
        })
    {
    }
};

// Configured with no address index -- for tests of the utxo set scan path.
struct bitcoind_no_address_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_no_address_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.database.outs.buckets = 0;
        })
    {
    }
};

// Configured with peer rate limits -- for effective upload target, the most
// configured connections can send in timeframe.
struct bitcoind_limited_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_limited_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.network.rate_limit = 1'000;
            config.network.inbound.connections = 2;
            config.network.inbound.binds = { { "127.0.0.1" } };
            config.network.outbound.connections = 3;
        })
    {
    }
};

// Configured with outbound socks proxy and tor gossip -- for network
// reachability and proxy reporting of getnetworkinfo.
struct bitcoind_proxied_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_proxied_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.network.gossip_tor = true;
            config.network.outbound.socks = { "127.0.0.1:9050" };
        })
    {
    }
};

// Configured with an allowed host that the test client does not send.
struct bitcoind_hosted_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_hosted_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.server.bitcoind.hosts = { { "example.com" } };
        })
    {
    }
};

struct bitcoind_witness_setup_fixture
    : bitcoind_setup_fixture
{
    inline bitcoind_witness_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_three_block_witness_store(query);
        })
    {
    }
};

struct bitcoind_rival_setup_fixture
    : bitcoind_setup_fixture
{
    inline bitcoind_rival_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_rival_address_store(query);
        })
    {
    }
};

struct bitcoind_unassociated_setup_fixture
    : bitcoind_setup_fixture
{
    inline bitcoind_unassociated_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_unassociated_store(query);
        })
    {
    }
};

struct bitcoind_dangling_setup_fixture
    : bitcoind_setup_fixture
{
    inline bitcoind_dangling_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_dangling_store(query);
        })
    {
    }
};

// Configured with populated address pool -- loaded from hosts file. Pool is
// loaded by start sequence, which base fixture bypasses.
struct bitcoind_hosts_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_hosts_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            // Write hosts file (10 ipv4, 2 ipv6) for pool to load.
            // Services must satisfy node.services_required (network|witness).
            system::ofstream file{ TEST_DIRECTORY + "/peers.cache" };
            file << "10.0.0.1:42/0/9\n";
            file << "10.0.0.2:42/0/9\n";
            file << "10.0.0.3:42/0/9\n";
            file << "10.0.0.4:42/0/9\n";
            file << "10.0.0.5:42/0/9\n";
            file << "10.0.0.6:42/0/9\n";
            file << "10.0.0.7:42/0/9\n";
            file << "10.0.0.8:42/0/9\n";
            file << "10.0.0.9:42/0/9\n";
            file << "10.0.0.10:42/0/9\n";
            file << "[abcd::1]:42/0/9\n";
            file << "[abcd::2]:42/0/9\n";
            return file.good() && test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.network.path = TEST_DIRECTORY;
            config.network.gossip_ipv6 = true;
            config.network.outbound.host_pool_capacity = 42;
        }, true)
    {
    }
};

// Configured with chasers started and currency window -- test store is
// historical, so tx pool is closed and tx chaser refuses submission.
struct bitcoind_closed_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_closed_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, {}, true)
    {
    }
};

// Block9 archived as a header only, off the candidate chain.
struct bitcoind_archived_header_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_archived_header_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_archived_header_store(query);
        })
    {
    }
};

// Configured with csv flagged in the top header context and activated there.
struct bitcoind_csv_active_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_csv_active_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            constexpr auto csv = system::chain::flags::bip68_rule |
                system::chain::flags::bip112_rule |
                system::chain::flags::bip113_rule;
            const auto stored = test::setup_ten_block_store(query, csv);
            const auto link = query.to_header(test::block9_hash);
            return stored && query.set_activation(csv, link);
        })
    {
    }
};

// Configured with csv activated at a height whose header is not flagged.
struct bitcoind_csv_unconfirmed_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_csv_unconfirmed_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            const auto stored = test::setup_ten_block_store(query);
            const auto link = query.to_header(test::block9_hash);
            const auto rule = system::chain::flags::bip68_rule;
            return stored && query.set_activation(rule, link);
        })
    {
    }
};

// Configured with the bip54 coinbase rule active above genesis.
struct bitcoind_bip54_active_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_bip54_active_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_broadcast_store(query);
        }, [](configuration& config)
        {
            using deployment = system::chain::chain_state::deployment;
            config.node.currency_window_minutes = 0;
            config.bitcoin.forks.bip54_coinbase = true;
            config.bitcoin.bip9_bit3_deployment.start =
                deployment::always_active;
        }, true)
    {
    }
};

// Configured with the bip54 coinbase rule, its deployment never signaled.
struct bitcoind_bip54_never_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_bip54_never_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_broadcast_store(query);
        }, [](configuration& config)
        {
            config.node.currency_window_minutes = 0;
            config.bitcoin.forks.bip54_coinbase = true;
            config.bitcoin.forks.bip_panic = true;
            config.bitcoin.bip9_bit3_deployment.threshold = 0;
            config.bitcoin.bip9_bit4_deployment.threshold = 0;
        }, true)
    {
    }
};

// Configured with signet and a challenge of OP_TRUE.
struct bitcoind_signet_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_signet_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_broadcast_store(query);
        }, [](configuration& config)
        {
            config.node.currency_window_minutes = 0;
            config.bitcoin.forks.signet = true;
            config.bitcoin.signet_challenge = system::base16_chunk("51");
        }, true)
    {
    }
};

// Configured with taproot signaling started, in periods of two blocks.
struct bitcoind_taproot_started_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_taproot_started_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_broadcast_store(query);
        }, [](configuration& config)
        {
            config.node.currency_window_minutes = 0;
            config.bitcoin.bip9_activation_period = 2;
            config.bitcoin.bip9_bit2_deployment.start = 1;
            config.bitcoin.bip9_bit2_deployment.timeout = max_uint32;
        }, true)
    {
    }
};

// Configured with taproot flagged in the top header context.
struct bitcoind_taproot_active_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_taproot_active_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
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

// Configured with chasers started and no currency window -- for tests of
// transaction submission, which tx chaser refuses unless top is current.
struct bitcoind_submit_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_submit_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.node.currency_window_minutes = 0;
        }, true)
    {
    }
};

// Configured as submission, over a regtest genesis store.
struct bitcoind_regtest_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_regtest_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            using namespace system::chain;
            const system::settings regtest{ selection::regtest };
            return query.initialize(regtest.genesis_block);
        }, [](configuration& config)
        {
            using namespace system::chain;
            config.bitcoin = system::settings{ selection::regtest };
            config.node.currency_window_minutes = 0;
        }, true)
    {
    }
};

// Configured as submission, over a store with an anyone-can-spend output.
struct bitcoind_broadcast_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_broadcast_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_broadcast_store(query);
        }, [](configuration& config)
        {
            config.node.currency_window_minutes = 0;
        }, true)
    {
    }
};

// Templates replaced by a one second interval while demanded.
struct bitcoind_longpoll_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_longpoll_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_broadcast_store(query);
        }, [](configuration& config)
        {
            config.node.currency_window_minutes = 0;
            config.node.mine.template_interval_seconds = 1;
        }, true)
    {
    }
};

// Configured with no block filter tables.
struct bitcoind_unfiltered_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_unfiltered_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.database.envelope.provide_filters = false;
        })
    {
    }
};

// Ten block store with its blocks also candidate, and mock block 10 candidate
// above confirmed top (block or header only).
bool setup_candidate_store(test::query_t& query, bool associated) NOEXCEPT;

struct bitcoind_candidate_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_candidate_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return setup_candidate_store(query, true);
        })
    {
    }
};

struct bitcoind_candidate_header_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_candidate_header_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return setup_candidate_store(query, false);
        })
    {
    }
};

// The three block store with a confirmed block 3 header timestamped as block 2.
bool setup_simultaneous_store(test::query_t& query) NOEXCEPT;
bool setup_unrooted_store(test::query_t& query) NOEXCEPT;
bool setup_dangling_candidate_store(test::query_t& query) NOEXCEPT;

struct bitcoind_simultaneous_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_simultaneous_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return setup_simultaneous_store(query);
        })
    {
    }
};

struct bitcoind_unrooted_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_unrooted_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return setup_unrooted_store(query);
        })
    {
    }
};

struct bitcoind_dangling_candidate_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_dangling_candidate_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return setup_dangling_candidate_store(query);
        })
    {
    }
};

// Configured with no address index -- for the utxo set scan path.
struct bitcoind_dangling_no_address_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_dangling_no_address_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_dangling_store(query);
        }, [](configuration& config)
        {
            config.database.outs.buckets = 0;
        })
    {
    }
};

// Configured with advertised inbound addresses.
struct bitcoind_selfs_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_selfs_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.network.inbound.selfs = { { "1.2.3.4:8333" } };
        })
    {
    }
};

// Configured with a zmq binding (no connections, so not served).
struct zmq_bound_setup_fixture
  : bitcoind_setup_fixture
{
    inline zmq_bound_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.server.zmq.binds = { { "127.0.0.1:28332" } };
        })
    {
    }
};

struct zmq_unkeyed_setup_fixture
  : bitcoind_setup_fixture
{
    inline zmq_unkeyed_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.server.zmq.binds = { { "127.0.0.1:28332" } };
            config.server.zmq.safes = { { "127.0.0.1:28333" } };
        })
    {
    }
};

/// Configured with credential scoped to single rest method -- for tests that
// verify rest and rpc method names are permitted separately.
struct bitcoind_rest_credential_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_rest_credential_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.server.bitcoind.credentials =
            {
                {
                    BITCOIND_TEST_USERNAME ":" BITCOIND_TEST_PASSWORD ":"
                    BITCOIND_TEST_REST_METHOD
                }
            };
        })
    {
    }
};

struct bitcoind_pruned_setup_fixture
  : bitcoind_setup_fixture
{
    inline bitcoind_pruned_setup_fixture()
      : bitcoind_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_pruned_store(query);
        }, test::configure_pruned)
    {
    }
};

#endif
