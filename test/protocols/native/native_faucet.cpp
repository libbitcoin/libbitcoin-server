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

namespace http = network::http;

// The key of secret one and its witness key hash address (bip173).
#define FAUCET_KEY "KwDiBf89QgGbjEhKnhXJuH7LrciVrZi3qYjgd9M7rFU73sVHnoWn"
#define FAUCET_ADDRESS "bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kv8f3t4"
#define PAYEE_ADDRESS "1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa"

struct native_faucet_setup_fixture
  : native_setup_fixture
{
    inline native_faucet_setup_fixture()
      : native_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](server::configuration& config)
        {
            config.server.wallet.faucet_private_key_ = FAUCET_KEY;
        })
    {
    }
};

struct native_faucet_no_address_setup_fixture
  : native_setup_fixture
{
    inline native_faucet_no_address_setup_fixture()
      : native_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](server::configuration& config)
        {
            config.server.wallet.faucet_private_key_ = FAUCET_KEY;
            config.database.outs.buckets = 0;
        })
    {
    }
};

BC_FIXTURE_TEST_SUITE(native_tests, native_ten_block_setup_fixture)

// faucet
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__faucet__no_key__not_implemented)
{
    BC_REQUIRE(post_response("/v1/faucet/" PAYEE_ADDRESS "?format=json", "").result() == http::status::not_implemented);
}

BC_AUTO_TEST_CASE(native__faucet__get__method_not_allowed)
{
    const auto response = get_response("/v1/faucet/" PAYEE_ADDRESS "?format=json");
    BC_REQUIRE(response.result() == http::status::method_not_allowed);
    BC_REQUIRE_EQUAL(response[http::field::allow], "POST");
}

BC_AUTO_TEST_CASE(native__faucet__post_balance__method_not_allowed)
{
    const auto response = post_response("/v1/faucet?format=json", "");
    BC_REQUIRE(response.result() == http::status::method_not_allowed);
    BC_REQUIRE_EQUAL(response[http::field::allow], "GET");
}

BC_AUTO_TEST_CASE(native__faucet_balance__no_key__not_implemented)
{
    BC_REQUIRE(get_response("/v1/faucet?format=json").result() == http::status::not_implemented);
}

BC_AUTO_TEST_CASE(native__faucet__extra_segment__bad_request)
{
    BC_REQUIRE(post_response("/v1/faucet/" PAYEE_ADDRESS "/extra?format=json", "").result() == http::status::bad_request);
}

BC_AUTO_TEST_CASE(native__faucet__no_media__not_acceptable)
{
    BC_REQUIRE(post_response("/v1/faucet/" PAYEE_ADDRESS, "").result() == http::status::not_acceptable);
}

BC_AUTO_TEST_CASE(native__configuration__no_faucet_key__null_faucet_address)
{
    const auto response = get_json("/v1/configuration?format=json");
    const auto& wallet = response.as_object().at("wallet").as_object();
    BC_REQUIRE(wallet.at("faucet_address").is_null());
    BC_REQUIRE_EQUAL(wallet.at("faucet_amount").as_int64(), 100'000);
    BC_REQUIRE_EQUAL(wallet.at("faucet_cooldown_minutes").as_int64(), 10);
    BC_REQUIRE_EQUAL(wallet.at("faucet_daily_limit").as_int64(), 10'000'000);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_faucet_tests, native_faucet_setup_fixture)

BC_AUTO_TEST_CASE(native__faucet__invalid_address__bad_request)
{
    BC_REQUIRE(post_response("/v1/faucet/invalid?format=json", "").result() == http::status::bad_request);
}

BC_AUTO_TEST_CASE(native__faucet__other_network_address__bad_request)
{
    BC_REQUIRE(post_response("/v1/faucet/tb1qw508d6qejxtdg4y5r3zarvary0c5xw7kxpjzsx?format=json", "").result() == http::status::bad_request);
}

BC_AUTO_TEST_CASE(native__faucet__unfunded__service_unavailable_faucet_unfunded)
{
    const auto response = post_response("/v1/faucet/" PAYEE_ADDRESS "?format=json", "");
    BC_REQUIRE(response.result() == http::status::service_unavailable);
    BC_REQUIRE_EQUAL(response.body(), "faucet_unfunded");
}

BC_AUTO_TEST_CASE(native__faucet__unfunded_twice__not_held_or_limited)
{
    BC_REQUIRE(post_response("/v1/faucet/" PAYEE_ADDRESS "?format=json", "").result() == http::status::service_unavailable);
    BC_REQUIRE_EQUAL(post_response("/v1/faucet/" PAYEE_ADDRESS "?format=json", "").body(), "faucet_unfunded");
}

BC_AUTO_TEST_CASE(native__faucet_balance__unfunded__zero)
{
    const auto response = get_json("/v1/faucet?format=json");
    const auto& balance = response.as_object();
    BC_REQUIRE_EQUAL(balance.at("address").as_string(), FAUCET_ADDRESS);
    BC_REQUIRE_EQUAL(balance.at("spendable").as_int64(), 0);
    BC_REQUIRE_EQUAL(balance.at("immature").as_int64(), 0);
    BC_REQUIRE_EQUAL(balance.at("unconfirmed").as_int64(), 0);
    BC_REQUIRE_EQUAL(balance.at("daily_paid").as_int64(), 0);
}

BC_AUTO_TEST_CASE(native__faucet_balance__text__zero)
{
    BC_REQUIRE_EQUAL(get_text("/v1/faucet?format=text"), "00");
}

BC_AUTO_TEST_CASE(native__ws_faucet_balance__unfunded__zero)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE_EQUAL(ws_get_json("/v1/faucet?format=json").as_object().at("spendable").as_int64(), 0);
}

BC_AUTO_TEST_CASE(native__ws_faucet__unfunded__faucet_unfunded)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/faucet/" PAYEE_ADDRESS "?format=json").find("faucet_unfunded") != std::string::npos);
}

BC_AUTO_TEST_CASE(native__configuration__faucet_key__faucet_address_without_key)
{
    const auto response = get_json("/v1/configuration?format=json");
    const auto& wallet = response.as_object().at("wallet").as_object();
    BC_REQUIRE_EQUAL(wallet.at("faucet_address").as_string(), FAUCET_ADDRESS);
    BC_REQUIRE(!wallet.contains("faucet_private_key"));
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_faucet_no_address_tests, native_faucet_no_address_setup_fixture)

BC_AUTO_TEST_CASE(native__faucet__address_index_disabled__not_implemented)
{
    BC_REQUIRE(post_response("/v1/faucet/" PAYEE_ADDRESS "?format=json", "").result() == http::status::not_implemented);
}

BC_AUTO_TEST_CASE(native__faucet_balance__address_index_disabled__not_implemented)
{
    BC_REQUIRE(get_response("/v1/faucet?format=json").result() == http::status::not_implemented);
}

BC_AUTO_TEST_SUITE_END()
