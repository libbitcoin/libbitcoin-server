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
#include "electrum_setup_fixture.hpp"

BC_FIXTURE_TEST_SUITE(electrum_tests, electrum_ten_block_setup_fixture)

using namespace system;
static const code not_found{ server::error::electrum::bad_request };
static const code wrong_version{ server::error::electrum::bad_request };
static const code invalid_argument{ server::error::electrum::bad_request };
static const code excessive_resource_usage
{
    server::error::electrum::excessive_resource_usage
};
static const std::string found_address{ "1BaMPFdqMUQ46BV8iRcwbVfsam57oBLMM" };
static const std::string bogus_hash{ "4242424242424242424242424242424242424242424242424242424242424242" };

// blockchain.utxo.get_address

BC_AUTO_TEST_CASE(electrum__blockchain_utxo_get_address__obsoleted_version__wrong_version)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    constexpr auto request = R"({{"id":901,"method":"blockchain.utxo.get_address","params":["{}",0]}})" "\n";
    const auto result = get_error(std::format(request, bogus_hash));
    BC_REQUIRE_EQUAL(result, wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_utxo_get_address__missing_arguments__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto response = get(R"({"id":903,"method":"blockchain.utxo.get_address","params":[]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_utxo_get_address__invalid_index__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    constexpr auto request = R"({{"id":901,"method":"blockchain.utxo.get_address","params":["{}",-1]}})" "\n";
    const auto result = get_error(std::format(request, bogus_hash));
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_utxo_get_address__invalid_hash__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto result = get_error(R"({"id":904,"method":"blockchain.utxo.get_address","params":["not_a_hash", 0]})" "\n");
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_utxo_get_address__tx_not_found__null)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    constexpr auto request = R"({{"id":901,"method":"blockchain.utxo.get_address","params":["{}",0]}})" "\n";
    const auto response = get(std::format(request, bogus_hash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_null());
}

BC_AUTO_TEST_CASE(electrum__blockchain_utxo_get_address__index_out_of_range__null)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto hash = test::genesis.transactions_ptr()->front()->hash(false);
    constexpr auto request = R"({{"id":903,"method":"blockchain.utxo.get_address","params":["{}",1]}})" "\n";
    const auto response = get(std::format(request, encode_hash(hash)));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_null());
}

BC_AUTO_TEST_CASE(electrum__blockchain_utxo_get_address__genesis_p2pk__null)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto hash = test::genesis.transactions_ptr()->front()->hash(false);
    constexpr auto request = R"({{"id":902,"method":"blockchain.utxo.get_address","params":["{}",0]}})" "\n";
    const auto response = get(std::format(request, encode_hash(hash)));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_null());
}

BC_AUTO_TEST_CASE(electrum__blockchain_utxo_get_address__p2kh__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    // Add a confirmed p2sh/p2kh block.
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), false));

    const auto hash = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    constexpr auto request = R"({{"id":901,"method":"blockchain.utxo.get_address","params":["{}",0]}})" "\n";
    const auto response = get(std::format(request, encode_hash(hash)));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());

    const auto& result = response.at("result").as_string();
    BC_REQUIRE_EQUAL(result, found_address);
}

BC_AUTO_TEST_CASE(electrum__blockchain_utxo_get_address__p2sh__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    // Add a confirmed p2sh/p2kh block.
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), false));

    const auto hash = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    constexpr auto request = R"({{"id":901,"method":"blockchain.utxo.get_address","params":["{}",1]}})" "\n";
    const auto response = get(std::format(request, encode_hash(hash)));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());

    const auto& result = response.at("result").as_string();
    BC_REQUIRE_EQUAL(result, "31xsx7sPoS2UfoUAKfoXLX6wTPvpetyo7s");
}

