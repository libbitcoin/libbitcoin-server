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

// blockchain.transaction.broadcast

using namespace system;
static const code not_found{ server::error::electrum::bad_request };
static const code daemon_error{ server::error::electrum::daemon_error };
static const code wrong_version{ server::error::electrum::bad_request };
static const code not_implemented{ server::error::electrum::method_not_found };
static const code invalid_argument{ server::error::electrum::bad_request };
static const code unsupported_argument{ server::error::electrum::bad_request };
static const code unconfirmable_transaction{ server::error::electrum::daemon_error };
static const code rejected_transaction{ server::error::electrum::bad_request };
static const code coinbase_transaction{ system::error::coinbase_transaction };
static const code internal_double_spend{ system::error::block_internal_double_spend };

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast__empty__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto response = get(R"({"id":74,"method":"blockchain.transaction.broadcast","params":[""]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast__invalid_encoding__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto response = get(R"({"id":75,"method":"blockchain.transaction.broadcast","params":["xxxx"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast__invalid_tx__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_6));

    const auto response = get(R"({"id":76,"method":"blockchain.transaction.broadcast","params":["0100000001"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast__v1_0_genesis_coinbase__coinbase_transaction_response)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto tx0_text = encode_base16(test::genesis.transactions_ptr()->front()->to_data(true));
    constexpr auto request = R"({{"id":73,"method":"blockchain.transaction.broadcast","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, tx0_text));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), coinbase_transaction.message());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast__v1_6_genesis_coinbase__coinbase_transaction_bad_request)
{
    BC_REQUIRE(handshake(electrum::version::v1_6));

    const auto tx0_text = encode_base16(test::genesis.transactions_ptr()->front()->to_data(true));
    constexpr auto request = R"({{"id":74,"method":"blockchain.transaction.broadcast","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, tx0_text));
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), rejected_transaction.value());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("message").as_string(), coinbase_transaction.message());
}

