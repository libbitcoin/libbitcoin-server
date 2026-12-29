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

static const std::string coinbase1_hash = "0e3e2357e806b6cdb1f70b54c3a3a17b6714ee1f0e68bebb44a74b1efd512098";
static const chain::transaction& coinbase1() NOEXCEPT
{
    return *test::block1.transactions_ptr()->front();
}

static std::string spend10_hash() NOEXCEPT
{
    return encode_hash(test::pruned_block10.transactions_ptr()->back()->hash(false));
}

BC_FIXTURE_TEST_SUITE(native_tests, native_ten_block_setup_fixture)

// tx
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__tx__data__expected)
{
    BC_REQUIRE_EQUAL(get_data("/v1/tx/" + coinbase1_hash + "?format=data"), coinbase1().to_data(true));
}

BC_AUTO_TEST_CASE(native__tx__text__expected)
{
    BC_REQUIRE_EQUAL(get_text("/v1/tx/" + coinbase1_hash + "?format=text"), encode_base16(coinbase1().to_data(true)));
}

BC_AUTO_TEST_CASE(native__tx__json__expected)
{
    const auto response = get_json("/v1/tx/" + coinbase1_hash + "?format=json");
    BC_REQUIRE(response.is_object());

    const auto& object = response.as_object();
    BC_REQUIRE_EQUAL(object.at("hash").as_string(), coinbase1_hash);
    BC_REQUIRE_EQUAL(object.at("version").as_int64(), 1);
    BC_REQUIRE_EQUAL(object.at("inputs").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(object.at("outputs").as_array().size(), 1u);
}

BC_AUTO_TEST_CASE(native__tx__unknown__not_found)
{
    const auto hash = encode_hash(null_hash);
    BC_REQUIRE_EQUAL(get_status("/v1/tx/" + hash + "?format=data"), http::status::not_found);
}

BC_AUTO_TEST_CASE(native__tx__invalid_hash__bad_request)
{
    BC_REQUIRE_EQUAL(get_status("/v1/tx/42?format=data"), http::status::bad_request);
}

BC_AUTO_TEST_CASE(native__ws_tx__invalid_hash__target_named)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/tx/42").starts_with("Bad Request [target=/v1/tx/42\n"));
}

// tx/header
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__tx_header__data__expected)
{
    BC_REQUIRE_EQUAL(get_data("/v1/tx/" + coinbase1_hash + "/header?format=data"), to_chunk(test::header1_data));
}

BC_AUTO_TEST_CASE(native__tx_header__text__expected)
{
    BC_REQUIRE_EQUAL(get_text("/v1/tx/" + coinbase1_hash + "/header?format=text"), encode_base16(test::header1_data));
}

BC_AUTO_TEST_CASE(native__tx_header__json__expected)
{
    const auto response = get_json("/v1/tx/" + coinbase1_hash + "/header?format=json");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE_EQUAL(response.as_object().at("hash").as_string(), encode_hash(test::block1_hash));
    BC_REQUIRE_EQUAL(response.as_object().at("height").as_int64(), 1);
}

BC_AUTO_TEST_CASE(native__tx_header__unknown__not_found)
{
    const auto hash = encode_hash(null_hash);
    BC_REQUIRE_EQUAL(get_status("/v1/tx/" + hash + "/header?format=data"), http::status::not_found);
}

// tx/details
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__tx_details__coinbase__expected)
{
    const auto response = get_json("/v1/tx/" + coinbase1_hash + "/details?format=json");
    BC_REQUIRE(response.is_object());

    const auto& object = response.as_object();
    BC_REQUIRE(!object.at("segregated").as_bool());
    BC_REQUIRE(object.at("coinbase").as_bool());
    BC_REQUIRE_EQUAL(object.at("nominal").as_int64(), 134);
    BC_REQUIRE_EQUAL(object.at("maximal").as_int64(), 134);
    BC_REQUIRE_EQUAL(object.at("weight").as_int64(), 536);
    BC_REQUIRE_EQUAL(object.at("virtual").as_int64(), 134);
    BC_REQUIRE_EQUAL(object.at("value").as_int64(), 0);
    BC_REQUIRE_EQUAL(object.at("spend").as_int64(), 5000000000);
    BC_REQUIRE_EQUAL(object.at("fee").as_int64(), 0);

    BC_REQUIRE(!object.contains("confirmable"));

    const auto& confirmed = object.at("confirmed").as_object();
    BC_REQUIRE_EQUAL(confirmed.at("height").as_int64(), 1);
    BC_REQUIRE_EQUAL(confirmed.at("position").as_int64(), 0);
}

