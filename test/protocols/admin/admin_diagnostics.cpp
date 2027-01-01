/**
 * Copyright (c) 2011-2027 libbitcoin developers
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
#include "admin_setup_fixture.hpp"

using namespace network::http;

BC_FIXTURE_TEST_SUITE(admin_tests, admin_ten_block_setup_fixture)

// log subscribe (http)
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(admin__log_subscribe__json__previous_zero)
{
    const auto response = get_json("/v1/log/subscribe?filter=1&format=json");
    REQUIRE_NO_THROW_TRUE(response.at("previous").is_int64());
    BC_REQUIRE_EQUAL(response.at("previous").as_int64(), 0);
}

BC_AUTO_TEST_CASE(admin__log_subscribe__omitted_filter__previous_zero)
{
    const auto response = get_json("/v1/log/subscribe?format=json");
    REQUIRE_NO_THROW_TRUE(response.at("previous").is_int64());
    BC_REQUIRE_EQUAL(response.at("previous").as_int64(), 0);
}

BC_AUTO_TEST_CASE(admin__log_subscribe__repeat__previous_expected)
{
    auto response = get_json("/v1/log/subscribe?filter=3&format=json");
    REQUIRE_NO_THROW_TRUE(response.at("previous").is_int64());
    BC_REQUIRE_EQUAL(response.at("previous").as_int64(), 0);

    response = get_json("/v1/log/subscribe?filter=5&format=json");
    REQUIRE_NO_THROW_TRUE(response.at("previous").is_int64());
    BC_REQUIRE_EQUAL(response.at("previous").as_int64(), 3);

    response = get_json("/v1/log/subscribe?filter=0&format=json");
    REQUIRE_NO_THROW_TRUE(response.at("previous").is_int64());
    BC_REQUIRE_EQUAL(response.at("previous").as_int64(), 5);

    response = get_json("/v1/log/subscribe?filter=0&format=json");
    REQUIRE_NO_THROW_TRUE(response.at("previous").is_int64());
    BC_REQUIRE_EQUAL(response.at("previous").as_int64(), 0);
}

BC_AUTO_TEST_CASE(admin__log_subscribe__maximum_filter__previous_zero)
{
    // 2^53 - 1 is the maximum exact json number.
    const auto response = get_json("/v1/log/subscribe?filter=9007199254740991&format=json");
    REQUIRE_NO_THROW_TRUE(response.at("previous").is_int64());
    BC_REQUIRE_EQUAL(response.at("previous").as_int64(), 0);
}

BC_AUTO_TEST_CASE(admin__log_subscribe__excess_filter__bad_request)
{
    // 2^53 exceeds the maximum exact json number.
    const auto value = get_status("/v1/log/subscribe?filter=9007199254740992&format=json");
    BC_REQUIRE(value == status::bad_request);
}

BC_AUTO_TEST_CASE(admin__log_subscribe__non_numeric_filter__bad_request)
{
    const auto value = get_status("/v1/log/subscribe?filter=abc&format=json");
    BC_REQUIRE(value == status::bad_request);
}

BC_AUTO_TEST_CASE(admin__log_subscribe__leading_zero_filter__bad_request)
{
    const auto value = get_status("/v1/log/subscribe?filter=01&format=json");
    BC_REQUIRE(value == status::bad_request);
}

BC_AUTO_TEST_CASE(admin__log_subscribe__xml__bad_request)
{
    // An unrecognized format value is malformed, not a negotiation failure.
    const auto value = get_status("/v1/log/subscribe?filter=1&format=xml");
    BC_REQUIRE(value == status::bad_request);
}

BC_AUTO_TEST_CASE(admin__log_subscribe__no_format__not_acceptable)
{
    const auto value = get_status("/v1/log/subscribe?filter=1");
    BC_REQUIRE(value == status::not_acceptable);
}

// event subscribe (http)
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(admin__event_subscribe__json__previous_zero)
{
    const auto response = get_json("/v1/event/subscribe?filter=1&format=json");
    REQUIRE_NO_THROW_TRUE(response.at("previous").is_int64());
    BC_REQUIRE_EQUAL(response.at("previous").as_int64(), 0);
}

// dispatch (http)
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(admin__dispatch__invalid_target__bad_request)
{
    BC_REQUIRE(get_status("/v1/bogus") == status::bad_request);
}

BC_AUTO_TEST_CASE(admin__dispatch__invalid_subcomponent__bad_request)
{
    BC_REQUIRE(get_status("/v1/log/bogus") == status::bad_request);
}

BC_AUTO_TEST_CASE(admin__dispatch__html__not_implemented)
{
    BC_REQUIRE(get_status("/v1/log/subscribe?filter=1&format=html") == status::not_implemented);
}

// native (http)
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(admin__native_top__json__expected)
{
    const auto response = get_json("/v1/top?format=json");
    BC_REQUIRE_EQUAL(response.as_array().at(0).at("height").as_int64(), 9);
    BC_REQUIRE_EQUAL(response.as_array().at(1).at("height").as_int64(), 0);
}

BC_AUTO_TEST_CASE(admin__native_configuration__json__object)
{
    const auto response = get_json("/v1/configuration?format=json");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE(response.as_object().contains("node"));
}

BC_AUTO_TEST_CASE(admin__native_configuration__json__admin)
{
    const auto response = get_json("/v1/configuration?format=json");
    const auto& admin = response.at("admin").as_object();
    BC_REQUIRE_EQUAL(admin.size(), 4u);
    BC_REQUIRE(admin.at("accounts").as_object().empty());
    BC_REQUIRE_EQUAL(admin.at("cores").to_number<uint64_t>(), database::cores());
    BC_REQUIRE_EQUAL(admin.at("memory").to_number<uint64_t>(), database::physical_memory());
    BC_REQUIRE(admin.at("disk").is_number());
}

BC_AUTO_TEST_CASE(admin__native_configuration__advertised__native_urls)
{
    config_.server.native.connections = 1;
    config_.server.native.advertise = { system::config::url{ "https://example.com:443" }, system::config::url{ "http://example.com:8180" } };
    const auto response = get_json("/v1/configuration?format=json");
    const auto& server = response.as_object().at("server").as_object();
    BC_REQUIRE_EQUAL(server.size(), 1u);
    const auto& urls = server.at("native").as_object().at("advertise").as_array();
    BC_REQUIRE_EQUAL(urls.size(), 2u);
    BC_REQUIRE_EQUAL(urls.at(0).as_string(), "https://example.com:443");
    BC_REQUIRE_EQUAL(urls.at(1).as_string(), "http://example.com:8180");
}

BC_AUTO_TEST_CASE(admin__native_configuration__payout_address__payout_accounts)
{
    config_.server.stratum_v1.connections = 1;
    config_.server.stratum_v1.payout_address = system::wallet::address{ "1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa" };
    config_.server.stratum_sl.connections = 1;
    config_.server.stratum_sl.payout_address = system::wallet::address{ "1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa" };
    const auto response = get_json("/v1/configuration?format=json");
    const auto& accounts = response.at("admin").at("accounts").as_object();
    BC_REQUIRE_EQUAL(accounts.size(), 2u);
    BC_REQUIRE_EQUAL(accounts.at("stratum_v1").as_string(), "addr(1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa)");
    BC_REQUIRE_EQUAL(accounts.at("stratum_sl").as_string(), "addr(1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa)");
}

BC_AUTO_TEST_CASE(admin__native_configuration__disabled_payout_address__empty)
{
    config_.server.stratum_v2.payout_address = system::wallet::address{ "1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa" };
    const auto response = get_json("/v1/configuration?format=json");
    BC_REQUIRE(response.at("admin").at("accounts").as_object().empty());
}

BC_AUTO_TEST_CASE(admin__native_configuration__donate_payout_accounts__ordered)
{
    config_.server.wallet.donate_address = system::wallet::address{ "1BitcoinEaterAddressDontSendf59kuE" };
    config_.server.wallet.donate_account = system::wallet::descriptor{ "addr(1BitcoinEaterAddressDontSendf59kuE)", system::wallet::btc_mainnet, false };
    config_.server.wallet.accounts = { system::wallet::descriptor{ "addr(3J98t1WpEZ73CNmQviecrnyiWrnqRhWNLy)", system::wallet::btc_mainnet, false }, system::wallet::descriptor{ "addr(1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa)", system::wallet::btc_mainnet, false } };
    config_.server.stratum_v1.connections = 1;
    config_.server.stratum_v1.payout_address = system::wallet::address{ "1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa" };
    const auto response = get_json("/v1/configuration?format=json");
    const std::string expected{ R"json({"donate":"addr(1BitcoinEaterAddressDontSendf59kuE)","stratum_v1":"addr(1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa)","account1":"addr(3J98t1WpEZ73CNmQviecrnyiWrnqRhWNLy)","account2":"addr(1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa)"})json" };
    BC_REQUIRE_EQUAL(system::json::serialize(response.at("admin").at("accounts")), expected);
}

BC_AUTO_TEST_CASE(admin__native_configuration__faucet_address__faucet_account)
{
    config_.server.wallet.faucet_address = system::wallet::address{ "bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kv8f3t4" };
    const auto response = get_json("/v1/configuration?format=json");
    BC_REQUIRE_EQUAL(response.at("admin").at("accounts").at("faucet").as_string(), "addr(bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kv8f3t4)");
}

BC_AUTO_TEST_CASE(admin__native_top__default__not_acceptable)
{
    BC_REQUIRE(get_status("/v1/top") == status::not_acceptable);
}

// subscribe (websockets)
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(admin__ws_log_subscribe__json__previous_zero)
{
    BC_REQUIRE(!ws_upgrade());

    const auto ack = ws_get_json("/v1/log/subscribe?filter=1024");
    REQUIRE_NO_THROW_TRUE(ack.at("previous").is_int64());
    BC_REQUIRE_EQUAL(ack.at("previous").as_int64(), 0);
}

BC_AUTO_TEST_CASE(admin__ws_subscribe__channels__independent)
{
    BC_REQUIRE(!ws_upgrade());

    // Masks use bits above defined levels/events (no live traffic).
    auto ack = ws_get_json("/v1/log/subscribe?filter=1024");
    REQUIRE_NO_THROW_TRUE(ack.at("previous").is_int64());
    BC_REQUIRE_EQUAL(ack.at("previous").as_int64(), 0);

    ack = ws_get_json("/v1/event/subscribe?filter=2048");
    REQUIRE_NO_THROW_TRUE(ack.at("previous").is_int64());
    BC_REQUIRE_EQUAL(ack.at("previous").as_int64(), 0);

    ack = ws_get_json("/v1/log/subscribe?filter=0");
    REQUIRE_NO_THROW_TRUE(ack.at("previous").is_int64());
    BC_REQUIRE_EQUAL(ack.at("previous").as_int64(), 1024);

    ack = ws_get_json("/v1/event/subscribe?filter=0");
    REQUIRE_NO_THROW_TRUE(ack.at("previous").is_int64());
    BC_REQUIRE_EQUAL(ack.at("previous").as_int64(), 2048);
}

BC_AUTO_TEST_CASE(admin__ws_log_subscribe__invalid_filter__bad_request)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/log/subscribe?filter=xyz").starts_with("Bad Request"));
}

BC_AUTO_TEST_CASE(admin__ws_log_subscribe__html__not_acceptable)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/log/subscribe?filter=1&format=html").starts_with("Not Acceptable"));
}

BC_AUTO_TEST_CASE(admin__ws_dispatch__invalid_target__bad_request)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/bogus").starts_with("Bad Request"));
}

BC_AUTO_TEST_CASE(admin__ws_dispatch__missing_subcomponent__bad_request)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/log").starts_with("Bad Request"));
}

// native (websockets)
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(admin__ws_native_top__json__expected)
{
    BC_REQUIRE(!ws_upgrade());

    const auto response = ws_get_json("/v1/top");
    BC_REQUIRE_EQUAL(response.as_array().at(0).at("height").as_int64(), 9);
    BC_REQUIRE_EQUAL(response.as_array().at(1).at("height").as_int64(), 0);
}

BC_AUTO_TEST_CASE(admin__ws_native_and_admin__same_connection__expected)
{
    BC_REQUIRE(!ws_upgrade());

    const auto ack = ws_get_json("/v1/log/subscribe?filter=1024");
    REQUIRE_NO_THROW_TRUE(ack.at("previous").is_int64());
    BC_REQUIRE_EQUAL(ack.at("previous").as_int64(), 0);

    const auto top = ws_get_json("/v1/top");
    BC_REQUIRE_EQUAL(top.as_array().at(0).at("height").as_int64(), 9);
}

// streams (websockets)
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(admin__ws_log_subscribe__write__notified)
{
    BC_REQUIRE(!ws_upgrade());

    // Bit 10 is above defined levels; server's own request logging (generated
    // by this test's traffic) can never match mask.
    const auto ack = ws_get_json("/v1/log/subscribe?filter=1024");
    REQUIRE_NO_THROW_TRUE(ack.at("previous").is_int64());
    BC_REQUIRE_EQUAL(ack.at("previous").as_int64(), 0);

    write(10, "test");

    const auto notification = ws_receive_json();
    const auto& frame = notification.at("data");
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "log");
    REQUIRE_NO_THROW_TRUE(frame.at("level").is_int64());
    REQUIRE_NO_THROW_TRUE(frame.at("time").is_int64());
    REQUIRE_NO_THROW_TRUE(frame.at("message").is_string());
    BC_REQUIRE_EQUAL(frame.at("level").as_int64(), 10);
    BC_REQUIRE_EQUAL(frame.at("message").as_string(), "test");
}

BC_AUTO_TEST_CASE(admin__ws_log_subscribe__unfiltered_level__not_notified)
{
    BC_REQUIRE(!ws_upgrade());

    const auto ack = ws_get_json("/v1/log/subscribe?filter=1024");
    REQUIRE_NO_THROW_TRUE(ack.at("previous").is_int64());
    BC_REQUIRE_EQUAL(ack.at("previous").as_int64(), 0);

    // Sequential commitment on the logger strand orders these writes.
    write(11, "dropped");
    write(10, "matched");

    const auto notification = ws_receive_json();
    const auto& frame = notification.at("data");
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "log");
    REQUIRE_NO_THROW_TRUE(frame.at("level").is_int64());
    BC_REQUIRE_EQUAL(frame.at("level").as_int64(), 10);
    REQUIRE_NO_THROW_TRUE(frame.at("message").is_string());
    BC_REQUIRE_EQUAL(frame.at("message").as_string(), "matched");
}

BC_AUTO_TEST_CASE(admin__ws_log_subscribe__live_level__eventually_notified)
{
    BC_REQUIRE(!ws_upgrade());

    const auto ack = ws_get_json("/v1/log/subscribe?filter=1");
    REQUIRE_NO_THROW_TRUE(ack.at("previous").is_int64());
    BC_REQUIRE_EQUAL(ack.at("previous").as_int64(), 0);

    write(0, "sentinel");

    // Server self-logging may interleave; drain to the sentinel.
    while (ws_receive_json().at("data").at("message").as_string() != "sentinel");
}

BC_AUTO_TEST_CASE(admin__ws_event_subscribe__fire__notified)
{
    BC_REQUIRE(!ws_upgrade());

    // block_archived (bit 3), no node activity fires events in this test.
    const auto ack = ws_get_json("/v1/event/subscribe?filter=8");
    REQUIRE_NO_THROW_TRUE(ack.at("previous").is_int64());
    BC_REQUIRE_EQUAL(ack.at("previous").as_int64(), 0);

    fire(node::events::block_archived, 42);

    const auto notification = ws_receive_json();
    const auto& frame = notification.at("data");
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "event");
    REQUIRE_NO_THROW_TRUE(frame.at("time").is_int64());
    REQUIRE_NO_THROW_TRUE(frame.at("event").is_int64());
    REQUIRE_NO_THROW_TRUE(frame.at("value").is_int64());
    BC_REQUIRE_EQUAL(frame.at("event").as_int64(), node::events::block_archived);
    BC_REQUIRE_EQUAL(frame.at("value").as_int64(), 42);
}

BC_AUTO_TEST_CASE(admin__ws_event_subscribe__unfiltered_event__not_notified)
{
    BC_REQUIRE(!ws_upgrade());

    const auto ack = ws_get_json("/v1/event/subscribe?filter=8");
    REQUIRE_NO_THROW_TRUE(ack.at("previous").is_int64());
    BC_REQUIRE_EQUAL(ack.at("previous").as_int64(), 0);

    fire(node::events::header_archived, 1);
    fire(node::events::block_archived, 2);

    const auto notification = ws_receive_json();
    const auto& frame = notification.at("data");
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "event");
    REQUIRE_NO_THROW_TRUE(frame.at("event").is_int64());
    REQUIRE_NO_THROW_TRUE(frame.at("value").is_int64());
    BC_REQUIRE_EQUAL(frame.at("event").as_int64(), node::events::block_archived);
    BC_REQUIRE_EQUAL(frame.at("value").as_int64(), 2);
}

BC_AUTO_TEST_CASE(admin__ws_event_subscribe__unsubscribed__not_notified)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE_EQUAL(ws_get_json("/v1/event/subscribe?filter=8").at("previous").as_int64(), 0);
    BC_REQUIRE_EQUAL(ws_get_json("/v1/event/subscribe?filter=0").at("previous").as_int64(), 8);
    BC_REQUIRE_EQUAL(ws_get_json("/v1/log/subscribe?filter=1024").at("previous").as_int64(), 0);

    fire(node::events::block_archived, 1);
    write(10, "marker");

    const auto notification = ws_receive_json();
    const auto& frame = notification.at("data");
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "log");
    REQUIRE_NO_THROW_TRUE(frame.at("message").is_string());
    BC_REQUIRE_EQUAL(frame.at("message").as_string(), "marker");
}

// mining
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(admin__mining__no_rigs__empty_rigs_and_blocks)
{
    const auto response = get_json("/v1/mining?format=json");
    BC_REQUIRE(response.at("rigs").as_array().empty());
    BC_REQUIRE(response.at("blocks").as_array().empty());
}

BC_AUTO_TEST_CASE(admin__mining__rig_with_share_and_block__rig_and_block_listed)
{
    const auto link = add_rig(0, 4'000'000'000);
    add_share(link, database::table::share::block, 4'000'000'000);
    const auto response = get_json("/v1/mining?format=json");
    const auto& rig = response.at("rigs").as_array().at(0);
    const auto& block = response.at("blocks").as_array().at(0);
    BC_REQUIRE_EQUAL(rig.at("id").as_string(), "0");
    BC_REQUIRE_EQUAL(rig.at("service").as_string(), "stratum_v1");
    BC_REQUIRE_EQUAL(rig.at("transport").as_string(), "tcp");
    BC_REQUIRE_EQUAL(rig.at("address").as_string(), "1.2.3.4:5");
    BC_REQUIRE_EQUAL(rig.at("client").as_string(), "client");
    BC_REQUIRE_EQUAL(rig.at("workers").as_array().at(0).as_string(), "worker");
    BC_REQUIRE_EQUAL(rig.at("connected").as_int64(), 42'000);
    BC_REQUIRE_EQUAL(rig.at("accepted").as_int64(), 2);
    BC_REQUIRE_EQUAL(rig.at("rejected").as_int64(), 0);
    BC_REQUIRE_EQUAL(rig.at("blocks").as_int64(), 1);
    BC_REQUIRE_EQUAL(rig.at("shares").as_array().size(), 2u);
    BC_REQUIRE_EQUAL(block.at("rig").as_string(), "0");
    BC_REQUIRE_EQUAL(block.at("height").as_int64(), 9);
    BC_REQUIRE_EQUAL(block.at("hash").as_string(), system::encode_hash(test::block9_hash));
}

BC_AUTO_TEST_CASE(admin__mining_subscribe__http__not_acceptable)
{
    BC_REQUIRE(get_status("/v1/mining/subscribe?format=json") == status::not_acceptable);
}

BC_AUTO_TEST_CASE(admin__ws_mining_subscribe__rig__snapshot)
{
    add_rig();
    BC_REQUIRE(!ws_upgrade());
    const auto snapshot = ws_get_json("/v1/mining/subscribe");
    BC_REQUIRE_EQUAL(snapshot.at("rigs").as_array().size(), 1u);
    BC_REQUIRE(snapshot.at("blocks").as_array().empty());
}

BC_AUTO_TEST_CASE(admin__ws_mining_subscribe__rig_registered__registered_object)
{
    BC_REQUIRE(!ws_upgrade());
    const auto snapshot = ws_get_json("/v1/mining/subscribe");
    fire(node::events::rig_registered, node::mining_event::rejected(7, 2, {}, node::mining_pool::rejection::stale));
    const auto notification = ws_receive_json();
    const auto& object = notification.at("data").at("registered");
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "mining");
    BC_REQUIRE(snapshot.is_object());
    BC_REQUIRE_EQUAL(object.at("rig").as_string(), "7");
    BC_REQUIRE_EQUAL(object.at("count").as_int64(), 2);
}

BC_AUTO_TEST_CASE(admin__ws_mining_subscribe__share_accepted__accepted_object)
{
    BC_REQUIRE(!ws_upgrade());
    const auto snapshot = ws_get_json("/v1/mining/subscribe");
    fire(node::events::share_accepted, node::mining_event::rejected(7, 2, {}, node::mining_pool::rejection::stale));
    const auto notification = ws_receive_json();
    const auto& object = notification.at("data").at("accepted");
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "mining");
    BC_REQUIRE(snapshot.is_object());
    BC_REQUIRE_EQUAL(object.at("rig").as_string(), "7");
    BC_REQUIRE_EQUAL(object.at("count").as_int64(), 2);
}

BC_AUTO_TEST_CASE(admin__ws_mining_subscribe__share_rejected__rejected_object)
{
    BC_REQUIRE(!ws_upgrade());
    const auto snapshot = ws_get_json("/v1/mining/subscribe");
    fire(node::events::share_rejected, node::mining_event::rejected(7, 2, {}, node::mining_pool::rejection::stale));
    const auto notification = ws_receive_json();
    const auto& object = notification.at("data").at("rejected");
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "mining");
    BC_REQUIRE(snapshot.is_object());
    BC_REQUIRE_EQUAL(object.at("rig").as_string(), "7");
    BC_REQUIRE_EQUAL(object.at("count").as_int64(), 2);
}

BC_AUTO_TEST_CASE(admin__ws_mining_subscribe__block_found__found_object)
{
    BC_REQUIRE(!ws_upgrade());
    const auto snapshot = ws_get_json("/v1/mining/subscribe");
    fire(node::events::block_found, node::mining_event::rejected(7, 2, {}, node::mining_pool::rejection::stale));
    const auto notification = ws_receive_json();
    const auto& object = notification.at("data").at("found");
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "mining");
    BC_REQUIRE(snapshot.is_object());
    BC_REQUIRE_EQUAL(object.at("rig").as_string(), "7");
    BC_REQUIRE_EQUAL(object.at("count").as_int64(), 2);
}

BC_AUTO_TEST_CASE(admin__ws_mining_subscribe__rig_deregistered__deregistered_object)
{
    BC_REQUIRE(!ws_upgrade());
    const auto snapshot = ws_get_json("/v1/mining/subscribe");
    fire(node::events::rig_deregistered, node::mining_event::deregistered(7, network::error::channel_stopped));
    const auto notification = ws_receive_json();
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "mining");
    BC_REQUIRE(snapshot.is_object());
    BC_REQUIRE_EQUAL(notification.at("data").at("deregistered").at("rig").as_string(), "7");
}

BC_AUTO_TEST_CASE(admin__ws_mining_subscribe__other_event__not_notified)
{
    BC_REQUIRE(!ws_upgrade());
    const auto snapshot = ws_get_json("/v1/mining/subscribe");
    fire(node::events::block_archived, 1);
    fire(node::events::rig_deregistered, node::mining_event::deregistered(2, network::error::channel_stopped));
    const auto notification = ws_receive_json();
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "mining");
    BC_REQUIRE(snapshot.is_object());
    BC_REQUIRE_EQUAL(notification.at("data").at("deregistered").at("rig").as_string(), "2");
}

BC_AUTO_TEST_CASE(admin__ws_mining_subscribe__repeated__events_notified_once)
{
    BC_REQUIRE(!ws_upgrade());
    const auto first = ws_get_json("/v1/mining/subscribe");
    const auto second = ws_get_json("/v1/mining/subscribe");
    fire(node::events::rig_deregistered, node::mining_event::deregistered(1, network::error::channel_stopped));
    fire(node::events::rig_deregistered, node::mining_event::deregistered(2, network::error::channel_stopped));
    const auto notification1 = ws_receive_json();
    const auto notification2 = ws_receive_json();
    BC_REQUIRE(first.is_object());
    BC_REQUIRE(second.is_object());
    BC_REQUIRE_EQUAL(notification1.at("data").at("deregistered").at("rig").as_string(), "1");
    BC_REQUIRE_EQUAL(notification2.at("data").at("deregistered").at("rig").as_string(), "2");
}

BC_AUTO_TEST_CASE(admin__ws_mining_subscribe__stop__events_not_notified_until_subscribed)
{
    BC_REQUIRE(!ws_upgrade());
    const auto first = ws_get_json("/v1/mining/subscribe");
    const auto stopped = ws_get_text("/v1/mining/subscribe?stop=true");
    fire(node::events::rig_deregistered, node::mining_event::deregistered(1, network::error::channel_stopped));
    const auto second = ws_get_json("/v1/mining/subscribe");
    fire(node::events::rig_deregistered, node::mining_event::deregistered(2, network::error::channel_stopped));
    const auto notification = ws_receive_json();
    BC_REQUIRE(first.is_object());
    BC_REQUIRE(stopped.empty());
    BC_REQUIRE(second.is_object());
    BC_REQUIRE_EQUAL(notification.at("data").at("deregistered").at("rig").as_string(), "2");
}

BC_AUTO_TEST_CASE(admin__ws_event_subscribe__pool_event_not_subscribed_to_mining__event_frame_only)
{
    BC_REQUIRE(!ws_upgrade());
    const auto filter = std::to_string(system::bit_right<uint64_t>(node::events::rig_deregistered));
    const auto ack = ws_get_json("/v1/event/subscribe?filter=" + filter);
    fire(node::events::rig_deregistered, 3);
    const auto notification = ws_receive_json();
    const auto& frame = notification.at("data");
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "event");
    BC_REQUIRE_EQUAL(ack.at("previous").as_int64(), 0);
    BC_REQUIRE_EQUAL(frame.at("event").as_int64(), node::events::rig_deregistered);
    BC_REQUIRE_EQUAL(frame.at("value").as_int64(), 3);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(accounting_tests, accounting_setup_fixture)

BC_AUTO_TEST_CASE(accounting__get__http__upgrade_required)
{
    BC_REQUIRE(get_status("/v1/mining?format=json") == status::upgrade_required);
}

BC_AUTO_TEST_CASE(accounting__ws__pool_events__notified_in_order)
{
    BC_REQUIRE(!ws_upgrade());
    fire(node::events::share_rejected, node::mining_event::rejected(7, 2, {}, node::mining_pool::rejection::stale));
    fire(node::events::rig_deregistered, node::mining_event::deregistered(7, network::error::channel_stopped));
    const auto notification1 = ws_receive_json();
    const auto notification2 = ws_receive_json();
    BC_REQUIRE_EQUAL(notification1.at("notify").as_string(), "mining");
    BC_REQUIRE_EQUAL(notification1.at("data").at("rejected").at("rig").as_string(), "7");
    BC_REQUIRE_EQUAL(notification1.at("data").at("rejected").at("count").as_int64(), 2);
    BC_REQUIRE_EQUAL(notification2.at("notify").as_string(), "mining");
    BC_REQUIRE_EQUAL(notification2.at("data").at("deregistered").at("rig").as_string(), "7");
}

BC_AUTO_TEST_CASE(accounting__ws__other_event__not_notified)
{
    BC_REQUIRE(!ws_upgrade());
    fire(node::events::block_archived, 1);
    fire(node::events::rig_deregistered, node::mining_event::deregistered(2, network::error::channel_stopped));
    BC_REQUIRE_EQUAL(ws_receive_json().at("data").at("deregistered").at("rig").as_string(), "2");
}

BC_AUTO_TEST_CASE(accounting__ws__message__dropped_and_feed_continues)
{
    BC_REQUIRE(!ws_upgrade());
    ws_send("/v1/mining/subscribe?stop=true");
    fire(node::events::rig_deregistered, node::mining_event::deregistered(3, network::error::channel_stopped));
    BC_REQUIRE_EQUAL(ws_receive_json().at("data").at("deregistered").at("rig").as_string(), "3");
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(admin_disabled_metrics_tests, admin_ten_block_setup_fixture)

BC_AUTO_TEST_CASE(admin__metrics__disabled__not_found)
{
    BC_REQUIRE(get_status("/v1/metrics?format=text") == status::not_found);
}

BC_AUTO_TEST_CASE(admin__mining__format_text__not_acceptable)
{
    BC_REQUIRE(get_status("/v1/mining?format=text") == status::not_acceptable);
}

BC_AUTO_TEST_SUITE_END()

// The family of the name in json metrics, null if none.
static system::json::value family_of(const system::json::value& metrics,
    std::string_view name)
{
    for (const auto& family: metrics.as_array())
        if (family.at("name").as_string() == name)
            return family;

    return {};
}

BC_FIXTURE_TEST_SUITE(admin_metrics_tests, admin_metrics_setup_fixture)

BC_AUTO_TEST_CASE(admin__metrics__format_text__exposition)
{
    BC_REQUIRE(collect());
    BC_REQUIRE(get_text("/v1/metrics?format=text").find("# TYPE bs_block_validated_total counter\n") != std::string::npos);
}

BC_AUTO_TEST_CASE(admin__metrics__format_text__collections_rendered)
{
    const auto collected = collect();
    const auto text = get_text("/v1/metrics?format=text");
    BC_REQUIRE(collected);
    BC_REQUIRE(text.find("# TYPE bs_peers gauge\nbs_peers{direction=\"inbound\"} 0\n") != std::string::npos);
    BC_REQUIRE(text.find("# TYPE bs_messages_total counter\n") != std::string::npos);
    BC_REQUIRE(text.find("bs_confirmed_height 9\n") != std::string::npos);
    BC_REQUIRE(text.find("# TYPE bs_store_bytes gauge\n") != std::string::npos);
    BC_REQUIRE(text.find("# TYPE bs_mining_rigs gauge\nbs_mining_rigs 0\n") != std::string::npos);
    BC_REQUIRE(text.find("# TYPE bs_mining_shares_total counter\nbs_mining_shares_total{result=\"accepted\"} 0\nbs_mining_shares_total{result=\"rejected\"} 0\n") != std::string::npos);
    BC_REQUIRE(text.find("# TYPE bs_mining_work_total counter\nbs_mining_work_total 0\n") != std::string::npos);
    BC_REQUIRE(text.find("# TYPE bs_mining_blocks_total counter\nbs_mining_blocks_total 0\n") != std::string::npos);
    BC_REQUIRE(text.find("# TYPE bs_fee_estimate gauge\n") != std::string::npos);
    BC_REQUIRE(text.find("bs_connections{service=\"admin\"} 1\n") != std::string::npos);
    BC_REQUIRE(text.find("# TYPE bs_connections_limit gauge\nbs_connections_limit{service=\"admin\"} ") != std::string::npos);
    BC_REQUIRE(text.find("bs_build_info{version=\"") != std::string::npos);
    BC_REQUIRE(text.find("# TYPE bs_peers_inbound_limit gauge\n") != std::string::npos);
    BC_REQUIRE(text.find("# TYPE bs_difficulty gauge\n") != std::string::npos);
    BC_REQUIRE(text.find("# TYPE bs_pool_bytes gauge\n") != std::string::npos);
    BC_REQUIRE(text.find("bs_store_fault 0\n") != std::string::npos);
    BC_REQUIRE(text.find("bs_store_full 0\n") != std::string::npos);
    BC_REQUIRE(text.find("# TYPE process_start_time_seconds gauge\n") != std::string::npos);
    BC_REQUIRE(text.find("# TYPE bs_system_cores gauge\n") != std::string::npos);
}

BC_AUTO_TEST_CASE(admin__metrics__format_text__pool_totals_rendered)
{
    const auto mined = mine();
    const auto collected = collect();
    const auto text = get_text("/v1/metrics?format=text");
    BC_REQUIRE(mined);
    BC_REQUIRE(collected);
    BC_REQUIRE(text.find("bs_mining_rigs 1\n") != std::string::npos);
    BC_REQUIRE(text.find("bs_mining_shares_total{result=\"accepted\"} 1\n") != std::string::npos);
    BC_REQUIRE(text.find("bs_mining_shares_total{result=\"rejected\"} 1\n") != std::string::npos);
    BC_REQUIRE(text.find("bs_mining_work_total 4295032833\n") != std::string::npos);
    BC_REQUIRE(text.find("bs_mining_blocks_total 1\n") != std::string::npos);
}

BC_AUTO_TEST_CASE(admin__metrics__prometheus_accept__ok)
{
    constexpr auto accept = "application/openmetrics-text;version=1.0.0,application/openmetrics-text;version=0.0.1;q=0.75,text/plain;version=0.0.4;q=0.5,*/*;q=0.1";
    BC_REQUIRE(collect());
    BC_REQUIRE(get_status("/v1/metrics", field::accept, accept) == status::ok);
}

