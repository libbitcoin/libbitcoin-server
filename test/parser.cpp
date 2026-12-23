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
#include "test.hpp"

#include <fstream>
#include <sstream>

BC_FIXTURE_TEST_SUITE(parser_tests, test::directory_setup_fixture)

using namespace bc::system::chain;

static const server::settings::embedded_pages pages{};

static std::string write_config(const std::string& text)
{
    const auto path = TEST_PATH + ".cfg";
    std::ofstream file{ path };
    file << "[folders]\nroot = " << TEST_PATH << "\n" << text;
    return path;
}

static system::config::path root_path(const std::string& network)
{
    return std::filesystem::path{ TEST_PATH } / network;
}

static system::config::path store_path(const std::string& network)
{
    return root_path(network) / "store";
}

static system::config::path default_store(const std::string& network)
{
    return std::filesystem::path{ network } / "store";
}

static std::string genesis_text(selection network)
{
    return system::settings{ network }.genesis_block.to_string();
}

static std::string genesis_config(selection network)
{
    return "[bitcoin]\ngenesis_block = " + genesis_text(network) + "\n";
}

static std::string unknown_genesis_config()
{
    auto text = genesis_text(selection::mainnet);
    text.at(136) = 'f';
    return "[bitcoin]\ngenesis_block = " + text + "\n";
}

// net

BC_AUTO_TEST_CASE(parser__parse__net_testnet4__testnet4_defaults)
{
    const char* argv[]{ "bs", "-n", "testnet4" };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));

    const auto& configured = instance.configured;
    BC_REQUIRE(configured.net == selection::testnet4);
    BC_REQUIRE(!configured.make);
    BC_REQUIRE(configured.bitcoin.network == selection::testnet4);
    BC_REQUIRE(configured.node.network == selection::testnet4);
    BC_REQUIRE_EQUAL(configured.network.identifier, 675223068u);
    BC_REQUIRE(configured.server.network == selection::testnet4);
    BC_REQUIRE_EQUAL(configured.database.path, default_store("testnet4"));
    BC_REQUIRE_EQUAL(configured.database.header.expected, 156'456u);
    BC_REQUIRE_EQUAL(configured.database.strong.buckets, 14'810'011u);
}

BC_AUTO_TEST_CASE(parser__parse__net_testnet5__testnet5_defaults)
{
    const char* argv[]{ "bs", "-n", "testnet5" };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));

    const auto& configured = instance.configured;
    BC_REQUIRE(configured.net == selection::testnet5);
    BC_REQUIRE(!configured.make);
    BC_REQUIRE(configured.bitcoin.network == selection::testnet5);
    BC_REQUIRE(configured.node.network == selection::testnet5);
    BC_REQUIRE_EQUAL(configured.network.identifier, 1163282758u);
    BC_REQUIRE(configured.server.network == selection::testnet5);
    BC_REQUIRE_EQUAL(configured.database.path, default_store("testnet5"));
    BC_REQUIRE_EQUAL(configured.database.header.expected, 156'456u);
    BC_REQUIRE_EQUAL(configured.database.strong.buckets, 14'810'011u);
}

BC_AUTO_TEST_CASE(parser__parse__net_attached_signet__signet_defaults)
{
    const char* argv[]{ "bs", "-nsignet" };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(2, argv, error));
    BC_REQUIRE(instance.configured.bitcoin.network == selection::signet);
    BC_REQUIRE_EQUAL(instance.configured.network.identifier, 1087308554u);
}

BC_AUTO_TEST_CASE(parser__parse__net_long_form__regtest_defaults)
{
    const char* argv[]{ "bs", "--net=regtest" };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(2, argv, error));
    BC_REQUIRE(instance.configured.bitcoin.network == selection::regtest);
    BC_REQUIRE_EQUAL(instance.configured.bitcoin.prefix.p2w, "bcrt");
}

BC_AUTO_TEST_CASE(parser__parse__net_bare__false)
{
    const char* argv[]{ "bs", "-n" };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(!instance.parse(2, argv, error));
}

BC_AUTO_TEST_CASE(parser__parse__net_unknown__false)
{
    const char* argv[]{ "bs", "-n", "testnet" };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(!instance.parse(3, argv, error));
}

// make