// blockchain.transaction.broadcast_package

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast_package__empty_v1_4__wrong_version)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":76,"method":"blockchain.transaction.broadcast_package","params":[[]]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast_package__empty_verbose__unsupported_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_6));

    const auto response = get(R"({"id":76,"method":"blockchain.transaction.broadcast_package","params":[[],true]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), unsupported_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast_package__string__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_6));

    const auto response = get(R"({"id":76,"method":"blockchain.transaction.broadcast_package","params":[""]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast_package__empty__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_6));

    const auto response = get(R"({"id":76,"method":"blockchain.transaction.broadcast_package","params":[[]]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast_package__not_string__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_6));

    const auto response = get(R"({"id":75,"method":"blockchain.transaction.broadcast_package","params":[[true,false]]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast_package__invalid_encoding__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_6));

    const auto response = get(R"({"id":75,"method":"blockchain.transaction.broadcast_package","params":[["xxxx"]]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast_package__invalid_tx__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_6));

    const auto response = get(R"({"id":76,"method":"blockchain.transaction.broadcast_package","params":[["0100000001"]]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

// Two coinbases spend the same null point, so the package is in conflict.
BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast_package__two_coinbases__internal_double_spend)
{
    BC_REQUIRE(handshake(electrum::version::v1_6));

    const auto tx0_text = encode_base16(test::genesis.transactions_ptr()->front()->to_data(true));
    const auto tx1_text = encode_base16(test::block1.transactions_ptr()->front()->to_data(true));
    const auto tx0_hash = encode_hash(test::genesis.transactions_ptr()->front()->hash(false));
    constexpr auto request = R"({{"id":73,"method":"blockchain.transaction.broadcast_package","params":[["{}","{}"]]}})" "\n";
    const auto response = get(std::format(request, tx0_text, tx1_text));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto& result = response.at("result").as_object();
    REQUIRE_NO_THROW_TRUE(result.at("success").is_bool());
    REQUIRE_NO_THROW_TRUE(result.at("errors").is_array());
    BC_REQUIRE(!result.at("success").as_bool());

    const auto& errors = result.at("errors").as_array();
    BC_REQUIRE_EQUAL(errors.size(), 1u);
    BC_REQUIRE(errors.at(0).is_object());

    const auto& error1 = errors.at(0).as_object();
    REQUIRE_NO_THROW_TRUE(error1.at("txid").is_string());
    REQUIRE_NO_THROW_TRUE(error1.at("error").is_string());
    BC_REQUIRE_EQUAL(error1.at("txid").as_string(), tx0_hash);
    BC_REQUIRE_EQUAL(error1.at("error").as_string(), internal_double_spend.message());
}

// blockchain.transaction.get

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_testmempoolaccept__insufficient_version__wrong_version)
{
    BC_REQUIRE(handshake(electrum::version::v1_6));

    const auto result = get_error(R"({"id":90,"method":"blockchain.transaction.testmempoolaccept","params":[[]]})" "\n");
    BC_REQUIRE_EQUAL(result, wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_testmempoolaccept__not_array__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto result = get_error(R"({"id":91,"method":"blockchain.transaction.testmempoolaccept","params":["not_an_array"]})" "\n");
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_testmempoolaccept__not_string__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto result = get_error(R"({"id":91,"method":"blockchain.transaction.testmempoolaccept","params":[[true]]})" "\n");
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_testmempoolaccept__empty_array__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto result = get_error(R"({"id":92,"method":"blockchain.transaction.testmempoolaccept","params":[[]]})" "\n");
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_testmempoolaccept__invalid_encoding__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto result = get_error(R"({"id":93,"method":"blockchain.transaction.testmempoolaccept","params":[["xxxx"]]})" "\n");
    BC_REQUIRE_EQUAL(result, invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_testmempoolaccept__genesis_coinbase__not_allowed)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto& coinbase = *test::genesis.transactions_ptr()->front();
    const auto tx0_text = encode_base16(coinbase.to_data(true));
    constexpr auto request = R"({{"id":94,"method":"blockchain.transaction.testmempoolaccept","params":[["{}"]]}})" "\n";
    const auto response = get(std::format(request, tx0_text));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());

    const auto& results = response.at("result").as_array();
    BC_REQUIRE_EQUAL(results.size(), 1u);

    const auto& value = results.at(0).as_object();
    BC_REQUIRE_EQUAL(value.at("txid").as_string(), encode_hash(coinbase.hash(false)));
    BC_REQUIRE_EQUAL(value.at("wtxid").as_string(), encode_hash(coinbase.hash(true)));
    REQUIRE_NO_THROW_TRUE(value.at("allowed").is_bool());
    BC_REQUIRE(!value.at("allowed").as_bool());
    REQUIRE_NO_THROW_TRUE(value.at("reason").is_string());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__empty_hash__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto response = get(R"({"id":77,"method":"blockchain.transaction.get","params":["",false]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__invalid_hash__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto response = get(R"({"id":78,"method":"blockchain.transaction.get","params":["deadbeef",false]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__nonexistent_tx__not_found)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto bogus = "0000000000000000000000000000000000000000000000000000000000000042";
    constexpr auto request = R"({{"id":79,"method":"blockchain.transaction.get","params":["{}",false]}})" "\n";
    const auto response = get(std::format(request, bogus));
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), daemon_error.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__missing_verbose__defaults_false)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto& coinbase = *test::genesis.transactions_ptr()->front();
    const auto tx0_hash = encode_hash(coinbase.hash(false));
    constexpr auto request = R"({{"id":80,"method":"blockchain.transaction.get","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, tx0_hash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), encode_base16(coinbase.to_data(true)));
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__extra_param__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto& coinbase = *test::genesis.transactions_ptr()->front();
    const auto tx0_hash = encode_hash(coinbase.hash(false));
    constexpr auto request = R"({{"id":81,"method":"blockchain.transaction.get","params":["{}",false,"extra"]}})" "\n";
    const auto response = get(std::format(request, tx0_hash));
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__genesis_coinbase_verbose_false__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto& coinbase = *test::genesis.transactions_ptr()->front();
    const auto tx0_hash = encode_hash(coinbase.hash(false));
    constexpr auto request = R"({{"id":82,"method":"blockchain.transaction.get","params":["{}",false]}})" "\n";
    const auto response = get(std::format(request, tx0_hash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), encode_base16(coinbase.to_data(true)));
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__version_1_0_height__ignored)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto& coinbase = *test::genesis.transactions_ptr()->front();
    const auto tx0_hash = encode_hash(coinbase.hash(false));
    constexpr auto request = R"({{"id":84,"method":"blockchain.transaction.get","params":["{}",123]}})" "\n";
    const auto response = get(std::format(request, tx0_hash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), encode_base16(coinbase.to_data(true)));
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__version_1_0_named_height__ignored)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto& coinbase = *test::genesis.transactions_ptr()->front();
    const auto tx0_hash = encode_hash(coinbase.hash(false));
    constexpr auto request = R"({{"jsonrpc":"2.0","id":85,"method":"blockchain.transaction.get","params":{{"tx_hash":"{}","height":123}}}})" "\n";
    const auto response = get(std::format(request, tx0_hash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").as_string(), encode_base16(coinbase.to_data(true)));
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__version_1_1_verbose__wrong_version)
{
    BC_REQUIRE(handshake(electrum::version::v1_1));

    const auto& coinbase = *test::genesis.transactions_ptr()->front();
    const auto tx0_hash = encode_hash(coinbase.hash(false));
    constexpr auto request = R"({{"id":83,"method":"blockchain.transaction.get","params":["{}",true]}})" "\n";
    const auto response = get(std::format(request, tx0_hash));
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__version_1_2_verbose__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_2));

    const auto& coinbase = *test::genesis.transactions_ptr()->front();
    const auto tx0_hash = encode_hash(coinbase.hash(false));
    constexpr auto request = R"({{"id":83,"method":"blockchain.transaction.get","params":["{}",true]}})" "\n";
    const auto response = get(std::format(request, tx0_hash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    // Parsed as the response is, so that amounts are doubles.
    auto expected = json::parse(json::serialize(value_from(bc::bitcoind(coinbase))));
    BC_REQUIRE(expected.is_object());

    // The test store is ten confirmed blocks, so top height of nine.
    constexpr auto top = 9u;
    auto& tx = expected.as_object();
    tx["in_active_chain"] = true;
    tx["blockhash"] = encode_hash(test::genesis.hash());
    tx["confirmations"] = add1(top);
    tx["blocktime"] = test::genesis.header().timestamp();
    tx["time"] = test::genesis.header().timestamp();

    // The server adds the network context (desc, no address for pay-to-public-key).
    auto& script = tx.at("vout").as_array().front().as_object().at("scriptPubKey").as_object();
    script["desc"] = "pk(04678afdb0fe5548271967f1a67130b7105cd6a828e03909a67962e0ea1f61deb649f6bc3f4cef38c4f35504e51ec112de5c384df7ba0b8d578a4c702b6bf11d5f)#vlz6ztea";
    BC_REQUIRE_EQUAL(response.at("result").as_object(), expected);
}

// blockchain.transaction.get_merkle

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get_merkle__v1_0_genesis_coinbase__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto& coinbase = *test::genesis.transactions_ptr()->front();
    const auto tx_hash = encode_hash(coinbase.hash(false));
    constexpr auto request = R"({{"id":100,"method":"blockchain.transaction.get_merkle","params":["{}",0]}})" "\n";
    const auto response = get(std::format(request, tx_hash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto& result = response.at("result").as_object();
    BC_REQUIRE_EQUAL(result.at("block_height").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("pos").as_int64(), 0);
    BC_REQUIRE(result.at("merkle").as_array().empty());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get_merkle__empty_hash__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":100,"method":"blockchain.transaction.get_merkle","params":["",0]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get_merkle__invalid_hash__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":101,"method":"blockchain.transaction.get_merkle","params":["deadbeef",0]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get_merkle__nonexistent_height__not_found)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto bogus = "0000000000000000000000000000000000000000000000000000000000000042";
    constexpr auto request = R"({{"id":102,"method":"blockchain.transaction.get_merkle","params":["{}",999]}})" "\n";
    const auto response = get(std::format(request, bogus));
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), not_found.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get_merkle__tx_not_in_block__not_found)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto bogus = "0000000000000000000000000000000000000000000000000000000000000042";
    constexpr auto request = R"({{"id":103,"method":"blockchain.transaction.get_merkle","params":["{}",0]}})" "\n";
    const auto response = get(std::format(request, bogus));
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), not_found.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get_merkle__genesis_coinbase__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto& coinbase = *test::genesis.transactions_ptr()->front();
    const auto tx_hash = encode_hash(coinbase.hash(false));
    constexpr auto request = R"({{"id":104,"method":"blockchain.transaction.get_merkle","params":["{}",0]}})" "\n";
    const auto response = get(std::format(request, tx_hash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto& result = response.at("result").as_object();
    REQUIRE_NO_THROW_TRUE(result.at("block_height").is_int64());
    REQUIRE_NO_THROW_TRUE(result.at("pos").is_int64());
    REQUIRE_NO_THROW_TRUE(result.at("merkle").is_array());
    BC_REQUIRE_EQUAL(result.at("block_height").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("pos").as_int64(), 0);
    BC_REQUIRE(result.at("merkle").as_array().empty());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get_merkle__mutiple_txs_block__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto& txs = *test::mock_block10.transactions_ptr();
    const auto& tx0 = *txs.at(0);
    const auto& tx1 = *txs.at(1);
    const auto& tx2 = *txs.at(2);
    const auto tx0_hash = tx0.hash(false);
    const auto tx1_hash = tx1.hash(false);
    const auto tx2_hash = tx2.hash(false);

    // Add a confirmed multi-tx block.
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));

    constexpr auto request = R"({{"id":104,"method":"blockchain.transaction.get_merkle","params":["{}",10]}})" "\n";
    const auto response = get(std::format(request, encode_hash(tx1_hash)));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto& result = response.at("result").as_object();
    REQUIRE_NO_THROW_TRUE(result.at("block_height").is_int64());
    REQUIRE_NO_THROW_TRUE(result.at("pos").is_int64());
    REQUIRE_NO_THROW_TRUE(result.at("merkle").is_array());
    BC_REQUIRE_EQUAL(result.at("block_height").as_int64(), 10);
    BC_REQUIRE_EQUAL(result.at("pos").as_int64(), 1);

    const auto& merkle = result.at("merkle").as_array();
    BC_REQUIRE_EQUAL(merkle.size(), 2u);
    BC_REQUIRE(merkle.at(0).is_string());
    BC_REQUIRE_EQUAL(merkle.at(0).as_string(), encode_hash(tx0_hash));
    BC_REQUIRE_EQUAL(merkle.at(1).as_string(), encode_hash(bitcoin_hash(tx2_hash, tx2_hash)));
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get_merkle__missing_param__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto& coinbase = *test::genesis.transactions_ptr()->front();
    const auto tx_hash = encode_hash(coinbase.hash(false));
    constexpr auto request = R"({{"id":105,"method":"blockchain.transaction.get_merkle","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, tx_hash));
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get_merkle__extra_param__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto& coinbase = *test::genesis.transactions_ptr()->front();
    const auto tx_hash = encode_hash(coinbase.hash(false));
    constexpr auto request = R"({{"id":106,"method":"blockchain.transaction.get_merkle","params":["{}",0,"extra"]}})" "\n";
    const auto response = get(std::format(request, tx_hash));
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

