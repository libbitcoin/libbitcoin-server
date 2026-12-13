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

// Block 1 coinbase pays its key (p2pk), with the parentheses url encoded.
#define BLOCK1_PK "pk%280496b538e853519c726a2c91e61ec11600ae1390813a627c66fb8be7947be63c52da7589379515d4e0a604f8141781e62294721166bf621e73a82cbf2342c858ee%29"
#define BLOCK3_PK "pk%280494b9d3e76c5b1629ecf97fff95d7a4bbdac87cc26099ada28066c6ff1eb9191223cd897194a08d0c2726c5747f1db49e8cf90e75dc3e3550ae9b30086f3cd5aa%29"
#define XPUB_A "xpub661MyMwAqRbcFWohJWt7PHsFEJfZAvw9ZxwQoDa4SoMgsDDM1T7WK3u9E4edkC4ugRnZ8E4xDZRpk8Rnts3Nbt97dPwT52CwBdDWroaZf8U"

// Block 1 coinbase output script hash, as an addr descriptor.
static std::string block1_key() NOEXCEPT
{
    const auto& output = *test::block1.transactions_ptr()->front()->outputs_ptr()->front();
    return "addr%28" + system::encode_hash(system::sha256_hash(output.script().to_data(false))) + "%29";
}

BC_FIXTURE_TEST_SUITE(native_tests, native_ten_block_setup_fixture)

// account
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__account__used_key__coinbase_tx)
{
    const auto response = get_json("/v1/account/" BLOCK1_PK "?format=json");
    const auto& txs = response.at("txs");
    BC_REQUIRE_EQUAL(response.at("descriptor").as_string(), "pk(0496b538e853519c726a2c91e61ec11600ae1390813a627c66fb8be7947be63c52da7589379515d4e0a604f8141781e62294721166bf621e73a82cbf2342c858ee)");
    BC_REQUIRE_EQUAL(response.at("height").to_number<uint64_t>(), 9u);
    BC_REQUIRE_EQUAL(txs.as_array().size(), 1u);
    BC_REQUIRE_EQUAL(txs.at(0).at("height").to_number<uint64_t>(), 1u);
    BC_REQUIRE(txs.at(0).at("coinbase").as_bool());
    BC_REQUIRE_EQUAL(txs.at(0).at("outputs").at(0).at("value").to_number<uint64_t>(), 5'000'000'000u);
    BC_REQUIRE_EQUAL(txs.at(0).at("outputs").at(0).at("address").as_string(), "cc0d7111befe9f24f1824c797e837c5cff2f8773901ccb9aca0372a2a6c48d34");
    BC_REQUIRE(txs.at(0).at("inputs").as_array().empty());
    BC_REQUIRE_EQUAL(response.at("branches").at(0).at("next_index").to_number<uint32_t>(), 1u);
    BC_REQUIRE_EQUAL(response.at("branches").at(0).at("used").to_number<uint64_t>(), 1u);
    BC_REQUIRE(response.at("conflicts").as_array().empty());
}

BC_AUTO_TEST_CASE(native__account__unused_ranged__one_branch)
{
    const auto response = get_json("/v1/account/wpkh(" XPUB_A "/0/*)?format=json");
    BC_REQUIRE_EQUAL(response.at("branches").as_array().size(), 1u);
    BC_REQUIRE(response.at("txs").as_array().empty());
}

BC_AUTO_TEST_CASE(native__account__invalid_descriptor__bad_request)
{
    BC_REQUIRE_EQUAL(get_status("/v1/account/wpkh(" XPUB_A "/0/*/*)?format=json"), http::status::bad_request);
}

BC_AUTO_TEST_CASE(native__account__maximum_gap__success)
{
    config_.server.native.maximum_gap = 20;
    BC_REQUIRE_EQUAL(get_status("/v1/account/wpkh(" XPUB_A "/0/*)?gap=20&format=json"), http::status::ok);
}

BC_AUTO_TEST_CASE(native__account__above_maximum_gap__bad_request)
{
    config_.server.native.maximum_gap = 20;
    BC_REQUIRE_EQUAL(get_status("/v1/account/wpkh(" XPUB_A "/0/*)?gap=21&format=json"), http::status::bad_request);
}

BC_AUTO_TEST_CASE(native__account__unbalanced__bad_request)
{
    BC_REQUIRE_EQUAL(get_status("/v1/account/wpkh(" XPUB_A "/0/*?format=json"), http::status::bad_request);
}

BC_AUTO_TEST_CASE(native__account__text__base16_data)
{
    const auto data = get_data("/v1/account/" BLOCK1_PK "?format=data");
    const auto text = get_text("/v1/account/" BLOCK1_PK "?format=text");
    BC_REQUIRE(!data.empty());
    BC_REQUIRE_EQUAL(text, system::encode_base16(data));
}

BC_AUTO_TEST_CASE(native__account__invalid_view__bad_request)
{
    BC_REQUIRE_EQUAL(get_status("/v1/account/" BLOCK1_PK "/bogus?format=json"), http::status::bad_request);
}

// wallet/confirmed, wallet/unconfirmed
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__account_confirmed__used_key__coinbase_tx)
{
    BC_REQUIRE_EQUAL(get_json("/v1/account/" BLOCK1_PK "/confirmed?format=json").at("txs").as_array().size(), 1u);
}

