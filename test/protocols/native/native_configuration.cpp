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
#include "native_setup_fixture.hpp"

namespace http = network::http;
namespace ws = network::ws;

BC_FIXTURE_TEST_SUITE(native_tests, native_ten_block_setup_fixture)

// configuration
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__configuration__json__expected)
{
    const auto response = get_json("/v1/configuration?format=json");
    BC_REQUIRE(response.is_object());

    const auto& object = response.as_object();
    BC_REQUIRE_EQUAL(object.size(), 7u);
    BC_REQUIRE(!object.contains("admin"));
    BC_REQUIRE(object.at("server").as_object().empty());

    const auto& store = object.at("store").as_object();
    BC_REQUIRE_EQUAL(store.size(), 5u);
    BC_REQUIRE(store.at("address").as_bool());
    BC_REQUIRE(store.at("filter").as_bool());
    BC_REQUIRE(store.at("silent").is_null());
    BC_REQUIRE(!store.at("turbo").as_bool());
    BC_REQUIRE_EQUAL(store.at("pruned").as_int64(), 0);

    const auto& node = object.at("node").as_object();
    BC_REQUIRE_EQUAL(node.size(), 8u);
    BC_REQUIRE_EQUAL(node.at("network").as_string(), "mainnet");
    BC_REQUIRE(!node.at("limited").as_bool());
    BC_REQUIRE(!node.at("delay").as_bool());
    BC_REQUIRE_EQUAL(node.at("window").as_int64(), 1440);
    BC_REQUIRE(node.at("blocks").as_bool());
    BC_REQUIRE(node.at("witness").as_bool());
    BC_REQUIRE(!node.at("filters").as_bool());
    BC_REQUIRE(node.at("privacy").as_bool());

    const auto& prefix = object.at("prefix").as_object();
    BC_REQUIRE_EQUAL(prefix.size(), 9u);
    BC_REQUIRE_EQUAL(prefix.at("p2kh").as_int64(), 0x00);
    BC_REQUIRE_EQUAL(prefix.at("p2sh").as_int64(), 0x05);
    BC_REQUIRE_EQUAL(prefix.at("wif").as_int64(), 0x80);
    BC_REQUIRE_EQUAL(prefix.at("witness").as_string(), "bc");
    BC_REQUIRE_EQUAL(prefix.at("silent").as_string(), "sp");
    BC_REQUIRE_EQUAL(prefix.at("silent_scan").as_string(), "spscan");
    BC_REQUIRE_EQUAL(prefix.at("silent_spend").as_string(), "spspend");
    BC_REQUIRE_EQUAL(prefix.at("hd_private").as_int64(), 0x0488ade4);
    BC_REQUIRE_EQUAL(prefix.at("hd_public").as_int64(), 0x0488b21e);

    const auto& wallet = object.at("wallet").as_object();
    BC_REQUIRE_EQUAL(wallet.size(), 7u);
    BC_REQUIRE(wallet.at("donate_address").is_null());
    BC_REQUIRE(wallet.at("donate_name").is_null());
    BC_REQUIRE(wallet.at("donate_message").is_null());

    const auto& network = object.at("network").as_object();
    BC_REQUIRE_EQUAL(network.size(), 10u);
    BC_REQUIRE(network.contains("relay"));
    BC_REQUIRE(network.contains("alert"));
    BC_REQUIRE(network.contains("reject"));
    BC_REQUIRE(network.contains("compact"));
    BC_REQUIRE(network.contains("address"));
    BC_REQUIRE(network.contains("witness_tx"));
    BC_REQUIRE(network.contains("memory_pool"));
    BC_REQUIRE(network.contains("not_found"));
    BC_REQUIRE(!network.contains("address_v2"));
    BC_REQUIRE_EQUAL(network.at("protocol_maximum").as_int64(), network::messages::peer::level::maximum_protocol);
    BC_REQUIRE(network.at("protocol_minimum").is_int64());

    const auto& forks = object.at("forks").as_object();
    BC_REQUIRE_EQUAL(forks.size(), 32u);
    BC_REQUIRE(forks.at("bip16").as_bool());
    BC_REQUIRE(!forks.at("bip90").as_bool());
    BC_REQUIRE(forks.at("bip30").as_bool());
    BC_REQUIRE(forks.at("bip42").as_bool());
    BC_REQUIRE(forks.at("bip34").as_bool());
    BC_REQUIRE(forks.at("bip65").as_bool());
    BC_REQUIRE(forks.at("bip66").as_bool());
    BC_REQUIRE(forks.at("bip68").as_bool());
    BC_REQUIRE(forks.at("bip112").as_bool());
    BC_REQUIRE(forks.at("bip113").as_bool());
    BC_REQUIRE(forks.at("bip141").as_bool());
    BC_REQUIRE(forks.at("bip143").as_bool());
    BC_REQUIRE(forks.at("bip147").as_bool());
    BC_REQUIRE(forks.at("bip341").as_bool());
    BC_REQUIRE(forks.at("bip342").as_bool());
    BC_REQUIRE(forks.at("bip54_timewarp").as_bool());
    BC_REQUIRE(forks.at("bip54_timespan").as_bool());
    BC_REQUIRE(forks.at("bip54_sigops").as_bool());
    BC_REQUIRE(forks.at("bip54_txsize").as_bool());
    BC_REQUIRE(forks.at("bip54_coinbase").as_bool());
    BC_REQUIRE(!forks.at("bip360").as_bool());
    BC_REQUIRE(!forks.at("bip_csmux").as_bool());
    BC_REQUIRE(!forks.at("bip_panic").as_bool());
    BC_REQUIRE(!forks.at("bip_p521").as_bool());
    BC_REQUIRE(forks.at("retarget").as_bool());
    BC_REQUIRE(forks.at("difficult").as_bool());
    BC_REQUIRE(!forks.at("time_warp_patch").as_bool());
    BC_REQUIRE(!forks.at("block_storm_patch").as_bool());
    BC_REQUIRE(!forks.at("signet").as_bool());
    BC_REQUIRE(!forks.at("ltc_time_warp_patch").as_bool());
    BC_REQUIRE(!forks.at("ltc_retarget_overflow_patch").as_bool());
    BC_REQUIRE(!forks.at("ltc_scrypt_proof_of_work").as_bool());
}

