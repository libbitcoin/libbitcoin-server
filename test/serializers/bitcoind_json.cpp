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
#include "../test.hpp"
#include "../mocks/blocks.hpp"

using namespace system;

static std::string as_text(const system::json::value& value) NOEXCEPT
{
    return { value.as_string().c_str() };
}

// to_btc
// ----------------------------------------------------------------------------

BC_AUTO_TEST_SUITE(bitcoind_to_btc_tests)

BC_AUTO_TEST_CASE(bitcoind_json__to_btc__amounts__eight_places)
{
    BC_REQUIRE_EQUAL(system::json::serialize(to_btc(0)), "0.00000000");
    BC_REQUIRE_EQUAL(system::json::serialize(to_btc(100)), "0.00000100");
    BC_REQUIRE_EQUAL(system::json::serialize(to_btc(150'000'000)), "1.50000000");
    BC_REQUIRE_EQUAL(system::json::serialize(to_btc(2'100'000'000'000'000)), "21000000.00000000");
}

BC_AUTO_TEST_SUITE_END()

// bitcoind(header)
// ----------------------------------------------------------------------------
// The serializer moved to system, this guards the fields consumed by rpc.

BC_AUTO_TEST_SUITE(bitcoind_header_to_bitcoind_tests)

BC_AUTO_TEST_CASE(bitcoind_json__header_to_bitcoind__block1_header__maps_fields)
{
    const auto& header = test::block1.header();
    const auto out = system::json::value_from(bc::bitcoind(header)).as_object();

    BC_REQUIRE_EQUAL(as_text(out.at("hash")), encode_hash(header.hash()));
    BC_REQUIRE_EQUAL(out.at("version").to_number<int64_t>(), header.version());
    BC_REQUIRE_EQUAL(as_text(out.at("versionHex")), encode_base16(to_big_endian(header.version())));
    BC_REQUIRE_EQUAL(as_text(out.at("merkleroot")), encode_hash(header.merkle_root()));
    BC_REQUIRE_EQUAL(out.at("time").to_number<uint64_t>(), header.timestamp());
    BC_REQUIRE_EQUAL(out.at("nonce").to_number<uint64_t>(), header.nonce());
    BC_REQUIRE_EQUAL(as_text(out.at("bits")), encode_base16(to_big_endian(header.bits())));
    BC_REQUIRE(out.at("difficulty").is_number());
    BC_REQUIRE(!out.contains("height"));
    BC_REQUIRE(!out.contains("confirmations"));
}

BC_AUTO_TEST_SUITE_END()

// ----------------------------------------------------------------------------

struct bitcoind_json_setup_fixture
{
    DELETE_COPY_MOVE(bitcoind_json_setup_fixture);

    bitcoind_json_setup_fixture()
      : config_
        {
            system::chain::selection::mainnet,
            test::web_pages,
            test::web_pages
        },
        store_
        {
            [this]() NOEXCEPT -> const database::settings&
            {
                test::configure(config_);
                config_.database.path = TEST_DIRECTORY;
                return config_.database;
            }()
        },
        query_{ store_ }
    {
        try
        {
            BC_REQUIRE_MESSAGE(test::clear(test::directory), "json setup");
            config_.database.interval_depth = 2;

            const auto ec = store_.create([](auto, auto) {});
            BC_REQUIRE_MESSAGE(!ec, ec.message());
            BC_REQUIRE_MESSAGE(test::setup_ten_block_store(query_), "json initialize");
        }
        catch (...)
        {
            teardown();
            throw;
        }
    }

    ~bitcoind_json_setup_fixture()
    {
        teardown();
    }

    configuration config_;
    test::store_t store_;
    test::query_t query_;

private:
    void teardown()
    {
        const auto ec = store_.close([](auto, auto) {});
        BC_WARN_MESSAGE(!ec, ec.message());
        BC_WARN_MESSAGE(test::clear(test::directory), "json cleanup");
    }
};

BC_FIXTURE_TEST_SUITE(bitcoind_json_tests, bitcoind_json_setup_fixture)

// chain_name

BC_AUTO_TEST_CASE(bitcoind_json__chain_name__mainnet__main)
{
    system::settings settings{ system::chain::selection::mainnet };
    settings.initialize();
    BC_REQUIRE_EQUAL(chain_name(settings), "main");
}

BC_AUTO_TEST_CASE(bitcoind_json__chain_name__testnet3__test)
{
    system::settings settings{ system::chain::selection::testnet3 };
    settings.initialize();
    BC_REQUIRE_EQUAL(chain_name(settings), "test");
}

BC_AUTO_TEST_CASE(bitcoind_json__chain_name__testnet4__testnet4)
{
    system::settings settings{ system::chain::selection::testnet4 };
    settings.initialize();
    BC_REQUIRE_EQUAL(chain_name(settings), "testnet4");
}

BC_AUTO_TEST_CASE(bitcoind_json__chain_name__regtest__regtest)
{
    system::settings settings{ system::chain::selection::regtest };
    settings.initialize();
    BC_REQUIRE_EQUAL(chain_name(settings), "regtest");
}

BC_AUTO_TEST_CASE(bitcoind_json__chain_name__signet__signet)
{
    system::settings settings{ system::chain::selection::signet };
    settings.initialize();
    BC_REQUIRE_EQUAL(chain_name(settings), "signet");
}

BC_AUTO_TEST_CASE(bitcoind_json__chain_name__testnet5__testnet5)
{
    system::settings settings{ system::chain::selection::testnet5 };
    settings.initialize();
    BC_REQUIRE_EQUAL(chain_name(settings), "testnet5");
}

BC_AUTO_TEST_CASE(bitcoind_json__chain_name__uninitialized__unknown)
{
    const system::settings settings{ system::chain::selection::mainnet };
    BC_REQUIRE_EQUAL(chain_name(settings), "unknown");
}

// median_time

// The median of mainnet block 0..5 timestamps (self-inclusive, as bitcoind).
BC_AUTO_TEST_CASE(bitcoind_json__median_time__self_inclusive_window)
{
    const system::settings settings{ chain::selection::mainnet };
    const auto link = query_.to_header(test::block5_hash);
    BC_REQUIRE_EQUAL(median_time(query_, settings, link), 1231470173u);
}

// inject_block_context

BC_AUTO_TEST_CASE(bitcoind_json__inject_block_context__middle__height_confirmations_siblings)
{
    const system::settings settings{ chain::selection::mainnet };
    const auto link = query_.to_header(test::block5_hash);
    const auto header = query_.get_header(link);
    BC_REQUIRE(header);

    system::json::object out{};
    inject_block_context(out, query_, settings, link, *header);

    BC_REQUIRE_EQUAL(out.at("height").to_number<uint64_t>(), 5u);
    BC_REQUIRE_EQUAL(out.at("confirmations").to_number<int64_t>(), 5);
    BC_REQUIRE_EQUAL(out.at("mediantime").to_number<uint32_t>(), 1231470173u);
    BC_REQUIRE_EQUAL(as_text(out.at("previousblockhash")), encode_hash(test::block4_hash));
    BC_REQUIRE_EQUAL(as_text(out.at("nextblockhash")), encode_hash(test::block6_hash));
}

BC_AUTO_TEST_CASE(bitcoind_json__inject_block_context__genesis__no_previous)
{
    const system::settings settings{ chain::selection::mainnet };
    const auto link = query_.to_header(test::block0_hash);
    const auto header = query_.get_header(link);
    BC_REQUIRE(header);

    system::json::object out{};
    inject_block_context(out, query_, settings, link, *header);

    BC_REQUIRE_EQUAL(out.at("height").to_number<uint64_t>(), 0u);
    BC_REQUIRE_EQUAL(out.at("confirmations").to_number<int64_t>(), 10);
    BC_REQUIRE(!out.contains("previousblockhash"));
    BC_REQUIRE_EQUAL(as_text(out.at("nextblockhash")), encode_hash(test::block1_hash));
}

BC_AUTO_TEST_CASE(bitcoind_json__inject_block_context__top__no_next)
{
    const system::settings settings{ chain::selection::mainnet };
    const auto link = query_.to_header(test::block9_hash);
    const auto header = query_.get_header(link);
    BC_REQUIRE(header);

    system::json::object out{};
    inject_block_context(out, query_, settings, link, *header);

    BC_REQUIRE_EQUAL(out.at("height").to_number<uint64_t>(), 9u);
    BC_REQUIRE_EQUAL(out.at("confirmations").to_number<int64_t>(), 1);
    BC_REQUIRE_EQUAL(as_text(out.at("previousblockhash")), encode_hash(test::block8_hash));
    BC_REQUIRE(!out.contains("nextblockhash"));
}

// inject_tx_context

BC_AUTO_TEST_CASE(bitcoind_json__inject_tx_context__confirmed_coinbase__block_context)
{
    const auto txid = test::block1.transactions_ptr()->front()->hash(false);
    const auto link = query_.to_tx(txid);

    system::json::object out{};
    inject_tx_context(out, query_, link);

    BC_REQUIRE(out.at("in_active_chain").as_bool());
    BC_REQUIRE_EQUAL(as_text(out.at("blockhash")), encode_hash(test::block1_hash));
    BC_REQUIRE_EQUAL(out.at("confirmations").to_number<int64_t>(), 9);
    BC_REQUIRE_EQUAL(out.at("blocktime").to_number<uint64_t>(), test::block1.header().timestamp());
}

BC_AUTO_TEST_CASE(bitcoind_json__inject_tx_context__unknown__zero_confirmations)
{
    const auto link = query_.to_tx(null_hash);

    system::json::object out{};
    inject_tx_context(out, query_, link);

    BC_REQUIRE_EQUAL(out.at("confirmations").to_number<int64_t>(), 0);
    BC_REQUIRE(!out.contains("blockhash"));
    BC_REQUIRE(!out.contains("in_active_chain"));
}

// inject_block_context (unknown)

BC_AUTO_TEST_CASE(bitcoind_json__inject_block_context__unknown__unchanged)
{
    const system::settings settings{ chain::selection::mainnet };
    system::json::object out{};
    inject_block_context(out, query_, settings, database::header_link{}, test::block1.header());
    BC_REQUIRE(out.empty());
}

// chain_states_entry

BC_AUTO_TEST_CASE(bitcoind_json__chain_states_entry__top__expected)
{
    const auto link = query_.to_header(test::block9_hash);
    const auto out = chain_states_entry(query_, link, 1.0, true);
    BC_REQUIRE_EQUAL(std::get<uint64_t>(out.at("blocks").value()), 9u);
    BC_REQUIRE_EQUAL(std::get<network::rpc::string_t>(out.at("bestblockhash").value()), encode_hash(test::block9_hash));
    BC_REQUIRE_EQUAL(std::get<network::rpc::string_t>(out.at("bits").value()), "1d00ffff");
    BC_REQUIRE(std::get<bool>(out.at("validated").value()));
}

BC_AUTO_TEST_CASE(bitcoind_json__chain_states_entry__unknown__empty)
{
    BC_REQUIRE(chain_states_entry(query_, database::header_link{}, 1.0, true).empty());
}

// inject_activity

BC_AUTO_TEST_CASE(bitcoind_json__inject_activity__watched_output__receive_and_spend)
{
    using namespace network::rpc;
    BC_REQUIRE(query_.set(test::mock_block13, database::context{ 0, 10, 0 }, {}, false, false));

    const auto& txs = *test::mock_block13.transactions_ptr();
    const auto blockhash = encode_hash(test::mock_block13.hash());
    const auto script = test::mock_tx13.outputs_ptr()->front()->script().to_data(false);
    const std::unordered_set<std::string> watch{ encode_base16(script) };

    const json_t amount{ system::json::decimal{ 9, 8 } };
    array_t out{};
    BC_REQUIRE(inject_activity(out, query_, query_.to_header(test::mock_block13.hash()), watch, 0x00, 0x05, "bc", 0));
    BC_REQUIRE_EQUAL(out.size(), 2u);

    const auto& receive = std::get<object_t>(out.at(0).value());
    BC_REQUIRE_EQUAL(std::get<string_t>(receive.at("type").value()), "receive");
    BC_REQUIRE(std::get<json_t>(receive.at("amount").value()) == amount);
    BC_REQUIRE_EQUAL(std::get<string_t>(receive.at("blockhash").value()), blockhash);
    BC_REQUIRE_EQUAL(std::get<uint64_t>(receive.at("height").value()), 10u);
    BC_REQUIRE_EQUAL(std::get<string_t>(receive.at("txid").value()), encode_hash(test::mock_tx13.hash(false)));
    BC_REQUIRE_EQUAL(std::get<uint32_t>(receive.at("vout").value()), 0u);

    const auto& spend = std::get<object_t>(out.at(1).value());
    BC_REQUIRE_EQUAL(std::get<string_t>(spend.at("type").value()), "spend");
    BC_REQUIRE(std::get<json_t>(spend.at("amount").value()) == amount);
    BC_REQUIRE_EQUAL(std::get<string_t>(spend.at("blockhash").value()), blockhash);
    BC_REQUIRE_EQUAL(std::get<uint64_t>(spend.at("height").value()), 10u);
    BC_REQUIRE_EQUAL(std::get<string_t>(spend.at("spend_txid").value()), encode_hash(txs.back()->hash(false)));
    BC_REQUIRE_EQUAL(std::get<uint32_t>(spend.at("spend_vin").value()), 0u);
    BC_REQUIRE_EQUAL(std::get<string_t>(spend.at("prevout_txid").value()), encode_hash(test::mock_tx13.hash(false)));
    BC_REQUIRE_EQUAL(std::get<uint32_t>(spend.at("prevout_vout").value()), 0u);

    const auto& prevout_spk = std::get<json_t>(spend.at("prevout_spk").value());
    BC_REQUIRE_EQUAL(as_text(prevout_spk.at("address")), "1BaMPFdqMUQ46BV8iRcwbVfsam57oBLMM");
}

BC_AUTO_TEST_CASE(bitcoind_json__inject_activity__unwatched__empty)
{
    network::rpc::array_t out{};
    BC_REQUIRE(inject_activity(out, query_, query_.to_header(test::block1_hash), {}, 0x00, 0x05, "bc", 0));
    BC_REQUIRE(out.empty());
}

BC_AUTO_TEST_CASE(bitcoind_json__inject_activity__unknown_block__false)
{
    network::rpc::array_t out{};
    BC_REQUIRE(!inject_activity(out, query_, database::header_link{}, {}, 0x00, 0x05, "bc", 0));
}

BC_AUTO_TEST_SUITE_END()
