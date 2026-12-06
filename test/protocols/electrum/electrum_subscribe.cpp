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
static const std::string bogus_address{ "1JqDybm2nWTENrHvMyafbSXXtTk5Uv5QAn" };
static const std::string found_address{ "1BaMPFdqMUQ46BV8iRcwbVfsam57oBLMM" };
static const std::string bogus_scripthash{ "9c2c84a6cf9809e08af19557e28d38257e6fee6981269760637a5f9dfb000b05" };
static const std::string found_scripthash{ "bad83872c90886be19b98734fd16741611efcd9f5de699c14b712675eec682f5" };
static const chain::script bogus{ chain::script::to_pay_key_hash_pattern({ 0x42 }) };
static const chain::script found{ chain::script::to_pay_key_hash_pattern({ 0x02 }) };
static const auto bogus_script = encode_base16(bogus.to_data(false));
static const auto found_script = encode_base16(found.to_data(false));

// Pays the found script, rivals test::rival_low at a lower fee.
static const chain::transaction rival_found
{
    0x01,
    chain::inputs
    {
        chain::input
        {
            chain::point{ test::block5.transactions_ptr()->front()->hash(false), 0x00 },
            chain::script{},
            chain::witness{},
            0x07
        }
    },
    chain::outputs
    {
        chain::output{ 0x05, found }
    },
    0x00
};

BC_FIXTURE_TEST_SUITE(electrum_tests, electrum_ten_block_setup_fixture)

// blockchain.address.subscribe

BC_AUTO_TEST_CASE(electrum__blockchain_address_subscribe__obsolete_version__wrong_version)
{
    BC_REQUIRE(handshake(electrum::version::v1_3));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.address.subscribe","params":["{}"]}})" "\n";
    const auto result = get_error(std::format(request, bogus_address));
    BC_REQUIRE_EQUAL(result, wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_address_subscribe__missing_arguments__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto response = get(R"({"id":1102,"method":"blockchain.address.subscribe","params":[]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_address_subscribe__invalid_hash__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto result = get_error(R"({"id":1103,"method":"blockchain.address.subscribe","params":["not_a_hash"]})" "\n");
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_address_subscribe__extra_argument__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto response = get(R"({"id":1104,"method":"blockchain.address.subscribe","params":["%1%",42]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_address_subscribe__bogus_p2pkh__null)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.address.subscribe","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, bogus_address));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_null());
}

BC_AUTO_TEST_CASE(electrum__blockchain_address_subscribe__initialization__expected_status)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    // Validates hash accumulator copy in get_scripthash_history() and
    // incorporates confirmed, rooted and unrooted txs, duplicates, and sort.
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block11, 11));
    BC_REQUIRE(query_.set(test::mock_block12, database::context{ 0, 12, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block12, 12));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));

    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto hash11 = test::mock_block11.transactions_ptr()->at(0)->hash(false);
    const auto hash12 = test::mock_block12.transactions_ptr()->at(0)->hash(false);
    const auto expected_initial = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":0:" +
        encode_hash(hash12) + ":-1:"
    ));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.address.subscribe","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, found_address));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), expected_initial);
}

BC_AUTO_TEST_CASE(electrum__blockchain_address_subscribe__repeat_call__idempotent)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    // This validates cursor/midstate consistency.
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block11, 11));
    BC_REQUIRE(query_.set(test::mock_block12, database::context{ 0, 12, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block12, 12));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));

    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto hash11 = test::mock_block11.transactions_ptr()->at(0)->hash(false);
    const auto hash12 = test::mock_block12.transactions_ptr()->at(0)->hash(false);
    const auto expected_initial = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":0:" +
        encode_hash(hash12) + ":-1:"
    ));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.address.subscribe","params":["{}"]}})" "\n";
    const auto response1 = get(std::format(request, found_address));
    REQUIRE_NO_THROW_TRUE(response1.at("result").is_string());
    BC_REQUIRE_EQUAL(response1.at("result").as_string(), expected_initial);

    const auto response2 = get(std::format(request, found_address));
    REQUIRE_NO_THROW_TRUE(response2.at("result").is_string());
    BC_REQUIRE_EQUAL(response2.at("result").as_string(), expected_initial);

    // Testing below a third subscription to ensure that duplicates are merged.
    BC_REQUIRE_LE(config_.server.electrum.maximum_subscriptions, 2u);

    const auto response3 = get(std::format(request, found_address));
    REQUIRE_NO_THROW_TRUE(response3.at("result").is_string());
    BC_REQUIRE_EQUAL(response3.at("result").as_string(), expected_initial);
}

