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

std::string param(const std::string& text) NOEXCEPT
{
    return R"([")" + text + R"("])";
}

std::string coinbase_txid(const chain::block& block) NOEXCEPT
{
    return encode_hash(block.transactions_ptr()->front()->hash(false));
}

std::string rival_raw() NOEXCEPT
{
    const auto& coinbase = *test::block5.transactions_ptr()->front();
    const auto& script = coinbase.outputs_ptr()->front()->script();
    return checked("raw(" + encode_base16(script.to_data(false)) + ")");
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

BC_AUTO_TEST_CASE(bitcoind_wallet__importdescriptors__range_end_above_32_bits__invalid_parameter)
{
    rpc("createwallet", R"(["w", true])");
    const auto response = rpc("importdescriptors", R"([[{"desc":")" + receive() + R"(","timestamp":"now","range":4294967296}]])");
    BC_REQUIRE(!response.at("result").at(0).at("success").as_bool());
    BC_REQUIRE_EQUAL(response.at("result").at(0).at("error").at("code").as_int64(), -8);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__importdescriptors__next_index_above_range__invalid_parameter)
{
    rpc("createwallet", R"(["w", true])");
    const auto response = rpc("importdescriptors", R"([[{"desc":")" + receive() + R"(","timestamp":"now","range":[0,9],"next_index":4294967296}]])");
    BC_REQUIRE(!response.at("result").at(0).at("success").as_bool());
    BC_REQUIRE_EQUAL(response.at("result").at(0).at("error").at("code").as_int64(), -8);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__importdescriptors__unranged_next_index__ignored)
{
    rpc("createwallet", R"(["w", true])");
    const auto response = rpc("importdescriptors", R"([[{"desc":")" + rival_raw() + R"(","timestamp":"now","next_index":5}]])");
    BC_REQUIRE(response.at("result").at(0).at("success").as_bool());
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

BC_AUTO_TEST_CASE(bitcoind_wallet__rescanblockchain__stop_height_above_domain__invalid_parameter)
{
    rpc("createwallet", R"(["w", true])");
    BC_REQUIRE_EQUAL(code_of(rpc("rescanblockchain", "[0, 1e300]")), -8);
}

// gettransaction, listtransactions, listsinceblock

BC_AUTO_TEST_CASE(bitcoind_wallet__gettransaction__immature_coinbase__details)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(checked("pk(" BLOCK1_KEY ")")));
    const auto response = rpc("gettransaction", param(coinbase_txid(test::block1)));
    const auto& result = response.at("result");
    const auto& detail = result.at("details").at(0);
    BC_REQUIRE_EQUAL(result.at("confirmations").as_int64(), 9);
    BC_REQUIRE(result.at("generated").as_bool());
    BC_REQUIRE_EQUAL(result.at("blockheight").as_int64(), 1);
    BC_REQUIRE_EQUAL(result.at("amount").to_number<double>(), 0.0);
    BC_REQUIRE(result.at("walletconflicts").as_array().empty());
    BC_REQUIRE_EQUAL(result.at("details").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(detail.at("category").as_string(), "immature");
    BC_REQUIRE_EQUAL(detail.at("amount").to_number<double>(), 50.0);
    BC_REQUIRE_EQUAL(detail.at("vout").as_int64(), 0);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__gettransaction__non_wallet__invalid_address_or_key)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(checked("pk(" BLOCK1_KEY ")")));
    BC_REQUIRE_EQUAL(code_of(rpc("gettransaction", param(coinbase_txid(test::block2)))), -5);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__listtransactions__immature_coinbase__one_entry)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(checked("pk(" BLOCK1_KEY ")")));
    const auto response = rpc("listtransactions");
    const auto& entry = response.at("result").at(0);
    BC_REQUIRE_EQUAL(response.at("result").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(entry.at("category").as_string(), "immature");
    BC_REQUIRE_EQUAL(entry.at("confirmations").as_int64(), 9);
    BC_REQUIRE_EQUAL(entry.at("txid").as_string(), coinbase_txid(test::block1));
}