BC_AUTO_TEST_CASE(native__tx_details__coinbase__no_time)
{
    const auto response = get_json("/v1/tx/" + coinbase1_hash + "/details?format=json");
    BC_REQUIRE(!response.as_object().contains("time"));
}

BC_AUTO_TEST_CASE(native__tx_details__text__not_acceptable)
{
    BC_REQUIRE_EQUAL(get_status("/v1/tx/" + coinbase1_hash + "/details?format=text"), http::status::not_acceptable);
}

BC_AUTO_TEST_CASE(native__tx_details__unknown__not_found)
{
    const auto hash = encode_hash(null_hash);
    BC_REQUIRE_EQUAL(get_status("/v1/tx/" + hash + "/details?format=json"), http::status::not_found);
}

// tx (post)
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__tx_broadcast__get__method_not_allowed)
{
    const auto response = get_response("/v1/tx?format=json", http::field::user_agent, "libbitcoin");
    BC_REQUIRE(response.result() == http::status::method_not_allowed);
    BC_REQUIRE_EQUAL(response[http::field::allow], "POST");
}

BC_AUTO_TEST_CASE(native__tx_test__get__method_not_allowed)
{
    BC_REQUIRE_EQUAL(get_status("/v1/tx/test?format=json"), http::status::method_not_allowed);
}

BC_AUTO_TEST_CASE(native__tx__post__method_not_allowed)
{
    const auto response = post_response("/v1/tx/" + coinbase1_hash + "?format=json", "00");
    BC_REQUIRE(response.result() == http::status::method_not_allowed);
    BC_REQUIRE_EQUAL(response[http::field::allow], "GET");
}

BC_AUTO_TEST_CASE(native__tx_broadcast__invalid_encoding__bad_request)
{
    BC_REQUIRE(post_response("/v1/tx?format=json", "xxxx").result() == http::status::bad_request);
}

BC_AUTO_TEST_CASE(native__tx_broadcast__truncated__bad_request)
{
    BC_REQUIRE(post_response("/v1/tx?format=json", "0100000001").result() == http::status::bad_request);
}

BC_AUTO_TEST_CASE(native__tx_broadcast__truncated_data__bad_request)
{
    BC_REQUIRE(post_response("/v1/tx?format=json", to_string(base16_chunk("0100000001")), "application/octet-stream").result() == http::status::bad_request);
}

BC_AUTO_TEST_CASE(native__tx_broadcast__no_media__not_acceptable)
{
    BC_REQUIRE(post_response("/v1/tx", encode_base16(coinbase1().to_data(true))).result() == http::status::not_acceptable);
}

BC_AUTO_TEST_CASE(native__tx_broadcast__html__not_acceptable)
{
    BC_REQUIRE(post_response("/v1/tx?format=html", encode_base16(coinbase1().to_data(true))).result() == http::status::not_acceptable);
}

BC_AUTO_TEST_CASE(native__tx_broadcast__missing_version__bad_request)
{
    BC_REQUIRE(post_response("/tx?format=json", encode_base16(coinbase1().to_data(true))).result() == http::status::bad_request);
}

// The tx chaser refuses submission while the pool is closed.
BC_AUTO_TEST_CASE(native__tx_broadcast__closed_pool__pooling_disabled)
{
    const code pooling_disabled{ node::error::pooling_disabled };
    const auto response = post_response("/v1/tx?format=json", encode_base16(coinbase1().to_data(true)));
    BC_REQUIRE(response.result() == http::status::bad_request);
    BC_REQUIRE_EQUAL(response.body(), pooling_disabled.message());
}

// tx/subscribe
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__ws_tx_subscribe__notify_text__expected)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/tx/subscribe?format=text").empty());

    const auto link = query_.to_tx(coinbase1().hash(false));
    notify(node::chases::transaction{ link.value });

    BC_REQUIRE_EQUAL(to_string(ws_receive()), encode_base16(coinbase1().hash(false)));
}

BC_AUTO_TEST_CASE(native__ws_tx_subscribe__notify_data__expected)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/tx/subscribe?format=data").empty());

    const auto link = query_.to_tx(coinbase1().hash(false));
    notify(node::chases::transaction{ link.value });

    BC_REQUIRE_EQUAL(ws_receive(), to_chunk(coinbase1().hash(false)));
}

