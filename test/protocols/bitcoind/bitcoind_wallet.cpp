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
#include "bitcoind_setup_fixture.hpp"

using namespace system;

namespace {

// Block 1 coinbase pays its key (p2pk).
#define BLOCK1_KEY "0496b538e853519c726a2c91e61ec11600ae1390813a627c66fb8be7947be63c52da7589379515d4e0a604f8141781e62294721166bf621e73a82cbf2342c858ee"
#define ABANDON_84_ZPUB "zpub6rFR7y4Q2AijBEqTUquhVz398htDFrtymD9xYYfG1m4wAcvPhXNfE3EfH1r1ADqtfSdVCToUG868RvUUkgDKf31mGDtKsAYz2oz2AGutZYs"
#define ABANDON_84_RECEIVE0 "bc1qcr8te4kr609gcawutmrza0j4xv80jy8z306fyu"
#define ABANDON_84_RECEIVE1 "bc1qnjg0jd8228aq7egyzacy8cys3knf9xvrerkf9g"
#define ABANDON_84_CHANGE0 "bc1q8c6fshw2dlwun7ekn9qwf37cu2rn755upcp6el"
#define MAINNET_M "xprv9s21ZrQH143K3QTDL4LXw2F7HEK3wJUD2nW2nRk4stbPy6cq3jPPqjiChkVvvNKmPGJxWUtg6LnF5kejMRNNU3TGtRBeJgk33yuGBxrMPHi"

int64_t code_of(const json::value& response) NOEXCEPT
{
    return response.at("error").at("code").as_int64();
}

std::string checked(const std::string& body) NOEXCEPT
{
    return body + "#" + wallet::descriptor::to_checksum(body);
}

std::string account_xpub() NOEXCEPT
{
    wallet::hd_public key{};
    auto type = wallet::script_type::invalid;
    wallet::account::decode(key, type, ABANDON_84_ZPUB, wallet::btc_mainnet);
    return key.encoded();
}

std::string receive() NOEXCEPT
{
    return checked("wpkh(" + account_xpub() + "/0/*)");
}

std::string change() NOEXCEPT
{
    return checked("wpkh(" + account_xpub() + "/1/*)");
}

std::string import(const std::string& desc, bool active=false,
    bool internal=false) NOEXCEPT
{
    return R"([[{"desc":")" + desc + R"(","timestamp":"now","active":)" +
        (active ? "true" : "false") + R"(,"internal":)" +
        (internal ? "true" : "false") + "}]]";
}

} // namespace

BC_FIXTURE_TEST_SUITE(bitcoind_wallet_tests, bitcoind_ten_block_setup_fixture)

// createwallet, loadwallet, unloadwallet, listwallets

BC_AUTO_TEST_CASE(bitcoind_wallet__createwallet__watch_only__name)
{
    const auto response = rpc("createwallet", R"(["w", true])");
    BC_REQUIRE_EQUAL(response.at("result").at("name").as_string(), "w");
}

BC_AUTO_TEST_CASE(bitcoind_wallet__createwallet__private_keys__wallet_error)
{
    BC_REQUIRE_EQUAL(code_of(rpc("createwallet", R"(["w"])")), -4);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__createwallet__passphrase__wallet_error)
{
    BC_REQUIRE_EQUAL(code_of(rpc("createwallet", R"(["w", true, false, "secret"])")), -4);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__createwallet__duplicate__wallet_error)
{
    rpc("createwallet", R"(["w", true])");
    const auto response = rpc("createwallet", R"(["w", true])");
    BC_REQUIRE_EQUAL(code_of(response), -4);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__listwallets__created__names)
{
    rpc("createwallet", R"(["a", true])");
    rpc("createwallet", R"(["b", true])");
    const auto response = rpc("listwallets");
    BC_REQUIRE_EQUAL(response.at("result").as_array().size(), 2u);
    BC_REQUIRE_EQUAL(response.at("result").at(0).as_string(), "a");
    BC_REQUIRE_EQUAL(response.at("result").at(1).as_string(), "b");
}

BC_AUTO_TEST_CASE(bitcoind_wallet__loadwallet__missing__wallet_not_found)
{
    BC_REQUIRE_EQUAL(code_of(rpc("loadwallet", R"(["w"])")), -18);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__unloadwallet__loaded__removed)
{
    rpc("createwallet", R"(["w", true])");
    const auto unloaded = rpc("unloadwallet", R"(["w"])");
    const auto listed = rpc("listwallets");
    BC_REQUIRE_EQUAL(unloaded.at("result").at("warning").as_string(), "");
    BC_REQUIRE(listed.at("result").as_array().empty());
}

// wallet selection

