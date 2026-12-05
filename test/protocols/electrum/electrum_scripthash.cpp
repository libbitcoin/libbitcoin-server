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

using namespace system;
static const code not_found{ server::error::electrum::bad_request };
static const code wrong_version{ server::error::electrum::bad_request };
static const code invalid_argument{ server::error::electrum::bad_request };
static const code excessive_history{ server::error::electrum::excessive_history };
static const std::string bogus_scripthash{ "9c2c84a6cf9809e08af19557e28d38257e6fee6981269760637a5f9dfb000b05" };
static const std::string found_scripthash{ "bad83872c90886be19b98734fd16741611efcd9f5de699c14b712675eec682f5" };
static const chain::script bogus{ chain::script::to_pay_key_hash_pattern({ 0x42 }) };
static const auto bogus_script = encode_base16(bogus.to_data(false));

BC_FIXTURE_TEST_SUITE(electrum_tests, electrum_ten_block_setup_fixture)

// blockchain.scripthash.get_balance

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_balance__missing_arguments__invalid_params)
{
    BC_REQUIRE(query_.address_enabled());
    BC_REQUIRE(handshake(electrum::version::v1_1));

    const auto response = get(R"({"id":901,"method":"blockchain.scripthash.get_balance","params":[]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_balance__insufficient_version__dropped)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto response = get(R"({"id":902,"method":"blockchain.scripthash.get_balance","params":[""]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_balance__obsoleted_version__wrong_version)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto response = get(R"({"id":902,"method":"blockchain.scripthash.get_balance","params":[""]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_balance__invalid_address__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    const auto response = get(R"({"id":903,"method":"blockchain.scripthash.get_balance","params":["invalid"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_balance__not_found_address__zero)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    constexpr auto request = R"({{"id":904,"method":"blockchain.scripthash.get_balance","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, bogus_scripthash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto& result = response.at("result").as_object();
    REQUIRE_NO_THROW_TRUE(result.at("confirmed").is_int64());
    REQUIRE_NO_THROW_TRUE(result.at("unconfirmed").is_int64());
    BC_REQUIRE_EQUAL(result.at("confirmed").as_int64(), 0x00);
    BC_REQUIRE_EQUAL(result.at("unconfirmed").as_int64(), 0x00);
}

// A null scripthash is a valid query that matches nothing, not an error.
BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_balance__null_scripthash__empty)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    const auto response = get(R"({"id":905,"method":"blockchain.scripthash.get_balance","params":["0000000000000000000000000000000000000000000000000000000000000000"]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto& result = response.at("result").as_object();
    BC_REQUIRE_EQUAL(result.at("confirmed").as_int64(), 0x00);
    BC_REQUIRE_EQUAL(result.at("unconfirmed").as_int64(), 0x00);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_balance__confirmed_and_unconfirmed_address__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    // Add one confirmed p2sh/p2kh block and one unconfirmed.
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));

    constexpr auto request = R"({{"id":905,"method":"blockchain.scripthash.get_balance","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, found_scripthash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto& result = response.at("result").as_object();
    REQUIRE_NO_THROW_TRUE(result.at("confirmed").is_int64());
    REQUIRE_NO_THROW_TRUE(result.at("unconfirmed").is_int64());
    BC_REQUIRE_EQUAL(result.at("confirmed").as_int64(), 0x09); // mock_block10

    // Currently unconfirmed ALWAYS returns zero (no graph to order conflicts).
    BC_REQUIRE_EQUAL(result.at("unconfirmed").as_int64(), 0x00);
    ////BC_REQUIRE_EQUAL(result.at("unconfirmed").as_int64(), 0x10 + 0x11 + 0x12); // mock_block11
}

// blockchain.scripthash.get_history

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_history__missing_arguments__invalid_params)
{
    BC_REQUIRE(query_.address_enabled());
    BC_REQUIRE(handshake(electrum::version::v1_1));

    const auto response = get(R"({"id":1002,"method":"blockchain.scripthash.get_history","params":[]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_history__insufficient_version__dropped)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto response = get(R"({"id":902,"method":"blockchain.scripthash.get_history","params":[""]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_history__obsoleted_version__wrong_version)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto response = get(R"({"id":1003,"method":"blockchain.scripthash.get_history","params":[""]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_history__invalid_address__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    const auto response = get(R"({"id":1004,"method":"blockchain.scripthash.get_history","params":["invalid"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_history__not_found_address__empty)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    constexpr auto request = R"({{"id":1005,"method":"blockchain.scripthash.get_history","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, bogus_scripthash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").as_array().empty());
}

// A null scripthash is a valid query that matches nothing, not an error.
BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_history__null_scripthash__empty)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    const auto response = get(R"({"id":915,"method":"blockchain.scripthash.get_history","params":["0000000000000000000000000000000000000000000000000000000000000000"]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").as_array().empty());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_history__confirmed_and_unconfirmed_address__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    // Add one confirmed p2sh/p2kh block and one unconfirmed (mirrors the get_balance confirmed test).
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block11, 11));
    BC_REQUIRE(query_.set(test::mock_block12, database::context{ 0, 12, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block12, 12));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));

    constexpr auto request = R"({{"id":1006,"method":"blockchain.scripthash.get_history","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, found_scripthash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());

    const auto& history = response.at("result").as_array();
    BC_REQUIRE_EQUAL(history.size(), 3u);

    const auto hash1 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto& tx1 = history.at(0).as_object();
    REQUIRE_NO_THROW_TRUE(tx1.at("height").is_int64());
    REQUIRE_NO_THROW_TRUE(tx1.at("tx_hash").is_string());
    BC_REQUIRE(!tx1.contains("fee"));
    BC_REQUIRE_EQUAL(tx1.at("height").as_int64(), 10);
    BC_REQUIRE_EQUAL(tx1.at("tx_hash").as_string(), encode_hash(hash1));

    const auto hash2 = test::mock_block11.transactions_ptr()->at(0)->hash(false);
    const auto& tx2 = history.at(1).as_object();
    REQUIRE_NO_THROW_TRUE(tx2.at("height").is_int64());
    REQUIRE_NO_THROW_TRUE(tx2.at("tx_hash").is_string());
    BC_REQUIRE_EQUAL(tx2.at("fee").as_int64(), floored_subtract(5'000'000'000 + 5'000'000'000, 0x10 + 0x11 + 0x12 + 0x13 + 0x14));
    BC_REQUIRE_EQUAL(tx2.at("height").as_int64(), 0);  // rooted
    BC_REQUIRE_EQUAL(tx2.at("tx_hash").as_string(), encode_hash(hash2));

    const auto hash3 = test::mock_block12.transactions_ptr()->at(0)->hash(false);
    const auto& tx3 = history.at(2).as_object();
    REQUIRE_NO_THROW_TRUE(tx3.at("height").is_int64());
    REQUIRE_NO_THROW_TRUE(tx3.at("tx_hash").is_string());
    BC_REQUIRE_EQUAL(tx3.at("fee").as_int64(), floored_subtract(0x10 + 0x11, 0x0a));
    BC_REQUIRE_EQUAL(tx3.at("height").as_int64(), -1); // not rooted
    BC_REQUIRE_EQUAL(tx3.at("tx_hash").as_string(), encode_hash(hash3));
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_history__history_exceeds_maximum__excessive_history)
{
    config_.server.electrum.maximum_history = 1;
    BC_REQUIRE(handshake(electrum::version::v1_1));

    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));

    constexpr auto request = R"({{"id":1007,"method":"blockchain.scripthash.get_history","params":["{}"]}})" "\n";
    const auto result = get_error(std::format(request, found_scripthash));
    BC_REQUIRE_EQUAL(result, excessive_history.value());
}