BC_AUTO_TEST_CASE(admin__metrics__format_json__families)
{
    const auto collected = collect();
    const auto metrics = get_json("/v1/metrics?format=json");
    const auto height = family_of(metrics, "bs_confirmed_height");
    const auto peers = family_of(metrics, "bs_peers");
    const auto& sample = peers.at("samples").as_array().front();
    BC_REQUIRE(collected);
    BC_REQUIRE_EQUAL(height.at("type").as_string(), "gauge");
    BC_REQUIRE_EQUAL(height.at("samples").as_array().front().at("value").as_int64(), 9);
    BC_REQUIRE_EQUAL(sample.at("name").as_string(), "bs_peers");
    BC_REQUIRE_EQUAL(sample.at("labels").at("direction").as_string(), "inbound");
}

BC_AUTO_TEST_CASE(admin__metrics__format_json__suffixed_sample_names)
{
    const auto collected = collect();
    const auto metrics = get_json("/v1/metrics?format=json");
    const auto family = family_of(metrics, "bs_tx_dropped");
    const auto& samples = family.at("samples").as_array();
    BC_REQUIRE(collected);
    BC_REQUIRE_EQUAL(family.at("type").as_string(), "summary");
    BC_REQUIRE_EQUAL(samples.front().at("name").as_string(), "bs_tx_dropped_sum");
    BC_REQUIRE_EQUAL(samples.back().at("name").as_string(), "bs_tx_dropped_count");
}

