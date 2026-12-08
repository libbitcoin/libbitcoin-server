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

using namespace system;
namespace http = network::http;
namespace ws = network::ws;

static const chain::transaction& tx1() NOEXCEPT
{
    return *test::block1a.transactions_ptr()->front();
}

static const chain::output_cptrs& tx1_outputs() NOEXCEPT
{
    return *tx1().outputs_ptr();
}

static std::string tx1_hash() NOEXCEPT
{
    return encode_hash(tx1().hash(false));
}

static const chain::transaction& tx2() NOEXCEPT
{
    return *test::block2a.transactions_ptr()->front();
}

static std::string tx2_hash() NOEXCEPT
{
    return encode_hash(tx2().hash(false));
}

static std::string coinbase_hash(const chain::block& block) NOEXCEPT
{
    return encode_hash(block.transactions_ptr()->front()->hash(false));
}

// A spender as the output resource presents it.
static json::value spender(const chain::transaction& tx, uint32_t index,
    const json::value& height) NOEXCEPT
{
    return json::object
    {
        { "hash", encode_hash(tx.hash(false)) },
        { "index", index },
        { "height", height }
    };
}

BC_FIXTURE_TEST_SUITE(native_tests, native_ten_block_setup_fixture)

BC_AUTO_TEST_CASE(native__outputs__unknown__not_found)
{
    const auto hash = encode_hash(null_hash);
    BC_REQUIRE_EQUAL(get_status("/v1/output/" + hash + "?format=data"), http::status::not_found);
}

// output/subscribe
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__ws_output_subscribe__unspent__height_no_spenders)
{
    BC_REQUIRE(!ws_upgrade());
    const auto response = ws_get_json("/v1/output/" + coinbase_hash(test::block9) + "/0/subscribe?format=json");
    BC_REQUIRE_EQUAL(response.at("hash").as_string(), coinbase_hash(test::block9));
    BC_REQUIRE_EQUAL(response.at("index").to_number<uint32_t>(), 0u);
    BC_REQUIRE_EQUAL(response.at("height").to_number<size_t>(), 9u);
    BC_REQUIRE(response.at("spenders").as_array().empty());
}

BC_AUTO_TEST_CASE(native__ws_output_subscribe__unknown__not_found)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/output/" + encode_hash(null_hash) + "/0/subscribe?format=json").starts_with("Not Found"));
}

BC_AUTO_TEST_CASE(native__ws_output_subscribe__index_above_count__not_found)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/output/" + coinbase_hash(test::block9) + "/1/subscribe?format=json").starts_with("Not Found"));
}

BC_AUTO_TEST_CASE(native__ws_output_subscribe__maximum_subscriptions__bad_request)
{
    config_.server.native.maximum_subscriptions = 1;
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(!ws_get_text("/v1/output/" + coinbase_hash(test::block9) + "/0/subscribe?format=json").empty());
    BC_REQUIRE(ws_get_text("/v1/output/" + coinbase_hash(test::block8) + "/0/subscribe?format=json").starts_with("Bad Request"));
}

BC_AUTO_TEST_CASE(native__ws_output_subscribe__reorganized__removed)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE_EQUAL(ws_get_json("/v1/output/" + coinbase_hash(test::block9) + "/0/subscribe?format=json").at("height").to_number<size_t>(), 9u);
    BC_REQUIRE(query_.pop_confirmed());
    notify(node::chases::reorganized{ query_.to_header(test::block9.hash()).value });
    const auto notification = test::parse_json(to_string(ws_receive()));
    const auto& data = notification.at("data");
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "output");
    BC_REQUIRE_EQUAL(data.at("hash").as_string(), coinbase_hash(test::block9));
    BC_REQUIRE_EQUAL(data.at("index").to_number<uint32_t>(), 0u);
    BC_REQUIRE_EQUAL(data.at("removed").as_string(), "unknown");
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_rival_tests, native_rival_address_setup_fixture)

BC_AUTO_TEST_CASE(native__ws_output_subscribe__pooled_rivals__both_spenders)
{
    BC_REQUIRE(!ws_upgrade());
    const auto response = ws_get_json("/v1/output/" + coinbase_hash(test::block5) + "/0/subscribe?format=json");
    const auto& spenders = response.at("spenders").as_array();
    BC_REQUIRE_EQUAL(response.at("height").to_number<size_t>(), 5u);
    BC_REQUIRE_EQUAL(spenders.size(), 2u);
    BC_REQUIRE(contains(spenders, spender(test::rival_low, 0, nullptr)));
    BC_REQUIRE(contains(spenders, spender(test::rival_high, 0, nullptr)));
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_single_rival_tests, native_single_rival_setup_fixture)

BC_AUTO_TEST_CASE(native__ws_output_subscribe__unpooled_spender__not_presented)
{
    BC_REQUIRE(!ws_upgrade());
    const auto response = ws_get_json("/v1/output/" + coinbase_hash(test::block5) + "/0/subscribe?format=json");
    BC_REQUIRE_EQUAL(response.at("spenders").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(response.at("spenders").at(0), spender(test::rival_low, 0, nullptr));
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_witness_tests, native_witness_setup_fixture)

// outputs
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__outputs__data__expected)
{
    BC_REQUIRE_EQUAL(get_data("/v1/output/" + tx1_hash() + "?format=data"), base16_chunk("18000000000000000179" "2a00000000000000017a"));
}

BC_AUTO_TEST_CASE(native__outputs__text__expected)
{
    BC_REQUIRE_EQUAL(get_text("/v1/output/" + tx1_hash() + "?format=text"), "18000000000000000179" "2a00000000000000017a");
}

