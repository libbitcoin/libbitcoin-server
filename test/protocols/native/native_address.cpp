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

static const chain::transaction& coinbase1() NOEXCEPT
{
    return *test::block1.transactions_ptr()->front();
}

static std::string funded() NOEXCEPT
{
    const auto& output = *coinbase1().outputs_ptr()->front();
    return encode_hash(sha256_hash(output.script().to_data(false)));
}

static const chain::transaction& coinbase2() NOEXCEPT
{
    return *test::block2.transactions_ptr()->front();
}

static std::string funded2() NOEXCEPT
{
    const auto& output = *coinbase2().outputs_ptr()->front();
    return encode_hash(sha256_hash(output.script().to_data(false)));
}

static const std::string unfunded = encode_hash(null_hash);

static chain::outpoint outpoint1() NOEXCEPT
{
    const chain::point point{ coinbase1().hash(false), 0 };
    return chain::outpoint{ point, 5000000000 };
}

BC_FIXTURE_TEST_SUITE(native_tests, native_ten_block_setup_fixture)

// address
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__address__data__expected)
{
    BC_REQUIRE_EQUAL(get_data("/v1/address/" + funded() + "?format=data"), outpoint1().to_data());
}

BC_AUTO_TEST_CASE(native__address__text__expected)
{
    BC_REQUIRE_EQUAL(get_text("/v1/address/" + funded() + "?format=text"), encode_base16(outpoint1().to_data()));
}

BC_AUTO_TEST_CASE(native__address__json__expected)
{
    const auto response = get_json("/v1/address/" + funded() + "?format=json");
    BC_REQUIRE(response.is_array());
    BC_REQUIRE_EQUAL(response.as_array().size(), 1u);
    BC_REQUIRE_EQUAL(response.as_array().front().as_object().at("value").as_int64(), 5000000000);
    BC_REQUIRE_EQUAL(response.as_array().front(), value_from(outpoint1()));
}

BC_AUTO_TEST_CASE(native__address__no_turbo__expected)
{
    BC_REQUIRE_EQUAL(get_data("/v1/address/" + funded() + "?format=data&turbo=false"), outpoint1().to_data());
}

BC_AUTO_TEST_CASE(native__address__unfunded__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/v1/address/" + unfunded + "?format=data"), http::status::not_found);
}

BC_AUTO_TEST_CASE(native__address__encoded_unfunded__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/v1/address/1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa?format=data"), http::status::not_found);
}

BC_AUTO_TEST_CASE(native__address__invalid_address__bad_request)
{
    BC_REQUIRE_EQUAL(get_status("/v1/address/invalidhex?format=data"), http::status::bad_request);
}

// address/confirmed
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__address_confirmed__data__expected)
{
    BC_REQUIRE_EQUAL(get_data("/v1/address/" + funded() + "/confirmed?format=data"), outpoint1().to_data());
}

BC_AUTO_TEST_CASE(native__address_confirmed__json__expected)
{
    BC_REQUIRE_EQUAL(get_json("/v1/address/" + funded() + "/confirmed?format=json").as_array().front(), value_from(outpoint1()));
}

BC_AUTO_TEST_CASE(native__address_confirmed__unfunded__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/v1/address/" + unfunded + "/confirmed?format=data"), http::status::not_found);
}

// address/unconfirmed
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__address_unconfirmed__confirmed__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/v1/address/" + funded() + "/unconfirmed?format=data"), http::status::not_found);
}

// address/balance
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__address_balance__data__expected)
{
    BC_REQUIRE_EQUAL(get_data("/v1/address/" + funded() + "/balance?format=data"), base16_chunk("00f2052a01"));
}

BC_AUTO_TEST_CASE(native__address_balance__text__expected)
{
    BC_REQUIRE_EQUAL(get_text("/v1/address/" + funded() + "/balance?format=text"), "00f2052a01");
}

BC_AUTO_TEST_CASE(native__address_balance__json__expected)
{
    const auto response = get_json("/v1/address/" + funded() + "/balance?format=json");
    BC_REQUIRE(response.is_int64());
    BC_REQUIRE_EQUAL(response.as_int64(), 5000000000);
}

BC_AUTO_TEST_CASE(native__address_balance__unfunded__zero)
{
    const auto response = get_json("/v1/address/" + unfunded + "/balance?format=json");
    BC_REQUIRE(response.is_int64());
    BC_REQUIRE_EQUAL(response.as_int64(), 0);
}

BC_AUTO_TEST_CASE(native__address_balance__unfunded_data__zero_byte)
{
    BC_REQUIRE_EQUAL(get_data("/v1/address/" + unfunded + "/balance?format=data"), base16_chunk("00"));
}

BC_AUTO_TEST_CASE(native__address_balance__unfunded_text__zero_byte)
{
    BC_REQUIRE_EQUAL(get_text("/v1/address/" + unfunded + "/balance?format=text"), "00");
}