// blockchain.transaction.id_from_pos

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_id_from_pos__insufficient_version__wrong_version)
{
    BC_REQUIRE(handshake(electrum::version::v1_3));

    const auto response = get(R"({"id":90,"method":"blockchain.transaction.id_from_pos","params":[0,0]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), wrong_version.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_id_from_pos__genesis_coinbase_default__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto& coinbase = *test::genesis.transactions_ptr()->front();
    const auto tx0_hash = encode_hash(coinbase.hash(false));
    const auto response = get(R"({"id":90,"method":"blockchain.transaction.id_from_pos","params":[0,0]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), tx0_hash);
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_id_from_pos__coinbase_false__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto& coinbase = *test::block2.transactions_ptr()->front();
    const auto tx0_hash = encode_hash(coinbase.hash(false));
    const auto response = get(R"({"id":91,"method":"blockchain.transaction.id_from_pos","params":[2,0,false]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), tx0_hash);
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_id_from_pos__merkle_proof_one_tx__empty)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto& coinbase = *test::block9.transactions_ptr()->front();
    const auto tx0_hash = encode_hash(coinbase.hash(false));
    const auto response = get(R"({"id":92,"method":"blockchain.transaction.id_from_pos","params":[9,0,true]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto& object = response.at("result").as_object();
    REQUIRE_NO_THROW_TRUE(object.at("tx_hash").is_string());
    REQUIRE_NO_THROW_TRUE(object.at("merkle").is_array());
    BC_REQUIRE_EQUAL(object.at("tx_hash").as_string(), tx0_hash);
    BC_REQUIRE(object.at("merkle").as_array().empty());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_id_from_pos__missing_block__not_found)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":93,"method":"blockchain.transaction.id_from_pos","params":[11,0]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), not_found.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_id_from_pos__missing_position__not_found)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":94,"method":"blockchain.transaction.id_from_pos","params":[0,1]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), not_found.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_id_from_pos__negative_height__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":95,"method":"blockchain.transaction.id_from_pos","params":[-1,0]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_id_from_pos__fractional_position__invalid_argument)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":96,"method":"blockchain.transaction.id_from_pos","params":[0,1.5]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__unconfirmed_block_tx__daemon_error)
{
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto tx_hash = encode_hash(test::mock_block10.transactions_ptr()->at(1)->hash(false));
    constexpr auto request = R"({{"id":97,"method":"blockchain.transaction.get","params":["{}",false]}})" "\n";
    BC_REQUIRE_EQUAL(get_error(std::format(request, tx_hash)), daemon_error.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__confirmed_block_tx__expected)
{
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto& tx = *test::mock_block10.transactions_ptr()->at(1);
    constexpr auto request = R"({{"id":98,"method":"blockchain.transaction.get","params":["{}",false]}})" "\n";
    const auto response = get(std::format(request, encode_hash(tx.hash(false))));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").as_string(), encode_base16(tx.to_data(true)));
}

BC_AUTO_TEST_SUITE_END()

// broadcast
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(electrum_broadcast_tests, electrum_broadcast_setup_fixture)

using namespace system;
static const code broadcast_daemon_error{ server::error::electrum::daemon_error };
static const code broadcast_bad_request{ server::error::electrum::bad_request };
static const code insufficient_fee{ node::error::insufficient_fee };

static constexpr int64_t tx1c_fee = 0x64 - 0x5a;

static std::string tx1c_text() NOEXCEPT
{
    return encode_base16(test::tx1c.to_data(true));
}

static std::string tx1c_hash() NOEXCEPT
{
    return encode_hash(test::tx1c.hash(false));
}

// The scripthash tx1c pays to.
static std::string received_scripthash() NOEXCEPT
{
    return encode_hash(test::tx1c.outputs_ptr()->front()->script().hash());
}

// The scripthash tx1c spends from (archived by block1c at height one).
static std::string spent_scripthash() NOEXCEPT
{
    const auto& funder = *test::block1c.transactions_ptr()->front();
    return encode_hash(funder.outputs_ptr()->front()->script().hash());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast__spendable_prevout__txid)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    constexpr auto request = R"({{"id":2000,"method":"blockchain.transaction.broadcast","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, tx1c_text()));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), tx1c_hash());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__not_broadcast__daemon_error)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    constexpr auto request = R"({{"id":2001,"method":"blockchain.transaction.get","params":["{}",false]}})" "\n";
    const auto response = get(std::format(request, tx1c_hash()));
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), broadcast_daemon_error.value());
}