BC_AUTO_TEST_CASE(native__ws_tx_subscribe__notify_json__expected)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/tx/subscribe?format=json").empty());

    const auto link = query_.to_tx(coinbase1().hash(false));
    notify(node::chases::transaction{ link.value });

    const auto notification = test::parse_json(to_string(ws_receive()));
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "tx");
    BC_REQUIRE_EQUAL(notification.at("data").as_string(), coinbase1_hash);
}

BC_AUTO_TEST_CASE(native__ws_tx_subscribe__stop__empty)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/tx/subscribe?stop=true").empty());
}

// template/subscribe
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__ws_template_subscribe__notify_text__expected)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/template/subscribe?format=text").empty());
    notify(node::chases::template_{ 0x00010203 });
    BC_REQUIRE_EQUAL(to_string(ws_receive()), "03020100");
}

BC_AUTO_TEST_CASE(native__ws_template_subscribe__notify_data__expected)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/template/subscribe?format=data").empty());
    notify(node::chases::template_{ 0x00010203 });
    BC_REQUIRE_EQUAL(ws_receive(), data_chunk({ 0x03, 0x02, 0x01, 0x00 }));
}

BC_AUTO_TEST_CASE(native__ws_template_subscribe__notify_json__expected)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/template/subscribe?format=json").empty());
    notify(node::chases::template_{ 11 });
    const auto notification = test::parse_json(to_string(ws_receive()));
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "template");
    BC_REQUIRE_EQUAL(notification.at("data").as_int64(), 11);
}

BC_AUTO_TEST_CASE(native__ws_template_subscribe__stop__empty)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/template/subscribe?stop=true").empty());
}

// txs
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__txs__json__not_implemented)
{
    BC_REQUIRE_EQUAL(get_status("/v1/txs?format=json"), status::not_implemented);
}

BC_AUTO_TEST_CASE(native__txs_details__json__not_implemented)
{
    BC_REQUIRE_EQUAL(get_status("/v1/txs/details?format=json"), status::not_implemented);
}

BC_AUTO_TEST_CASE(native__txs_confirmed__json__not_implemented)
{
    BC_REQUIRE_EQUAL(get_status("/v1/txs/confirmed?format=json"), status::not_implemented);
}

BC_AUTO_TEST_CASE(native__txs_confirmed_details__json__not_implemented)
{
    BC_REQUIRE_EQUAL(get_status("/v1/txs/confirmed/details?format=json"), status::not_implemented);
}

BC_AUTO_TEST_CASE(native__txs_unconfirmed__relay_disabled__not_implemented)
{
    BC_REQUIRE_EQUAL(get_status("/v1/txs/unconfirmed?format=json"), status::not_implemented);
}

BC_AUTO_TEST_CASE(native__txs_unconfirmed_details__relay_disabled__not_implemented)
{
    BC_REQUIRE_EQUAL(get_status("/v1/txs/unconfirmed/details?format=text"), status::not_implemented);
}

// fees
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__fees__relay_disabled__not_implemented)
{
    BC_REQUIRE_EQUAL(get_status("/v1/fees?format=json"), status::not_implemented);
}

BC_AUTO_TEST_CASE(native__fees__text__not_acceptable)
{
    BC_REQUIRE_EQUAL(get_status("/v1/fees?format=text"), http::status::not_acceptable);
}

BC_AUTO_TEST_CASE(native__fees__data__not_acceptable)
{
    BC_REQUIRE_EQUAL(get_status("/v1/fees?format=data"), http::status::not_acceptable);
}

// template
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__template__relay_disabled__not_implemented)
{
    BC_REQUIRE_EQUAL(get_status("/v1/template/10?format=json"), status::not_implemented);
}

BC_AUTO_TEST_CASE(native__template__text__not_acceptable)
{
    BC_REQUIRE_EQUAL(get_status("/v1/template/10?format=text"), http::status::not_acceptable);
}

BC_AUTO_TEST_CASE(native__template__below_next__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/v1/template/9?format=json"), status::not_found);
}

BC_AUTO_TEST_CASE(native__template__above_next_relay_disabled__not_implemented)
{
    BC_REQUIRE_EQUAL(get_status("/v1/template/11?format=json"), status::not_implemented);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_closed_tests, native_closed_setup_fixture)

BC_AUTO_TEST_CASE(native__fees__closed_pool__service_unavailable)
{
    BC_REQUIRE_EQUAL(get_status("/v1/fees?format=json"), status::service_unavailable);
}

BC_AUTO_TEST_CASE(native__ws_fees__closed_pool__service_unavailable)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/fees").starts_with("Service Unavailable"));
}