BC_AUTO_TEST_CASE(electrum__blockchain_address_subscribe__progressive__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    // This validates cursor/midstate consistency.
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block11, 11));
    BC_REQUIRE(query_.set(test::mock_block12, database::context{ 0, 12, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block12, 12));
    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto hash11 = test::mock_block11.transactions_ptr()->at(0)->hash(false);
    const auto hash12 = test::mock_block12.transactions_ptr()->at(0)->hash(false);

    // Confirming block 10 also makes block 11 to rooted.
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));
    const auto expected_confirm10 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":0:" +
        encode_hash(hash12) + ":-1:"
    ));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.address.subscribe","params":["{}"]}})" "\n";
    const auto response1 = get(std::format(request, found_address));
    REQUIRE_NO_THROW_TRUE(response1.at("result").is_string());
    BC_REQUIRE_EQUAL(response1.at("result").as_string(), expected_confirm10);

    // Confirming block 11 also makes block 12 rooted.
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block11.hash()), true));
    const auto expected_confirm11 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":11:" +
        encode_hash(hash12) + ":0:"
    ));

    const auto response2 = get(std::format(request, found_address));
    REQUIRE_NO_THROW_TRUE(response2.at("result").is_string());
    BC_REQUIRE_EQUAL(response2.at("result").as_string(), expected_confirm11);

    // Confirming block 12 only makes block 12 confirmed.
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block12.hash()), true));
    const auto expected_confirm12 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":11:" +
        encode_hash(hash12) + ":12:"
    ));

    const auto response3 = get(std::format(request, found_address));
    REQUIRE_NO_THROW_TRUE(response3.at("result").is_string());
    BC_REQUIRE_EQUAL(response3.at("result").as_string(), expected_confirm12);
}

BC_AUTO_TEST_CASE(electrum__blockchain_address_subscribe__progressive_notify__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    // This validates cursor/midstate consistency.
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block11, config_.bitcoin));
    BC_REQUIRE(query_.set(test::mock_block12, database::context{ 0, 12, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block12, config_.bitcoin));
    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto hash11 = test::mock_block11.transactions_ptr()->at(0)->hash(false);
    const auto hash12 = test::mock_block12.transactions_ptr()->at(0)->hash(false);

    // Confirming block 10 also makes block 11 to rooted.
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));
    const auto expected_confirm10 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":0:" +
        encode_hash(hash12) + ":-1:"
    ));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.address.subscribe","params":["{}"]}})" "\n";
    const auto response1 = get(std::format(request, found_address));
    REQUIRE_NO_THROW_TRUE(response1.at("result").is_string());
    BC_REQUIRE_EQUAL(response1.at("result").as_string(), expected_confirm10);

    // Confirming block 11 also makes block 12 rooted.
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block11.hash()), true));
    const auto expected_confirm11 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":11:" +
        encode_hash(hash12) + ":0:"
    ));

    // Trigger node chaser event to electrum event subscriber.
    notify(node::chases::organized{ query_.to_header(test::mock_block11.hash()).value });

    const auto notification1 = receive();
    REQUIRE_NO_THROW_TRUE(notification1.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification1.at("params").is_array());
    BC_REQUIRE_EQUAL(notification1.at("method").as_string(), "blockchain.address.subscribe");

    const auto& params1 = notification1.at("params").as_array();
    BC_REQUIRE_EQUAL(params1.size(), 2u);
    BC_REQUIRE(params1.at(0).is_string());
    BC_REQUIRE(params1.at(1).is_string());
    BC_REQUIRE_EQUAL(params1.at(0).as_string(), found_scripthash);
    BC_REQUIRE_EQUAL(params1.at(1).as_string(), expected_confirm11);

    // Confirming block 12 only makes block 12 confirmed.
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block12.hash()), true));
    const auto expected_confirm12 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":11:" +
        encode_hash(hash12) + ":12:"
    ));

    // Trigger node chaser event to electrum event subscriber.
    notify(node::chases::organized{ query_.to_header(test::mock_block12.hash()).value });

    const auto notification2 = receive();
    REQUIRE_NO_THROW_TRUE(notification2.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification2.at("params").is_array());
    BC_REQUIRE_EQUAL(notification2.at("method").as_string(), "blockchain.address.subscribe");

    const auto& params2 = notification2.at("params").as_array();
    BC_REQUIRE_EQUAL(params2.size(), 2u);
    BC_REQUIRE(params2.at(0).is_string());
    BC_REQUIRE(params2.at(1).is_string());
    BC_REQUIRE_EQUAL(params2.at(0).as_string(), found_scripthash);
    BC_REQUIRE_EQUAL(params2.at(1).as_string(), expected_confirm12);
}