// blockchain.scripthash.get_mempool

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_mempool__missing_arguments__invalid_params)
{
    BC_REQUIRE(query_.address_enabled());
    BC_REQUIRE(handshake(electrum::version::v1_1));

    const auto response = get(R"({"id":1002,"method":"blockchain.scripthash.get_mempool","params":[]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_mempool__insufficient_version__dropped)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto response = get(R"({"id":902,"method":"blockchain.scripthash.get_mempool","params":[""]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_mempool__obsoleted_version__wrong_version)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto response = get(R"({"id":1003,"method":"blockchain.scripthash.get_mempool","params":[""]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_mempool__invalid_address__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    const auto response = get(R"({"id":1004,"method":"blockchain.scripthash.get_mempool","params":["invalid"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_mempool__not_found_address__empty)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    constexpr auto request = R"({{"id":1005,"method":"blockchain.scripthash.get_mempool","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, bogus_scripthash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").as_array().empty());
}

// A null scripthash is a valid query that matches nothing, not an error.
BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_mempool__null_scripthash__empty)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    const auto response = get(R"({"id":925,"method":"blockchain.scripthash.get_mempool","params":["0000000000000000000000000000000000000000000000000000000000000000"]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").as_array().empty());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_mempool__confirmed_and_unconfirmed_address__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    // Add one confirmed p2sh/p2kh block and one unconfirmed (mirrors the get_balance confirmed test).
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block11, 11));
    BC_REQUIRE(query_.set(test::mock_block12, database::context{ 0, 12, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block12, 12));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));

    constexpr auto request = R"({{"id":1006,"method":"blockchain.scripthash.get_mempool","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, found_scripthash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());

    const auto& history = response.at("result").as_array();
    BC_REQUIRE_EQUAL(history.size(), 2u);

    const auto hash1 = test::mock_block11.transactions_ptr()->at(0)->hash(false);
    const auto& tx1 = history.at(0).as_object();
    REQUIRE_NO_THROW_TRUE(tx1.at("height").is_int64());
    REQUIRE_NO_THROW_TRUE(tx1.at("tx_hash").is_string());
    BC_REQUIRE_EQUAL(tx1.at("fee").as_int64(), floored_subtract(5'000'000'000 + 5'000'000'000, 0x10 + 0x11 + 0x12 + 0x13 + 0x14));
    BC_REQUIRE_EQUAL(tx1.at("height").as_int64(), 0);  // rooted
    BC_REQUIRE_EQUAL(tx1.at("tx_hash").as_string(), encode_hash(hash1));

    const auto hash2 = test::mock_block12.transactions_ptr()->at(0)->hash(false);
    const auto& tx2 = history.at(1).as_object();
    REQUIRE_NO_THROW_TRUE(tx2.at("height").is_int64());
    REQUIRE_NO_THROW_TRUE(tx2.at("tx_hash").is_string());
    BC_REQUIRE_EQUAL(tx1.at("fee").as_int64(), floored_subtract(5'000'000'000 + 5'000'000'000, 0x10 + 0x11 + 0x12 + 0x13 + 0x14));
    BC_REQUIRE_EQUAL(tx2.at("height").as_int64(), -1); // not rooted
    BC_REQUIRE_EQUAL(tx2.at("tx_hash").as_string(), encode_hash(hash2));
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_mempool__history_exceeds_maximum__excessive_history)
{
    config_.server.electrum.maximum_history = 1;
    BC_REQUIRE(handshake(electrum::version::v1_1));

    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));

    constexpr auto request = R"({{"id":1007,"method":"blockchain.scripthash.get_mempool","params":["{}"]}})" "\n";
    const auto result = get_error(std::format(request, found_scripthash));
    BC_REQUIRE_EQUAL(result, excessive_history.value());
}