BC_AUTO_TEST_CASE(native__template__closed_pool__service_unavailable)
{
    BC_REQUIRE_EQUAL(get_status("/v1/template/10?format=json"), status::service_unavailable);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_pooling_tests, native_pooling_setup_fixture)

BC_AUTO_TEST_CASE(native__fees__empty_pool__zeros)
{
    const auto response = get_json("/v1/fees?format=json");
    BC_REQUIRE(response.is_object());

    const auto& object = response.as_object();
    BC_REQUIRE_EQUAL(object.size(), 6u);
    BC_REQUIRE(object.contains("projection"));
    BC_REQUIRE_EQUAL(object.at("count").as_int64(), 0);
    BC_REQUIRE_EQUAL(object.at("virtual").as_int64(), 0);
    BC_REQUIRE_EQUAL(object.at("fee").as_int64(), 0);
    BC_REQUIRE(object.at("histogram").as_array().empty());

    const auto& estimates = object.at("estimates").as_object();
    BC_REQUIRE_EQUAL(estimates.size(), 4u);
    BC_REQUIRE_EQUAL(estimates.at("economical").as_object().size(), 5u);
    BC_REQUIRE_EQUAL(estimates.at("conservative").as_object().size(), 5u);
    BC_REQUIRE_EQUAL(estimates.at("geometric").as_object().size(), 5u);
    BC_REQUIRE_EQUAL(estimates.at("basic").as_object().size(), 5u);
    BC_REQUIRE(estimates.at("economical").as_object().contains("1"));
    BC_REQUIRE(estimates.at("economical").as_object().contains("144"));
}

BC_AUTO_TEST_CASE(native__ws_fees__empty_pool__json)
{
    BC_REQUIRE(!ws_upgrade());

    const auto response = ws_get_json("/v1/fees");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE_EQUAL(response.as_object().at("count").as_int64(), 0);
}

BC_AUTO_TEST_CASE(native__txs_unconfirmed__empty_pool__empty)
{
    const auto response = get_json("/v1/txs/unconfirmed?format=json");
    BC_REQUIRE(response.is_array());
    BC_REQUIRE(response.as_array().empty());
}

BC_AUTO_TEST_CASE(native__txs_unconfirmed_details__empty_pool__empty)
{
    const auto response = get_json("/v1/txs/unconfirmed/details?format=json");
    BC_REQUIRE(response.is_array());
    BC_REQUIRE(response.as_array().empty());
}

BC_AUTO_TEST_CASE(native__template__empty_pool__summary)
{
    const auto response = get_json("/v1/template/10?format=json");
    BC_REQUIRE(response.is_object());

    const auto& object = response.as_object();
    BC_REQUIRE_EQUAL(object.at("height").as_int64(), 10);
    BC_REQUIRE_EQUAL(object.at("count").as_int64(), 0);
    BC_REQUIRE_EQUAL(object.at("virtual").as_int64(), 0);
    BC_REQUIRE_EQUAL(object.at("weight").as_int64(), 0);
    BC_REQUIRE_EQUAL(object.at("fees").as_int64(), 0);
    BC_REQUIRE_EQUAL(object.at("clusters").as_int64(), 0);
}

BC_AUTO_TEST_CASE(native__template_txs__empty_pool__coinbase)
{
    const auto response = get_json("/v1/template/10/txs?format=json");
    BC_REQUIRE(response.is_array());
    BC_REQUIRE_EQUAL(response.as_array().size(), 1u);
    BC_REQUIRE_EQUAL(response.as_array().front().as_string(), encode_hash(null_hash));
}

BC_AUTO_TEST_CASE(native__template_txs_details__empty_pool__coinbase_reservation)
{
    const auto response = get_json("/v1/template/10/txs/details?format=json");
    BC_REQUIRE(response.is_array());
    BC_REQUIRE_EQUAL(response.as_array().size(), 1u);

    const auto& object = response.as_array().front().as_object();
    BC_REQUIRE(object.at("segregated").as_bool());
    BC_REQUIRE_EQUAL(object.at("nominal").as_int64(), 444);
    BC_REQUIRE_EQUAL(object.at("maximal").as_int64(), 527);
    BC_REQUIRE_EQUAL(object.at("weight").as_int64(), 1859);
    BC_REQUIRE_EQUAL(object.at("virtual").as_int64(), 465);
    BC_REQUIRE_EQUAL(object.at("value").as_int64(), 5000000000);
    BC_REQUIRE_EQUAL(object.at("spend").as_int64(), 5000000000);
    BC_REQUIRE_EQUAL(object.at("fee").as_int64(), 0);
    BC_REQUIRE_EQUAL(object.at("cluster").as_int64(), 0);
}