BC_AUTO_TEST_CASE(electrum__mempool_recent__broadcast__expected)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    constexpr auto broadcast = R"({{"id":2010,"method":"blockchain.transaction.broadcast","params":["{}"]}})" "\n";
    BC_REQUIRE(get(std::format(broadcast, tx1c_text())).as_object().contains("result"));

    const auto response = get(R"({"id":2011,"method":"mempool.recent","params":[]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());

    const auto& recent = response.at("result").as_array();
    BC_REQUIRE_EQUAL(recent.size(), 1u);

    const auto& tx = recent.front().as_object();
    const auto vsize = to_signed(test::tx1c.virtual_size());
    BC_REQUIRE_EQUAL(tx.at("txid").as_string(), tx1c_hash());
    BC_REQUIRE_EQUAL(tx.at("fee").as_int64(), tx1c_fee);
    BC_REQUIRE_EQUAL(tx.at("vsize").as_int64(), vsize);
}

BC_AUTO_TEST_CASE(electrum__mempool_get_fee_histogram__broadcast_partial_bin__empty)
{
    BC_REQUIRE(handshake(electrum::version::v1_2));

    constexpr auto broadcast = R"({{"id":2012,"method":"blockchain.transaction.broadcast","params":["{}"]}})" "\n";
    BC_REQUIRE(get(std::format(broadcast, tx1c_text())).as_object().contains("result"));

    const auto response = get(R"({"id":2013,"method":"mempool.get_fee_histogram","params":[]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());
    BC_REQUIRE(response.at("result").as_array().empty());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__broadcast__archived_tx)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    constexpr auto broadcast = R"({{"id":2002,"method":"blockchain.transaction.broadcast","params":["{}"]}})" "\n";
    BC_REQUIRE(get(std::format(broadcast, tx1c_text())).as_object().contains("result"));

    constexpr auto request = R"({{"id":2003,"method":"blockchain.transaction.get","params":["{}",false]}})" "\n";
    const auto response = get(std::format(request, tx1c_hash()));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), tx1c_text());
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_history__broadcast__received_unconfirmed)
{
    BC_REQUIRE(query_.address_enabled());
    BC_REQUIRE(handshake(electrum::version::v1_4));

    constexpr auto broadcast = R"({{"id":2004,"method":"blockchain.transaction.broadcast","params":["{}"]}})" "\n";
    BC_REQUIRE(get(std::format(broadcast, tx1c_text())).as_object().contains("result"));

    constexpr auto request = R"({{"id":2005,"method":"blockchain.scripthash.get_history","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, received_scripthash()));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());

    // The tx is the only entry.
    const auto& history = response.at("result").as_array();
    BC_REQUIRE_EQUAL(history.size(), 1u);

    const auto& tx = history.front().as_object();
    REQUIRE_NO_THROW_TRUE(tx.at("height").is_int64());
    REQUIRE_NO_THROW_TRUE(tx.at("tx_hash").is_string());
    BC_REQUIRE_EQUAL(tx.at("height").as_int64(), 0);  // rooted
    BC_REQUIRE_EQUAL(tx.at("tx_hash").as_string(), tx1c_hash());
    BC_REQUIRE_EQUAL(tx.at("fee").as_int64(), tx1c_fee);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_history__broadcast__spent_appended)
{
    BC_REQUIRE(query_.address_enabled());
    BC_REQUIRE(handshake(electrum::version::v1_4));

    constexpr auto broadcast = R"({{"id":2006,"method":"blockchain.transaction.broadcast","params":["{}"]}})" "\n";
    BC_REQUIRE(get(std::format(broadcast, tx1c_text())).as_object().contains("result"));

    constexpr auto request = R"({{"id":2007,"method":"blockchain.scripthash.get_history","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, spent_scripthash()));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());

    // The archived funding tx, followed by the unconfirmed spend of it.
    const auto& history = response.at("result").as_array();
    BC_REQUIRE_EQUAL(history.size(), 2u);

    const auto& funding = history.front().as_object();
    BC_REQUIRE_EQUAL(funding.at("height").as_int64(), 1);
    BC_REQUIRE(!funding.contains("fee"));

    const auto& tx = history.back().as_object();
    BC_REQUIRE_EQUAL(tx.at("height").as_int64(), 0);  // rooted
    BC_REQUIRE_EQUAL(tx.at("tx_hash").as_string(), tx1c_hash());
    BC_REQUIRE_EQUAL(tx.at("fee").as_int64(), tx1c_fee);
}