BC_AUTO_TEST_CASE(native__account_unconfirmed__used_key__empty)
{
    BC_REQUIRE(get_json("/v1/account/" BLOCK1_PK "/unconfirmed?format=json").at("txs").as_array().empty());
}

// wallet/balance
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__account_balance__used_key__coinbase_value)
{
    BC_REQUIRE_EQUAL(get_json("/v1/account/" BLOCK1_PK "/balance?format=json").to_number<uint64_t>(), 5'000'000'000u);
}

BC_AUTO_TEST_CASE(native__account__addr_script_hash__coinbase_tx)
{
    const auto response = get_json("/v1/account/" + block1_key() + "?format=json");
    BC_REQUIRE_EQUAL(response.at("txs").as_array().size(), 1u);
    BC_REQUIRE(response.at("branches").as_array().front().at("next_address").is_null());
    BC_REQUIRE_EQUAL(get_json("/v1/account/" + block1_key() + "/balance?format=json").to_number<uint64_t>(), 5'000'000'000u);
}

// wallet/subscribe
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__ws_account_subscribe__used_key__account)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE_EQUAL(ws_get_json("/v1/account/" BLOCK1_PK "/subscribe?format=json").at("txs").as_array().size(), 1u);
}

BC_AUTO_TEST_CASE(native__ws_account_subscribe__stop__empty)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/account/" BLOCK1_PK "/subscribe?stop=true").empty());
}

BC_AUTO_TEST_CASE(native__ws_account_subscribe__confirmed_touch__account_tx)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE_EQUAL(ws_get_json("/v1/account/" BLOCK1_PK "/subscribe?format=json").at("txs").as_array().size(), 1u);
    notify(node::chases::transaction{ query_.to_tx(test::block1.transactions_ptr()->front()->hash(false)).value });
    const auto notification = test::parse_json(system::to_string(ws_receive()));
    const auto& data = notification.at("data");
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "account");
    BC_REQUIRE_EQUAL(data.at("descriptor").as_string(), "pk(0496b538e853519c726a2c91e61ec11600ae1390813a627c66fb8be7947be63c52da7589379515d4e0a604f8141781e62294721166bf621e73a82cbf2342c858ee)");
    BC_REQUIRE_EQUAL(data.at("height").to_number<uint64_t>(), 9u);
    BC_REQUIRE_EQUAL(data.at("branches").at(0).at("used").to_number<uint64_t>(), 1u);
    BC_REQUIRE_EQUAL(data.at("txs").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(data.at("txs").at(0).at("hash").as_string(), system::encode_hash(test::block1.transactions_ptr()->front()->hash(false)));
    BC_REQUIRE_EQUAL(data.at("txs").at(0).at("height").to_number<uint64_t>(), 1u);
    BC_REQUIRE_EQUAL(data.at("txs").at(0).at("outputs").at(0).at("value").to_number<uint64_t>(), 5'000'000'000u);
    BC_REQUIRE(data.at("removed").as_array().empty());
}

BC_AUTO_TEST_CASE(native__ws_account_subscribe__unrelated_touch__not_notified)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE_EQUAL(ws_get_json("/v1/account/" BLOCK1_PK "/subscribe?format=json").at("txs").as_array().size(), 1u);
    notify(node::chases::transaction{ query_.to_tx(test::block2.transactions_ptr()->front()->hash(false)).value });
    notify(node::chases::transaction{ query_.to_tx(test::block1.transactions_ptr()->front()->hash(false)).value });
    BC_REQUIRE_EQUAL(test::parse_json(system::to_string(ws_receive())).at("data").at("txs").at(0).at("height").to_number<uint64_t>(), 1u);
}

BC_AUTO_TEST_CASE(native__ws_account_subscribe__reorganized__account_tx)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE_EQUAL(ws_get_json("/v1/account/" BLOCK1_PK "/subscribe?format=json").at("txs").as_array().size(), 1u);
    notify(node::chases::reorganized{ query_.to_header(test::block1.hash()).value });
    BC_REQUIRE_EQUAL(test::parse_json(system::to_string(ws_receive())).at("data").at("txs").at(0).at("hash").as_string(), system::encode_hash(test::block1.transactions_ptr()->front()->hash(false)));
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_account_unconfirmed_tests, native_unconfirmed_coinbase_setup_fixture)

BC_AUTO_TEST_CASE(native__ws_account_subscribe__unpooled_touch__removed)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_json("/v1/account/" BLOCK1_PK "/subscribe?format=json").at("txs").as_array().empty());
    notify(node::chases::transaction{ query_.to_tx(test::block1.transactions_ptr()->front()->hash(false)).value });
    const auto notification = test::parse_json(system::to_string(ws_receive()));
    const auto& data = notification.at("data");
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "account");
    BC_REQUIRE(data.at("txs").as_array().empty());
    BC_REQUIRE_EQUAL(data.at("removed").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(data.at("removed").at(0).at("hash").as_string(), system::encode_hash(test::block1.transactions_ptr()->front()->hash(false)));
    BC_REQUIRE_EQUAL(data.at("removed").at(0).at("reason").as_string(), "unknown");
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_account_pooled_tests, native_pooled_address_setup_fixture)