BC_AUTO_TEST_CASE(admin__metrics__websocket_json__families)
{
    BC_REQUIRE(collect());
    BC_REQUIRE(!ws_upgrade());
    const auto metrics = ws_get_json("/v1/metrics?format=json");
    BC_REQUIRE_EQUAL(family_of(metrics, "bs_confirmed_height").at("samples").as_array().front().at("value").as_int64(), 9);
}

BC_AUTO_TEST_CASE(admin__metrics__websocket_text__exposition)
{
    BC_REQUIRE(collect());
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/metrics?format=text").find("bs_confirmed_height 9\n") != std::string::npos);
}

BC_AUTO_TEST_CASE(admin__metrics__extra_segment__bad_target)
{
    BC_REQUIRE(get_status("/v1/metrics/subscribe/extra?format=json") == status::bad_request);
}

BC_AUTO_TEST_CASE(admin__metrics_subscribe__http__not_acceptable)
{
    BC_REQUIRE(get_status("/v1/metrics/subscribe?format=json") == status::not_acceptable);
}

BC_AUTO_TEST_CASE(admin__ws_metrics_subscribe__collected__snapshot_then_notification)
{
    BC_REQUIRE(collect());
    BC_REQUIRE(!ws_upgrade());
    const auto snapshot = ws_get_json("/v1/metrics/subscribe");
    BC_REQUIRE(collect_metrics());
    const auto notification = ws_receive_json();
    BC_REQUIRE_EQUAL(family_of(snapshot, "bs_confirmed_height").at("samples").as_array().front().at("value").as_int64(), 9);
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "metrics");
    BC_REQUIRE_EQUAL(family_of(notification.at("data"), "bs_confirmed_height").at("samples").as_array().front().at("value").as_int64(), 9);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(admin_scoped_credential_tests,
    admin_scoped_credential_setup_fixture)

BC_AUTO_TEST_CASE(admin__event_subscribe__scoped_credential__ok)
{
    BC_REQUIRE(get_status("/v1/event/subscribe?filter=1&format=json", network::http::field::authorization, ADMIN_TEST_AUTHORIZATION) == status::ok);
}

BC_AUTO_TEST_CASE(admin__log_subscribe__scoped_credential_unlisted_method__forbidden)
{
    BC_REQUIRE(get_status("/v1/log/subscribe?filter=1&format=json", network::http::field::authorization, ADMIN_TEST_AUTHORIZATION) == status::forbidden);
}

BC_AUTO_TEST_CASE(admin__native_top__scoped_credential_unlisted_method__forbidden)
{
    BC_REQUIRE(get_status("/v1/top?format=json", network::http::field::authorization, ADMIN_TEST_AUTHORIZATION) == status::forbidden);
}

BC_AUTO_TEST_CASE(admin__event_subscribe__no_credential__unauthorized)
{
    BC_REQUIRE(get_status("/v1/event/subscribe?filter=1&format=json") == status::unauthorized);
}

BC_AUTO_TEST_SUITE_END()