BC_AUTO_TEST_CASE(native__configuration__text__not_acceptable)
{
    BC_REQUIRE_EQUAL(get_status("/v1/configuration?format=text"), http::status::not_acceptable);
}

BC_AUTO_TEST_CASE(native__configuration__data__not_acceptable)
{
    BC_REQUIRE_EQUAL(get_status("/v1/configuration?format=data"), http::status::not_acceptable);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_advertise_tests, native_advertise_setup_fixture)

BC_AUTO_TEST_CASE(native__configuration__advertised__native_urls)
{
    const auto response = get_json("/v1/configuration?format=json");
    const auto& server = response.as_object().at("server").as_object();
    BC_REQUIRE_EQUAL(server.size(), 1u);
    const auto& urls = server.at("native").as_object().at("advertise").as_array();
    BC_REQUIRE_EQUAL(urls.size(), 2u);
    BC_REQUIRE_EQUAL(urls.at(0).as_string(), "https://example.com:443");
    BC_REQUIRE_EQUAL(urls.at(1).as_string(), "http://example.com:8180");
}

BC_AUTO_TEST_CASE(native__ws_configuration__default__json)
{
    BC_REQUIRE(!ws_upgrade());

    const auto response = ws_get_json("/v1/configuration");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE(response.as_object().at("node").as_object().at("witness").as_bool());
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_stratum_sl_tests, native_stratum_sl_setup_fixture)

BC_AUTO_TEST_CASE(native__configuration__stratum_sl__open_coinbase)
{
    const auto response = get_json("/v1/configuration?format=json");
    const auto& service = response.as_object().at("server").as_object().at("stratum_sl").as_object();
    BC_REQUIRE_EQUAL(service.at("graffiti_budget").as_int64(), 16);
    BC_REQUIRE_EQUAL(service.at("miner_outputs").as_int64(), 1);
    BC_REQUIRE_EQUAL(service.at("advertise").as_array().at(0).as_string(), "http://example.com:9080");
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_limited_tests, native_limited_setup_fixture)

BC_AUTO_TEST_CASE(native__configuration__limited_blocks_unreached_milestone__pruned_zero)
{
    const auto response = get_json("/v1/configuration?format=json");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE_EQUAL(response.as_object().at("store").as_object().at("pruned").as_int64(), 0);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_silent_tests, native_silent_setup_fixture)