BC_AUTO_TEST_CASE(native__template_txs_details__empty_pool_text__coinbase_reservation)
{
    BC_REQUIRE_EQUAL(get_text("/v1/template/10/txs/details?format=text"), encode_base16(to_detail(444, 527, 5000000000, 5000000000, 0, 0)));
}

BC_AUTO_TEST_CASE(native__template_txs_details__empty_pool_data__coinbase_reservation)
{
    BC_REQUIRE_EQUAL(get_data("/v1/template/10/txs/details?format=data"), to_detail(444, 527, 5000000000, 5000000000, 0, 0));
}

BC_AUTO_TEST_CASE(native__template_txs__empty_pool_above_next__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/v1/template/11/txs?format=data"), status::not_found);
}

BC_AUTO_TEST_CASE(native__template_txs__below_next__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/v1/template/9/txs?format=data"), status::not_found);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_broadcast_tests, native_broadcast_setup_fixture)

BC_AUTO_TEST_CASE(native__template_txs_details__pooled__expected)
{
    BC_REQUIRE(!submit(test::tx1c));

    const auto response = get_json("/v1/template/2/txs/details?format=json");
    BC_REQUIRE(response.is_array());
    BC_REQUIRE_EQUAL(response.as_array().size(), 2u);

    const auto& object = response.as_array().at(1).as_object();
    BC_REQUIRE(!object.at("segregated").as_bool());
    BC_REQUIRE_EQUAL(object.at("virtual").as_int64(), to_signed(test::tx1c.virtual_size()));
    BC_REQUIRE_EQUAL(object.at("value").as_int64(), 100);
    BC_REQUIRE_EQUAL(object.at("spend").as_int64(), 90);
    BC_REQUIRE_EQUAL(object.at("fee").as_int64(), 10);
    BC_REQUIRE_EQUAL(object.at("cluster").as_int64(), 1);
}

BC_AUTO_TEST_CASE(native__template_txs_details__pooled_child__clustered)
{
    BC_REQUIRE(!submit(test::tx1c));
    BC_REQUIRE(!submit(test::tx1c_child));

    const auto response = get_json("/v1/template/2/txs/details?format=json");
    BC_REQUIRE(response.is_array());

    const auto& txs = response.as_array();
    BC_REQUIRE_EQUAL(txs.size(), 3u);
    BC_REQUIRE_EQUAL(txs.at(1).as_object().at("fee").as_int64(), 10);
    BC_REQUIRE_EQUAL(txs.at(2).as_object().at("fee").as_int64(), 10);
    BC_REQUIRE_EQUAL(txs.at(1).as_object().at("cluster").as_int64(), 1);
    BC_REQUIRE_EQUAL(txs.at(2).as_object().at("cluster").as_int64(), 1);
}

BC_AUTO_TEST_CASE(native__template__pooled_child__summary)
{
    BC_REQUIRE(!submit(test::tx1c));
    BC_REQUIRE(!submit(test::tx1c_child));

    const auto response = get_json("/v1/template/2?format=json");
    BC_REQUIRE(response.is_object());

    const auto& object = response.as_object();
    BC_REQUIRE_EQUAL(object.at("height").as_int64(), 2);
    BC_REQUIRE_EQUAL(object.at("count").as_int64(), 2);
    BC_REQUIRE_EQUAL(object.at("virtual").as_int64(), to_signed(test::tx1c.virtual_size() + test::tx1c_child.virtual_size()));
    BC_REQUIRE_EQUAL(object.at("fees").as_int64(), 20);
    BC_REQUIRE_EQUAL(object.at("clusters").as_int64(), 1);
}

BC_AUTO_TEST_CASE(native__template__pooled_one_block__above_next_not_found)
{
    BC_REQUIRE(!submit(test::tx1c));
    BC_REQUIRE_EQUAL(get_status("/v1/template/3?format=json"), status::not_found);
}

BC_AUTO_TEST_CASE(native__template_txs__pooled_child__json_hashes)
{
    BC_REQUIRE(!submit(test::tx1c));
    BC_REQUIRE(!submit(test::tx1c_child));

    const auto response = get_json("/v1/template/2/txs?format=json");
    BC_REQUIRE(response.is_array());
    BC_REQUIRE_EQUAL(response.as_array().size(), 3u);
    BC_REQUIRE_EQUAL(response.as_array().at(0).as_string(), encode_hash(null_hash));
    BC_REQUIRE_EQUAL(response.as_array().at(1).as_string(), encode_hash(test::tx1c.hash(false)));
    BC_REQUIRE_EQUAL(response.as_array().at(2).as_string(), encode_hash(test::tx1c_child.hash(false)));
}

BC_AUTO_TEST_CASE(native__txs_unconfirmed__pooled_child__json_hashes)
{
    BC_REQUIRE(!submit(test::tx1c));
    BC_REQUIRE(!submit(test::tx1c_child));

    const auto response = get_json("/v1/txs/unconfirmed?format=json");
    BC_REQUIRE(response.is_array());
    BC_REQUIRE_EQUAL(response.as_array().size(), 2u);
    BC_REQUIRE_EQUAL(response.as_array().at(0).as_string(), encode_hash(test::tx1c.hash(false)));
    BC_REQUIRE_EQUAL(response.as_array().at(1).as_string(), encode_hash(test::tx1c_child.hash(false)));
}

BC_AUTO_TEST_CASE(native__txs_unconfirmed__pooled__data_hashes)
{
    BC_REQUIRE(!submit(test::tx1c));
    BC_REQUIRE_EQUAL(get_data("/v1/txs/unconfirmed?format=data"), to_chunk(test::tx1c.hash(false)));
}

BC_AUTO_TEST_CASE(native__txs_unconfirmed_details__pooled_data__expected)
{
    BC_REQUIRE(!submit(test::tx1c));
    const auto nominal = possible_narrow_cast<uint32_t>(test::tx1c.serialized_size(false));
    const auto maximal = possible_narrow_cast<uint32_t>(test::tx1c.serialized_size(true));
    const auto details = get_data("/v1/txs/unconfirmed/details?format=data");
    BC_REQUIRE_EQUAL(details.size(), 40u);
    BC_REQUIRE_EQUAL(data_chunk(details.begin(), std::next(details.begin(), 36)), to_detail(nominal, maximal, 100, 90, 10, 0));
}

BC_AUTO_TEST_CASE(native__txs_unconfirmed_details__pooled_child__clustered)
{
    BC_REQUIRE(!submit(test::tx1c));
    BC_REQUIRE(!submit(test::tx1c_child));

    const auto response = get_json("/v1/txs/unconfirmed/details?format=json");
    BC_REQUIRE(response.is_array());

    const auto& txs = response.as_array();
    BC_REQUIRE_EQUAL(txs.size(), 2u);
    BC_REQUIRE(txs.at(0).as_object().at("time").as_int64() > 0);
    BC_REQUIRE_EQUAL(txs.at(0).as_object().at("fee").as_int64(), 10);
    BC_REQUIRE_EQUAL(txs.at(1).as_object().at("fee").as_int64(), 10);
    BC_REQUIRE_EQUAL(txs.at(0).as_object().at("cluster").as_int64(), 0);
    BC_REQUIRE_EQUAL(txs.at(1).as_object().at("cluster").as_int64(), 0);
}

BC_AUTO_TEST_CASE(native__template_txs__pooled__data_hashes)
{
    BC_REQUIRE(!submit(test::tx1c));
    BC_REQUIRE_EQUAL(get_data("/v1/template/2/txs?format=data"), to_chunk(splice(null_hash, test::tx1c.hash(false))));
}

BC_AUTO_TEST_CASE(native__template_txs__pooled__text_hashes)
{
    BC_REQUIRE(!submit(test::tx1c));
    BC_REQUIRE_EQUAL(get_text("/v1/template/2/txs?format=text"), encode_base16(splice(null_hash, test::tx1c.hash(false))));
}

BC_AUTO_TEST_CASE(native__tx_broadcast__json__hash)
{
    const auto tx1c = encode_base16(test::tx1c.to_data(true));
    const auto response = post_response("/v1/tx?format=json", tx1c);
    BC_REQUIRE(response.result() == http::status::ok);
    BC_REQUIRE_EQUAL(test::parse_json(response.body()).as_string(), encode_hash(test::tx1c.hash(false)));
    BC_REQUIRE_EQUAL(get_data("/v1/txs/unconfirmed?format=data"), to_chunk(test::tx1c.hash(false)));
}

BC_AUTO_TEST_CASE(native__tx_broadcast__text__hash)
{
    const auto tx1c = encode_base16(test::tx1c.to_data(true));
    const auto response = post_response("/v1/tx?format=text", tx1c);
    BC_REQUIRE(response.result() == http::status::ok);
    BC_REQUIRE_EQUAL(response.body(), encode_base16(test::tx1c.hash(false)));
}

BC_AUTO_TEST_CASE(native__tx_broadcast__data__hash)
{
    const auto tx1c = to_string(test::tx1c.to_data(true));
    const auto response = post_response("/v1/tx?format=data", tx1c, "application/octet-stream");
    BC_REQUIRE(response.result() == http::status::ok);
    BC_REQUIRE_EQUAL(to_chunk(response.body()), to_chunk(test::tx1c.hash(false)));
}

BC_AUTO_TEST_CASE(native__tx_broadcast__duplicate__hash)
{
    const auto tx1c = encode_base16(test::tx1c.to_data(true));
    BC_REQUIRE(post_response("/v1/tx?format=json", tx1c).result() == http::status::ok);

    const auto response = post_response("/v1/tx?format=json", tx1c);
    BC_REQUIRE(response.result() == http::status::ok);
    BC_REQUIRE_EQUAL(test::parse_json(response.body()).as_string(), encode_hash(test::tx1c.hash(false)));
}

BC_AUTO_TEST_CASE(native__tx_broadcast__coinbase__coinbase_transaction)
{
    const code coinbase_transaction{ system::error::coinbase_transaction };
    const auto response = post_response("/v1/tx?format=json", encode_base16(coinbase1().to_data(true)));
    BC_REQUIRE(response.result() == http::status::bad_request);
    BC_REQUIRE_EQUAL(response.body(), coinbase_transaction.message());
}

BC_AUTO_TEST_CASE(native__tx_test__json__hash_not_pooled)
{
    const auto tx1c = encode_base16(test::tx1c.to_data(true));
    const auto response = post_response("/v1/tx/test?format=json", tx1c);
    BC_REQUIRE(response.result() == http::status::ok);
    BC_REQUIRE_EQUAL(test::parse_json(response.body()).as_string(), encode_hash(test::tx1c.hash(false)));
    BC_REQUIRE(get_json("/v1/txs/unconfirmed?format=json").as_array().empty());
}

BC_AUTO_TEST_CASE(native__tx_test__coinbase__coinbase_transaction)
{
    const code coinbase_transaction{ system::error::coinbase_transaction };
    const auto response = post_response("/v1/tx/test?format=json", encode_base16(coinbase1().to_data(true)));
    BC_REQUIRE(response.result() == http::status::bad_request);
    BC_REQUIRE_EQUAL(response.body(), coinbase_transaction.message());
}

BC_AUTO_TEST_CASE(native__ws_tx_broadcast__json__hash)
{
    BC_REQUIRE(!ws_upgrade());
    const auto tx1c = encode_base16(test::tx1c.to_data(true));
    BC_REQUIRE_EQUAL(ws_get_json("/v1/tx?format=json\n" + tx1c).as_string(), encode_hash(test::tx1c.hash(false)));
}

BC_AUTO_TEST_CASE(native__ws_tx_test__text__hash)
{
    BC_REQUIRE(!ws_upgrade());
    const auto tx1c = encode_base16(test::tx1c.to_data(true));
    BC_REQUIRE_EQUAL(ws_get_text("/v1/tx/test?format=text\n" + tx1c), encode_base16(test::tx1c.hash(false)));
}

BC_AUTO_TEST_CASE(native__tx_details__pooled__time)
{
    BC_REQUIRE(!submit(test::tx1c));
    const auto response = get_json("/v1/tx/" + encode_hash(test::tx1c.hash(false)) + "/details?format=json");
    BC_REQUIRE(!response.as_object().contains("confirmed"));
    BC_REQUIRE(response.as_object().at("confirmable").as_bool());
    BC_REQUIRE(response.as_object().at("time").as_int64() > 0);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_address_tests, native_address_setup_fixture)

// tx (unconfirmed witness)
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__tx__witness__expected)
{
    const auto hash = encode_hash(test::tx4.hash(false));
    BC_REQUIRE_EQUAL(get_data("/v1/tx/" + hash + "?format=data"), test::tx4.to_data(true));
}