BC_AUTO_TEST_CASE(electrum__blockchain_scripthash_get_mempool__broadcast__received_unconfirmed)
{
    BC_REQUIRE(query_.address_enabled());
    BC_REQUIRE(handshake(electrum::version::v1_4));

    constexpr auto broadcast = R"({{"id":2008,"method":"blockchain.transaction.broadcast","params":["{}"]}})" "\n";
    BC_REQUIRE(get(std::format(broadcast, tx1c_text())).as_object().contains("result"));

    constexpr auto request = R"({{"id":2009,"method":"blockchain.scripthash.get_mempool","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, received_scripthash()));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());

    const auto& history = response.at("result").as_array();
    BC_REQUIRE_EQUAL(history.size(), 1u);

    const auto& tx = history.front().as_object();
    BC_REQUIRE_EQUAL(tx.at("height").as_int64(), 0);  // rooted
    BC_REQUIRE_EQUAL(tx.at("tx_hash").as_string(), tx1c_hash());
    BC_REQUIRE_EQUAL(tx.at("fee").as_int64(), tx1c_fee);
}

// Configured rate is btc/vkb, so derive it from tx1c rate to pin conversion
// (error of scale would break both directions).
static double tx1c_rate(double factor) NOEXCEPT
{
    constexpr auto vbytes_per_vkbyte = 1'000.0;
    constexpr auto satoshis_per_bitcoin = 100'000'000.0;
    const auto satoshis_per_vkbyte =
        (tx1c_fee * vbytes_per_vkbyte) / test::tx1c.virtual_size();

    return (satoshis_per_vkbyte * factor) / satoshis_per_bitcoin;
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast__below_fee_rate__insufficient_fee_bad_request)
{
    config_.node.pool.minimum_fee_rate = tx1c_rate(2.0);
    BC_REQUIRE(handshake(electrum::version::v1_4));

    constexpr auto request = R"({{"id":2100,"method":"blockchain.transaction.broadcast","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, tx1c_text()));
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), broadcast_bad_request.value());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("message").as_string(), insufficient_fee.message());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast__above_fee_rate__txid)
{
    config_.node.pool.minimum_fee_rate = tx1c_rate(0.5);
    BC_REQUIRE(handshake(electrum::version::v1_4));

    constexpr auto request = R"({{"id":2101,"method":"blockchain.transaction.broadcast","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, tx1c_text()));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").as_string(), tx1c_hash());
}