BC_AUTO_TEST_CASE(native__configuration__silent_enabled__start_height)
{
    const auto response = get_json("/v1/configuration?format=json");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE_EQUAL(response.as_object().at("store").as_object().at("silent").as_int64(), 42);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(server_node_tests, server_node_setup_fixture)

static const std::string unavailable{ "192.0.2.1:65009" };

BC_AUTO_TEST_CASE(server_node__server_config__always__configuration)
{
    BC_REQUIRE(&server_.server_config() == &config_);
}

BC_AUTO_TEST_CASE(server_node__server_settings__always__server_settings)
{
    BC_REQUIRE(&server_.server_settings() == &config_.server);
}

BC_AUTO_TEST_CASE(server_node__run__default__success)
{
    BC_REQUIRE(!run([](server::configuration&) {}));
}

BC_AUTO_TEST_CASE(server_node__run__inbound_unavailable__failure)
{
    BC_REQUIRE(run([](server::configuration& config)
    {
        config.network.inbound.binds = { { unavailable } };
        config.network.inbound.connections = 1;
    }));
}

BC_AUTO_TEST_CASE(server_node__run__admin_unavailable__failure)
{
    BC_REQUIRE(run([](server::configuration& config)
    {
        config.server.admin.path = "unused";
        config.server.admin.binds = { { unavailable } };
        config.server.admin.connections = 1;
    }));
}

BC_AUTO_TEST_CASE(server_node__run__native_unavailable__failure)
{
    BC_REQUIRE(run([](server::configuration& config)
    {
        config.server.native.path = "unused";
        config.server.native.binds = { { unavailable } };
        config.server.native.connections = 1;
    }));
}

BC_AUTO_TEST_CASE(server_node__run__bitcoind_unavailable__failure)
{
    BC_REQUIRE(run([](server::configuration& config)
    {
        config.server.bitcoind.binds = { { unavailable } };
        config.server.bitcoind.connections = 1;
    }));
}

BC_AUTO_TEST_CASE(server_node__run__btcd_unavailable__failure)
{
    BC_REQUIRE(run([](server::configuration& config)
    {
        config.server.btcd.binds = { { unavailable } };
        config.server.btcd.connections = 1;
    }));
}

BC_AUTO_TEST_CASE(server_node__run__electrum_unavailable__failure)
{
    BC_REQUIRE(run([](server::configuration& config)
    {
        config.server.electrum.binds = { { unavailable } };
        config.server.electrum.connections = 1;
    }));
}

BC_AUTO_TEST_CASE(server_node__run__sparrow_unavailable__failure)
{
    BC_REQUIRE(run([](server::configuration& config)
    {
        config.server.sparrow.binds = { { unavailable } };
        config.server.sparrow.connections = 1;
    }));
}

BC_AUTO_TEST_CASE(server_node__run__esplora_unavailable__failure)
{
    BC_REQUIRE(run([](server::configuration& config)
    {
        config.server.esplora.binds = { { unavailable } };
        config.server.esplora.connections = 1;
    }));
}

BC_AUTO_TEST_CASE(server_node__run__mempool_space_unavailable__failure)
{
    BC_REQUIRE(run([](server::configuration& config)
    {
        config.server.mempool_space.binds = { { unavailable } };
        config.server.mempool_space.connections = 1;
    }));
}

BC_AUTO_TEST_CASE(server_node__run__stratum_v1_unavailable__failure)
{
    BC_REQUIRE(run([](server::configuration& config)
    {
        config.server.stratum_v1.binds = { { unavailable } };
        config.server.stratum_v1.connections = 1;
    }));
}

BC_AUTO_TEST_CASE(server_node__run__stratum_v2_unavailable__failure)
{
    BC_REQUIRE(run([](server::configuration& config)
    {
        config.server.stratum_v2.binds = { { unavailable } };
        config.server.stratum_v2.connections = 1;
    }));
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_pruned_tests, native_pruned_setup_fixture)

BC_AUTO_TEST_CASE(native__configuration__limited_blocks_reached_milestone__pruned_milestone)
{
    const auto response = get_json("/v1/configuration?format=json");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE_EQUAL(response.as_object().at("store").as_object().at("pruned").as_int64(), 10);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_pruned_unsegregated_tests, native_pruned_unsegregated_setup_fixture)

BC_AUTO_TEST_CASE(native__configuration__limited_blocks_unsegregated_milestone__pruned_milestone)
{
    const auto response = get_json("/v1/configuration?format=json");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE_EQUAL(response.as_object().at("store").as_object().at("pruned").as_int64(), 8);
}

BC_AUTO_TEST_SUITE_END()