BC_AUTO_TEST_CASE(bitcoind_wallet__listtransactions__negative_count__invalid_parameter)
{
    rpc("createwallet", R"(["w", true])");
    BC_REQUIRE_EQUAL(code_of(rpc("listtransactions", R"(["*", -1])")), -8);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__listsinceblock__default__all_to_top)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(checked("pk(" BLOCK1_KEY ")")));
    const auto response = rpc("listsinceblock");
    const auto best = rpc("getbestblockhash");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("transactions").as_array().size(), 1u);
    BC_REQUIRE(result.at("removed").as_array().empty());
    BC_REQUIRE_EQUAL(result.at("lastblock").as_string(), best.at("result").as_string());
}

BC_AUTO_TEST_CASE(bitcoind_wallet__listsinceblock__containing_block__excluded)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(checked("pk(" BLOCK1_KEY ")")));
    const auto response = rpc("listsinceblock", param(encode_hash(test::block1.hash())));
    BC_REQUIRE(response.at("result").at("transactions").as_array().empty());
}

BC_AUTO_TEST_CASE(bitcoind_wallet__listsinceblock__unknown_block__invalid_address_or_key)
{
    rpc("createwallet", R"(["w", true])");
    BC_REQUIRE_EQUAL(code_of(rpc("listsinceblock", param(encode_hash(null_hash)))), -5);
}

// getreceivedbyaddress, getreceivedbylabel, listreceivedbyaddress, listreceivedbylabel

BC_AUTO_TEST_CASE(bitcoind_wallet__getreceivedbyaddress__unused__zero)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    const auto response = rpc("getreceivedbyaddress", param(ABANDON_84_RECEIVE0));
    BC_REQUIRE_EQUAL(response.at("result").to_number<double>(), 0.0);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__getreceivedbyaddress__not_mine__wallet_error)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    BC_REQUIRE_EQUAL(code_of(rpc("getreceivedbyaddress", param(ABANDON_84_CHANGE0))), -4);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__getreceivedbylabel__star__invalid_label_name)
{
    rpc("createwallet", R"(["w", true])");
    BC_REQUIRE_EQUAL(code_of(rpc("getreceivedbylabel", param("*"))), -11);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__listreceivedbyaddress__labeled_empty__listed)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    rpc("getnewaddress", param("x"));
    const auto empty = rpc("listreceivedbyaddress", "[0, false]");
    const auto response = rpc("listreceivedbyaddress", "[0, true]");
    const auto& entry = response.at("result").at(0);
    BC_REQUIRE(empty.at("result").as_array().empty());
    BC_REQUIRE_EQUAL(response.at("result").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(entry.at("address").as_string(), ABANDON_84_RECEIVE0);
    BC_REQUIRE_EQUAL(entry.at("label").as_string(), "x");
    BC_REQUIRE_EQUAL(entry.at("amount").to_number<double>(), 0.0);
    BC_REQUIRE_EQUAL(entry.at("confirmations").as_int64(), 0);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__listreceivedbylabel__labeled_empty__listed)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    rpc("getnewaddress", param("x"));
    const auto response = rpc("listreceivedbylabel", "[0, true]");
    BC_REQUIRE_EQUAL(response.at("result").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(response.at("result").at(0).at("label").as_string(), "x");
}

// setlabel, listlabels, getaddressesbylabel

BC_AUTO_TEST_CASE(bitcoind_wallet__setlabel__not_mine__send_purpose)
{
    rpc("createwallet", R"(["w", true])");
    const auto set = rpc("setlabel", R"([")" ABANDON_84_CHANGE0 R"(", "y"])");
    const auto addresses = rpc("getaddressesbylabel", param("y"));
    const auto labels = rpc("listlabels");
    const auto receives = rpc("listlabels", param("receive"));
    BC_REQUIRE(set.at("result").is_null());
    BC_REQUIRE_EQUAL(addresses.at("result").at(ABANDON_84_CHANGE0).at("purpose").as_string(), "send");
    BC_REQUIRE_EQUAL(labels.at("result").at(0).as_string(), "y");
    BC_REQUIRE(receives.at("result").as_array().empty());
}