BC_AUTO_TEST_CASE(bitcoind_wallet__getbalances__no_wallet__wallet_not_found)
{
    BC_REQUIRE_EQUAL(code_of(rpc("getbalances")), -18);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__getwalletinfo__two_wallets__endpoint_selects)
{
    rpc("createwallet", R"(["a", true])");
    rpc("createwallet", R"(["b", true])");
    const auto root = rpc("getwalletinfo");
    const auto endpoint = wallet_rpc("b", "getwalletinfo");
    BC_REQUIRE_EQUAL(code_of(root), -19);
    BC_REQUIRE_EQUAL(endpoint.at("result").at("walletname").as_string(), "b");
    BC_REQUIRE(!endpoint.at("result").at("private_keys_enabled").as_bool());
    BC_REQUIRE_EQUAL(endpoint.at("result").at("lastprocessedblock").at("height").as_int64(), 9);
}

// importdescriptors, listdescriptors

BC_AUTO_TEST_CASE(bitcoind_wallet__importdescriptors__used_key__immature_balance)
{
    rpc("createwallet", R"(["w", true])");
    const auto imported = rpc("importdescriptors", import(checked("pk(" BLOCK1_KEY ")")));
    const auto balances = rpc("getbalances");
    const auto& mine = balances.at("result").at("mine");
    BC_REQUIRE(imported.at("result").at(0).at("success").as_bool());
    BC_REQUIRE_EQUAL(mine.at("immature").to_number<double>(), 50.0);
    BC_REQUIRE_EQUAL(mine.at("trusted").to_number<double>(), 0.0);
    BC_REQUIRE_EQUAL(mine.at("untrusted_pending").to_number<double>(), 0.0);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__importdescriptors__missing_checksum__invalid_address_or_key)
{
    rpc("createwallet", R"(["w", true])");
    const auto response = rpc("importdescriptors", import("pk(" BLOCK1_KEY ")"));
    BC_REQUIRE(!response.at("result").at(0).at("success").as_bool());
    BC_REQUIRE_EQUAL(response.at("result").at(0).at("error").at("code").as_int64(), -5);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__importdescriptors__private_key__wallet_error)
{
    rpc("createwallet", R"(["w", true])");
    const auto response = rpc("importdescriptors", import(checked("wpkh(" MAINNET_M "/0/*)")));
    BC_REQUIRE(!response.at("result").at(0).at("success").as_bool());
    BC_REQUIRE_EQUAL(response.at("result").at(0).at("error").at("code").as_int64(), -4);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__listdescriptors__imported__public_descriptor)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    const auto listed = rpc("listdescriptors");
    const auto secret = rpc("listdescriptors", "[true]");
    const auto& entry = listed.at("result").at("descriptors").at(0);
    BC_REQUIRE_EQUAL(entry.at("desc").as_string(), receive());
    BC_REQUIRE(entry.at("active").as_bool());
    BC_REQUIRE(!entry.at("internal").as_bool());
    BC_REQUIRE_EQUAL(code_of(secret), -4);
}

// getnewaddress, getrawchangeaddress, getaddressinfo

BC_AUTO_TEST_CASE(bitcoind_wallet__getnewaddress__active_receive__sequential)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    const auto first = rpc("getnewaddress");
    const auto second = rpc("getnewaddress");
    BC_REQUIRE_EQUAL(first.at("result").as_string(), ABANDON_84_RECEIVE0);
    BC_REQUIRE_EQUAL(second.at("result").as_string(), ABANDON_84_RECEIVE1);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__getrawchangeaddress__active_change__first_change)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(change(), true, true));
    const auto response = rpc("getrawchangeaddress");
    BC_REQUIRE_EQUAL(response.at("result").as_string(), ABANDON_84_CHANGE0);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__getnewaddress__no_active__keypool_ran_out)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive()));
    BC_REQUIRE_EQUAL(code_of(rpc("getnewaddress")), -12);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__getnewaddress__unknown_type__invalid_address_or_key)
{
    rpc("createwallet", R"(["w", true])");
    BC_REQUIRE_EQUAL(code_of(rpc("getnewaddress", R"(["", "bogus"])")), -5);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__getaddressinfo__receive__mine)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    const auto response = rpc("getaddressinfo", R"([")" ABANDON_84_RECEIVE0 R"("])");
    const auto& result = response.at("result");
    BC_REQUIRE(result.at("ismine").as_bool());
    BC_REQUIRE(!result.at("ischange").as_bool());
    BC_REQUIRE(result.at("iswitness").as_bool());
    BC_REQUIRE_EQUAL(result.at("parent_desc").as_string(), receive());
}

// listunspent, getbalance, rescanblockchain

BC_AUTO_TEST_CASE(bitcoind_wallet__listunspent__immature_coinbase__excluded)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(checked("pk(" BLOCK1_KEY ")")));
    const auto unspent = rpc("listunspent", "[0]");
    const auto balance = rpc("getbalance");
    BC_REQUIRE(unspent.at("result").as_array().empty());
    BC_REQUIRE_EQUAL(balance.at("result").to_number<double>(), 0.0);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__rescanblockchain__default__zero_to_top)
{
    rpc("createwallet", R"(["w", true])");
    const auto response = rpc("rescanblockchain");
    BC_REQUIRE_EQUAL(response.at("result").at("start_height").as_int64(), 0);
    BC_REQUIRE_EQUAL(response.at("result").at("stop_height").as_int64(), 9);
}

BC_AUTO_TEST_SUITE_END()