BC_AUTO_TEST_CASE(parser__parse__make__mainnet_defaults)
{
    const char* argv[]{ "bs", "-m" };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(2, argv, error));

    const auto& configured = instance.configured;
    BC_REQUIRE(configured.make);
    BC_REQUIRE(configured.net == selection::none);
    BC_REQUIRE(configured.bitcoin.network == selection::mainnet);
    BC_REQUIRE_EQUAL(configured.network.identifier, 3652501241u);
    BC_REQUIRE_EQUAL(configured.database.path, default_store("mainnet"));
    BC_REQUIRE_EQUAL(configured.database.strong.buckets, 1'359'871'695u);
}

BC_AUTO_TEST_CASE(parser__parse__make_net__net_defaults)
{
    const char* argv[]{ "bs", "-m", "-n", "regtest" };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(4, argv, error));

    const auto& configured = instance.configured;
    BC_REQUIRE(configured.make);
    BC_REQUIRE(configured.bitcoin.network == selection::regtest);
    BC_REQUIRE_EQUAL(configured.database.path, default_store("regtest"));
}

// bitcoin.network

BC_AUTO_TEST_CASE(parser__parse__no_net__unset)
{
    const auto config = write_config("");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE(instance.configured.net == selection::none);
    BC_REQUIRE(!instance.configured.make);
    BC_REQUIRE(instance.configured.bitcoin.network == selection::mainnet);
}