// blockchain.scripthash.subscribe

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_subscribe__insufficient_version__wrong_version)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scripthash.subscribe","params":["{}"]}})" "\n";
    const auto result = get_error(std::format(request, bogus_scripthash));
    BC_REQUIRE_EQUAL(result, wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_subscribe__missing_arguments__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    const auto response = get(R"({"id":1102,"method":"blockchain.scripthash.subscribe","params":[]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_subscribe__invalid_hash__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    const auto result = get_error(R"({"id":1103,"method":"blockchain.scripthash.subscribe","params":["not_a_hash"]})" "\n");
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_subscribe__extra_argument__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    constexpr auto request = R"({{"id":1104,"method":"blockchain.scripthash.subscribe","params":["{}",42]}})" "\n";
    const auto response = get(std::format(request, bogus_scripthash));
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_subscribe__bogus_scripthash__null)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scripthash.subscribe","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, bogus_scripthash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_null());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_subscribe__initialization__expected_status)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    // Validates hash accumulator copy in get_scripthash_history() and
    // incorporates confirmed, rooted and unrooted transactions, duplicates, and
    // sort.
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block11, 11));
    BC_REQUIRE(query_.set(test::mock_block12, database::context{ 0, 12, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block12, 12));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));

    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto hash11 = test::mock_block11.transactions_ptr()->at(0)->hash(false);
    const auto hash12 = test::mock_block12.transactions_ptr()->at(0)->hash(false);
    const auto expected_initial = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":0:" +
        encode_hash(hash12) + ":-1:"
    ));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scripthash.subscribe","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, found_scripthash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), expected_initial);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_subscribe__repeat_call__idempotent)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    // This validates cursor/midstate consistency.
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block11, 11));
    BC_REQUIRE(query_.set(test::mock_block12, database::context{ 0, 12, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block12, 12));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));

    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto hash11 = test::mock_block11.transactions_ptr()->at(0)->hash(false);
    const auto hash12 = test::mock_block12.transactions_ptr()->at(0)->hash(false);
    const auto expected_initial = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":0:" +
        encode_hash(hash12) + ":-1:"
    ));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scripthash.subscribe","params":["{}"]}})" "\n";
    const auto response1 = get(std::format(request, found_scripthash));
    REQUIRE_NO_THROW_TRUE(response1.at("result").is_string());
    BC_REQUIRE_EQUAL(response1.at("result").as_string(), expected_initial);

    const auto response2 = get(std::format(request, found_scripthash));
    REQUIRE_NO_THROW_TRUE(response2.at("result").is_string());
    BC_REQUIRE_EQUAL(response2.at("result").as_string(), expected_initial);

    // Testing below a third subscription to ensure that duplicates are merged.
    BC_REQUIRE_LE(config_.server.electrum.maximum_subscriptions, 2u);

    const auto response3 = get(std::format(request, found_scripthash));
    REQUIRE_NO_THROW_TRUE(response3.at("result").is_string());
    BC_REQUIRE_EQUAL(response3.at("result").as_string(), expected_initial);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_subscribe__progressive__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    // This validates cursor/midstate consistency.
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block11, 11));
    BC_REQUIRE(query_.set(test::mock_block12, database::context{ 0, 12, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block12, 12));
    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto hash11 = test::mock_block11.transactions_ptr()->at(0)->hash(false);
    const auto hash12 = test::mock_block12.transactions_ptr()->at(0)->hash(false);

    // Confirming block 10 also makes block 11 to rooted.
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));
    const auto expected_confirm10 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":0:" +
        encode_hash(hash12) + ":-1:"
    ));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scripthash.subscribe","params":["{}"]}})" "\n";
    const auto response1 = get(std::format(request, found_scripthash));
    REQUIRE_NO_THROW_TRUE(response1.at("result").is_string());
    BC_REQUIRE_EQUAL(response1.at("result").as_string(), expected_confirm10);

    // Confirming block 11 also makes block 12 rooted.
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block11.hash()), true));
    const auto expected_confirm11 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":11:" +
        encode_hash(hash12) + ":0:"
    ));

    const auto response2 = get(std::format(request, found_scripthash));
    REQUIRE_NO_THROW_TRUE(response2.at("result").is_string());
    BC_REQUIRE_EQUAL(response2.at("result").as_string(), expected_confirm11);

    // Confirming block 12 only makes block 12 confirmed.
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block12.hash()), true));
    const auto expected_confirm12 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":11:" +
        encode_hash(hash12) + ":12:"
    ));

    const auto response3 = get(std::format(request, found_scripthash));
    REQUIRE_NO_THROW_TRUE(response3.at("result").is_string());
    BC_REQUIRE_EQUAL(response3.at("result").as_string(), expected_confirm12);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_subscribe__progressive_notify__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    // This validates cursor/midstate consistency.
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block11, config_.bitcoin));
    BC_REQUIRE(query_.set(test::mock_block12, database::context{ 0, 12, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block12, config_.bitcoin));
    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto hash11 = test::mock_block11.transactions_ptr()->at(0)->hash(false);
    const auto hash12 = test::mock_block12.transactions_ptr()->at(0)->hash(false);

    // Confirming block 10 also makes block 11 to rooted.
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));
    const auto expected_confirm10 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":0:" +
        encode_hash(hash12) + ":-1:"
    ));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scripthash.subscribe","params":["{}"]}})" "\n";
    const auto response1 = get(std::format(request, found_scripthash));
    REQUIRE_NO_THROW_TRUE(response1.at("result").is_string());
    BC_REQUIRE_EQUAL(response1.at("result").as_string(), expected_confirm10);

    // Confirming block 11 also makes block 12 rooted.
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block11.hash()), true));
    const auto expected_confirm11 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":11:" +
        encode_hash(hash12) + ":0:"
    ));

    // Trigger node chaser event to electrum event subscriber.
    notify(node::chases::organized{ query_.to_header(test::mock_block11.hash()).value });

    const auto notification1 = receive();
    REQUIRE_NO_THROW_TRUE(notification1.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification1.at("params").is_array());
    BC_REQUIRE_EQUAL(notification1.at("method").as_string(), "blockchain.scripthash.subscribe");

    const auto& params1 = notification1.at("params").as_array();
    BC_REQUIRE_EQUAL(params1.size(), 2u);
    BC_REQUIRE(params1.at(0).is_string());
    BC_REQUIRE(params1.at(1).is_string());
    BC_REQUIRE_EQUAL(params1.at(0).as_string(), found_scripthash);
    BC_REQUIRE_EQUAL(params1.at(1).as_string(), expected_confirm11);

    // Confirming block 12 only makes block 12 confirmed.
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block12.hash()), true));
    const auto expected_confirm12 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":11:" +
        encode_hash(hash12) + ":12:"
    ));

    // Trigger node chaser event to electrum event subscriber.
    notify(node::chases::organized{ query_.to_header(test::mock_block12.hash()).value });

    const auto notification2 = receive();
    REQUIRE_NO_THROW_TRUE(notification2.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification2.at("params").is_array());
    BC_REQUIRE_EQUAL(notification2.at("method").as_string(), "blockchain.scripthash.subscribe");

    const auto& params2 = notification2.at("params").as_array();
    BC_REQUIRE_EQUAL(params2.size(), 2u);
    BC_REQUIRE(params2.at(0).is_string());
    BC_REQUIRE(params2.at(1).is_string());
    BC_REQUIRE_EQUAL(params2.at(0).as_string(), found_scripthash);
    BC_REQUIRE_EQUAL(params2.at(1).as_string(), expected_confirm12);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_subscribe__transaction_notify__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));
    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto hash11 = test::mock_block11.transactions_ptr()->at(0)->hash(false);
    const auto expected_initial = encode_base16(sha256_hash(encode_hash(hash10) + ":10:"));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scripthash.subscribe","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, found_scripthash));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), expected_initial);

    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block11, 11));
    const auto expected_rooted11 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":0:"
    ));

    notify(node::chases::transaction{ query_.to_tx(hash11).value });

    const auto notification = receive();
    REQUIRE_NO_THROW_TRUE(notification.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification.at("params").is_array());
    BC_REQUIRE_EQUAL(notification.at("method").as_string(), "blockchain.scripthash.subscribe");

    const auto& params = notification.at("params").as_array();
    BC_REQUIRE_EQUAL(params.size(), 2u);
    BC_REQUIRE(params.at(0).is_string());
    BC_REQUIRE(params.at(1).is_string());
    BC_REQUIRE_EQUAL(params.at(0).as_string(), found_scripthash);
    BC_REQUIRE_EQUAL(params.at(1).as_string(), expected_rooted11);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_subscribe__unconfirmed_loses_conflict__null_notify)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    BC_REQUIRE(query_.set(rival_found));
    BC_REQUIRE(test::pool_tx(query_, rival_found, config_.bitcoin));
    const auto expected_rooted = encode_base16(sha256_hash(encode_hash(rival_found.hash(false)) + ":0:"));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scripthash.subscribe","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, found_scripthash));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), expected_rooted);

    BC_REQUIRE(query_.set(test::rival_low));
    BC_REQUIRE(test::pool_tx(query_, test::rival_low, config_.bitcoin));
    notify(node::chases::transaction{ query_.to_tx(test::rival_low.hash(false)).value });

    const auto notification = receive();
    REQUIRE_NO_THROW_TRUE(notification.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification.at("params").is_array());
    BC_REQUIRE_EQUAL(notification.at("method").as_string(), "blockchain.scripthash.subscribe");

    const auto& params = notification.at("params").as_array();
    BC_REQUIRE_EQUAL(params.size(), 2u);
    BC_REQUIRE(params.at(0).is_string());
    BC_REQUIRE_EQUAL(params.at(0).as_string(), found_scripthash);
    BC_REQUIRE(params.at(1).is_null());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_subscribe__confirmed_and_unconfirmed_loses_conflict__confirmed_notify)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));
    BC_REQUIRE(query_.set(rival_found));
    BC_REQUIRE(test::pool_tx(query_, rival_found, config_.bitcoin));
    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto expected_confirmed = encode_base16(sha256_hash(encode_hash(hash10) + ":10:"));
    const auto expected_rooted = encode_base16(sha256_hash(encode_hash(hash10) + ":10:" + encode_hash(rival_found.hash(false)) + ":0:"));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scripthash.subscribe","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, found_scripthash));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), expected_rooted);

    BC_REQUIRE(query_.set(test::rival_low));
    BC_REQUIRE(test::pool_tx(query_, test::rival_low, config_.bitcoin));
    notify(node::chases::transaction{ query_.to_tx(test::rival_low.hash(false)).value });

    const auto notification = receive();
    REQUIRE_NO_THROW_TRUE(notification.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification.at("params").is_array());
    BC_REQUIRE_EQUAL(notification.at("method").as_string(), "blockchain.scripthash.subscribe");

    const auto& params = notification.at("params").as_array();
    BC_REQUIRE_EQUAL(params.size(), 2u);
    BC_REQUIRE(params.at(0).is_string());
    BC_REQUIRE(params.at(1).is_string());
    BC_REQUIRE_EQUAL(params.at(0).as_string(), found_scripthash);
    BC_REQUIRE_EQUAL(params.at(1).as_string(), expected_confirmed);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_subscribe__history_exceeds_maximum__excessive_history)
{
    config_.server.electrum.maximum_history = 1;
    BC_REQUIRE(handshake(electrum::version::v1_1));

    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scripthash.subscribe","params":["{}"]}})" "\n";
    const auto result = get_error(std::format(request, found_scripthash));
    BC_REQUIRE_EQUAL(result, excessive_history.value());
}