// blockchain.scripthash.list_unspent

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_list_unspent__missing_arguments__invalid_params)
{
    BC_REQUIRE(query_.address_enabled());
    BC_REQUIRE(handshake(electrum::version::v1_1));

    const auto response = get(R"({"id":1002,"method":"blockchain.scripthash.listunspent","params":[]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_list_unspent__insufficient_version__dropped)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto response = get(R"({"id":902,"method":"blockchain.scripthash.listunspent","params":[""]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_list_unspent__obsoleted_version__wrong_version)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto response = get(R"({"id":1003,"method":"blockchain.scripthash.listunspent","params":[""]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_list_unspent__invalid_address__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    const auto response = get(R"({"id":1004,"method":"blockchain.scripthash.listunspent","params":["invalid"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_list_unspent__not_found_address__empty)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    constexpr auto request = R"({{"id":1005,"method":"blockchain.scripthash.listunspent","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, bogus_scripthash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").as_array().empty());
}

// A null scripthash is a valid query that matches nothing, not an error.
BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_list_unspent__null_scripthash__empty)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    const auto response = get(R"({"id":935,"method":"blockchain.scripthash.listunspent","params":["0000000000000000000000000000000000000000000000000000000000000000"]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").as_array().empty());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_list_unspent__confirmed_and_unconfirmed_address__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    // Add one confirmed p2sh/p2kh block and one unconfirmed (mirrors the get_balance confirmed test).
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block11, 11));
    BC_REQUIRE(query_.set(test::mock_block12, database::context{ 0, 12, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block12, 12));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));

    constexpr auto request = R"({{"id":1006,"method":"blockchain.scripthash.listunspent","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, found_scripthash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());

    const auto& unspent = response.at("result").as_array();
    BC_REQUIRE_EQUAL(unspent.size(), 4u);

    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto& tx1 = unspent.at(0).as_object();
    BC_REQUIRE_EQUAL(tx1.at("tx_hash").as_string(), encode_hash(hash10));
    BC_REQUIRE_EQUAL(tx1.at("tx_pos").as_int64(), 0);    // tx.output.index(0)
    BC_REQUIRE_EQUAL(tx1.at("height").as_int64(), 10);   // confirmed
    BC_REQUIRE_EQUAL(tx1.at("value").as_int64(), 0x09);

    const auto hash11 = test::mock_block11.transactions_ptr()->at(0)->hash(false);
    const auto& tx2 = unspent.at(1).as_object();
    BC_REQUIRE_EQUAL(tx2.at("tx_hash").as_string(), encode_hash(hash11));
    BC_REQUIRE_EQUAL(tx2.at("tx_pos").as_int64(), 0);    // tx.output.index(0)
    BC_REQUIRE_EQUAL(tx2.at("height").as_int64(), 0);    // unconfirmed
    BC_REQUIRE_EQUAL(tx2.at("value").as_int64(), 0x10);

    const auto hash12 = test::mock_block12.transactions_ptr()->at(0)->hash(false);
    const auto& tx4 = unspent.at(2).as_object();
    BC_REQUIRE_EQUAL(tx4.at("tx_hash").as_string(), encode_hash(hash12));
    BC_REQUIRE_EQUAL(tx4.at("tx_pos").as_int64(), 0);    // tx.output.index(0)
    BC_REQUIRE_EQUAL(tx4.at("height").as_int64(), 0);    // unconfirmed
    BC_REQUIRE_EQUAL(tx4.at("value").as_int64(), 0x10);

    const auto& tx3 = unspent.at(3).as_object();
    BC_REQUIRE_EQUAL(tx3.at("tx_hash").as_string(), encode_hash(hash11));
    BC_REQUIRE_EQUAL(tx3.at("tx_pos").as_int64(), 1);    // tx.output.index(1)
    BC_REQUIRE_EQUAL(tx3.at("height").as_int64(), 0);    // unconfirmed
    BC_REQUIRE_EQUAL(tx3.at("value").as_int64(), 0x11);

    // Index is point arbitrary sort priority.
    const auto point11_0 = chain::point{ hash11, 0 };
    const auto point11_1 = chain::point{ hash11, 1 };
    const auto point12_0 = chain::point{ hash12, 0 };
    BC_REQUIRE(point11_0 < point12_0);
    BC_REQUIRE(point12_0 < point11_1);
}