BC_AUTO_TEST_CASE(bitcoind_wallet__setlabel__star__invalid_label_name)
{
    rpc("createwallet", R"(["w", true])");
    BC_REQUIRE_EQUAL(code_of(rpc("setlabel", R"([")" ABANDON_84_CHANGE0 R"(", "*"])")), -11);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__getaddressesbylabel__missing__invalid_label_name)
{
    rpc("createwallet", R"(["w", true])");
    BC_REQUIRE_EQUAL(code_of(rpc("getaddressesbylabel", param("z"))), -11);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__listlabels__invalid_purpose__invalid_address_or_key)
{
    rpc("createwallet", R"(["w", true])");
    BC_REQUIRE_EQUAL(code_of(rpc("listlabels", param("bogus"))), -5);
}

BC_AUTO_TEST_CASE(bitcoind_wallet__getaddressinfo__labeled__labels)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    rpc("getnewaddress", param("x"));
    const auto response = rpc("getaddressinfo", param(ABANDON_84_RECEIVE0));
    BC_REQUIRE_EQUAL(response.at("result").at("labels").at(0).as_string(), "x");
}

BC_AUTO_TEST_CASE(bitcoind_wallet__importdescriptors__ranged_label__invalid_parameter)
{
    rpc("createwallet", R"(["w", true])");
    const auto response = rpc("importdescriptors", R"([[{"desc":")" + receive() + R"(","timestamp":"now","label":"x"}]])");
    BC_REQUIRE(!response.at("result").at(0).at("success").as_bool());
    BC_REQUIRE_EQUAL(response.at("result").at(0).at("error").at("code").as_int64(), -8);
}

// Address index disabled.

BC_FIXTURE_TEST_CASE(bitcoind_wallet__getwalletinfo__no_address_index__method_not_found, bitcoind_no_address_setup_fixture)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    BC_REQUIRE_EQUAL(code_of(rpc("getwalletinfo")), -32601);
}

BC_FIXTURE_TEST_CASE(bitcoind_wallet__getbalances__no_address_index__method_not_found, bitcoind_no_address_setup_fixture)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    BC_REQUIRE_EQUAL(code_of(rpc("getbalances")), -32601);
}

BC_FIXTURE_TEST_CASE(bitcoind_wallet__getbalance__no_address_index__method_not_found, bitcoind_no_address_setup_fixture)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    BC_REQUIRE_EQUAL(code_of(rpc("getbalance")), -32601);
}

BC_FIXTURE_TEST_CASE(bitcoind_wallet__listunspent__no_address_index__method_not_found, bitcoind_no_address_setup_fixture)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    BC_REQUIRE_EQUAL(code_of(rpc("listunspent")), -32601);
}

BC_FIXTURE_TEST_CASE(bitcoind_wallet__getnewaddress__no_address_index__method_not_found, bitcoind_no_address_setup_fixture)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    BC_REQUIRE_EQUAL(code_of(rpc("getnewaddress")), -32601);
}

BC_FIXTURE_TEST_CASE(bitcoind_wallet__getrawchangeaddress__no_address_index__method_not_found, bitcoind_no_address_setup_fixture)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(change(), true, true));
    BC_REQUIRE_EQUAL(code_of(rpc("getrawchangeaddress")), -32601);
}

BC_FIXTURE_TEST_CASE(bitcoind_wallet__getaddressinfo__no_address_index__method_not_found, bitcoind_no_address_setup_fixture)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    BC_REQUIRE_EQUAL(code_of(rpc("getaddressinfo", R"([")" ABANDON_84_RECEIVE0 R"("])")), -32601);
}

