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

static const code invalid_argument{ error::electrum::bad_request };
static const code method_not_found{ error::electrum::method_not_found };
static const std::string bogus_scripthash{ "9c2c84a6cf9809e08af19557e28d38257e6fee6981269760637a5f9dfb000b05" };

BC_FIXTURE_TEST_SUITE(electrum_tests, electrum_ten_block_setup_fixture)

// handshake

BC_AUTO_TEST_CASE(electrum__handshake__channel_stopped__completed_once)
{
    const auto codes = stop_handshake<session_electrum>(config_.server.electrum);
    BC_REQUIRE_EQUAL(codes.size(), 1u);
    BC_REQUIRE_EQUAL(codes.front(), network::error::peer_disconnect);
}

// server.version

BC_AUTO_TEST_CASE(electrum__server_version__default__expected)
{
    const auto response = get(R"({"id":0,"method":"server.version","params":["foobar"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("id").is_int64());
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 0);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), "server_name");
}

BC_AUTO_TEST_CASE(electrum__server_version__no_params__minimum)
{
    const auto response = get(R"({"jsonrpc":"2.0","id":4,"method":"server.version"})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), "server_name");
}

BC_AUTO_TEST_CASE(electrum__server_version__single_value_params__minimum)
{
    const auto response = get(R"({"jsonrpc":"2.0","id":5,"method":"server.version","params":"foobar"})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), "server_name");
}

BC_AUTO_TEST_CASE(electrum__server_version__trailing_arguments__ignored)
{
    const auto response = get(R"({"id":1,"method":"server.version","params":["foobar","1.7",42,"extra"]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());

    const auto& result = response.at("result").as_array();
    BC_REQUIRE_EQUAL(result.size(), 2u);
    BC_REQUIRE_EQUAL(result.at(1).as_string(), "1.7");
}

BC_AUTO_TEST_CASE(electrum__server_version__trailing_arguments_below_1_6__invalid_params)
{
    const auto response = get(R"({"id":2,"method":"server.version","params":["foobar","1.4",42]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
    REQUIRE_NO_THROW_TRUE(receive().at("dropped").as_bool());
}

BC_AUTO_TEST_CASE(electrum__server_version__repeat_trailing_arguments_below_1_6__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto response = get(R"({"id":3,"method":"server.version","params":["foobar","1.0",42]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
    REQUIRE_NO_THROW_TRUE(receive().at("dropped").as_bool());
}

BC_AUTO_TEST_CASE(electrum__server_version__named_extraneous__ignored)
{
    const auto response = get(R"({"jsonrpc":"2.0","id":3,"method":"server.version","params":{"client_name":"foobar","protocol_version":"1.7","extra":1}})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());
    BC_REQUIRE_EQUAL(response.at("result").as_array().at(1).as_string(), "1.7");
}

BC_AUTO_TEST_CASE(electrum__server_version__minimum__expected)
{
    const auto response = get(R"({"id":42,"method":"server.version","params":["foobar","1.0"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("id").is_int64());
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 42);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_string(), "server_name");
}

BC_AUTO_TEST_CASE(electrum__server_version__maximum__expected)
{
    const auto response = get(R"({"id":42,"method":"server.version","params":["foobar","1.7"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("id").is_int64());
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 42);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());

    const auto& result = response.at("result").as_array();
    BC_REQUIRE_EQUAL(result.size(), 2u);
    BC_REQUIRE(result.at(0).is_string());
    BC_REQUIRE_EQUAL(result.at(0).as_string(), "server_name");
    BC_REQUIRE_EQUAL(result.at(1).as_string(), "1.7");
}

BC_AUTO_TEST_CASE(electrum__server_version__valid_range__expected)
{
    const auto response = get(R"({"id":42,"method":"server.version","params":["foobar",["1.0","1.7"]]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());
    BC_REQUIRE_EQUAL(response.at("result").as_array().at(1).as_string(), "1.7");
}

BC_AUTO_TEST_CASE(electrum__server_version__future_range__negotiates_maximum)
{
    // An undefined future maximum negotiates down to the defined maximum.
    const auto response = get(R"({"id":42,"method":"server.version","params":["foobar",["1.4","2.0"]]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());
    BC_REQUIRE_EQUAL(response.at("result").as_array().at(1).as_string(), "1.7");
}

BC_AUTO_TEST_CASE(electrum__server_version__undefined_minimum__negotiates_maximum)
{
    // An undefined past minimum negotiates up to the defined maximum.
    const auto response = get(R"({"id":42,"method":"server.version","params":["foobar",["0.7","1.7"]]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());
    BC_REQUIRE_EQUAL(response.at("result").as_array().at(1).as_string(), "1.7");
}

BC_AUTO_TEST_CASE(electrum__server_version__undefined_within_range__negotiates_floor)
{
    // An undefined version within the range floors to a defined version.
    const auto response = get(R"({"id":42,"method":"server.version","params":["foobar",["1.4","1.5"]]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());
    BC_REQUIRE_EQUAL(response.at("result").as_array().at(1).as_string(), "1.4.2");
}

BC_AUTO_TEST_CASE(electrum__server_version__future_version__invalid_argument)
{
    // A single undefined future version cannot be served.
    const auto response = get(R"({"id":42,"method":"server.version","params":["foobar","1.8"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__server_version__undefined_exact__invalid_argument)
{
    // A single undefined version within bounds floors below the minimum.
    const auto response = get(R"({"id":42,"method":"server.version","params":["foobar","1.5"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__server_version__invalid__invalid_argument)
{
    const auto response = get(R"({"id":42,"method":"server.version","params":["foobar","42"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("id").is_int64());
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 42);
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__server_version__below_minimum__invalid_argument)
{
    const auto response = get(R"({"id":42,"method":"server.version","params":["foobar","0.0"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__server_version__array_min_exceeds_max__invalid_argument)
{
    const auto response = get(R"({"id":42,"method":"server.version","params":["foobar",["1.4.2","1.4"]]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__server_version__array_wrong_size__invalid_argument)
{
    const auto response = get(R"({"id":52,"method":"server.version","params":["foobar",["1.4","1.4.2","extra"]]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__server_version__not_strings__invalid_argument)
{
    const auto response = get(R"({"id":42,"method":"server.version","params":["foobar",[1.4,1.4]]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__server_version__non_string__invalid_argument)
{
    const auto response = get(R"({"id":42,"method":"server.version","params":["foobar",1.4]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

// Renegotiation below 1.4 is not implemented, a repeat returns the negotiated.
BC_AUTO_TEST_CASE(electrum__server_version__subsequent_call__returns_negotiated)
{
    const auto version = electrum::version::v1_2;
    const auto expected = electrum::version_to_string(version);
    BC_REQUIRE(handshake(version));

    constexpr auto request = R"({{"id":42,"method":"server.version","params":["newname","{}"]}})" "\n";
    const auto response = get(std::format(request, expected));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());
    BC_REQUIRE_EQUAL(response.at("result").as_array().size(), 2u);
    BC_REQUIRE(response.at("result").as_array().at(1).is_string());
    BC_REQUIRE_EQUAL(response.at("result").as_array().at(1).as_string(), expected);
}

BC_AUTO_TEST_CASE(electrum__server_version__repeat_from_1_4__rejected)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":43,"method":"server.version","params":["foobar","1.4"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__server_version__non_version_opener__negotiated)
{
    const auto opener = R"({"id":1,"method":"server.banner","params":[]})" "\n";
    const auto first = get(opener + std::string(R"({"id":2,"method":"server.version","params":["foobar","1.4"]})" "\n"));
    BC_REQUIRE_EQUAL(first.at("id").as_int64(), 1);

    const auto response = receive();
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 2);
    BC_REQUIRE_EQUAL(response.at("result").as_array().at(1).as_string(), "1.4");
}

BC_AUTO_TEST_CASE(electrum__server_version__non_version_opener__restricted)
{
    const auto opener = R"({"id":1,"method":"server.banner","params":[]})" "\n";
    const auto first = get(opener + std::string(R"({"id":2,"method":"server.version","params":["foobar",["1.0","1.7"]]})" "\n"));
    BC_REQUIRE_EQUAL(first.at("id").as_int64(), 1);

    const auto response = receive();
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").as_array().at(1).as_string(), "1.4.2");
}

BC_AUTO_TEST_CASE(electrum__server_version__non_version_opener_exact_future__bad_request)
{
    const auto opener = R"({"id":1,"method":"server.banner","params":[]})" "\n";
    const auto first = get(opener + std::string(R"({"id":2,"method":"server.version","params":["foobar","1.7"]})" "\n"));
    BC_REQUIRE_EQUAL(first.at("id").as_int64(), 1);

    const auto response = receive();
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), code{ server::error::electrum::bad_request }.value());
    REQUIRE_NO_THROW_TRUE(receive().at("dropped").as_bool());
}

BC_AUTO_TEST_CASE(electrum__server_version__non_version_opener_no_version__served_at_minimum)
{
    const auto opener = R"({"id":1,"method":"server.banner","params":[]})" "\n";
    const auto first = get(opener + std::string(R"({"id":2,"method":"server.banner","params":[]})" "\n"));
    BC_REQUIRE_EQUAL(first.at("id").as_int64(), 1);

    const auto response = receive();
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 2);
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
}

BC_AUTO_TEST_CASE(electrum__server_version__non_version_opener__answered)
{
    const auto response = get(R"({"id":1,"method":"server.banner","params":[]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 1);
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
}

BC_AUTO_TEST_CASE(electrum__server_version__non_version_opener_unknown__method_not_found)
{
    const auto response = get(R"({"id":1,"method":"server.bogus","params":[]})" "\n");
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 1);
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), method_not_found.value());
}

BC_AUTO_TEST_CASE(electrum__server_version__inconsistent_repeat_below_1_4__bad_request)
{
    BC_REQUIRE(handshake(electrum::version::v1_2));

    const auto response = get(R"({"id":44,"method":"server.version","params":["foobar","1.1"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), code{ server::error::electrum::bad_request }.value());
    REQUIRE_NO_THROW_TRUE(receive().at("dropped").as_bool());
}

BC_AUTO_TEST_CASE(electrum__server_version__client_name_overflow__truncated)
{
    const std::string name(1025, 'a');
    const auto response = get(std::format(R"({{"id":42,"method":"server.version","params":["{}","1.4"]}})" "\n", name));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());
    BC_REQUIRE_EQUAL(response.at("result").as_array().at(1).as_string(), "1.4");
}

// batch
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(electrum__batch__two_requests__two_ordered_responses)
{
    const auto response = get(
        R"([{"jsonrpc":"2.0","id":1,"method":"server.version","params":["a","1.2"]},)"
        R"({"jsonrpc":"2.0","id":2,"method":"server.version","params":["b","1.2"]}])" "\n");

    BC_REQUIRE(response.is_array());
    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 2u);
    REQUIRE_NO_THROW_TRUE(batch.at(0).at("id").is_int64());
    BC_REQUIRE_EQUAL(batch.at(0).at("id").as_int64(), 1);
    BC_REQUIRE_EQUAL(batch.at(1).at("id").as_int64(), 2);
    REQUIRE_NO_THROW_TRUE(batch.at(0).at("result").is_array());
    REQUIRE_NO_THROW_TRUE(batch.at(1).at("result").is_array());
    BC_REQUIRE_EQUAL(batch.at(0).at("result").as_array().at(1).as_string(), "1.2");
    BC_REQUIRE_EQUAL(batch.at(1).at("result").as_array().at(1).as_string(), "1.2");
}

BC_AUTO_TEST_CASE(electrum__batch__single_element__array_of_one)
{
    const auto response = get(
        R"([{"jsonrpc":"2.0","id":7,"method":"server.version","params":["a","1.4"]}])" "\n");

    BC_REQUIRE(response.is_array());
    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 1u);
    REQUIRE_NO_THROW_TRUE(batch.at(0).at("id").is_int64());
    BC_REQUIRE_EQUAL(batch.at(0).at("id").as_int64(), 7);
    REQUIRE_NO_THROW_TRUE(batch.at(0).at("result").is_array());
}

BC_AUTO_TEST_CASE(electrum__batch__result_and_error__both_delivered_in_order)
{
    // The second element depends upon the negotiation by the first.
    const auto response = get(
        R"([{"jsonrpc":"2.0","id":3,"method":"server.version","params":["a","1.4"]},)"
        R"({"jsonrpc":"2.0","id":4,"method":"blockchain.transaction.get","params":["",false]}])" "\n");

    BC_REQUIRE(response.is_array());
    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 2u);
    REQUIRE_NO_THROW_TRUE(batch.at(0).at("result").is_array());
    BC_REQUIRE_EQUAL(batch.at(0).at("id").as_int64(), 3);
    BC_REQUIRE_EQUAL(batch.at(1).at("id").as_int64(), 4);
    REQUIRE_NO_THROW_TRUE(batch.at(1).at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(batch.at(1).at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__batch__failed_negotiation__closed_error_batch)
{
    // Failed first negotiation stops channel,
    // which closes open batch response (second element abandoned).
    const auto response = get(
        R"([{"jsonrpc":"2.0","id":3,"method":"server.version","params":["a","42"]},)"
        R"({"jsonrpc":"2.0","id":4,"method":"server.version","params":["b","1.4"]}])" "\n");

    BC_REQUIRE(response.is_array());
    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 1u);
    REQUIRE_NO_THROW_TRUE(batch.at(0).at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(batch.at(0).at("id").as_int64(), 3);
    BC_REQUIRE_EQUAL(batch.at(0).at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__batch__unversioned_element__invalid_request_element_and_continues)
{
    const auto response = get(R"([{"id":5,"method":"server.version","params":["a","1.4"]}])" "\n");
    REQUIRE_NO_THROW_TRUE(response.as_array().at(0).at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.as_array().at(0).at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_request);

    const auto next = get(R"({"jsonrpc":"2.0","id":6,"method":"server.version","params":["a","1.4"]})" "\n");
    REQUIRE_NO_THROW_TRUE(next.at("result").is_array());
}

BC_AUTO_TEST_CASE(electrum__batch__empty__invalid_request)
{
    const auto response = get("[]\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_request);
    REQUIRE_NO_THROW_TRUE(receive().at("dropped").as_bool());
}

BC_AUTO_TEST_SUITE_END()

// Configured protocol_minimum (1.2) and protocol_maximum (1.5, undefined).

BC_FIXTURE_TEST_SUITE(electrum_restricted_version_tests, electrum_restricted_version_setup_fixture)

BC_AUTO_TEST_CASE(electrum__server_version__restricted_default__minimum)
{
    const auto response = get(R"({"id":0,"method":"server.version","params":["foobar"]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());
    BC_REQUIRE_EQUAL(response.at("result").as_array().at(1).as_string(), "1.2");
}

BC_AUTO_TEST_CASE(electrum__server_version__restricted_range__floored_maximum)
{
    // The client range clamps to the configured maximum and floors.
    const auto response = get(R"({"id":42,"method":"server.version","params":["foobar",["1.0","1.7"]]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());
    BC_REQUIRE_EQUAL(response.at("result").as_array().at(1).as_string(), "1.4.2");
}

BC_AUTO_TEST_CASE(electrum__server_version__restricted_within_bounds__expected)
{
    const auto response = get(R"({"id":42,"method":"server.version","params":["foobar","1.4"]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());
    BC_REQUIRE_EQUAL(response.at("result").as_array().at(1).as_string(), "1.4");
}

BC_AUTO_TEST_CASE(electrum__server_version__restricted_minimum_range__configured_minimum)
{
    // The client range caps at the configured minimum.
    const auto response = get(R"({"id":42,"method":"server.version","params":["foobar",["1.0","1.2"]]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());
    BC_REQUIRE_EQUAL(response.at("result").as_array().at(1).as_string(), "1.2");
}

BC_AUTO_TEST_CASE(electrum__server_version__non_version_opener_async__answered_in_order)
{
    constexpr auto opener = R"({{"id":1,"method":"blockchain.scripthash.get_history","params":["{}"]}})" "\n";
    const auto first = get(std::format(opener, bogus_scripthash) + std::string(R"({"id":2,"method":"server.banner","params":[]})" "\n"));
    BC_REQUIRE_MESSAGE(first.is_object() && first.as_object().contains("result"), serialize(first));
    BC_REQUIRE_EQUAL(first.at("id").as_int64(), 1);
    REQUIRE_NO_THROW_TRUE(first.at("result").is_array());

    const auto response = receive();
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 2);
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
}

BC_AUTO_TEST_CASE(electrum__server_version__non_version_opener_verbose__expected)
{
    const auto& coinbase = *test::genesis.transactions_ptr()->front();
    const auto tx0_hash = system::encode_hash(coinbase.hash(false));
    constexpr auto opener = R"({{"id":1,"method":"blockchain.transaction.get","params":["{}",true]}})" "\n";
    const auto response = get(std::format(opener, tx0_hash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 1);
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());
}

BC_AUTO_TEST_CASE(electrum__server_version__above_configured_maximum__invalid_argument)
{
    // Defined and supported (1.6), but above the configured maximum.
    const auto response = get(R"({"id":42,"method":"server.version","params":["foobar","1.6"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__server_version__below_configured_minimum__invalid_argument)
{
    // Defined and supported (1.1), but below the configured minimum.
    const auto response = get(R"({"id":42,"method":"server.version","params":["foobar","1.1"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__server_features__restricted__configured_bounds)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":300,"method":"server.features","params":[]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto& result = response.at("result").as_object();
    REQUIRE_NO_THROW_TRUE(result.at("protocol_min").is_string());
    REQUIRE_NO_THROW_TRUE(result.at("protocol_max").is_string());
    BC_REQUIRE_EQUAL(result.at("protocol_min").as_string(), "1.2");
    BC_REQUIRE_EQUAL(result.at("protocol_max").as_string(), "1.5");
}

BC_AUTO_TEST_SUITE_END()

// Default protocol_minimum (1.4).

BC_FIXTURE_TEST_SUITE(electrum_default_version_tests, electrum_default_version_setup_fixture)

BC_AUTO_TEST_CASE(electrum__server_version__default_minimum_no_version__v1_4)
{
    const auto response = get(R"({"id":1,"method":"server.version","params":["foobar"]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());
    BC_REQUIRE_EQUAL(response.at("result").as_array().at(1).as_string(), "1.4");
}

BC_AUTO_TEST_CASE(electrum__server_version__default_minimum_non_version_opener__v1_4_header)
{
    const auto response = get(R"({"id":1,"method":"blockchain.headers.subscribe","params":[]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    const auto& result = response.at("result").as_object();
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), 9);
    BC_REQUIRE_EQUAL(result.at("hex").as_string(), system::encode_base16(test::header9_data));
}

BC_AUTO_TEST_CASE(electrum__server_version__default_minimum_v1_0__invalid_argument)
{
    const auto response = get(R"({"id":1,"method":"server.version","params":["foobar","1.0"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_SUITE_END()

// Configured protocol_minimum (0.6), a non-version opener is served at 0.6.

BC_FIXTURE_TEST_SUITE(electrum_legacy_version_tests, electrum_legacy_version_setup_fixture)

static const std::string legacy_opener{ R"({"id":1,"method":"server.banner","params":[]})" "\n" };

BC_AUTO_TEST_CASE(electrum__server_banner__below_v1_0__invalid_argument)
{
    const auto first = get(legacy_opener + R"({"id":2,"method":"server.banner","params":[]})" "\n");
    BC_REQUIRE_EQUAL(first.at("id").as_int64(), 1);

    const auto response = receive();
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 2);
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__server_donation_address__below_v1_0__invalid_argument)
{
    const auto first = get(legacy_opener + R"({"id":2,"method":"server.donation_address","params":[]})" "\n");
    BC_REQUIRE_EQUAL(first.at("id").as_int64(), 1);

    const auto response = receive();
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 2);
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__server_features__below_v1_0__invalid_argument)
{
    const auto first = get(legacy_opener + R"({"id":2,"method":"server.features","params":[]})" "\n");
    BC_REQUIRE_EQUAL(first.at("id").as_int64(), 1);

    const auto response = receive();
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 2);
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__server_peers_subscribe__below_v1_0__invalid_argument)
{
    const auto first = get(legacy_opener + R"({"id":2,"method":"server.peers.subscribe","params":[]})" "\n");
    BC_REQUIRE_EQUAL(first.at("id").as_int64(), 1);

    const auto response = receive();
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 2);
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_estimate_fee__below_v1_0__invalid_argument)
{
    const auto first = get(legacy_opener + R"({"id":2,"method":"blockchain.estimatefee","params":[1]})" "\n");
    BC_REQUIRE_EQUAL(first.at("id").as_int64(), 1);

    const auto response = receive();
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 2);
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_CASE(electrum__blockchain_transaction_broadcast__below_v1_0__invalid_argument)
{
    const auto first = get(legacy_opener + R"({"id":2,"method":"blockchain.transaction.broadcast","params":["00"]})" "\n");
    BC_REQUIRE_EQUAL(first.at("id").as_int64(), 1);

    const auto response = receive();
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 2);
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), invalid_argument.value());
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(electrum_required_version_tests, electrum_required_version_setup_fixture)

BC_AUTO_TEST_CASE(electrum__handshake_timeout__required_no_version__dropped)
{
    REQUIRE_NO_THROW_TRUE(receive().at("dropped").as_bool());
}

BC_AUTO_TEST_CASE(electrum__server_version__required_non_version_opener__bad_request_dropped)
{
    const auto code = get_error(R"({"id":1,"method":"server.ping","params":[]})" "\n");
    BC_REQUIRE_EQUAL(code, invalid_argument.value());
    REQUIRE_NO_THROW_TRUE(receive().at("dropped").as_bool());
}

BC_AUTO_TEST_SUITE_END()