BC_AUTO_TEST_SUITE_END()

// duplicate
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(electrum_duplicate_tests, electrum_duplicate_setup_fixture)

static std::string duplicate_hash() NOEXCEPT
{
    const auto& tx = *test::mock_block10.transactions_ptr()->at(1);
    return encode_hash(tx.hash(false));
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_history__duplicate__strong_instance)
{
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));
    BC_REQUIRE(handshake(electrum::version::v1_1));

    constexpr auto request = R"({{"id":1102,"method":"blockchain.scripthash.get_history","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, found_scripthash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& history = response.at("result").as_array();
    const auto duplicate = [](const auto& item) { return item.at("tx_hash").as_string() == duplicate_hash(); };
    const auto found = std::find_if(history.begin(), history.end(), duplicate);
    BC_REQUIRE_EQUAL(std::count_if(history.begin(), history.end(), duplicate), 1);
    BC_REQUIRE_EQUAL(found->at("height").as_int64(), 10);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_list_unspent__duplicate__strong_instance)
{
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));
    BC_REQUIRE(handshake(electrum::version::v1_1));

    constexpr auto request = R"({{"id":1103,"method":"blockchain.scripthash.listunspent","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, found_scripthash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& unspent = response.at("result").as_array();
    const auto duplicate = [](const auto& item) { return item.at("tx_hash").as_string() == duplicate_hash() && item.at("tx_pos").as_int64() == 0; };
    const auto found = std::find_if(unspent.begin(), unspent.end(), duplicate);
    BC_REQUIRE_EQUAL(std::count_if(unspent.begin(), unspent.end(), duplicate), 1);
    BC_REQUIRE_EQUAL(found->at("height").as_int64(), 10);
}