BC_AUTO_TEST_SUITE_END()

// closed tx pool
// ----------------------------------------------------------------------------
// Tx chaser refuses submission and testing while pool closed.

BC_FIXTURE_TEST_SUITE(electrum_closed_tests, electrum_closed_setup_fixture)

using namespace system;
static const code daemon_error{ server::error::electrum::daemon_error };
static const code pooling_disabled{ node::error::pooling_disabled };

BC_AUTO_TEST_CASE(electrum__blockchain_estimate_fee__closed_pool__negative_one)
{
    BC_REQUIRE(handshake(electrum::version::v1_6));

    const auto response = get(R"({"id":801,"method":"blockchain.estimatefee","params":[0,"basic"]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_int64());
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), -1);
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast__closed_pool__daemon_error)
{
    BC_REQUIRE(handshake(electrum::version::v1_6));

    const auto tx0 = encode_base16(test::genesis.transactions_ptr()->front()->to_data(true));
    constexpr auto request = R"({{"id":3000,"method":"blockchain.transaction.broadcast","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, tx0));
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), daemon_error.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast__closed_pool_v1_0__pooling_disabled_message)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto tx0 = encode_base16(test::genesis.transactions_ptr()->front()->to_data(true));
    constexpr auto request = R"({{"id":3001,"method":"blockchain.transaction.broadcast","params":["{}"]}})" "\n";
    const auto response = get(std::format(request, tx0));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), pooling_disabled.message());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast_package__closed_pool__pooling_disabled_error)
{
    BC_REQUIRE(handshake(electrum::version::v1_6));

    const auto tx0 = encode_base16(test::genesis.transactions_ptr()->front()->to_data(true));
    const auto tx0_hash = encode_hash(test::genesis.transactions_ptr()->front()->hash(false));
    constexpr auto request = R"({{"id":3002,"method":"blockchain.transaction.broadcast_package","params":[["{}"]]}})" "\n";
    const auto response = get(std::format(request, tx0));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto& result = response.at("result").as_object();
    BC_REQUIRE(!result.at("success").as_bool());

    const auto& errors = result.at("errors").as_array();
    BC_REQUIRE_EQUAL(errors.size(), 1u);
    BC_REQUIRE_EQUAL(errors.at(0).as_object().at("txid").as_string(), tx0_hash);
    BC_REQUIRE_EQUAL(errors.at(0).as_object().at("error").as_string(), pooling_disabled.message());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_testmempoolaccept__closed_pool__not_allowed)
{
    BC_REQUIRE(handshake(electrum::version::v1_7));

    const auto tx0 = encode_base16(test::genesis.transactions_ptr()->front()->to_data(true));
    constexpr auto request = R"({{"id":3003,"method":"blockchain.transaction.testmempoolaccept","params":[["{}"]]}})" "\n";
    const auto response = get(std::format(request, tx0));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());

    const auto& results = response.at("result").as_array();
    BC_REQUIRE_EQUAL(results.size(), 1u);
    BC_REQUIRE(!results.at(0).as_object().at("allowed").as_bool());
    BC_REQUIRE_EQUAL(results.at(0).as_object().at("reason").as_string(), pooling_disabled.message());
}