BC_AUTO_TEST_CASE(native__ws_account_subscribe__pooled_spend__unconfirmed_tx)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(!ws_get_json("/v1/account/" BLOCK3_PK "/subscribe?format=json").at("txs").as_array().empty());
    notify(node::chases::transaction{ query_.to_tx(test::mock_block11.transactions_ptr()->front()->hash(false)).value });
    const auto notification = test::parse_json(system::to_string(ws_receive()));
    const auto& data = notification.at("data");
    BC_REQUIRE_EQUAL(data.at("txs").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(data.at("txs").at(0).at("hash").as_string(), system::encode_hash(test::mock_block11.transactions_ptr()->front()->hash(false)));
    BC_REQUIRE(data.at("txs").at(0).at("height").is_null());
    BC_REQUIRE_EQUAL(data.at("txs").at(0).at("inputs").as_array().size(), 1u);
    BC_REQUIRE(data.at("removed").as_array().empty());
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_account_rival_tests, native_rival_address_setup_fixture)

// Both rivals pay the script, which owns neither input.
static std::string rival_target() NOEXCEPT
{
    const auto& output = *test::rival_low.outputs_ptr()->front();
    return "/v1/account/raw(" + system::encode_base16(output.script().to_data(false)) + ")?format=json";
}

BC_AUTO_TEST_CASE(native__account__rival_receipts__one_conflict)
{
    const auto response = get_json(rival_target());
    const auto& conflict = response.at("conflicts").at(0);
    const auto& txs = conflict.at("txs");
    const auto spent = system::encode_hash(test::block5.transactions_ptr()->front()->hash(false));
    BC_REQUIRE_EQUAL(response.at("txs").as_array().size(), 2u);
    BC_REQUIRE_EQUAL(response.at("conflicts").as_array().size(), 1u);
    BC_REQUIRE(conflict.at("complete").as_bool());
    BC_REQUIRE_EQUAL(txs.as_array().size(), 2u);
    BC_REQUIRE_EQUAL(txs.at(0).at("hash").as_string(), system::encode_hash(test::rival_low.hash(false)));
    BC_REQUIRE_EQUAL(txs.at(1).at("hash").as_string(), system::encode_hash(test::rival_high.hash(false)));
    BC_REQUIRE_EQUAL(txs.at(0).at("inputs").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(txs.at(0).at("inputs").at(0).at("hash").as_string(), spent);
    BC_REQUIRE_EQUAL(txs.at(0).at("inputs").at(0).at("index").to_number<uint32_t>(), 0u);
    BC_REQUIRE_EQUAL(txs.at(1).at("inputs").at(0).at("hash").as_string(), spent);
}

BC_AUTO_TEST_CASE(native__account__rival_receipts__outcomes)
{
    const auto response = get_json(rival_target());
    const auto& conflict = response.at("conflicts").at(0);
    const auto low = system::encode_hash(test::rival_low.hash(false));
    const auto high = system::encode_hash(test::rival_high.hash(false));
    BC_REQUIRE(conflict.at("exact").as_bool());
    BC_REQUIRE_EQUAL(conflict.at("pessimistic").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(conflict.at("pessimistic").at(0).as_string(), low);
    BC_REQUIRE_EQUAL(conflict.at("optimistic").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(conflict.at("optimistic").at(0).as_string(), high);
    BC_REQUIRE_EQUAL(conflict.at("expected").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(conflict.at("expected").at(0).as_string(), low);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_account_foreign_rival_tests, native_single_rival_setup_fixture)

static std::string receipt_target() NOEXCEPT
{
    const auto& output = *test::rival_low.outputs_ptr()->front();
    return "/v1/account/raw(" + system::encode_base16(output.script().to_data(false)) + ")/subscribe?format=json";
}

BC_AUTO_TEST_CASE(native__ws_account_subscribe__foreign_rival__conflict)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_json(receipt_target()).at("conflicts").as_array().empty());
    BC_REQUIRE(test::pool_tx(query_, test::rival_foreign, 10));
    notify(node::chases::transaction{ query_.to_tx(test::rival_foreign.hash(false)).value });
    const auto notification = test::parse_json(system::to_string(ws_receive()));
    const auto& data = notification.at("data");
    BC_REQUIRE_EQUAL(notification.at("notify").as_string(), "account");
    BC_REQUIRE(data.at("txs").as_array().empty());
    BC_REQUIRE(data.at("removed").as_array().empty());
    BC_REQUIRE_EQUAL(data.at("conflicts").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(data.at("conflicts").at(0).at("txs").as_array().size(), 2u);
}

BC_AUTO_TEST_SUITE_END()