// blockchain.outpoint.get_status

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_get_status__insufficient_version__wrong_version)
{
    BC_REQUIRE(handshake(electrum::version::v1_6));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.outpoint.get_status","params":["{}",0]}})" "\n";
    const auto result = get_error(std::format(request, bogus_hash));
    BC_REQUIRE_EQUAL(result, wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_get_status__missing_arguments__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto response = get(R"({"id":1102,"method":"blockchain.outpoint.get_status","params":[]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_get_status__invalid_hash__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto result = get_error(R"({"id":1103,"method":"blockchain.outpoint.get_status","params":["not_a_hash", 0]})" "\n");
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_get_status__invalid_index__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    constexpr auto request = R"({{"id":1104,"method":"blockchain.outpoint.get_status","params":["{}",-1]}})" "\n";
    const auto result = get_error(std::format(request, bogus_hash));
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_get_status__invalid_hint_encoding__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    constexpr auto request = R"({{"id":1104,"method":"blockchain.outpoint.get_status","params":["{}",0,"not_hex"]}})" "\n";
    const auto result = get_error(std::format(request, bogus_hash));
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_get_status__script_hint__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto& coinbase = *test::block1.transactions_ptr()->at(0);
    const auto hint = encode_base16(coinbase.outputs_ptr()->at(0)->script().to_data(false));
    constexpr auto request = R"({{"id":1108,"method":"blockchain.outpoint.get_status","params":["{}",0,"{}"]}})" "\n";
    const auto response = get(std::format(request, encode_hash(coinbase.hash(false)), hint));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto& history = response.at("result").as_object();
    REQUIRE_NO_THROW_TRUE(history.at("funder_height").is_int64());
    BC_REQUIRE_EQUAL(history.at("funder_height").as_int64(), 1);
    BC_REQUIRE(!history.contains("spender_txhash"));
    BC_REQUIRE(!history.contains("spender_height"));
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_get_status__tx_not_found__empty_object)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    constexpr auto request = R"({{"id":1105,"method":"blockchain.outpoint.get_status","params":["{}",0]}})" "\n";
    const auto response = get(std::format(request, bogus_hash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").as_object().empty());
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_get_status__confirmed_unspent__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto hash = test::block1.transactions_ptr()->at(0)->hash(false);
    constexpr auto request = R"({{"id":1106,"method":"blockchain.outpoint.get_status","params":["{}",0]}})" "\n";
    const auto response = get(std::format(request, encode_hash(hash)));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto& history = response.at("result").as_object();
    REQUIRE_NO_THROW_TRUE(history.at("funder_height").is_int64());
    BC_REQUIRE_EQUAL(history.at("funder_height").as_int64(), 1);
    BC_REQUIRE(!history.contains("spender_txhash"));
    BC_REQUIRE(!history.contains("spender_height"));
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_get_status__confirmed_spent__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));

    const auto hash1 = test::block1.transactions_ptr()->at(0)->hash(false);
    constexpr auto request = R"({{"id":1107,"method":"blockchain.outpoint.get_status","params":["{}",0]}})" "\n";
    const auto response = get(std::format(request, encode_hash(hash1)));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto& history = response.at("result").as_object();
    REQUIRE_NO_THROW_TRUE(history.at("funder_height").is_int64());
    REQUIRE_NO_THROW_TRUE(history.at("spender_height").is_int64());
    REQUIRE_NO_THROW_TRUE(history.at("spender_txhash").is_string());
    BC_REQUIRE_EQUAL(history.at("funder_height").as_int64(), 1);
    BC_REQUIRE_EQUAL(history.at("spender_height").as_int64(), 10);
    BC_REQUIRE_EQUAL(history.at("spender_txhash").as_string(), encode_hash(hash10));
}

// blockchain.outpoint.subscribe

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_subscribe__insufficient_version__wrong_version)
{
    BC_REQUIRE(handshake(electrum::version::v1_6));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.outpoint.subscribe","params":["{}",0]}})" "\n";
    const auto result = get_error(std::format(request, bogus_hash));
    BC_REQUIRE_EQUAL(result, wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_subscribe__missing_arguments__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto response = get(R"({"id":1102,"method":"blockchain.outpoint.subscribe","params":[]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_subscribe__invalid_hash__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto result = get_error(R"({"id":1103,"method":"blockchain.outpoint.subscribe","params":["not_a_hash", 0]})" "\n");
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_subscribe__invalid_index__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    constexpr auto request = R"({{"id":1104,"method":"blockchain.outpoint.subscribe","params":["{}",-1]}})" "\n";
    const auto result = get_error(std::format(request, bogus_hash));
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_subscribe__invalid_hint_encoding__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    constexpr auto request = R"({{"id":1104,"method":"blockchain.outpoint.subscribe","params":["{}",-1,"not_hex"]}})" "\n";
    const auto result = get_error(std::format(request, bogus_hash));
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_subscribe__invalid_hint__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    constexpr auto request = R"({{"id":1104,"method":"blockchain.outpoint.subscribe","params":["{}",-1,""]}})" "\n";
    const auto result = get_error(std::format(request, bogus_hash));
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_subscribe__extra_argument__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    constexpr auto request = R"({{"id":1104,"method":"blockchain.outpoint.subscribe","params":["{}",-1,"00",42]}})" "\n";
    const auto response = get(std::format(request, bogus_hash));
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_subscribe__tx_not_found__empty_object)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    constexpr auto request = R"({{"id":1105,"method":"blockchain.outpoint.subscribe","params":["{}",0]}})" "\n";
    const auto response = get(std::format(request, bogus_hash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").as_object().empty());
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_subscribe__confirmed_unspent__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto hash = test::block1.transactions_ptr()->at(0)->hash(false);
    constexpr auto request = R"({{"id":1106,"method":"blockchain.outpoint.subscribe","params":["{}",0]}})" "\n";
    const auto response = get(std::format(request, encode_hash(hash)));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto& history = response.at("result").as_object();
    REQUIRE_NO_THROW_TRUE(history.at("funder_height").is_int64());
    BC_REQUIRE(!history.contains("spender_txhash"));
    BC_REQUIRE(!history.contains("spender_height"));
    BC_REQUIRE_EQUAL(history.at("funder_height").as_int64(), 1);
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_subscribe__exceeds_maximum_subscriptions__excessive_resource_usage)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));
    BC_REQUIRE_EQUAL(config_.server.electrum.maximum_subscriptions, 2u);

    const auto hash1 = encode_hash(test::block1.transactions_ptr()->at(0)->hash(false));
    const auto hash2 = encode_hash(test::block2.transactions_ptr()->at(0)->hash(false));
    const auto hash3 = encode_hash(test::block3.transactions_ptr()->at(0)->hash(false));
    constexpr auto request = R"({{"id":1110,"method":"blockchain.outpoint.subscribe","params":["{}",0]}})" "\n";
    const auto response1 = get(std::format(request, hash1));
    BC_REQUIRE_MESSAGE(response1.is_object() && response1.as_object().contains("result"), serialize(response1));

    const auto response2 = get(std::format(request, hash2));
    BC_REQUIRE_MESSAGE(response2.is_object() && response2.as_object().contains("result"), serialize(response2));

    const auto result = get_error(std::format(request, hash3));
    BC_REQUIRE_EQUAL(result, excessive_resource_usage.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_subscribe__one_spender__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));

    const auto hash1 = test::block1.transactions_ptr()->at(0)->hash(false);
    constexpr auto request = R"({{"id":1107,"method":"blockchain.outpoint.subscribe","params":["{}",0]}})" "\n";
    const auto response = get(std::format(request, encode_hash(hash1)));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto& history = response.at("result").as_object();
    REQUIRE_NO_THROW_TRUE(history.at("funder_height").is_int64());
    REQUIRE_NO_THROW_TRUE(history.at("spender_height").is_int64());
    REQUIRE_NO_THROW_TRUE(history.at("spender_txhash").is_string());
    BC_REQUIRE_EQUAL(history.at("funder_height").as_int64(), 1);
    BC_REQUIRE_EQUAL(history.at("spender_height").as_int64(), 10);
    BC_REQUIRE_EQUAL(history.at("spender_txhash").as_string(), encode_hash(hash10));
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_subscribe__spender_reorganized__funder_only_notify)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));

    const auto hash1 = encode_hash(test::block1.transactions_ptr()->at(0)->hash(false));
    constexpr auto request = R"({{"id":1107,"method":"blockchain.outpoint.subscribe","params":["{}",0]}})" "\n";
    const auto response = get(std::format(request, hash1));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").at("spender_height").is_int64());
    BC_REQUIRE_EQUAL(response.at("result").at("spender_height").as_int64(), 10);

    query_.pop_confirmed(); // 10
    notify(node::chases::reorganized{ 0 });
    notify(node::chases::organized{ 0 });

    const auto notification = receive();
    REQUIRE_NO_THROW_TRUE(notification.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification.at("params").is_array());
    BC_REQUIRE_EQUAL(notification.at("method").as_string(), "blockchain.outpoint.subscribe");

    const auto& params = notification.at("params").as_array();
    BC_REQUIRE_EQUAL(params.size(), 3u);
    BC_REQUIRE_EQUAL(params.at(0).as_string(), hash1);

    const auto& history = params.at(2).as_object();
    REQUIRE_NO_THROW_TRUE(history.at("funder_height").is_int64());
    BC_REQUIRE_EQUAL(history.at("funder_height").as_int64(), 1);
    BC_REQUIRE(!history.contains("spender_txhash"));
    BC_REQUIRE(!history.contains("spender_height"));
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_subscribe__funder_reorganized__not_found_notify)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));

    const auto hash10 = encode_hash(test::mock_block10.transactions_ptr()->at(1)->hash(false));
    constexpr auto request = R"({{"id":1107,"method":"blockchain.outpoint.subscribe","params":["{}",0]}})" "\n";
    const auto response = get(std::format(request, hash10));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").at("funder_height").is_int64());
    BC_REQUIRE_EQUAL(response.at("result").at("funder_height").as_int64(), 10);

    query_.pop_confirmed(); // 10
    notify(node::chases::reorganized{ 0 });
    notify(node::chases::organized{ 0 });

    const auto notification = receive();
    REQUIRE_NO_THROW_TRUE(notification.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification.at("params").is_array());
    BC_REQUIRE_EQUAL(notification.at("method").as_string(), "blockchain.outpoint.subscribe");

    const auto& params = notification.at("params").as_array();
    BC_REQUIRE_EQUAL(params.size(), 3u);
    BC_REQUIRE_EQUAL(params.at(0).as_string(), hash10);
    BC_REQUIRE(params.at(2).as_object().empty());
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_subscribe__two_spenders__confirmed_spender)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    // Pop blocks 9-1 from default fixture.
    query_.pop_confirmed(); // 9
    query_.pop_confirmed(); // 8
    query_.pop_confirmed(); // 7
    query_.pop_confirmed(); // 6
    query_.pop_confirmed(); // 5
    query_.pop_confirmed(); // 4
    query_.pop_confirmed(); // 3
    query_.pop_confirmed(); // 2
    query_.pop_confirmed(); // 1
    BC_REQUIRE_EQUAL(query_.get_top_confirmed(), 0u);

    BC_REQUIRE(query_.set(test::block1a, database::context{ 0, 1, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::block2a, database::context{ 0, 2, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::block3a, database::context{ 0, 3, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::block1a.hash()), true));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::block2a.hash()), true));
    const auto hash1 = encode_hash(test::block1a.transactions_ptr()->at(0)->hash(false));
    const auto hash2 = encode_hash(test::block2a.transactions_ptr()->at(0)->hash(false));

    // block1a tx0 output0 [confirmed 1]
    constexpr auto request = R"({{"id":1107,"method":"blockchain.outpoint.subscribe","params":["{}",0]}})" "\n";
    const auto response = get(std::format(request, hash1));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    // spent by block2a tx0 input0 [confirmed 2]
    // block3a tx0 input1 is not pooled [unknown]
    const auto& result = response.at("result").as_object();
    REQUIRE_NO_THROW_TRUE(result.at("funder_height").is_int64());
    REQUIRE_NO_THROW_TRUE(result.at("spender_height").is_int64());
    REQUIRE_NO_THROW_TRUE(result.at("spender_txhash").is_string());
    BC_REQUIRE_EQUAL(result.at("funder_height").as_int64(), 1);
    BC_REQUIRE_EQUAL(result.at("spender_height").as_int64(), 2);
    BC_REQUIRE_EQUAL(result.at("spender_txhash").as_string(), hash2);
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_subscribe__not_found_progressive__expected_notifications)
{
    config_.server.electrum.conflicts = true;
    BC_REQUIRE(handshake(electrum::version::v1_7));

    // Pop blocks 9-1 from default fixture.
    query_.pop_confirmed(); // 9
    query_.pop_confirmed(); // 8
    query_.pop_confirmed(); // 7
    query_.pop_confirmed(); // 6
    query_.pop_confirmed(); // 5
    query_.pop_confirmed(); // 4
    query_.pop_confirmed(); // 3
    query_.pop_confirmed(); // 2
    query_.pop_confirmed(); // 1
    BC_REQUIRE_EQUAL(query_.get_top_confirmed(), 0u);

    // Doesn't yet exist.
    const auto hash1 = encode_hash(test::block1a.transactions_ptr()->at(0)->hash(false));
    const auto hash2 = encode_hash(test::block2a.transactions_ptr()->at(0)->hash(false));
    const auto hash3 = encode_hash(test::block3a.transactions_ptr()->at(0)->hash(false));
    const auto hash4 = encode_hash(test::tx4.hash(false));
    constexpr int64_t tx1_index0{};

    // block1a tx0 output0 [missing]
    constexpr auto request = R"({{"id":1107,"method":"blockchain.outpoint.subscribe","params":["{}",{}]}})" "\n";
    const auto response = get(std::format(request, hash1, tx1_index0));

    // Not found.
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").as_object().empty());

    // block1a tx0 output0 [confirmed]
    BC_REQUIRE(query_.set(test::block1a, database::context{ 0, 1, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::block1a.hash()), true));

    // Trigger node chaser event to electrum event subscriber.
    notify(node::chases::organized{ query_.to_header(test::block1a.hash()).value });

    // always same
    const auto notification1 = receive();
    REQUIRE_NO_THROW_TRUE(notification1.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification1.at("params").is_array());
    BC_REQUIRE_EQUAL(notification1.at("method").as_string(), "blockchain.outpoint.subscribe");

    // always same
    const auto& params1 = notification1.at("params").as_array();
    BC_REQUIRE_EQUAL(params1.size(), 3u);
    BC_REQUIRE(params1.at(0).is_string());
    BC_REQUIRE(params1.at(1).is_number());
    BC_REQUIRE(params1.at(2).is_object());

    // always same
    BC_REQUIRE_EQUAL(params1.at(0).as_string(), hash1);
    BC_REQUIRE_EQUAL(params1.at(1).as_int64(), tx1_index0);

    // Outpoint exists now, confirmed and with no spender.
    const auto& history1 = params1.at(2).as_object();
    REQUIRE_NO_THROW_TRUE(history1.at("funder_height").is_int64());
    BC_REQUIRE_EQUAL(history1.at("funder_height").as_int64(), 1); // outpoint confirmed at 1
    BC_REQUIRE(!history1.contains("spender_txhash"));
    BC_REQUIRE(!history1.contains("spender_height"));

    // spend by block2a tx0 input0 [confirmable]
    BC_REQUIRE(query_.set(test::block2a, database::context{ 0, 2, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_tx(query_, *test::block2a.transactions_ptr()->at(0), config_.bitcoin));

    // Trigger node chaser event to electrum event subscriber.
    notify(node::chases::transaction{ query_.to_tx(test::block2a.transactions_ptr()->at(0)->hash(false)).value });

    // always same
    const auto notification2 = receive();
    REQUIRE_NO_THROW_TRUE(notification2.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification2.at("params").is_array());
    BC_REQUIRE_EQUAL(notification2.at("method").as_string(), "blockchain.outpoint.subscribe");

    // always same
    const auto& params2 = notification2.at("params").as_array();
    BC_REQUIRE_EQUAL(params2.size(), 3u);
    BC_REQUIRE(params2.at(0).is_string());
    BC_REQUIRE(params2.at(1).is_number());
    BC_REQUIRE(params2.at(2).is_object());

    // always same
    BC_REQUIRE_EQUAL(params2.at(0).as_string(), hash1);
    BC_REQUIRE_EQUAL(params2.at(1).as_int64(), tx1_index0); // index

    const auto& history2 = params2.at(2).as_object();
    REQUIRE_NO_THROW_TRUE(history2.at("funder_height").is_int64());
    REQUIRE_NO_THROW_TRUE(history2.at("spender_height").is_int64());
    REQUIRE_NO_THROW_TRUE(history2.at("spender_txhash").is_string());
    BC_REQUIRE_EQUAL(history2.at("funder_height").as_int64(), 1); // outpoint confirmed at 1
    BC_REQUIRE_EQUAL(history2.at("spender_height").as_int64(), 0); // confirmable block2a spender
    BC_REQUIRE_EQUAL(history2.at("spender_txhash").as_string(), hash2);

    // spent by block3a tx0 input1 [confirmable]
    BC_REQUIRE(query_.set(test::block3a, database::context{ 0, 3, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_tx(query_, *test::block3a.transactions_ptr()->at(0), config_.bitcoin));

    // spent by tx4 input0 [confirmable]
    BC_REQUIRE(query_.set(test::tx4));
    BC_REQUIRE(test::pool_tx(query_, test::tx4, config_.bitcoin));

    // Trigger node chaser event to electrum event subscriber.
    notify(node::chases::transaction{ query_.to_tx(test::tx4.hash(false)).value });

    // tx4 reports before block1a.tx0 (both rooted) due to text hash sort.
    BC_REQUIRE_LT(hash4, hash2);

    // tx4 (confirmable) spends block1a (confirmed), so height is rooted (0).

    // always same
    const auto notification3 = receive();
    REQUIRE_NO_THROW_TRUE(notification3.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification3.at("params").is_array());
    BC_REQUIRE_EQUAL(notification3.at("method").as_string(), "blockchain.outpoint.subscribe");

    // always same
    const auto& params3 = notification3.at("params").as_array();
    BC_REQUIRE_EQUAL(params3.size(), 3u);
    BC_REQUIRE(params3.at(0).is_string());
    BC_REQUIRE(params3.at(1).is_number());
    BC_REQUIRE(params3.at(2).is_object());

    // always same
    BC_REQUIRE_EQUAL(params3.at(0).as_string(), hash1);
    BC_REQUIRE_EQUAL(params3.at(1).as_int64(), tx1_index0);

    const auto& history3 = params3.at(2).as_object();
    REQUIRE_NO_THROW_TRUE(history3.at("funder_height").is_int64());
    REQUIRE_NO_THROW_TRUE(history3.at("spender_height").is_int64());
    REQUIRE_NO_THROW_TRUE(history3.at("spender_txhash").is_string());
    BC_REQUIRE_EQUAL(history3.at("funder_height").as_int64(), 1); // outpoint confirmed at 1
    BC_REQUIRE_EQUAL(history3.at("spender_height").as_int64(), 0); // rooted
    BC_REQUIRE_EQUAL(history3.at("spender_txhash").as_string(), hash4);

    // Multiple notifications sent given multiple spender changes.
    // block3a (confirmable) spends block1a (confirmed), so height rooted (0).
    
    // always same
    const auto notification4 = receive();
    REQUIRE_NO_THROW_TRUE(notification4.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification4.at("params").is_array());
    BC_REQUIRE_EQUAL(notification4.at("method").as_string(), "blockchain.outpoint.subscribe");
    
    // always same
    const auto& params4 = notification4.at("params").as_array();
    BC_REQUIRE_EQUAL(params4.size(), 3u);
    BC_REQUIRE(params4.at(0).is_string());
    BC_REQUIRE(params4.at(1).is_number());
    BC_REQUIRE(params4.at(2).is_object());
    
    // always same
    BC_REQUIRE_EQUAL(params4.at(0).as_string(), hash1);
    BC_REQUIRE_EQUAL(params4.at(1).as_int64(), tx1_index0);

    const auto& history4 = params4.at(2).as_object();
    REQUIRE_NO_THROW_TRUE(history4.at("funder_height").is_int64());
    REQUIRE_NO_THROW_TRUE(history4.at("spender_height").is_int64());
    REQUIRE_NO_THROW_TRUE(history4.at("spender_txhash").is_string());
    BC_REQUIRE_EQUAL(history4.at("funder_height").as_int64(), 1); // outpoint confirmed at 1
    BC_REQUIRE_EQUAL(history4.at("spender_height").as_int64(), 0); // rooted
    BC_REQUIRE_EQUAL(history4.at("spender_txhash").as_string(), hash3);

    // confirm spending block2a tx0 input0 [confirmed]
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::block2a.hash()), true));

    // Trigger node chaser event to electrum event subscriber.
    notify(node::chases::organized{ query_.to_header(test::block2a.hash()).value });

    // always same
    const auto notification5 = receive();
    REQUIRE_NO_THROW_TRUE(notification5.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification5.at("params").is_array());
    BC_REQUIRE_EQUAL(notification5.at("method").as_string(), "blockchain.outpoint.subscribe");

    // always same
    const auto& params5 = notification5.at("params").as_array();
    BC_REQUIRE_EQUAL(params5.size(), 3u);
    BC_REQUIRE(params5.at(0).is_string());
    BC_REQUIRE(params5.at(1).is_number());
    BC_REQUIRE(params5.at(2).is_object());

    // always same
    BC_REQUIRE_EQUAL(params5.at(0).as_string(), hash1);
    BC_REQUIRE_EQUAL(params5.at(1).as_int64(), tx1_index0);

    const auto& history5 = params5.at(2).as_object();
    REQUIRE_NO_THROW_TRUE(history5.at("funder_height").is_int64());
    REQUIRE_NO_THROW_TRUE(history5.at("spender_height").is_int64());
    REQUIRE_NO_THROW_TRUE(history5.at("spender_txhash").is_string());
    BC_REQUIRE_EQUAL(history5.at("funder_height").as_int64(), 1); // outpoint confirmed at 1
    BC_REQUIRE_EQUAL(history5.at("spender_height").as_int64(), 2); // block2a tx0 confirmed
    BC_REQUIRE_EQUAL(history5.at("spender_txhash").as_string(), hash2);
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_subscribe__transaction_notify__found_spender_notification)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    // Pop blocks 9-1 from default fixture.
    query_.pop_confirmed(); // 9
    query_.pop_confirmed(); // 8
    query_.pop_confirmed(); // 7
    query_.pop_confirmed(); // 6
    query_.pop_confirmed(); // 5
    query_.pop_confirmed(); // 4
    query_.pop_confirmed(); // 3
    query_.pop_confirmed(); // 2
    query_.pop_confirmed(); // 1
    BC_REQUIRE_EQUAL(query_.get_top_confirmed(), 0u);

    BC_REQUIRE(query_.set(test::block1a, database::context{ 0, 1, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::block1a.hash()), true));
    const auto hash1 = encode_hash(test::block1a.transactions_ptr()->at(0)->hash(false));
    const auto hash4 = encode_hash(test::tx4.hash(false));

    constexpr auto request = R"({{"id":1109,"method":"blockchain.outpoint.subscribe","params":["{}",0]}})" "\n";
    const auto response1 = get(std::format(request, bogus_hash));
    REQUIRE_NO_THROW_TRUE(response1.at("result").as_object().empty());

    const auto response2 = get(std::format(request, hash1));
    REQUIRE_NO_THROW_TRUE(response2.at("result").is_object());
    BC_REQUIRE_EQUAL(response2.at("result").as_object().at("funder_height").as_int64(), 1);

    BC_REQUIRE(query_.set(test::tx4));
    BC_REQUIRE(test::pool_tx(query_, test::tx4, 2));
    notify(node::chases::transaction{ query_.to_tx(test::tx4.hash(false)).value });

    const auto notification = receive();
    REQUIRE_NO_THROW_TRUE(notification.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification.at("params").is_array());
    BC_REQUIRE_EQUAL(notification.at("method").as_string(), "blockchain.outpoint.subscribe");

    const auto& params = notification.at("params").as_array();
    BC_REQUIRE_EQUAL(params.size(), 3u);
    BC_REQUIRE(params.at(2).is_object());
    BC_REQUIRE_EQUAL(params.at(0).as_string(), hash1);
    BC_REQUIRE_EQUAL(params.at(1).as_int64(), 0);

    const auto& history = params.at(2).as_object();
    REQUIRE_NO_THROW_TRUE(history.at("funder_height").is_int64());
    REQUIRE_NO_THROW_TRUE(history.at("spender_height").is_int64());
    REQUIRE_NO_THROW_TRUE(history.at("spender_txhash").is_string());
    BC_REQUIRE_EQUAL(history.at("funder_height").as_int64(), 1);
    BC_REQUIRE_EQUAL(history.at("spender_height").as_int64(), 0);
    BC_REQUIRE_EQUAL(history.at("spender_txhash").as_string(), hash4);
}