BC_AUTO_TEST_SUITE_END()

// unassociated
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(electrum_unassociated_tests, electrum_unassociated_setup_fixture)

using namespace system;
static const code daemon_error{ server::error::electrum::daemon_error };

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get_merkle__unassociated__daemon_error)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto hash = encode_hash(test::block3.transactions_ptr()->front()->hash(false));
    constexpr auto request = R"({{"id":4000,"method":"blockchain.transaction.get_merkle","params":["{}",3]}})" "\n";
    const auto result = get_error(std::format(request, hash));
    BC_REQUIRE_EQUAL(result, daemon_error.value());
}

BC_AUTO_TEST_SUITE_END()

// rival transactions
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(electrum_rival_transaction_tests, electrum_rival_address_setup_fixture)

using namespace system;
static const code rival_daemon_error{ server::error::electrum::daemon_error };

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__rivals_with_conflicts__both)
{
    config_.server.electrum.conflicts = true;
    BC_REQUIRE(handshake(electrum::version::v1_4));

    constexpr auto request = R"({{"id":5000,"method":"blockchain.transaction.get","params":["{}",false]}})" "\n";
    const auto low = get(std::format(request, encode_hash(test::rival_low.hash(false))));
    const auto high = get(std::format(request, encode_hash(test::rival_high.hash(false))));
    BC_REQUIRE_MESSAGE(low.is_object() && low.as_object().contains("result"), serialize(low));
    BC_REQUIRE_MESSAGE(high.is_object() && high.as_object().contains("result"), serialize(high));
    BC_REQUIRE_EQUAL(low.at("result").as_string(), encode_base16(test::rival_low.to_data(true)));
    BC_REQUIRE_EQUAL(high.at("result").as_string(), encode_base16(test::rival_high.to_data(true)));
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__rivals_without_conflicts__chosen_expected)
{
    config_.server.electrum.conflicts = false;
    BC_REQUIRE(handshake(electrum::version::v1_4));

    constexpr auto request = R"({{"id":5001,"method":"blockchain.transaction.get","params":["{}",false]}})" "\n";
    const auto response = get(std::format(request, encode_hash(test::rival_low.hash(false))));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").as_string(), encode_base16(test::rival_low.to_data(true)));
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__rivals_without_conflicts__unchosen_daemon_error)
{
    config_.server.electrum.conflicts = false;
    BC_REQUIRE(handshake(electrum::version::v1_4));

    constexpr auto request = R"({{"id":5002,"method":"blockchain.transaction.get","params":["{}",false]}})" "\n";
    BC_REQUIRE_EQUAL(get_error(std::format(request, encode_hash(test::rival_high.hash(false)))), rival_daemon_error.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__rivals_without_conflicts_verbose__unchosen_daemon_error)
{
    config_.server.electrum.conflicts = false;
    BC_REQUIRE(handshake(electrum::version::v1_4));

    constexpr auto request = R"({{"id":5003,"method":"blockchain.transaction.get","params":["{}",true]}})" "\n";
    BC_REQUIRE_EQUAL(get_error(std::format(request, encode_hash(test::rival_high.hash(false)))), rival_daemon_error.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__rivals_pessimistic__unchosen_served)
{
    config_.server.electrum.conflicts = false;
    config_.server.electrum.balance = database::pool_outcome::pessimistic;
    BC_REQUIRE(handshake(electrum::version::v1_4));

    constexpr auto request = R"({{"id":5004,"method":"blockchain.transaction.get","params":["{}",false]}})" "\n";
    const auto response = get(std::format(request, encode_hash(test::rival_high.hash(false))));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").as_string(), encode_base16(test::rival_high.to_data(true)));
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(electrum_transactions_pruned_tests, electrum_pruned_setup_fixture)

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__pruned__daemon_error)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto txid = system::encode_hash(test::pruned_block10.transactions_ptr()->back()->hash(false));
    const auto response = get(R"({"id":77,"method":"blockchain.transaction.get","params":[")" + txid + R"(",false]})" "\n");
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), code{ server::error::electrum::daemon_error }.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_get__pruned_verbose__daemon_error)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto txid = system::encode_hash(test::pruned_block10.transactions_ptr()->back()->hash(false));
    const auto response = get(R"({"id":78,"method":"blockchain.transaction.get","params":[")" + txid + R"(",true]})" "\n");
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), code{ server::error::electrum::daemon_error }.value());
}

BC_AUTO_TEST_SUITE_END()