// blockchain.scripthash.unsubscribe

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_unsubscribe__insufficient_version__wrong_version)
{
    BC_REQUIRE(handshake(electrum::version::v1_4_1));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scripthash.unsubscribe","params":["{}"]}})" "\n";
    const auto result = get_error(std::format(request, bogus_scripthash));
    BC_REQUIRE_EQUAL(result, wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_unsubscribe__missing_arguments__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_4_2));

    const auto response = get(R"({"id":1102,"method":"blockchain.scripthash.unsubscribe","params":[]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_unsubscribe__invalid_hash__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_4_2));

    const auto result = get_error(R"({"id":1103,"method":"blockchain.scripthash.unsubscribe","params":["4242"]})" "\n");
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_unsubscribe__extra_argument__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_4_2));

    constexpr auto request = R"({{"id":1104,"method":"blockchain.scripthash.unsubscribe","params":["{}",-1]}})" "\n";
    const auto response = get(std::format(request, bogus_scripthash));
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_unsubscribe__unsubscribed__false)
{
    BC_REQUIRE(handshake(electrum::version::v1_4_2));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scripthash.unsubscribe","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, bogus_scripthash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_bool());
    BC_REQUIRE(!response.at("result").as_bool());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_unsubscribe__subscribed__true)
{
    BC_REQUIRE(handshake(electrum::version::v1_4_2));

    constexpr auto request1 = R"({{"id":1101,"method":"blockchain.scripthash.subscribe","params":["{}"]}})" "\n";
    const auto response1 = get(std::format(request1, found_scripthash));
    REQUIRE_NO_THROW_TRUE(response1.at("result").is_null());

    constexpr auto request2 = R"({{"id":1101,"method":"blockchain.scripthash.unsubscribe","params":["{}"]}})" "\n";
    const auto response2 = get(std::format(request2, found_scripthash));
    REQUIRE_NO_THROW_TRUE(response2.at("result").as_bool());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_unsubscribe__pipelined_request__own_ids)
{
    BC_REQUIRE(handshake(electrum::version::v1_4_2));

    constexpr auto request = R"({{"id":1110,"method":"blockchain.scripthash.unsubscribe","params":["{}"]}})" "\n" R"({{"id":1111,"method":"server.ping","params":[]}})" "\n";
    const auto response1 = get(std::format(request, bogus_scripthash));
    const auto response2 = receive();
    BC_REQUIRE_MESSAGE(response1.is_object() && response1.as_object().contains("result"), serialize(response1));
    BC_REQUIRE_MESSAGE(response2.is_object() && response2.as_object().contains("result"), serialize(response2));
    BC_REQUIRE_EQUAL(response1.at("id").as_int64(), 1110);
    BC_REQUIRE_EQUAL(response2.at("id").as_int64(), 1111);
    REQUIRE_NO_THROW_TRUE(response1.at("result").is_bool());
    REQUIRE_NO_THROW_TRUE(response2.at("result").is_null());
}