BC_AUTO_TEST_CASE(native__tx__no_witness__expected)
{
    const auto hash = encode_hash(test::tx4.hash(false));
    BC_REQUIRE_EQUAL(get_data("/v1/tx/" + hash + "?format=data&witness=false"), test::tx4.to_data(false));
}

BC_AUTO_TEST_CASE(native__tx_header__unconfirmed__not_found)
{
    const auto hash = encode_hash(test::tx4.hash(false));
    BC_REQUIRE_EQUAL(get_status("/v1/tx/" + hash + "/header?format=data"), http::status::not_found);
}

BC_AUTO_TEST_CASE(native__tx_details__unconfirmed_witness__expected)
{
    const auto hash = encode_hash(test::tx4.hash(false));
    const auto response = get_json("/v1/tx/" + hash + "/details?format=json");
    BC_REQUIRE(response.is_object());

    const auto& object = response.as_object();
    BC_REQUIRE(object.at("segregated").as_bool());
    BC_REQUIRE(!object.at("coinbase").as_bool());
    BC_REQUIRE_EQUAL(object.at("nominal").as_int64(), to_signed(test::tx4.serialized_size(false)));
    BC_REQUIRE_EQUAL(object.at("maximal").as_int64(), to_signed(test::tx4.serialized_size(true)));
    BC_REQUIRE_EQUAL(object.at("weight").as_int64(), to_signed(test::tx4.weight()));
    BC_REQUIRE_EQUAL(object.at("virtual").as_int64(), to_signed(test::tx4.virtual_size()));
    BC_REQUIRE_EQUAL(object.at("value").as_int64(), 0x18 + 0x2a);
    BC_REQUIRE_EQUAL(object.at("spend").as_int64(), 0x08);
    BC_REQUIRE_EQUAL(object.at("fee").as_int64(), 0x18 + 0x2a - 0x08);
    BC_REQUIRE(!object.contains("confirmed"));
}