// address/subscribe
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__address_subscribe__data__outpoints)
{
    BC_REQUIRE_EQUAL(get_data("/v1/address/" + funded() + "/subscribe?format=data"), outpoint1().to_data());
}

BC_AUTO_TEST_CASE(native__ws_address_subscribe__stop__empty)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/address/" + funded() + "/subscribe?stop=true").empty());
}

BC_AUTO_TEST_CASE(native__ws_address_subscribe__notify_text__paying_tx)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE_EQUAL(ws_get_text("/v1/address/" + funded() + "/subscribe?format=text"), encode_base16(outpoint1().to_data()));
    notify(node::chases::transaction{ query_.to_tx(coinbase1().hash(false)).value });
    BC_REQUIRE_EQUAL(to_string(ws_receive()), encode_base16(coinbase1().hash(false)));
}

BC_AUTO_TEST_CASE(native__ws_address_subscribe__notify_data__paying_tx)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE_EQUAL(ws_get_data("/v1/address/" + funded() + "/subscribe?format=data"), outpoint1().to_data());
    notify(node::chases::transaction{ query_.to_tx(coinbase1().hash(false)).value });
    BC_REQUIRE_EQUAL(ws_receive(), to_chunk(coinbase1().hash(false)));
}

BC_AUTO_TEST_CASE(native__ws_address_subscribe__unrelated_tx__not_notified)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(!ws_get_text("/v1/address/" + funded() + "/subscribe?format=text").empty());
    notify(node::chases::transaction{ query_.to_tx(coinbase2().hash(false)).value });
    notify(node::chases::transaction{ query_.to_tx(coinbase1().hash(false)).value });
    BC_REQUIRE_EQUAL(to_string(ws_receive()), encode_base16(coinbase1().hash(false)));
}

BC_AUTO_TEST_CASE(native__ws_address_subscribe__block__paying_tx)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(!ws_get_text("/v1/address/" + funded() + "/subscribe?format=text").empty());
    notify(node::chases::block{ query_.to_header(test::block1.hash()).value });
    BC_REQUIRE_EQUAL(to_string(ws_receive()), encode_base16(coinbase1().hash(false)));
}

BC_AUTO_TEST_CASE(native__ws_address_subscribe__stopped_key__not_notified)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(!ws_get_text("/v1/address/" + funded() + "/subscribe?format=text").empty());
    BC_REQUIRE(!ws_get_text("/v1/address/" + funded2() + "/subscribe?format=text").empty());
    BC_REQUIRE(ws_get_text("/v1/address/" + funded() + "/subscribe?stop=true").empty());
    notify(node::chases::transaction{ query_.to_tx(coinbase1().hash(false)).value });
    notify(node::chases::transaction{ query_.to_tx(coinbase2().hash(false)).value });
    BC_REQUIRE_EQUAL(to_string(ws_receive()), encode_base16(coinbase2().hash(false)));
}

BC_AUTO_TEST_CASE(native__ws_address_subscribe__text_then_data__each_own_format)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(!ws_get_text("/v1/address/" + funded() + "/subscribe?format=text").empty());
    BC_REQUIRE(!ws_get_data("/v1/address/" + funded2() + "/subscribe?format=data").empty());
    notify(node::chases::transaction{ query_.to_tx(coinbase1().hash(false)).value });
    BC_REQUIRE_EQUAL(to_string(ws_receive()), encode_base16(coinbase1().hash(false)));
    notify(node::chases::transaction{ query_.to_tx(coinbase2().hash(false)).value });
    BC_REQUIRE_EQUAL(ws_receive(), to_chunk(coinbase2().hash(false)));
}

BC_AUTO_TEST_CASE(native__ws_address_subscribe__maximum_subscriptions__bad_request)
{
    config_.server.native.maximum_subscriptions = 1;
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(!ws_get_text("/v1/address/" + funded() + "/subscribe?format=text").empty());
    BC_REQUIRE(!ws_get_text("/v1/address/" + funded() + "/subscribe?format=text").empty());
    BC_REQUIRE(ws_get_text("/v1/address/" + funded2() + "/subscribe?format=text").starts_with("Bad Request"));
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_address_unconfirmed_tests, native_unconfirmed_coinbase_setup_fixture)

BC_AUTO_TEST_CASE(native__ws_address_subscribe__confirmed_receipt__added_outpoint)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/address/" + funded() + "/subscribe?format=json").empty());
    notify(node::chases::transaction{ query_.to_tx(coinbase1().hash(false)).value });
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::block1.hash()), true));
    notify(node::chases::block{ query_.to_header(test::block1.hash()).value });
    const auto notification = test::parse_json(to_string(ws_receive()));
    const auto& data = notification.at("data");
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "address");
    BC_REQUIRE_EQUAL(data.at("address").as_string(), funded());
    BC_REQUIRE_EQUAL(data.at("outpoints").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(data.at("outpoints").at(0), value_from(outpoint1()));
    BC_REQUIRE(data.at("removed").as_array().empty());
}