// blockchain.scriptpubkey.subscribe

BC_AUTO_TEST_CASE(electrum__blockchain_scriptpubkey_subscribe__insufficient_version__wrong_version)
{
    BC_REQUIRE(handshake(electrum::version::v1_6));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scriptpubkey.subscribe","params":["{}"]}})" "\n";
    const auto result = get_error(std::format(request, bogus_script));
    BC_REQUIRE_EQUAL(result, wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scriptpubkey_subscribe__missing_arguments__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto response = get(R"({"id":1102,"method":"blockchain.scriptpubkey.subscribe","params":[]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scriptpubkey_subscribe__invalid_script_encoding__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto result = get_error(R"({"id":1103,"method":"blockchain.scriptpubkey.subscribe","params":["not_hex"]})" "\n");
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scriptpubkey_subscribe__extra_argument__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    constexpr auto request = R"({{"id":1104,"method":"blockchain.scriptpubkey.subscribe","params":["{}",42]}})" "\n";
    const auto response = get(std::format(request, bogus_scripthash));
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scriptpubkey_subscribe__bogus_script__null)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scriptpubkey.subscribe","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, bogus_script));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_null());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scriptpubkey_subscribe__initialization__expected_status)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    // Validates hash accumulator copy in get_scripthash_history() and
    // incorporates confirmed, rooted and unrooted transactions, duplicates, and
    // sort.
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block11, 11));
    BC_REQUIRE(query_.set(test::mock_block12, database::context{ 0, 12, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block12, 12));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));

    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto hash11 = test::mock_block11.transactions_ptr()->at(0)->hash(false);
    const auto hash12 = test::mock_block12.transactions_ptr()->at(0)->hash(false);
    const auto expected_initial = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":0:" +
        encode_hash(hash12) + ":-1:"
    ));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scriptpubkey.subscribe","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, found_script));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), expected_initial);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scriptpubkey_subscribe__repeat_call__idempotent)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    // This validates cursor/midstate consistency.
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block11, 11));
    BC_REQUIRE(query_.set(test::mock_block12, database::context{ 0, 12, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block12, 12));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));

    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto hash11 = test::mock_block11.transactions_ptr()->at(0)->hash(false);
    const auto hash12 = test::mock_block12.transactions_ptr()->at(0)->hash(false);
    const auto expected_initial = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":0:" +
        encode_hash(hash12) + ":-1:"
    ));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scriptpubkey.subscribe","params":["{}"]}})" "\n";
    const auto response1 = get(std::format(request, found_script));
    REQUIRE_NO_THROW_TRUE(response1.at("result").is_string());
    BC_REQUIRE_EQUAL(response1.at("result").as_string(), expected_initial);

    const auto response2 = get(std::format(request, found_script));
    REQUIRE_NO_THROW_TRUE(response2.at("result").is_string());
    BC_REQUIRE_EQUAL(response2.at("result").as_string(), expected_initial);

    // Testing below a third subscription to ensure that duplicates are merged.
    BC_REQUIRE_LE(config_.server.electrum.maximum_subscriptions, 2u);

    const auto response3 = get(std::format(request, found_script));
    REQUIRE_NO_THROW_TRUE(response3.at("result").is_string());
    BC_REQUIRE_EQUAL(response3.at("result").as_string(), expected_initial);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scriptpubkey_subscribe__progressive__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    // This validates cursor/midstate consistency.
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block11, 11));
    BC_REQUIRE(query_.set(test::mock_block12, database::context{ 0, 12, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block12, 12));
    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto hash11 = test::mock_block11.transactions_ptr()->at(0)->hash(false);
    const auto hash12 = test::mock_block12.transactions_ptr()->at(0)->hash(false);

    // Confirming block 10 also makes block 11 to rooted.
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));
    const auto expected_confirm10 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":0:" +
        encode_hash(hash12) + ":-1:"
    ));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scriptpubkey.subscribe","params":["{}"]}})" "\n";
    const auto response1 = get(std::format(request, found_script));
    REQUIRE_NO_THROW_TRUE(response1.at("result").is_string());
    BC_REQUIRE_EQUAL(response1.at("result").as_string(), expected_confirm10);

    // Confirming block 11 also makes block 12 rooted.
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block11.hash()), true));
    const auto expected_confirm11 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":11:" +
        encode_hash(hash12) + ":0:"
    ));

    const auto response2 = get(std::format(request, found_script));
    REQUIRE_NO_THROW_TRUE(response2.at("result").is_string());
    BC_REQUIRE_EQUAL(response2.at("result").as_string(), expected_confirm11);

    // Confirming block 12 only makes block 12 confirmed.
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block12.hash()), true));
    const auto expected_confirm12 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":11:" +
        encode_hash(hash12) + ":12:"
    ));

    const auto response3 = get(std::format(request, found_script));
    REQUIRE_NO_THROW_TRUE(response3.at("result").is_string());
    BC_REQUIRE_EQUAL(response3.at("result").as_string(), expected_confirm12);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scriptpubkey_subscribe__progressive_notify__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    // This validates cursor/midstate consistency.
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block11, config_.bitcoin));
    BC_REQUIRE(query_.set(test::mock_block12, database::context{ 0, 12, 0 }, {}, false, false));
    BC_REQUIRE(test::pool_block(query_, test::mock_block12, config_.bitcoin));
    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto hash11 = test::mock_block11.transactions_ptr()->at(0)->hash(false);
    const auto hash12 = test::mock_block12.transactions_ptr()->at(0)->hash(false);

    // Confirming block 10 also makes block 11 to rooted.
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));
    const auto expected_confirm10 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":0:" +
        encode_hash(hash12) + ":-1:"
    ));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scriptpubkey.subscribe","params":["{}"]}})" "\n";
    const auto response1 = get(std::format(request, found_script));
    REQUIRE_NO_THROW_TRUE(response1.at("result").is_string());
    BC_REQUIRE_EQUAL(response1.at("result").as_string(), expected_confirm10);

    // Confirming block 11 also makes block 12 rooted.
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block11.hash()), true));
    const auto expected_confirm11 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":11:" +
        encode_hash(hash12) + ":0:"
    ));

    // Trigger node chaser event to electrum event subscriber.
    notify(node::chases::organized{ query_.to_header(test::mock_block11.hash()).value });

    const auto notification1 = receive();
    REQUIRE_NO_THROW_TRUE(notification1.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification1.at("params").is_array());
    BC_REQUIRE_EQUAL(notification1.at("method").as_string(), "blockchain.scriptpubkey.subscribe");

    const auto& params1 = notification1.at("params").as_array();
    BC_REQUIRE_EQUAL(params1.size(), 2u);
    BC_REQUIRE(params1.at(0).is_string());
    BC_REQUIRE(params1.at(1).is_string());
    BC_REQUIRE_EQUAL(params1.at(0).as_string(), found_scripthash);
    BC_REQUIRE_EQUAL(params1.at(1).as_string(), expected_confirm11);

    // Confirming block 12 only makes block 12 confirmed.
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block12.hash()), true));
    const auto expected_confirm12 = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":11:" +
        encode_hash(hash12) + ":12:"
    ));

    // Trigger node chaser event to electrum event subscriber.
    notify(node::chases::organized{ query_.to_header(test::mock_block12.hash()).value });

    const auto notification2 = receive();
    REQUIRE_NO_THROW_TRUE(notification2.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification2.at("params").is_array());
    BC_REQUIRE_EQUAL(notification2.at("method").as_string(), "blockchain.scriptpubkey.subscribe");

    const auto& params2 = notification2.at("params").as_array();
    BC_REQUIRE_EQUAL(params2.size(), 2u);
    BC_REQUIRE(params2.at(0).is_string());
    BC_REQUIRE(params2.at(1).is_string());
    BC_REQUIRE_EQUAL(params2.at(0).as_string(), found_scripthash);
    BC_REQUIRE_EQUAL(params2.at(1).as_string(), expected_confirm12);
}