BC_AUTO_TEST_SUITE_END()

// rival address
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(electrum_rival_address_tests, electrum_rival_address_setup_fixture)

static std::string scripthash_of(const system::chain::transaction& tx) NOEXCEPT
{
    const auto& output = *tx.outputs_ptr()->front();
    return encode_hash(sha256_hash(output.script().to_data(false)));
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_balance__rival_receipts_pessimistic__unconfirmed_least)
{
    config_.server.electrum.balance = database::pool_outcome::pessimistic;
    BC_REQUIRE(handshake(electrum::version::v1_1));

    constexpr auto request = R"({{"id":906,"method":"blockchain.scripthash.get_balance","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, scripthash_of(test::rival_low)));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& result = response.at("result").as_object();
    BC_REQUIRE_EQUAL(result.at("confirmed").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("unconfirmed").as_int64(), 0x03);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_balance__rival_receipts_optimistic__unconfirmed_greatest)
{
    config_.server.electrum.balance = database::pool_outcome::optimistic;
    BC_REQUIRE(handshake(electrum::version::v1_1));

    constexpr auto request = R"({{"id":908,"method":"blockchain.scripthash.get_balance","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, scripthash_of(test::rival_low)));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").as_object().at("unconfirmed").as_int64(), 0x05);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_mempool__rivals_with_conflicts__both)
{
    config_.server.electrum.conflicts = true;
    BC_REQUIRE(handshake(electrum::version::v1_1));

    constexpr auto request = R"({{"id":909,"method":"blockchain.scripthash.get_mempool","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, scripthash_of(test::rival_low)));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").as_array().size(), 2u);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_mempool__rivals_without_conflicts_pessimistic__least)
{
    config_.server.electrum.conflicts = false;
    config_.server.electrum.balance = database::pool_outcome::pessimistic;
    BC_REQUIRE(handshake(electrum::version::v1_1));

    constexpr auto request = R"({{"id":910,"method":"blockchain.scripthash.get_mempool","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, scripthash_of(test::rival_low)));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(response.at("result").as_array().front().at("tx_hash").as_string(), encode_hash(test::rival_low.hash(false)));
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_mempool__rivals_without_conflicts_optimistic__greatest)
{
    config_.server.electrum.conflicts = false;
    config_.server.electrum.balance = database::pool_outcome::optimistic;
    BC_REQUIRE(handshake(electrum::version::v1_1));

    constexpr auto request = R"({{"id":911,"method":"blockchain.scripthash.get_mempool","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, scripthash_of(test::rival_low)));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(response.at("result").as_array().front().at("tx_hash").as_string(), encode_hash(test::rival_high.hash(false)));
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_mempool__rivals_without_conflicts_expected__one)
{
    config_.server.electrum.conflicts = false;
    config_.server.electrum.balance = database::pool_outcome::expected;
    BC_REQUIRE(handshake(electrum::version::v1_1));

    constexpr auto request = R"({{"id":912,"method":"blockchain.scripthash.get_mempool","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, scripthash_of(test::rival_low)));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").as_array().size(), 1u);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_balance__confirmed_spent_in_pool__unconfirmed_negative)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    constexpr auto request = R"({{"id":907,"method":"blockchain.scripthash.get_balance","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, scripthash_of(*test::block5.transactions_ptr()->front())));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& result = response.at("result").as_object();
    BC_REQUIRE_EQUAL(result.at("confirmed").as_int64(), 5'000'000'000);
    BC_REQUIRE_EQUAL(result.at("unconfirmed").as_int64(), -5'000'000'000);
}

BC_AUTO_TEST_SUITE_END()