BC_AUTO_TEST_CASE(native__tx_details__conflict_confirmed__unconfirmable)
{
    const auto response = get_json("/v1/tx/" + encode_hash(test::tx4.hash(false)) + "/details?format=json");
    BC_REQUIRE(!response.as_object().contains("confirmed"));
    BC_REQUIRE(!response.as_object().contains("confirmable"));
}

BC_AUTO_TEST_CASE(native__tx_details__spend_exceeds_value__internal_server_error)
{
    const auto& tx2 = *test::block2a.transactions_ptr()->front();
    const auto hash = encode_hash(tx2.hash(false));
    BC_REQUIRE_EQUAL(get_status("/v1/tx/" + hash + "/details?format=json"), http::status::internal_server_error);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_unconfirmed_coinbase_tests, native_unconfirmed_coinbase_setup_fixture)

BC_AUTO_TEST_CASE(native__tx_details__unconfirmed_coinbase__unconfirmed)
{
    const auto& coinbase = *test::block1.transactions_ptr()->front();
    const auto response = get_json("/v1/tx/" + encode_hash(coinbase.hash(false)) + "/details?format=json");
    BC_REQUIRE(response.as_object().at("coinbase").as_bool());
    BC_REQUIRE(!response.as_object().contains("confirmed"));
    BC_REQUIRE(!response.as_object().contains("confirmable"));
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_misassociated_tests, native_misassociated_setup_fixture)