BC_AUTO_TEST_CASE(native__ws_address_subscribe__json_then_text__json_notified)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/address/" + funded() + "/subscribe?format=json").empty());
    BC_REQUIRE(ws_get_text("/v1/address/" + funded2() + "/subscribe?format=text").empty());
    notify(node::chases::transaction{ query_.to_tx(coinbase1().hash(false)).value });
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::block1.hash()), true));
    notify(node::chases::block{ query_.to_header(test::block1.hash()).value });
    const auto notification = test::parse_json(to_string(ws_receive()));
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "address");
    BC_REQUIRE_EQUAL(notification.at("data").at("address").as_string(), funded());
}

BC_AUTO_TEST_CASE(native__ws_address_subscribe__reorganized_receipt__removed_outpoint)
{
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::block1.hash()), true));
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE_EQUAL(ws_get_json("/v1/address/" + funded() + "/subscribe?format=json").as_array().front(), value_from(outpoint1()));
    BC_REQUIRE(query_.pop_confirmed());
    notify(node::chases::reorganized{ query_.to_header(test::block1.hash()).value });
    const auto notification = test::parse_json(to_string(ws_receive()));
    const auto& removed = notification.at("data").at("removed");
    BC_REQUIRE(notification.at("data").at("outpoints").as_array().empty());
    BC_REQUIRE_EQUAL(removed.as_array().size(), 1u);
    BC_REQUIRE_EQUAL(removed.at(0).at("point"), value_from(outpoint1().point()));
    BC_REQUIRE_EQUAL(removed.at(0).at("reason").as_string(), "unknown");
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_no_address_tests, native_no_address_setup_fixture)

BC_AUTO_TEST_CASE(native__address__disabled__not_implemented)
{
    BC_REQUIRE_EQUAL(get_status("/v1/address/" + funded() + "?format=data"), http::status::not_implemented);
}

BC_AUTO_TEST_CASE(native__address_confirmed__disabled__not_implemented)
{
    BC_REQUIRE_EQUAL(get_status("/v1/address/" + funded() + "/confirmed?format=data"), http::status::not_implemented);
}

BC_AUTO_TEST_CASE(native__address_balance__disabled__not_implemented)
{
    BC_REQUIRE_EQUAL(get_status("/v1/address/" + funded() + "/balance?format=data"), http::status::not_implemented);
}

BC_AUTO_TEST_CASE(native__address_subscribe__disabled__not_implemented)
{
    BC_REQUIRE_EQUAL(get_status("/v1/address/" + funded() + "/subscribe?format=data"), http::status::not_implemented);
}

BC_AUTO_TEST_CASE(native__configuration__no_address__disabled)
{
    const auto response = get_json("/v1/configuration?format=json");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE(!response.as_object().at("store").as_object().at("address").as_bool());
}

BC_AUTO_TEST_SUITE_END()

// address/unconfirmed (unconfirmed)
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(native_unconfirmed_tests, native_pooled_address_setup_fixture)

static const chain::transaction& pooled_parent() NOEXCEPT
{
    return *test::mock_block11.transactions_ptr()->front();
}

static const chain::transaction& pooled_child() NOEXCEPT
{
    return *test::mock_block12.transactions_ptr()->front();
}

static std::string unconfirmed() NOEXCEPT
{
    const auto& output = *pooled_child().outputs_ptr()->front();
    return encode_hash(sha256_hash(output.script().to_data(false)));
}

static std::string spent() NOEXCEPT
{
    const auto& output = *test::block3.transactions_ptr()->front()->outputs_ptr()->front();
    return encode_hash(sha256_hash(output.script().to_data(false)));
}

BC_AUTO_TEST_CASE(native__ws_address_subscribe__spending_tx__notified)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(!ws_get_text("/v1/address/" + spent() + "/subscribe?format=text").empty());
    notify(node::chases::transaction{ query_.to_tx(pooled_parent().hash(false)).value });
    BC_REQUIRE_EQUAL(to_string(ws_receive()), encode_base16(pooled_parent().hash(false)));
}

BC_AUTO_TEST_CASE(native__address_unconfirmed__json__unconfirmed_outputs)
{
    const auto response = get_json("/v1/address/" + unconfirmed() + "/unconfirmed?format=json");
    BC_REQUIRE(response.is_array());

    const auto& outputs = response.as_array();
    BC_REQUIRE(contains(outputs, value_from(chain::outpoint{ chain::point{ pooled_parent().hash(false), 0 }, 0x10 })));
    BC_REQUIRE(contains(outputs, value_from(chain::outpoint{ chain::point{ pooled_child().hash(false), 0 }, 0x10 })));
}

BC_AUTO_TEST_SUITE_END()