BC_AUTO_TEST_CASE(native__outputs__json__expected)
{
    const auto response = get_json("/v1/output/" + tx1_hash() + "?format=json");
    BC_REQUIRE(response.is_array());
    BC_REQUIRE_EQUAL(response.as_array().size(), 2u);
    BC_REQUIRE_EQUAL(response.as_array().at(0).as_object().at("value").as_int64(), 0x18);
    BC_REQUIRE_EQUAL(response.as_array().at(1).as_object().at("value").as_int64(), 0x2a);
    BC_REQUIRE_EQUAL(response.as_array().at(1), value_from(*tx1_outputs().at(1)));
}

// output
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__output__data__expected)
{
    BC_REQUIRE_EQUAL(get_data("/v1/output/" + tx1_hash() + "/0?format=data"), base16_chunk("18000000000000000179"));
}

BC_AUTO_TEST_CASE(native__output__text__expected)
{
    BC_REQUIRE_EQUAL(get_text("/v1/output/" + tx1_hash() + "/1?format=text"), "2a00000000000000017a");
}

BC_AUTO_TEST_CASE(native__output__json__expected)
{
    const auto response = get_json("/v1/output/" + tx1_hash() + "/0?format=json");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE_EQUAL(response.as_object().at("value").as_int64(), 0x18);
    BC_REQUIRE_EQUAL(response, value_from(*tx1_outputs().at(0)));
}

BC_AUTO_TEST_CASE(native__output__index_above_count__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/v1/output/" + tx1_hash() + "/2?format=data"), http::status::not_found);
}

// output/script
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__output_script__data__expected)
{
    BC_REQUIRE_EQUAL(get_data("/v1/output/" + tx1_hash() + "/0/script?format=data"), base16_chunk("79"));
}

BC_AUTO_TEST_CASE(native__output_script__text__expected)
{
    BC_REQUIRE_EQUAL(get_text("/v1/output/" + tx1_hash() + "/1/script?format=text"), "7a");
}

BC_AUTO_TEST_CASE(native__output_script__json__expected)
{
    const auto& script = tx1_outputs().at(1)->script();
    BC_REQUIRE_EQUAL(get_json("/v1/output/" + tx1_hash() + "/1/script?format=json"), value_from(script));
}

BC_AUTO_TEST_CASE(native__output_script__index_above_count__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/v1/output/" + tx1_hash() + "/2/script?format=data"), http::status::not_found);
}

// output/spender
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__output_spender__data__expected)
{
    const auto expected = splice(tx2().hash(false), base16_chunk("01000000"));
    BC_REQUIRE_EQUAL(get_data("/v1/output/" + tx1_hash() + "/1/spender?format=data"), expected);
}

BC_AUTO_TEST_CASE(native__output_spender__text__expected)
{
    const auto expected = encode_base16(tx2().hash(false)) + "00000000";
    BC_REQUIRE_EQUAL(get_text("/v1/output/" + tx1_hash() + "/0/spender?format=text"), expected);
}

BC_AUTO_TEST_CASE(native__output_spender__json__expected)
{
    const auto response = get_json("/v1/output/" + tx1_hash() + "/0/spender?format=json");
    BC_REQUIRE_EQUAL(response, value_from(chain::point{ tx2().hash(false), 0 }));
}

BC_AUTO_TEST_CASE(native__output_spender__unspent__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/v1/output/" + tx2_hash() + "/0/spender?format=data"), http::status::not_found);
}

// output/spenders
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__output_spenders__data__expected)
{
    const auto expected = splice(tx2().hash(false), base16_chunk("00000000"));
    BC_REQUIRE_EQUAL(get_data("/v1/output/" + tx1_hash() + "/0/spenders?format=data"), expected);
}

BC_AUTO_TEST_CASE(native__output_spenders__text__expected)
{
    const auto expected = encode_base16(tx2().hash(false)) + "01000000";
    BC_REQUIRE_EQUAL(get_text("/v1/output/" + tx1_hash() + "/1/spenders?format=text"), expected);
}

BC_AUTO_TEST_CASE(native__output_spenders__json__expected)
{
    const auto response = get_json("/v1/output/" + tx1_hash() + "/1/spenders?format=json");
    BC_REQUIRE(response.is_array());
    BC_REQUIRE_EQUAL(response.as_array().size(), 1u);
}

BC_AUTO_TEST_CASE(native__output_spenders__unspent__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/v1/output/" + tx2_hash() + "/0/spenders?format=data"), http::status::not_found);
}

// output/subscribe
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__output_subscribe__data__not_acceptable)
{
    BC_REQUIRE_EQUAL(get_status("/v1/output/" + tx1_hash() + "/0/subscribe?format=data"), http::status::not_acceptable);
}

BC_AUTO_TEST_CASE(native__ws_output_subscribe__confirmed_spender__heights)
{
    BC_REQUIRE(!ws_upgrade());
    const auto response = ws_get_json("/v1/output/" + tx1_hash() + "/0/subscribe?format=json");
    BC_REQUIRE_EQUAL(response.at("height").to_number<size_t>(), 1u);
    BC_REQUIRE_EQUAL(response.at("spenders").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(response.at("spenders").at(0), spender(tx2(), 0, 2u));
}

BC_AUTO_TEST_CASE(native__ws_output_subscribe__stop__empty)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/output/" + tx1_hash() + "/0/subscribe?stop=true").empty());
}

BC_AUTO_TEST_SUITE_END()