BC_AUTO_TEST_CASE(native__tx_details__misassociated__internal_server_error)
{
    BC_REQUIRE_EQUAL(get_status("/v1/tx/" + coinbase1_hash + "/details?format=json"), http::status::internal_server_error);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_tx_pruned_tests, native_pruned_setup_fixture)

BC_AUTO_TEST_CASE(native__tx__pruned_data__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/v1/tx/" + spend10_hash() + "?format=data"), http::status::not_found);
}

BC_AUTO_TEST_CASE(native__tx__pruned_json__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/v1/tx/" + spend10_hash() + "?format=json"), http::status::not_found);
}

BC_AUTO_TEST_CASE(native__tx_details__pruned__no_witness_sizes)
{
    const auto response = get_json("/v1/tx/" + spend10_hash() + "/details?format=json");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE(response.as_object().contains("nominal"));
    BC_REQUIRE(!response.as_object().contains("segregated"));
    BC_REQUIRE(!response.as_object().contains("maximal"));
    BC_REQUIRE(!response.as_object().contains("weight"));
    BC_REQUIRE(!response.as_object().contains("virtual"));
}

BC_AUTO_TEST_CASE(native__tx__pruned_header__ok)
{
    BC_REQUIRE_EQUAL(get_status("/v1/tx/" + spend10_hash() + "/header?format=data"), http::status::ok);
}

BC_AUTO_TEST_CASE(native__tx__pruned_coinbase_data__ok)
{
    BC_REQUIRE_EQUAL(get_status("/v1/tx/" + coinbase1_hash + "?format=data"), http::status::ok);
}

BC_AUTO_TEST_SUITE_END()