// blockchain.outpoint.unsubscribe

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_unsubscribe__insufficient_version__wrong_version)
{
    BC_REQUIRE(handshake(electrum::version::v1_6));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.outpoint.unsubscribe","params":["{}",0]}})" "\n";
    const auto result = get_error(std::format(request, bogus_hash));
    BC_REQUIRE_EQUAL(result, wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_unsubscribe__missing_arguments__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto response = get(R"({"id":1102,"method":"blockchain.outpoint.unsubscribe","params":[]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_unsubscribe__invalid_hash__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto result = get_error(R"({"id":1103,"method":"blockchain.outpoint.unsubscribe","params":["4242", 0]})" "\n");
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_unsubscribe__invalid_index__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    constexpr auto request = R"({{"id":1104,"method":"blockchain.outpoint.unsubscribe","params":["{}",-1]}})" "\n";
    const auto result = get_error(std::format(request, bogus_hash));
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_unsubscribe__extra_argument__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    constexpr auto request = R"({{"id":1104,"method":"blockchain.outpoint.unsubscribe","params":["{}",-1,""]}})" "\n";
    const auto response = get(std::format(request, bogus_hash));
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_unsubscribe__unsubscribed__false)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.outpoint.unsubscribe","params":["{}",0]}})" "\n";
    const auto response = get(std::format(request, bogus_hash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_bool());
    BC_REQUIRE(!response.at("result").as_bool());
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_unsubscribe__subscribed__true)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto hash1 = encode_hash(test::block1.transactions_ptr()->at(0)->hash(false));
    constexpr auto request1 = R"({{"id":1107,"method":"blockchain.outpoint.subscribe","params":["{}",0]}})" "\n";
    const auto response1 = get(std::format(request1, hash1));
    REQUIRE_NO_THROW_TRUE(response1.at("result").is_object());

    constexpr auto request2 = R"({{"id":1101,"method":"blockchain.outpoint.unsubscribe","params":["{}",0]}})" "\n";
    const auto response2 = get(std::format(request2, hash1));
    REQUIRE_NO_THROW_TRUE(response2.at("result").as_bool());
}

BC_AUTO_TEST_CASE(electrum__blockchain_outpoint_unsubscribe__pipelined_request__own_ids)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    constexpr auto request = R"({{"id":1110,"method":"blockchain.outpoint.unsubscribe","params":["{}",0]}})" "\n" R"({{"id":1111,"method":"server.ping","params":[]}})" "\n";
    const auto response1 = get(std::format(request, bogus_hash));
    const auto response2 = receive();
    BC_REQUIRE_MESSAGE(response1.is_object() && response1.as_object().contains("result"), serialize(response1));
    BC_REQUIRE_MESSAGE(response2.is_object() && response2.as_object().contains("result"), serialize(response2));
    BC_REQUIRE_EQUAL(response1.at("id").as_int64(), 1110);
    BC_REQUIRE_EQUAL(response2.at("id").as_int64(), 1111);
    REQUIRE_NO_THROW_TRUE(response1.at("result").is_bool());
}

BC_AUTO_TEST_SUITE_END()