BC_FIXTURE_TEST_CASE(bitcoind_wallet__gettransaction__no_address_index__method_not_found, bitcoind_no_address_setup_fixture)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    BC_REQUIRE_EQUAL(code_of(rpc("gettransaction", param(coinbase_txid(test::block1)))), -32601);
}

BC_FIXTURE_TEST_CASE(bitcoind_wallet__listtransactions__no_address_index__method_not_found, bitcoind_no_address_setup_fixture)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    BC_REQUIRE_EQUAL(code_of(rpc("listtransactions")), -32601);
}

BC_FIXTURE_TEST_CASE(bitcoind_wallet__listsinceblock__no_address_index__method_not_found, bitcoind_no_address_setup_fixture)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    BC_REQUIRE_EQUAL(code_of(rpc("listsinceblock")), -32601);
}

BC_FIXTURE_TEST_CASE(bitcoind_wallet__getreceivedbyaddress__no_address_index__method_not_found, bitcoind_no_address_setup_fixture)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    BC_REQUIRE_EQUAL(code_of(rpc("getreceivedbyaddress", param(ABANDON_84_RECEIVE0))), -32601);
}

BC_FIXTURE_TEST_CASE(bitcoind_wallet__getreceivedbylabel__no_address_index__method_not_found, bitcoind_no_address_setup_fixture)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    BC_REQUIRE_EQUAL(code_of(rpc("getreceivedbylabel", param("x"))), -32601);
}

BC_FIXTURE_TEST_CASE(bitcoind_wallet__listreceivedbyaddress__no_address_index__method_not_found, bitcoind_no_address_setup_fixture)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    BC_REQUIRE_EQUAL(code_of(rpc("listreceivedbyaddress")), -32601);
}

BC_FIXTURE_TEST_CASE(bitcoind_wallet__listreceivedbylabel__no_address_index__method_not_found, bitcoind_no_address_setup_fixture)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    BC_REQUIRE_EQUAL(code_of(rpc("listreceivedbylabel")), -32601);
}

BC_FIXTURE_TEST_CASE(bitcoind_wallet__setlabel__no_address_index__method_not_found, bitcoind_no_address_setup_fixture)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    BC_REQUIRE_EQUAL(code_of(rpc("setlabel", R"([")" ABANDON_84_RECEIVE0 R"(", "x"])")), -32601);
}

BC_FIXTURE_TEST_CASE(bitcoind_wallet__listlabels__no_address_index__method_not_found, bitcoind_no_address_setup_fixture)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    BC_REQUIRE_EQUAL(code_of(rpc("listlabels")), -32601);
}

BC_FIXTURE_TEST_CASE(bitcoind_wallet__getaddressesbylabel__no_address_index__method_not_found, bitcoind_no_address_setup_fixture)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(receive(), true));
    BC_REQUIRE_EQUAL(code_of(rpc("getaddressesbylabel", param("x"))), -32601);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(bitcoind_wallet_rival_tests, bitcoind_rival_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_wallet__gettransaction__rival__walletconflicts)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(rival_raw()));
    const auto response = rpc("gettransaction", param(encode_hash(test::rival_low.hash(false))));
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("confirmations").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("walletconflicts").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(result.at("walletconflicts").at(0).as_string(), encode_hash(test::rival_high.hash(false)));
    BC_REQUIRE(result.at("mempoolconflicts").as_array().empty());
}

BC_AUTO_TEST_CASE(bitcoind_wallet__listtransactions__rivals__both_listed)
{
    rpc("createwallet", R"(["w", true])");
    rpc("importdescriptors", import(rival_raw()));
    const auto response = rpc("listtransactions");
    BC_REQUIRE_EQUAL(response.at("result").as_array().size(), 3u);
}

BC_AUTO_TEST_SUITE_END()