BC_AUTO_TEST_CASE(parser__parse__configured_network__configured_defaults)
{
    const auto config = write_config("[bitcoin]\nnetwork = signet\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE(instance.configured.bitcoin.network == selection::signet);
    BC_REQUIRE_EQUAL(instance.configured.network.identifier, 1087308554u);
}

BC_AUTO_TEST_CASE(parser__parse__public_signet__public_defaults)
{
    const auto config = write_config("[bitcoin]\nnetwork = signet\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.bitcoin.milestone.height(), 321295u);
    BC_REQUIRE(instance.configured.bitcoin.minimum_work != system::null_hash);
    BC_REQUIRE_EQUAL(instance.configured.network.outbound.seeds.size(), 3u);
    BC_REQUIRE_EQUAL(instance.configured.node.currency_window_minutes, 1440u);
}

BC_AUTO_TEST_CASE(parser__parse__custom_signet__public_defaults_cleared)
{
    const auto config = write_config("[bitcoin]\nnetwork = signet\nsignet_challenge = 1\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    const auto& bitcoin = instance.configured.bitcoin;
    BC_REQUIRE_EQUAL(bitcoin.milestone.height(), 0u);
    BC_REQUIRE(bitcoin.milestone.hash() == bitcoin.genesis_block.hash());
    BC_REQUIRE(bitcoin.minimum_work == system::null_hash);
    BC_REQUIRE(instance.configured.network.outbound.seeds.empty());
    BC_REQUIRE_EQUAL(instance.configured.node.currency_window_minutes, 0u);
}

BC_AUTO_TEST_CASE(parser__parse__custom_signet_configured_seed__seed_retained)
{
    const auto config = write_config("[bitcoin]\nnetwork = signet\nsignet_challenge = 1\n[outbound]\nseed = seed.example.com\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.network.outbound.seeds.size(), 1u);
}

BC_AUTO_TEST_CASE(parser__parse__configured_network_unconfigured_path__network_path)
{
    const auto path = TEST_PATH + ".cfg";
    std::ofstream file{ path };
    file << "[bitcoin]\nnetwork = signet\n";
    file.close();
    const char* argv[]{ "bs", "-c", path.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.database.path, default_store("signet"));
}

BC_AUTO_TEST_CASE(parser__parse__make_configured_network__configured_defaults)
{
    const auto config = write_config("[bitcoin]\nnetwork = regtest\n");
    const char* argv[]{ "bs", "-m", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(4, argv, error));
    BC_REQUIRE(instance.configured.bitcoin.network == selection::regtest);
    BC_REQUIRE_EQUAL(instance.configured.network.identifier, 3669344250u);
}

BC_AUTO_TEST_CASE(parser__parse__net_matching_network__net_network)
{
    const auto config = write_config("[bitcoin]\nnetwork = testnet4\n");
    const char* argv[]{ "bs", "-n", "testnet4", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(5, argv, error));
    BC_REQUIRE(instance.configured.bitcoin.network == selection::testnet4);
}

BC_AUTO_TEST_CASE(parser__parse__net_conflicting_network__net_network_configured_values)
{
    const auto config = write_config("[bitcoin]\nnetwork = regtest\n[outbound]\nconnections = 7\n[table.strong]\nbuckets = 42\n");
    const char* argv[]{ "bs", "-n", "testnet4", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(5, argv, error));

    const auto& configured = instance.configured;
    BC_REQUIRE(configured.bitcoin.network == selection::testnet4);
    BC_REQUIRE_EQUAL(configured.network.identifier, 675223068u);
    BC_REQUIRE_EQUAL(configured.network.outbound.connections, 7u);
    BC_REQUIRE_EQUAL(configured.database.path, store_path("testnet4"));
    BC_REQUIRE_EQUAL(configured.database.strong.buckets, 42u);
    BC_REQUIRE(instance.variables().at("bitcoin.network").as<system::config::selection>() == selection::regtest);
}

BC_AUTO_TEST_CASE(parser__parse__net_mainnet_configured_network__net_network)
{
    const auto config = write_config("[bitcoin]\nnetwork = testnet4\n");
    const char* argv[]{ "bs", "-n", "mainnet", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(5, argv, error));
    BC_REQUIRE(instance.configured.bitcoin.network == selection::mainnet);
    BC_REQUIRE_EQUAL(instance.configured.network.identifier, 3652501241u);
    BC_REQUIRE_EQUAL(instance.configured.database.path, store_path("mainnet"));
}

BC_AUTO_TEST_CASE(parser__parse__net_mainnet_known_genesis__mainnet_defaults)
{
    const auto config = write_config(genesis_config(selection::testnet5));
    const char* argv[]{ "bs", "-n", "mainnet", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(5, argv, error));
    BC_REQUIRE(instance.configured.bitcoin.network == selection::mainnet);
    BC_REQUIRE_EQUAL(instance.configured.database.path, store_path("mainnet"));
}

BC_AUTO_TEST_CASE(parser__parse__configured_path__network_under_path)
{
    const auto config = write_config("");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.database.path, store_path("mainnet"));
}

BC_AUTO_TEST_CASE(parser__parse__configured_path_net__net_under_path)
{
    const auto config = write_config("[bitcoin]\nnetwork = signet\n");
    const char* argv[]{ "bs", "-n", "regtest", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(5, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.database.path, store_path("regtest"));
}

BC_AUTO_TEST_CASE(parser__parse__configured_path_configured_network__network_under_path)
{
    const auto config = write_config("[bitcoin]\nnetwork = signet\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.database.path, store_path("signet"));
}

BC_AUTO_TEST_CASE(parser__parse__unconfigured_paths__network_root)
{
    const char* argv[]{ "bs", "-n", "testnet4" };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));

    const auto& configured = instance.configured;
    BC_REQUIRE_EQUAL(configured.log.console_path, system::config::path{ "testnet4" });
    BC_REQUIRE_EQUAL(configured.log.events_path, system::config::path{ "testnet4" });
    BC_REQUIRE_EQUAL(configured.network.path, system::config::path{ "testnet4" });
    BC_REQUIRE(configured.server.admin.cert_path.empty());
    BC_REQUIRE(configured.server.admin.path.empty());
}

BC_AUTO_TEST_CASE(parser__parse__relative_paths__under_root)
{
    const auto config = write_config("[folders]\nconsole = logs\nevents = events\npeers = peers\nstore = data\nadmin = web\n[admin]\ncert_path = cert.pem\n[electrum]\nkey_path = keys/key.pem\n");
    const char* argv[]{ "bs", "-n", "regtest", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(5, argv, error));

    const auto& configured = instance.configured;
    const auto root = std::filesystem::path{ root_path("regtest") };
    BC_REQUIRE_EQUAL(configured.database.path, system::config::path{ root / "data" });
    BC_REQUIRE_EQUAL(configured.log.console_path, system::config::path{ root / "logs" });
    BC_REQUIRE_EQUAL(configured.log.events_path, system::config::path{ root / "events" });
    BC_REQUIRE_EQUAL(configured.network.path, system::config::path{ root / "peers" });
    BC_REQUIRE_EQUAL(configured.server.admin.cert_path, system::config::path{ root / "cert.pem" });
    BC_REQUIRE_EQUAL(configured.server.admin.path, system::config::path{ root / "web" });
    BC_REQUIRE_EQUAL(configured.server.electrum.key_path, system::config::path{ root / "keys/key.pem" });
}

BC_AUTO_TEST_CASE(parser__parse__conflicts_and_balance__configured)
{
    const auto config = write_config("[electrum]\nconflicts = true\nbalance = optimistic\n[esplora]\nbalance = pessimistic\n");
    const char* argv[]{ "bs", "-n", "regtest", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(5, argv, error));

    const auto& configured = instance.configured;
    BC_REQUIRE(configured.server.electrum.conflicts);
    BC_REQUIRE(database::pool_outcome{ configured.server.electrum.balance } == database::pool_outcome::optimistic);
    BC_REQUIRE(!configured.server.esplora.conflicts);
    BC_REQUIRE(database::pool_outcome{ configured.server.esplora.balance } == database::pool_outcome::pessimistic);
}

BC_AUTO_TEST_CASE(parser__parse__balance_unknown__false)
{
    const auto config = write_config("[electrum]\nbalance = unknown\n");
    const char* argv[]{ "bs", "-n", "regtest", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(!instance.parse(5, argv, error));
}

BC_AUTO_TEST_CASE(parser__parse__pool_section__database_and_node_configured)
{
    const auto config = write_config("[pool]\ncutoff_rate = 0.00001\nmaximum_outcomes = 8\nbytes_per_sigop = 10\ncompactor_ratio = 20\nminimum_fee_rate = 0.00002\n[mine]\nmaximum_chunk_depth = 5\n");
    const char* argv[]{ "bs", "-n", "regtest", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(5, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.database.cutoff_rate, 0.00001);
    BC_REQUIRE_EQUAL(instance.configured.database.maximum_outcomes, 8u);
    BC_REQUIRE_EQUAL(instance.configured.database.bytes_per_sigop, 10u);
    BC_REQUIRE_EQUAL(instance.configured.database.maximum_chunk_depth, 5u);
    BC_REQUIRE_EQUAL(instance.configured.database.compactor_ratio, 20u);
    BC_REQUIRE_EQUAL(instance.configured.node.pool.minimum_fee_rate, 0.00002);
}

BC_AUTO_TEST_CASE(parser__parse__absolute_paths__unchanged)
{
    const auto absolute = std::filesystem::current_path() / "logs";
    const auto config = write_config("[folders]\nconsole = " + absolute.string() + "\n[admin]\ncert_path = " + absolute.string() + "\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.log.console_path, system::config::path{ absolute });
    BC_REQUIRE_EQUAL(instance.configured.server.admin.cert_path, system::config::path{ absolute });
    BC_REQUIRE_EQUAL(instance.configured.network.path, root_path("mainnet"));
}

// bitcoin.genesis_block

BC_AUTO_TEST_CASE(parser__parse__known_genesis__genesis_network_defaults)
{
    const auto config = write_config(genesis_config(selection::testnet5));
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));

    const auto& configured = instance.configured;
    BC_REQUIRE(configured.bitcoin.network == selection::testnet5);
    BC_REQUIRE(configured.node.network == selection::testnet5);
    BC_REQUIRE(configured.server.network == selection::testnet5);
    BC_REQUIRE(configured.bitcoin.genesis_block.hash() == system::settings{ selection::testnet5 }.genesis_block.hash());
    BC_REQUIRE_EQUAL(configured.database.path, store_path("testnet5"));
}

BC_AUTO_TEST_CASE(parser__parse__unknown_genesis__mainnet_defaults)
{
    const auto config = write_config(unknown_genesis_config());
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));

    const auto& configured = instance.configured;
    BC_REQUIRE(configured.bitcoin.network == selection::mainnet);
    BC_REQUIRE(configured.node.network == selection::mainnet);
    BC_REQUIRE(configured.bitcoin.genesis_block.hash() != system::settings{ selection::mainnet }.genesis_block.hash());
    BC_REQUIRE_EQUAL(configured.database.path, store_path("mainnet"));
}

BC_AUTO_TEST_CASE(parser__parse__configured_network_known_genesis__configured_network_defaults)
{
    const auto config = write_config(genesis_config(selection::testnet5) + "network = signet\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));

    const auto& configured = instance.configured;
    BC_REQUIRE(configured.bitcoin.network == selection::signet);
    BC_REQUIRE(configured.bitcoin.genesis_block.hash() == system::settings{ selection::testnet5 }.genesis_block.hash());
    BC_REQUIRE_EQUAL(configured.database.path, store_path("signet"));
}

BC_AUTO_TEST_CASE(parser__parse__net_known_genesis__net_defaults)
{
    const auto config = write_config(genesis_config(selection::testnet5));
    const char* argv[]{ "bs", "-n", "testnet4", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(5, argv, error));

    const auto& configured = instance.configured;
    BC_REQUIRE(configured.bitcoin.network == selection::testnet4);
    BC_REQUIRE(configured.bitcoin.genesis_block.hash() == system::settings{ selection::testnet5 }.genesis_block.hash());
    BC_REQUIRE_EQUAL(configured.database.path, store_path("testnet4"));
}

// derive_buckets

BC_AUTO_TEST_CASE(parser__parse__tx_expected_above_32_bits__strong_buckets_link_terminal)
{
    const auto config = write_config("[table]\ntx.expected = 4294967301\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.database.strong.buckets, 0x7fffffff_u32);
}

// derive_coinbase

BC_AUTO_TEST_CASE(parser__parse__stratum_disabled__configured_defaults)
{
    const auto config = write_config("");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_weight, 2'000u);
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_sigops, 400u);
}

BC_AUTO_TEST_CASE(parser__parse__stratum_enabled__largest_address_coinbase)
{
    const auto config = write_config("[stratum_v1]\nconnections = 1\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_weight, 656u);
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_sigops, 4u);
}

BC_AUTO_TEST_CASE(parser__parse__prefix__configured)
{
    const auto config = write_config("[prefix]\np2kh = 111\np2sh = 196\nwif = 239\nwitness = tb\nsilent = tsp\nsilent_scan = tspscan\nsilent_spend = tspspend\nhd_private = 70615956\nhd_public = 70617039\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    const auto& prefix = instance.configured.bitcoin.prefix;
    BC_REQUIRE_EQUAL(prefix.p2kh, system::wallet::ctx::btc::test.p2kh);
    BC_REQUIRE_EQUAL(prefix.p2sh, system::wallet::ctx::btc::test.p2sh);
    BC_REQUIRE_EQUAL(prefix.wif, system::wallet::ctx::btc::test.wif);
    BC_REQUIRE_EQUAL(prefix.p2w, system::wallet::ctx::btc::test.p2w);
    BC_REQUIRE_EQUAL(prefix.sp, system::wallet::ctx::btc::test.sp);
    BC_REQUIRE_EQUAL(prefix.sp_scan, system::wallet::ctx::btc::test.sp_scan);
    BC_REQUIRE_EQUAL(prefix.sp_spend, system::wallet::ctx::btc::test.sp_spend);
    BC_REQUIRE_EQUAL(prefix.hd_prefixes(), system::wallet::ctx::btc::test.hd_prefixes());
}

BC_AUTO_TEST_CASE(parser__parse__prefix_on_testnet4__configured_governs)
{
    const auto config = write_config("[bitcoin]\nnetwork = testnet4\n[prefix]\nwitness = xx\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.bitcoin.prefix.p2w, "xx");
    BC_REQUIRE_EQUAL(instance.configured.bitcoin.prefix.p2kh, system::wallet::ctx::btc::test.p2kh);
}

BC_AUTO_TEST_CASE(parser__parse__stratum_payout_address__address_coinbase)
{
    const auto config = write_config("[stratum_v1]\nconnections = 1\npayout_address = bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kv8f3t4\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_weight, 608u);
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_sigops, 0u);
}

BC_AUTO_TEST_CASE(parser__parse__stratum_invalid_payout_address__largest_address_coinbase)
{
    const auto config = write_config("[stratum_v1]\nconnections = 1\npayout_address = bogus\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_weight, 656u);
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_sigops, 4u);
}

BC_AUTO_TEST_CASE(parser__parse__stratum_tag__tagged_coinbase)
{
    const auto config = write_config("[stratum_v1]\nconnections = 1\ncoinbase_tag = /x/\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_weight, 672u);
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_sigops, 4u);
}

BC_AUTO_TEST_CASE(parser__parse__stratum_configured_coinbase__configured_values)
{
    const auto config = write_config("[stratum_v1]\nconnections = 1\n[mine]\ncoinbase_weight = 3000\ncoinbase_sigops = 8\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_weight, 3'000u);
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_sigops, 8u);
}

BC_AUTO_TEST_CASE(parser__parse__stratum_v2_enabled__largest_address_coinbase)
{
    const auto config = write_config("[stratum_v2]\nconnections = 1\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_weight, 688u);
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_sigops, 4u);
}

BC_AUTO_TEST_CASE(parser__parse__stratum_both_enabled__v2_larger_coinbase)
{
    const auto config = write_config("[stratum_v1]\nconnections = 1\n[stratum_v2]\nconnections = 1\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_weight, 688u);
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_sigops, 4u);
}

BC_AUTO_TEST_CASE(parser__parse__stratum_both_enabled__v1_larger_coinbase)
{
    const auto config = write_config("[stratum_v1]\nconnections = 1\ncoinbase_tag = /xyzabcd/\n[stratum_v2]\nconnections = 1\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_weight, 696u);
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_sigops, 4u);
}

BC_AUTO_TEST_CASE(parser__parse__stratum_both_enabled__larger_weight_and_sigops)
{
    const auto config = write_config("[stratum_v1]\nconnections = 1\npayout_address = bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kv8f3t4\ncoinbase_tag = /abcdefghijklmnopqr/\n[stratum_v2]\nconnections = 1\n");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_weight, 692u);
    BC_REQUIRE_EQUAL(instance.configured.node.mine.coinbase_sigops, 4u);
}

// read_envelope

BC_AUTO_TEST_CASE(parser__read_envelope__no_store__unchanged)
{
    const auto config = write_config("");
    const char* argv[]{ "bs", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    instance.read_envelope();
    BC_REQUIRE(instance.stored_code);
    BC_REQUIRE(instance.configured.bitcoin.network == selection::mainnet);
}

BC_AUTO_TEST_CASE(parser__read_envelope__regtest_store__stored_defaults)
{
    const auto config = write_config("");
    const char* create_argv[]{ "bs", "-m", "-n", "regtest", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser creator{ selection::mainnet, pages, pages };
    BC_REQUIRE(creator.parse(6, create_argv, error));
    BC_REQUIRE(!creator.configured.initialize());
    creator.configured.database.path = store_path("mainnet");
    BC_REQUIRE(test::clear(creator.configured.database.path));
    server::server_node::store store{ creator.configured.database };
    BC_REQUIRE(!store.create([](auto, auto) {}));
    BC_REQUIRE(!store.close([](auto, auto) {}));

    const char* argv[]{ "bs", "-c", config.c_str() };
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    BC_REQUIRE(instance.configured.bitcoin.network == selection::mainnet);
    instance.read_envelope();

    BC_REQUIRE(!instance.stored_code);
    BC_REQUIRE(instance.stored.schema == database::envelope::compiled);
    BC_REQUIRE(instance.stored.network == selection::regtest);

    const auto& configured = instance.configured;
    BC_REQUIRE(configured.bitcoin.network == selection::regtest);
    BC_REQUIRE_EQUAL(configured.network.identifier, 3669344250u);
    BC_REQUIRE_EQUAL(configured.database.strong.buckets, 100'000u);
    BC_REQUIRE_EQUAL(configured.database.path, store_path("mainnet"));
    BC_REQUIRE_EQUAL(configured.log.console_path, root_path("mainnet"));
    BC_REQUIRE_EQUAL(configured.network.path, root_path("mainnet"));
}

BC_AUTO_TEST_CASE(parser__read_envelope__flush_locked_snapshot__snapshot_applied)
{
    const auto config = write_config("");
    const char* create_argv[]{ "bs", "-m", "-n", "regtest", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser creator{ selection::mainnet, pages, pages };
    BC_REQUIRE(creator.parse(6, create_argv, error));
    BC_REQUIRE(!creator.configured.initialize());
    creator.configured.database.path = store_path("mainnet");
    creator.configured.database.outs.buckets = 0;
    BC_REQUIRE(test::clear(creator.configured.database.path));
    server::server_node::store store{ creator.configured.database };
    BC_REQUIRE(!store.create([](auto, auto) {}));
    BC_REQUIRE(!store.snapshot([](auto, auto) {}));
    BC_REQUIRE(!store.close([](auto, auto) {}));
    BC_REQUIRE(test::create(store_path("mainnet") / "flush.lock"));

    const char* argv[]{ "bs", "-c", config.c_str() };
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    instance.read_envelope();
    BC_REQUIRE_EQUAL(instance.stored_code, database::error::flush_lock);
    BC_REQUIRE(instance.applied);
    BC_REQUIRE(instance.configured.bitcoin.network == selection::regtest);
    BC_REQUIRE_EQUAL(instance.configured.database.outs.buckets, 0u);
}

BC_AUTO_TEST_CASE(parser__read_envelope__flush_locked_without_snapshot__unchanged)
{
    const auto config = write_config("");
    const char* create_argv[]{ "bs", "-m", "-n", "regtest", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser creator{ selection::mainnet, pages, pages };
    BC_REQUIRE(creator.parse(6, create_argv, error));
    BC_REQUIRE(!creator.configured.initialize());
    creator.configured.database.path = store_path("mainnet");
    BC_REQUIRE(test::clear(creator.configured.database.path));
    server::server_node::store store{ creator.configured.database };
    BC_REQUIRE(!store.create([](auto, auto) {}));
    BC_REQUIRE(!store.close([](auto, auto) {}));
    BC_REQUIRE(test::create(store_path("mainnet") / "flush.lock"));

    const char* argv[]{ "bs", "-c", config.c_str() };
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(3, argv, error));
    instance.read_envelope();
    BC_REQUIRE_EQUAL(instance.stored_code, database::error::missing_snapshot);
    BC_REQUIRE(!instance.applied);
    BC_REQUIRE(instance.configured.bitcoin.network == selection::mainnet);
}

BC_AUTO_TEST_CASE(parser__read_envelope__specified_network__stored_defaults_specified_network)
{
    const auto config = write_config("");
    const char* create_argv[]{ "bs", "-m", "-n", "regtest", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser creator{ selection::mainnet, pages, pages };
    BC_REQUIRE(creator.parse(6, create_argv, error));
    BC_REQUIRE(!creator.configured.initialize());
    creator.configured.database.path = store_path("testnet4");
    BC_REQUIRE(test::clear(creator.configured.database.path));
    server::server_node::store store{ creator.configured.database };
    BC_REQUIRE(!store.create([](auto, auto) {}));
    BC_REQUIRE(!store.close([](auto, auto) {}));

    const char* argv[]{ "bs", "-n", "testnet4", "-c", config.c_str() };
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(5, argv, error));
    instance.read_envelope();

    BC_REQUIRE(!instance.stored_code);
    BC_REQUIRE(instance.stored.network == selection::regtest);

    const auto& configured = instance.configured;
    BC_REQUIRE(configured.bitcoin.network == selection::regtest);
    BC_REQUIRE_EQUAL(configured.network.identifier, 3669344250u);
    BC_REQUIRE_EQUAL(configured.database.strong.buckets, 100'000u);
    BC_REQUIRE(instance.overrides == system::string_list{ "network" });
}

BC_AUTO_TEST_CASE(parser__read_envelope__make__unchanged)
{
    const auto config = write_config("");
    const char* create_argv[]{ "bs", "-m", "-n", "regtest", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser creator{ selection::mainnet, pages, pages };
    BC_REQUIRE(creator.parse(6, create_argv, error));
    BC_REQUIRE(!creator.configured.initialize());
    BC_REQUIRE(test::clear(creator.configured.database.path));
    server::server_node::store store{ creator.configured.database };
    BC_REQUIRE(!store.create([](auto, auto) {}));
    BC_REQUIRE(!store.close([](auto, auto) {}));

    const char* argv[]{ "bs", "-m", "-n", "testnet4", "-c", config.c_str() };
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(6, argv, error));
    instance.read_envelope();
    BC_REQUIRE(instance.stored.network == selection::none);
    BC_REQUIRE(instance.configured.bitcoin.network == selection::testnet4);
}

// portable

static const std::string portable
{
    "[outbound]\nseed = seed.example.com\n"
    "[inbound]\nbind = 0.0.0.0\nself = 1.2.3.4\n"
    "[manual]\npeer = 5.6.7.8\n"
    "[bitcoind]\nbind = 127.0.0.1\nhost = localhost\n"
    "origin = example.com\n"
    "[esplora]\nbind = 127.0.0.1\nhost = localhost\n"
};

static void require_portable(const char* name, uint16_t peer,
    uint16_t bitcoind, uint16_t esplora)
{
    const auto config = write_config(portable);
    const char* argv[]{ "bs", "-n", name, "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    BC_REQUIRE(instance.parse(5, argv, error));
    BC_REQUIRE(!instance.configured.initialize());

    const auto& p2p = instance.configured.network;
    BC_REQUIRE_EQUAL(p2p.inbound.binds.front().port(), peer);
    BC_REQUIRE_EQUAL(p2p.inbound.selfs.front().port(), peer);
    BC_REQUIRE_EQUAL(p2p.manual.peers.front().port(), peer);
    BC_REQUIRE_EQUAL(p2p.outbound.seeds.front().port(), peer);

    const auto& services = instance.configured.server;
    BC_REQUIRE_EQUAL(services.bitcoind.binds.front().port(), bitcoind);
    BC_REQUIRE_EQUAL(services.esplora.binds.front().port(), esplora);

    using namespace network::config;
    const auto bitcoind_host = "localhost:" + std::to_string(bitcoind);
    const auto esplora_host = "localhost:" + std::to_string(esplora);
    const auto origin = "http://example.com:" + std::to_string(bitcoind);
    const auto& hosts = services.bitcoind.host_names();
    const auto& origins = services.bitcoind.origin_names();
    BC_REQUIRE(contains_host(hosts, bitcoind_host, 80));
    BC_REQUIRE(contains_origin(origins, origin, 80));
    BC_REQUIRE(contains_host(services.esplora.host_names(), esplora_host, 80));
}

static const std::string browser
{
    "[electrum]\n" "host = localhost\n" "origin = example.com\n"
    "allow_opaque_origin = true\n"
    "[sparrow]\n" "host = localhost\n" "origin = example.com\n"
    "allow_opaque_origin = true\n"
    "[stratum_v1]\n" "host = localhost\n" "origin = example.com\n"
    "allow_opaque_origin = true\n"
    "[stratum_v2]\n" "host = localhost\n" "origin = example.com\n"
    "allow_opaque_origin = true\n"
};

BC_AUTO_TEST_CASE(parser__parse__browser_policy__expected)
{
    const auto config = write_config(browser);
    const char* argv[]{ "bs", "-n", "mainnet", "-c", config.c_str() };
    std::ostringstream error{};
    server::parser instance{ selection::mainnet, pages, pages };
    const auto parsed = instance.parse(5, argv, error);
    const auto& services = instance.configured.server;
    BC_REQUIRE(parsed);
    BC_REQUIRE_EQUAL(services.electrum.hosts.size(), 1u);
    BC_REQUIRE_EQUAL(services.electrum.origins.size(), 1u);
    BC_REQUIRE(services.electrum.allow_opaque_origin);
    BC_REQUIRE_EQUAL(services.sparrow.hosts.size(), 1u);
    BC_REQUIRE_EQUAL(services.sparrow.origins.size(), 1u);
    BC_REQUIRE(services.sparrow.allow_opaque_origin);
    BC_REQUIRE_EQUAL(services.stratum_v1.hosts.size(), 1u);
    BC_REQUIRE_EQUAL(services.stratum_v1.origins.size(), 1u);
    BC_REQUIRE(services.stratum_v1.allow_opaque_origin);
    BC_REQUIRE_EQUAL(services.stratum_v2.hosts.size(), 1u);
    BC_REQUIRE_EQUAL(services.stratum_v2.origins.size(), 1u);
    BC_REQUIRE(services.stratum_v2.allow_opaque_origin);
}

BC_AUTO_TEST_CASE(parser__parse__portable_mainnet__mainnet_ports)
{
    require_portable("mainnet", 8333, 8280, 8780);
}

BC_AUTO_TEST_CASE(parser__parse__portable_testnet4__testnet4_ports)
{
    require_portable("testnet4", 48333, 48280, 48780);
}

BC_AUTO_TEST_CASE(parser__parse__portable_regtest__regtest_ports)
{
    require_portable("regtest", 18444, 28280, 28780);
}

BC_AUTO_TEST_SUITE_END()