// blockchain.scriptpubkey.unsubscribe

BC_AUTO_TEST_CASE(electrum__blockchain_scriptpubkey_unsubscribe__insufficient_version__wrong_version)
{
    BC_REQUIRE(handshake(electrum::version::v1_6));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scriptpubkey.unsubscribe","params":["{}"]}})" "\n";
    const auto result = get_error(std::format(request, bogus_script));
    BC_REQUIRE_EQUAL(result, wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scriptpubkey_unsubscribe__missing_arguments__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto response = get(R"({"id":1102,"method":"blockchain.scriptpubkey.unsubscribe","params":[]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scriptpubkey_unsubscribe__invalid_script_encoding__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto result = get_error(R"({"id":1103,"method":"blockchain.scriptpubkey.unsubscribe","params":["not_hex"]})" "\n");
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scriptpubkey_unsubscribe__extra_argument__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    constexpr auto request = R"({{"id":1104,"method":"blockchain.scriptpubkey.unsubscribe","params":["{}",-1]}})" "\n";
    const auto response = get(std::format(request, bogus_scripthash));
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scriptpubkey_unsubscribe__unsubscribed__false)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scriptpubkey.unsubscribe","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, bogus_script));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_bool());
    BC_REQUIRE(!response.at("result").as_bool());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scriptpubkey_unsubscribe__subscribed__true)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    constexpr auto request1 = R"({{"id":1101,"method":"blockchain.scriptpubkey.subscribe","params":["{}"]}})" "\n";
    const auto response1 = get(std::format(request1, found_script));
    REQUIRE_NO_THROW_TRUE(response1.at("result").is_null());

    constexpr auto request2 = R"({{"id":1101,"method":"blockchain.scriptpubkey.unsubscribe","params":["{}"]}})" "\n";
    const auto response2 = get(std::format(request2, found_script));
    REQUIRE_NO_THROW_TRUE(response2.at("result").as_bool());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_subscribe__reorganized_notify__status_recomputed_clean)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block12, database::context{ 0, 12, 0 }, {}, false, false));
    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto hash11 = test::mock_block11.transactions_ptr()->at(0)->hash(false);
    const auto hash12 = test::mock_block12.transactions_ptr()->at(0)->hash(false);

    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block11.hash()), true));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block12.hash()), true));

    const auto expected_confirmed = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":11:" +
        encode_hash(hash12) + ":12:"
    ));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scripthash.subscribe","params":["{}"]}})" "\n";
    const auto response1 = get(std::format(request, found_scripthash));
    REQUIRE_NO_THROW_TRUE(response1.at("result").is_string());
    BC_REQUIRE_EQUAL(response1.at("result").as_string(), expected_confirmed);

    query_.pop_confirmed(); // 12
    notify(node::chases::reorganized{ 0 });
    notify(node::chases::organized{ 0 });

    const auto expected_reorganized = encode_base16(sha256_hash
    (
        encode_hash(hash10) + ":10:" +
        encode_hash(hash11) + ":11:"
    ));

    const auto notification = receive();
    REQUIRE_NO_THROW_TRUE(notification.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification.at("params").is_array());
    BC_REQUIRE_EQUAL(notification.at("method").as_string(), "blockchain.scripthash.subscribe");

    const auto& params = notification.at("params").as_array();
    BC_REQUIRE_EQUAL(params.size(), 2u);
    BC_REQUIRE(params.at(0).is_string());
    BC_REQUIRE(params.at(1).is_string());
    BC_REQUIRE_EQUAL(params.at(1).as_string(), expected_reorganized);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_subscribe__reorganized_to_empty__null_notify)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));
    const auto hash10 = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto expected_confirmed = encode_base16(sha256_hash(encode_hash(hash10) + ":10:"));

    constexpr auto request = R"({{"id":1101,"method":"blockchain.scripthash.subscribe","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, found_scripthash));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), expected_confirmed);

    query_.pop_confirmed(); // 10
    notify(node::chases::reorganized{ 0 });
    notify(node::chases::organized{ 0 });

    const auto notification = receive();
    REQUIRE_NO_THROW_TRUE(notification.at("method").is_string());
    REQUIRE_NO_THROW_TRUE(notification.at("params").is_array());
    BC_REQUIRE_EQUAL(notification.at("method").as_string(), "blockchain.scripthash.subscribe");

    const auto& params = notification.at("params").as_array();
    BC_REQUIRE_EQUAL(params.size(), 2u);
    BC_REQUIRE(params.at(1).is_null());
}

BC_AUTO_TEST_SUITE_END()
