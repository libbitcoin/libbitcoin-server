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

const auto block0 = encode_hash(test::block0_hash);
const auto block1 = encode_hash(test::block1_hash);
const auto block5 = encode_hash(test::block5_hash);
const auto block9 = encode_hash(test::block9_hash);

std::string hash_param(const hash_digest& hash) NOEXCEPT
{
    return "[\"" + encode_hash(hash) + "\"]";
}

std::string hash_param(const hash_digest& hash,
    const std::string& tail) NOEXCEPT
{
    return "[\"" + encode_hash(hash) + "\", " + tail + "]";
}

bool has_error(const system::json::value& response) NOEXCEPT
{
    return response.is_object() && response.as_object().contains("error") &&
        !response.at("error").is_null();
}

// Codes are the bitcoind wire values, not our enumeration.
bool has_code(const system::json::value& response, int64_t code) NOEXCEPT
{
    return has_error(response) &&
        response.at("error").at("code").as_int64() == code;
}

using method_code = std::tuple<std::string, std::string, int64_t>;
using method_params = std::pair<std::string, std::string>;

const std::vector<method_code> rejected_methods
{
    { "getblockfrompeer", R"(["",0])", -32601 },
    { "dumptxoutset", R"([""])", -32601 },
    { "loadtxoutset", R"([""])", -32601 },
    { "clearbanned", "[]", -20 },
    { "listbanned", "[]", -20 },
    { "setban", R"(["",""])", -20 },
    { "stop", "[]", -32601 },
    { "descriptorprocesspsbt", R"(["",[]])", -32601 },
    { "signrawtransactionwithkey", R"(["",[]])", -32601 },
    { "signmessagewithprivkey", R"(["",""])", -32601 }
};

std::string as_text(const system::json::value& value) NOEXCEPT
{
    return { value.as_string().c_str() };
}

const std::vector<method_params> scope_methods
{
    { "addconnection", R"(["","",false])" },
    { "addpeeraddress", R"(["",0])" },
    { "echo", "[]" },
    { "echoipc", R"([""])" },
    { "echojson", "[]" },
    { "estimaterawfee", R"([0])" },
    { "generate", "[]" },
    { "generateblock", R"(["",[]])" },
    { "generatetoaddress", R"([0,""])" },
    { "generatetodescriptor", R"([0,""])" },
    { "getmempoolfeeratediagram", "[]" },
    { "getorphantxs", "[]" },
    { "getrawaddrman", "[]" },
    { "invalidateblock", R"([""])" },
    { "mockscheduler", R"([0])" },
    { "reconsiderblock", R"([""])" },
    { "sendmsgtopeer", R"([0,"",""])" },
    { "setmocktime", R"([0])" },
    { "syncwithvalidationinterfacequeue", "[]" },
    { "abandontransaction", R"([""])" },
    { "abortrescan", "[]" },
    { "addhdkey", "[]" },
    { "backupwallet", R"([""])" },
    { "bumpfee", R"([""])" },
    { "createwalletdescriptor", R"([""])" },
    { "derivehdkey", R"([""])" },
    { "encryptwallet", R"([""])" },
    { "exportwatchonlywallet", R"([""])" },
    { "gethdkeys", "[]" },
    { "importprunedfunds", R"(["",""])" },
    { "keypoolrefill", "[]" },
    { "listaddressgroupings", "[]" },
    { "listlockunspent", "[]" },
    { "lockunspent", R"([false])" },
    { "migratewallet", "[]" },
    { "psbtbumpfee", R"([""])" },
    { "removeprunedfunds", R"([""])" },
    { "restorewallet", R"(["",""])" },
    { "send", R"([0])" },
    { "sendall", R"([[]])" },
    { "sendmany", "[]" },
    { "sendtoaddress", R"(["",0])" },
    { "setwalletflag", R"([""])" },
    { "signmessage", R"(["",""])" },
    { "signrawtransactionwithwallet", R"([""])" },
    { "simulaterawtransaction", "[]" },
    { "walletcreatefundedpsbt", "[]" },
    { "walletdisplayaddress", R"([""])" },
    { "walletlock", "[]" },
    { "walletpassphrase", R"(["",0])" },
    { "walletpassphrasechange", R"(["",""])" },
    { "walletprocesspsbt", R"([""])" },
    { "enumeratesigners", "[]" }
};

using interface_version = server::bitcoind::version;

// Methods introduced in v31, which do not exist at v30.
const std::vector<method_params> v31_methods
{
    { "abortprivatebroadcast", R"([""])" },
    { "getmempoolcluster", R"([""])" },
    { "getmempoolfeeratediagram", "[]" },
    { "getprivatebroadcastinfo", "[]" }
};

// Methods introduced in v32, which do not exist at v31 or v30.
const std::vector<method_params> v32_methods
{
    { "addhdkey", "[]" },
    { "derivehdkey", R"([""])" },
    { "exportasmap", R"([""])" },
    { "exportwatchonlywallet", R"([""])" },
    { "getopenrpcinfo", "[]" },
    { "rpc.discover", "[]" }
};

const std::vector<method_code> pending_methods
{
    { "getmempoolcluster", R"([""])", -33 },
    { "abortprivatebroadcast", R"([""])", -32601 },
    { "getprivatebroadcastinfo", "[]", -32601 },
    { "getprioritisedtransactions", "[]", -33 },
    { "prioritisetransaction", R"([""])", -33 }
};

} // namespace

BC_FIXTURE_TEST_SUITE(bitcoind_tests, bitcoind_ten_block_setup_fixture)

// blockchain
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockcount__ten_block_store__nine)
{
    const auto response = rpc("getblockcount");
    BC_REQUIRE(response.at("result").is_int64());
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getbestblockhash__ten_block_store__block9)
{
    const auto response = rpc("getbestblockhash");
    BC_REQUIRE_EQUAL(as_text(response.at("result")), block9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockhash__height_five__block5)
{
    const auto response = rpc("getblockhash", "[5]");
    BC_REQUIRE_EQUAL(as_text(response.at("result")), block5);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockhash__genesis__block0)
{
    const auto response = rpc("getblockhash", "[0]");
    BC_REQUIRE_EQUAL(as_text(response.at("result")), block0);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockheader__block9__no_transactions)
{
    const auto response = rpc("getblockheader", hash_param(test::block9_hash));
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(as_text(result.at("hash")), block9);
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), 9);
    BC_REQUIRE(!result.as_object().contains("tx"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__block9_verbosity1__txid_list)
{
    const auto response = rpc("getblock", hash_param(test::block9_hash, "1"));
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(as_text(result.at("hash")), block9);
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), 9);
    BC_REQUIRE(result.at("tx").is_array());
    BC_REQUIRE_EQUAL(result.at("tx").as_array().size(), 1u);
    BC_REQUIRE(result.at("tx").at(0).is_string());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__block9_verbosity2__tx_objects)
{
    const auto response = rpc("getblock", hash_param(test::block9_hash, "2"));
    const auto& tx = response.at("result").at("tx");
    BC_REQUIRE(tx.is_array());
    BC_REQUIRE(tx.at(0).is_object());
    BC_REQUIRE(tx.at(0).as_object().contains("txid"));
}

// Coinbase-only blocks carry no prevout context (no fee, no prevouts).
BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__block9_verbosity3__tx_objects)
{
    const auto response = rpc("getblock", hash_param(test::block9_hash, "3"));
    const auto& tx = response.at("result").at("tx");
    BC_REQUIRE(tx.is_array());
    BC_REQUIRE(tx.at(0).as_object().contains("txid"));
    BC_REQUIRE(!tx.at(0).as_object().contains("fee"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__spend_verbosity2__fee)
{
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));

    const auto response = rpc("getblock", hash_param(test::mock_block11.hash(), "2"));
    const auto& tx = response.at("result").at("tx");
    BC_REQUIRE(tx.at(0).as_object().contains("fee"));
    BC_REQUIRE(!tx.at(0).at("vin").at(0).as_object().contains("prevout"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawtransaction__spend_verbose__prevout)
{
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.set(test::mock_block11, database::context{ 0, 11, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block11.hash()), true));

    const auto txid = test::mock_block11.transactions_ptr()->front()->hash(false);
    const auto response = rpc("getrawtransaction", hash_param(txid, "2"));
    const auto& vin = response.at("result").at("vin").at(0);
    REQUIRE_NO_THROW_TRUE(vin.at("prevout").at("generated").as_bool());
    BC_REQUIRE_EQUAL(vin.at("prevout").at("height").as_int64(), 3);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__verbosity4__clamped_tx_objects)
{
    const auto response = rpc("getblock", hash_param(test::block9_hash, "4"));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").at("tx").at(0).is_object());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__negative_verbosity__clamped_hex)
{
    const auto response = rpc("getblock", hash_param(test::block9_hash, "-1"));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockheader__genesis__self_inclusive_mediantime)
{
    const auto response = rpc("getblockheader", hash_param(test::genesis.hash(), "true"));
    BC_REQUIRE_EQUAL(response.at("result").at("mediantime").as_int64(), 1231006505);
}

// The top block has no stored child context, so its mtp is promoted.
BC_AUTO_TEST_CASE(bitcoind_rpc__getblockheader__top__promoted_mediantime)
{
    const auto response = rpc("getblockheader", hash_param(test::block9_hash, "true"));
    BC_REQUIRE_EQUAL(response.at("result").at("mediantime").as_int64(), 1231471428);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockchaininfo__ten_block_store__expected)
{
    const auto response = rpc("getblockchaininfo");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(as_text(result.at("chain")), "main");
    BC_REQUIRE_EQUAL(result.at("blocks").as_int64(), 9);
    BC_REQUIRE(result.at("headers").is_int64());
    BC_REQUIRE_EQUAL(as_text(result.at("bestblockhash")), block9);
    BC_REQUIRE(result.as_object().contains("target"));
    BC_REQUIRE(result.at("warnings").is_array());
    BC_REQUIRE(result.at("initialblockdownload").is_bool());
    BC_REQUIRE(result.at("chainwork").is_string());
    BC_REQUIRE(result.at("size_on_disk").as_int64() > 0);
}

// Ten blocks at minimum difficulty: cumulative work is 10 * 0x0100010001.
BC_AUTO_TEST_CASE(bitcoind_rpc__getblockchaininfo__ten_block_store__chainwork)
{
    const auto response = rpc("getblockchaininfo");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(as_text(result.at("chainwork")), "0000000000000000000000000000000000000000000000000000000a000a000a");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__block9__chainwork)
{
    const auto response = rpc("getblock", hash_param(test::block9_hash, "1"));
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(as_text(result.at("chainwork")), "0000000000000000000000000000000000000000000000000000000a000a000a");
}

// The top header context has no taproot flags.
BC_AUTO_TEST_CASE(bitcoind_rpc__getblockchaininfo__bip9_softforks_taproot__not_yet_active__absent)
{
    const auto response = rpc("getblockchaininfo");
    const auto& result = response.at("result");
    BC_REQUIRE(result.as_object().contains("bip9_softforks"));
    BC_REQUIRE(!result.at("bip9_softforks").as_object().contains("taproot"));
    BC_REQUIRE(!result.as_object().contains("softforks"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxout__unspent_coinbase__output)
{
    const auto txid = test::block1.transactions_ptr()->front()->hash(false);
    const auto response = rpc("gettxout", hash_param(txid, "0"));
    const auto& result = response.at("result");
    BC_REQUIRE(result.is_object());
    BC_REQUIRE(result.as_object().contains("value"));
    BC_REQUIRE(result.as_object().contains("scriptPubKey"));

    // The coinbase is pay-to-public-key, which has a descriptor but no address.
    const auto& script = result.at("scriptPubKey").as_object();
    BC_REQUIRE_EQUAL(as_text(script.at("type")), "pubkey");
    BC_REQUIRE_EQUAL(as_text(script.at("desc")).find("pk(04"), 0u);
    BC_REQUIRE(as_text(script.at("asm")).ends_with(" OP_CHECKSIG"));
    BC_REQUIRE(!script.contains("address"));
    BC_REQUIRE(!script.contains("addresses"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxout__archived_unconfirmed__null)
{
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));

    const auto txid = test::mock_block10.transactions_ptr()->at(1)->hash(false);
    const auto response = rpc("gettxout", hash_param(txid, "0"));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_null());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxout__unknown__null)
{
    const auto response = rpc("gettxout", hash_param(null_hash, "0"));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_null());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxout__not_hash__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("gettxout", "[\"nothex\", 0]"), -8));
}

// blockchain validation
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__not_hash__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("getblock", "[\"nothex\"]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__fractional_verbosity__misc_error)
{
    BC_REQUIRE(has_code(rpc("getblock", hash_param(test::block9_hash, "1.5")), -1));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__true_verbosity__txid_list)
{
    const auto response = rpc("getblock", hash_param(test::block9_hash, "true"));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").at("tx").at(0).is_string());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__false_verbosity__hex)
{
    const auto response = rpc("getblock", hash_param(test::block9_hash, "false"));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__integral_verbosity__hex)
{
    const auto response = rpc("getblock", hash_param(test::block9_hash, "0.0"));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__string_verbosity__type_error)
{
    BC_REQUIRE(has_code(rpc("getblock", hash_param(test::block9_hash, "\"1\"")), -3));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__named_verbose__hex)
{
    const auto response = rpc("getblock", "{\"blockhash\":\"" + block9 + "\",\"verbose\":0}");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__named_verbosity__hex)
{
    const auto response = rpc("getblock", "{\"blockhash\":\"" + block9 + "\",\"verbosity\":false}");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__misnamed_optional__invalid_parameter)
{
    const auto response = rpc("getblock", "{\"blockhash\":\"" + block9 + "\",\"verbosty\":0}");
    BC_REQUIRE_MESSAGE(has_code(response, -8), serialize(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__both_aliases__invalid_parameter)
{
    const auto response = rpc("getblock", "{\"blockhash\":\"" + block9 + "\",\"verbose\":0,\"verbosity\":0}");
    BC_REQUIRE_MESSAGE(has_code(response, -8), serialize(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__unknown__invalid_address)
{
    const std::string unknown(64, '1');
    BC_REQUIRE(has_code(rpc("getblock", "[\"" + unknown + "\"]"), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockfilter__genesis__chained_header)
{
    const auto response = rpc("getblockfilter", hash_param(test::block0_hash, "\"basic\""));
    const auto& result = response.at("result");

    data_chunk filter{};
    BC_REQUIRE(decode_base16(filter, as_text(result.at("filter"))));
    BC_REQUIRE(!filter.empty());

    const auto expected = bitcoin_hash(splice(bitcoin_hash(filter), null_hash));
    BC_REQUIRE_EQUAL(as_text(result.at("header")), encode_hash(expected));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockfilter__unknown_type__invalid_address)
{
    BC_REQUIRE(has_code(rpc("getblockfilter", hash_param(test::block0_hash, "\"extended\"")), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockfilter__not_hash__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("getblockfilter", "[\"nothex\", \"basic\"]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockhash__negative__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("getblockhash", "[-1]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockhash__above_top__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("getblockhash", "[10]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockheader__not_verbose__hex)
{
    const auto response = rpc("getblockheader", hash_param(test::block9_hash, "false"));
    BC_REQUIRE_EQUAL(as_text(response.at("result")), encode_base16(test::header9_data));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockheader__not_hash__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("getblockheader", "[\"nothex\"]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockheader__unknown__invalid_address)
{
    const std::string unknown(64, '1');
    BC_REQUIRE(has_code(rpc("getblockheader", "[\"" + unknown + "\"]"), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockstats__not_hash__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("getblockstats", "[\"nothex\"]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockstats__negative_height__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("getblockstats", "[-1]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockstats__boolean__type_error)
{
    BC_REQUIRE(has_code(rpc("getblockstats", "[true]"), -3));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockstats__above_top__invalid_address)
{
    BC_REQUIRE(has_code(rpc("getblockstats", "[10]"), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockstats__numeric_stat__type_error)
{
    BC_REQUIRE(has_code(rpc("getblockstats", "[1, [1]]"), -3));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getchaintxstats__not_hash__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("getchaintxstats", "[1, \"nothex\"]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getchaintxstats__unknown__invalid_address)
{
    const std::string unknown(64, '1');
    BC_REQUIRE(has_code(rpc("getchaintxstats", "[1, \"" + unknown + "\"]"), -5));
}

// rawtransactions
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawtransaction__coinbase_raw__hex)
{
    const auto txid = test::block1.transactions_ptr()->front()->hash(false);
    const auto response = rpc("getrawtransaction", hash_param(txid, "0"));
    BC_REQUIRE(response.at("result").is_string());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawtransaction__coinbase_verbose__context)
{
    const auto txid = test::block1.transactions_ptr()->front()->hash(false);
    const auto response = rpc("getrawtransaction", hash_param(txid, "1"));
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(as_text(result.at("txid")), encode_hash(txid));
    BC_REQUIRE(result.at("vin").is_array());
    BC_REQUIRE(result.at("vout").is_array());
    BC_REQUIRE_EQUAL(as_text(result.at("blockhash")), block1);
    BC_REQUIRE_EQUAL(result.at("confirmations").as_int64(), 9);
}

// A coinbase has no prevouts, so fee and prevout context are omitted.
BC_AUTO_TEST_CASE(bitcoind_rpc__getrawtransaction__coinbase_verbosity_two__no_fee)
{
    const auto txid = test::block1.transactions_ptr()->front()->hash(false);
    const auto response = rpc("getrawtransaction", hash_param(txid, "2"));
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(as_text(result.at("txid")), encode_hash(txid));
    BC_REQUIRE(!result.as_object().contains("fee"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawtransaction__true_verbosity__object)
{
    const auto txid = test::block1.transactions_ptr()->front()->hash(false);
    const auto response = rpc("getrawtransaction", hash_param(txid, "true"));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawtransaction__named_verbose__object)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto response = rpc("getrawtransaction", "{\"txid\":\"" + txid + "\",\"verbose\":true}");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawtransaction__excess_verbosity__clamped_verbose)
{
    const auto txid = test::block1.transactions_ptr()->front()->hash(false);
    const auto response = rpc("getrawtransaction", hash_param(txid, "3"));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").at("vin").is_array());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawtransaction__negative_verbosity__clamped_hex)
{
    const auto txid = test::block1.transactions_ptr()->front()->hash(false);
    const auto response = rpc("getrawtransaction", hash_param(txid, "-1"));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawtransaction__unknown_txid__error)
{
    const auto response = rpc("getrawtransaction", hash_param(null_hash, "1"));
    BC_REQUIRE(has_error(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawtransaction__not_hash__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("getrawtransaction", "[\"nothex\"]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawtransaction__fractional_verbose__misc_error)
{
    const auto txid = test::block1.transactions_ptr()->front()->hash(false);
    BC_REQUIRE(has_code(rpc("getrawtransaction", hash_param(txid, "1.5")), -1));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__decoderawtransaction__not_transaction__deserialization_error)
{
    BC_REQUIRE(has_code(rpc("decoderawtransaction", "[\"0000\"]"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__testmempoolaccept__numeric__type_error)
{
    BC_REQUIRE(has_code(rpc("testmempoolaccept", "[[1]]"), -3));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__testmempoolaccept__not_transaction__deserialization_error)
{
    BC_REQUIRE(has_code(rpc("testmempoolaccept", "[[\"0000\"]]"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__testmempoolaccept__string_maxfeerate__accepted)
{
    BC_REQUIRE(has_code(rpc("testmempoolaccept", "[[\"0000\"], \"0.1\"]"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__testmempoolaccept__invalid_maxfeerate__type_error)
{
    BC_REQUIRE(has_code(rpc("testmempoolaccept", "[[\"0000\"], \"x\"]"), -3));
    BC_REQUIRE(has_code(rpc("testmempoolaccept", "[[\"0000\"], 0.123456789]"), -3));
    BC_REQUIRE(has_code(rpc("testmempoolaccept", "[[\"0000\"], -1]"), -3));
    BC_REQUIRE(has_code(rpc("testmempoolaccept", "[[\"0000\"], true]"), -3));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__sendrawtransaction__string_amounts__accepted)
{
    BC_REQUIRE(has_code(rpc("sendrawtransaction", "[\"nothex\", \"0.1\", \"0\"]"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__sendrawtransaction__invalid_maxburnamount__type_error)
{
    BC_REQUIRE(has_code(rpc("sendrawtransaction", "[\"nothex\", 0.1, \"x\"]"), -3));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__submitpackage__invalid_maxfeerate__type_error)
{
    BC_REQUIRE(has_code(rpc("submitpackage", "[[\"0000\"], \"x\"]"), -3));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinerawtransaction__not_transaction__deserialization_error)
{
    BC_REQUIRE(has_code(rpc("combinerawtransaction", "[[\"0000\"]]"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__sendrawtransaction__invalid_hex__error)
{
    const auto response = rpc("sendrawtransaction", "[\"nothex\"]");
    BC_REQUIRE(has_error(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__sendrawtransaction__malformed__error)
{
    const auto response = rpc("sendrawtransaction", "[\"00\"]");
    BC_REQUIRE_MESSAGE(has_code(response, -22), response);
    BC_REQUIRE_EQUAL(response.at("error").at("message").as_string(), "TX decode failed. Make sure the tx has at least one input.");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__sendrawtransaction__confirmed_unspent__verify_already_in_utxo_set)
{
    const auto tx0 = encode_base16(test::genesis.transactions_ptr()->front()->to_data(true));
    const auto response = rpc("sendrawtransaction", "[\"" + tx0 + "\"]");
    BC_REQUIRE_MESSAGE(has_code(response, -27), response);
    BC_REQUIRE_EQUAL(response.at("error").at("message").as_string(), "Transaction outputs already in utxo set");
}

// control, mining, rawtransactions, util
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(bitcoind_rpc__help__default__implemented_method_list)
{
    const auto response = rpc("help");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_NE(as_text(response.at("result")).find("getblockcount"), std::string::npos);
    BC_REQUIRE_EQUAL(as_text(response.at("result")).find("pruneblockchain"), std::string::npos);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getnetworkhashps__default__number)
{
    const auto response = rpc("getnetworkhashps");
    BC_REQUIRE(response.at("result").is_double() || response.at("result").is_int64());
}

// Work over the window divided by its timestamp span (early 2009 blocks).
BC_AUTO_TEST_CASE(bitcoind_rpc__getnetworkhashps__nine_block_window__positive)
{
    const auto response = rpc("getnetworkhashps", "[9, 9]");
    BC_REQUIRE(response.at("result").as_double() > 0.0);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getnetworkhashps__genesis_height__zero_window)
{
    const auto response = rpc("getnetworkhashps", "[120, 0]");
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), 0);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getnetworkhashps__nine_block_window__work_over_timespan)
{
    const auto work = (test::genesis.header().proof() * 9u).convert_to<double>();
    const auto span = test::block9.header().timestamp() - test::genesis.header().timestamp();
    const auto response = rpc("getnetworkhashps", "[9, 9]");
    BC_REQUIRE_EQUAL(response.at("result").as_double(), work / span);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getnetworkhashps__since_retarget__clamped_to_height)
{
    const auto window = rpc("getnetworkhashps", "[9, 9]");
    const auto retarget = rpc("getnetworkhashps", "[0]");
    BC_REQUIRE_EQUAL(retarget.at("result").as_double(), window.at("result").as_double());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getnetworkhashps__fractional_height__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("getnetworkhashps", "[9, 1.5]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getnetworkhashps__fractional_window__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("getnetworkhashps", "[1.5]"), -8));
}

// currentblockweight/currentblocktx omitted (no block ever assembled).
BC_AUTO_TEST_CASE(bitcoind_rpc__getmininginfo__ten_block_store__expected)
{
    const auto response = rpc("getmininginfo");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("blocks").as_int64(), 9);
    BC_REQUIRE_EQUAL(result.at("difficulty").as_double(), 1.0);
    BC_REQUIRE_EQUAL(result.at("pooledtx").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("blockmintxfee").as_double(), 0.0);
    BC_REQUIRE_EQUAL(as_text(result.at("chain")), "main");
    BC_REQUIRE(!result.as_object().contains("currentblockweight"));
    BC_REQUIRE_EQUAL(result.at("next").at("height").as_int64(), 10);
    BC_REQUIRE_EQUAL(result.at("next").at("difficulty").as_double(), 1.0);
    BC_REQUIRE(result.at("warnings").as_array().empty());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmininginfo__ten_block_store__default_network_hash_ps)
{
    const auto info = rpc("getmininginfo");
    const auto rate = rpc("getnetworkhashps");
    BC_REQUIRE(rate.at("result").as_double() > 0.0);
    BC_REQUIRE_EQUAL(info.at("result").at("networkhashps").as_double(), rate.at("result").as_double());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__one_in_one_out__hex)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto response = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": 0.001}]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__amount__exact_satoshis)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto created = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": 83052.07783498}]");
    const auto decoded = rpc("decoderawtransaction", "[\"" + std::string{ as_text(created.at("result")) } + "\"]");
    BC_REQUIRE_EQUAL(decoded.at("result").at("vout").at(0).at("value").as_double(), 83052.07783498);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__string_amount__exact_satoshis)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto created = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": \"83052.07783498\"}]");
    const auto decoded = rpc("decoderawtransaction", "[\"" + std::string{ as_text(created.at("result")) } + "\"]");
    BC_REQUIRE_EQUAL(decoded.at("result").at("vout").at(0).at("value").as_double(), 83052.07783498);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__inexact_amount__type_error)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto response = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": \"0.000000001\"}]");
    BC_REQUIRE_MESSAGE(has_code(response, -3), response);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__excess_amount__error)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto response = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": 21000001}]");
    BC_REQUIRE_MESSAGE(has_code(response, -3), response);
}

// combinerawtransaction

BC_AUTO_TEST_CASE(bitcoind_rpc__combinerawtransaction__no_transactions__invalid_parameter)
{
    // 'txs' is one positional arg that is itself an array: [[...]].
    const auto response = rpc("combinerawtransaction", "[[]]");
    BC_REQUIRE(has_code(response, -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinerawtransaction__invalid_hex__deserialization)
{
    const auto response = rpc("combinerawtransaction", R"([["not-hex"]])");
    BC_REQUIRE(has_code(response, -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinerawtransaction__unknown_input__verify_error)
{
    using namespace chain;
    const transaction tx
    {
        1,
        inputs{ input{ point{ one_hash, 0 }, script{}, witness{}, 0xffffffff } },
        outputs{ output{ 1, script{ script::to_pay_key_hash_pattern(short_hash{}) } } },
        0
    };

    const auto hex = encode_base16(tx.to_data(true));
    const auto response = rpc("combinerawtransaction", R"([[")" + hex + R"("]])");
    BC_REQUIRE(has_code(response, -25));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinerawtransaction__key_hash_variants__endorsing_candidate)
{
    using namespace chain;
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));

    // The found_address p2kh output of mock_block10's second transaction.
    const point prevout{ test::mock_block10.transactions_ptr()->at(1)->hash(false), 0 };
    const output out{ 1, script{ script::to_pay_key_hash_pattern(short_hash{}) } };
    const script endorsing{ operations{ { data_chunk(71, 0x30), false }, { data_chunk(33, 0x02), false } } };

    const transaction unsigned_tx{ 1, inputs{ input{ prevout, script{}, witness{}, 0xffffffff } }, outputs{ out }, 0 };
    const transaction signed_tx{ 1, inputs{ input{ prevout, endorsing, witness{}, 0xffffffff } }, outputs{ out }, 0 };

    // The unsigned variant is the base, the endorsing candidate is taken.
    const auto params = R"([[")" + encode_base16(unsigned_tx.to_data(true)) + R"(",")" + encode_base16(signed_tx.to_data(true)) + R"("]])";
    const auto response = rpc("combinerawtransaction", params);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(as_text(response.at("result")), encode_base16(signed_tx.to_data(true)));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinerawtransaction__multisig_partials__merged_in_key_order)
{
    using namespace chain;
    const ec_secret secret1{ { 0x01 } };
    const ec_secret secret2{ { 0x02 } };
    const ec_secret secret3{ { 0x03 } };
    ec_compressed point1{};
    ec_compressed point2{};
    ec_compressed point3{};
    BC_REQUIRE(secret_to_public(point1, secret1));
    BC_REQUIRE(secret_to_public(point2, secret2));
    BC_REQUIRE(secret_to_public(point3, secret3));

    // A block paying 2-of-3 multisig of the derived keys, confirmed at 10.
    constexpr uint64_t value = 100'000'000;
    const script multisig{ script::to_pay_multisig_pattern(2, ec_compresseds{ point1, point2, point3 }) };
    const block block10
    {
        header{ 0x31323334, test::block9_hash, hash_digest{ 0x10, 0xcc }, 0x41424344, 0x51525354, 0x61626364 },
        transactions{ transaction{ 1, inputs{ input{ point{}, script{}, witness{}, 0x01 } }, outputs{ output{ value, multisig } }, 0 } }
    };

    BC_REQUIRE(query_.set(block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(block10.hash()), true));

    // A spend of the multisig output, endorsed separately by two keys.
    const point prevout{ block10.transactions_ptr()->front()->hash(false), 0 };
    const output out{ 1, script{ script::to_pay_key_hash_pattern(short_hash{}) } };
    const transaction spend{ 1, inputs{ input{ prevout, script{}, witness{}, 0xffffffff } }, outputs{ out }, 0 };

    endorsement endorse1{};
    endorsement endorse2{};
    BC_REQUIRE(spend.create_endorsement(endorse1, secret1, multisig, 0, value, coverage::hash_all, script_version::unversioned, flags::no_rules));
    BC_REQUIRE(spend.create_endorsement(endorse2, secret2, multisig, 0, value, coverage::hash_all, script_version::unversioned, flags::no_rules));

    const script partial1{ operations{ { opcode::push_size_0 }, { data_chunk{ endorse1 }, false } } };
    const script partial2{ operations{ { opcode::push_size_0 }, { data_chunk{ endorse2 }, false } } };
    const transaction variant1{ 1, inputs{ input{ prevout, partial1, witness{}, 0xffffffff } }, outputs{ out }, 0 };
    const transaction variant2{ 1, inputs{ input{ prevout, partial2, witness{}, 0xffffffff } }, outputs{ out }, 0 };

    // Passed in reverse to show ordering is by key position, not variant.
    const auto params = R"([[")" + encode_base16(variant2.to_data(true)) + R"(",")" + encode_base16(variant1.to_data(true)) + R"("]])";
    const auto response = rpc("combinerawtransaction", params);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());

    data_chunk data{};
    BC_REQUIRE(decode_base16(data, as_text(response.at("result"))));

    const transaction merged{ data, true };
    BC_REQUIRE(merged.is_valid());

    const auto& ops = merged.inputs_ptr()->front()->script().ops();
    BC_REQUIRE_EQUAL(ops.size(), 3u);
    BC_REQUIRE(ops.at(1).data() == endorse1);
    BC_REQUIRE(ops.at(2).data() == endorse2);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinerawtransaction__multisig_partial__padded_empty)
{
    using namespace chain;
    const ec_secret secret1{ { 0x01 } };
    const ec_secret secret2{ { 0x02 } };
    const ec_secret secret3{ { 0x03 } };
    ec_compressed point1{};
    ec_compressed point2{};
    ec_compressed point3{};
    BC_REQUIRE(secret_to_public(point1, secret1));
    BC_REQUIRE(secret_to_public(point2, secret2));
    BC_REQUIRE(secret_to_public(point3, secret3));

    // A block paying 2-of-3 multisig of the derived keys, confirmed at 10.
    constexpr uint64_t value = 100'000'000;
    const script multisig{ script::to_pay_multisig_pattern(2, ec_compresseds{ point1, point2, point3 }) };
    const block block10
    {
        header{ 0x31323334, test::block9_hash, hash_digest{ 0x10, 0xcc }, 0x41424344, 0x51525354, 0x61626364 },
        transactions{ transaction{ 1, inputs{ input{ point{}, script{}, witness{}, 0x01 } }, outputs{ output{ value, multisig } }, 0 } }
    };

    BC_REQUIRE(query_.set(block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(block10.hash()), true));

    // A spend of the multisig output, endorsed by the second key only.
    const point prevout{ block10.transactions_ptr()->front()->hash(false), 0 };
    const output out{ 1, script{ script::to_pay_key_hash_pattern(short_hash{}) } };
    const transaction spend{ 1, inputs{ input{ prevout, script{}, witness{}, 0xffffffff } }, outputs{ out }, 0 };

    endorsement endorse2{};
    BC_REQUIRE(spend.create_endorsement(endorse2, secret2, multisig, 0, value, coverage::hash_all, script_version::unversioned, flags::no_rules));

    const script partial2{ operations{ { opcode::push_size_0 }, { data_chunk{ endorse2 }, false } } };
    const transaction variant2{ 1, inputs{ input{ prevout, partial2, witness{}, 0xffffffff } }, outputs{ out }, 0 };

    const auto params = R"([[")" + encode_base16(spend.to_data(true)) + R"(",")" + encode_base16(variant2.to_data(true)) + R"("]])";
    const auto response = rpc("combinerawtransaction", params);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    data_chunk data{};
    BC_REQUIRE(decode_base16(data, as_text(response.at("result"))));

    const transaction merged{ data, true };
    BC_REQUIRE(merged.is_valid());

    // bitcoind: [0, endorse2, 0] for one of two required endorsements.
    const auto& ops = merged.inputs_ptr()->front()->script().ops();
    BC_REQUIRE_EQUAL(ops.size(), 3u);
    BC_REQUIRE(ops.at(0).code() == opcode::push_size_0);
    BC_REQUIRE(ops.at(1).data() == endorse2);
    BC_REQUIRE(ops.at(2).code() == opcode::push_size_0);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinerawtransaction__multisig_partial_two_missing__padded_one_empty)
{
    using namespace chain;
    const ec_secret secret1{ { 0x01 } };
    const ec_secret secret2{ { 0x02 } };
    const ec_secret secret3{ { 0x03 } };
    const ec_secret secret4{ { 0x04 } };
    const ec_secret secret5{ { 0x05 } };
    ec_compressed point1{};
    ec_compressed point2{};
    ec_compressed point3{};
    ec_compressed point4{};
    ec_compressed point5{};
    BC_REQUIRE(secret_to_public(point1, secret1));
    BC_REQUIRE(secret_to_public(point2, secret2));
    BC_REQUIRE(secret_to_public(point3, secret3));
    BC_REQUIRE(secret_to_public(point4, secret4));
    BC_REQUIRE(secret_to_public(point5, secret5));

    // A block paying 3-of-5 multisig of the derived keys, confirmed at 10.
    constexpr uint64_t value = 100'000'000;
    const script multisig{ script::to_pay_multisig_pattern(3, ec_compresseds{ point1, point2, point3, point4, point5 }) };
    const block block10
    {
        header{ 0x31323334, test::block9_hash, hash_digest{ 0x10, 0xcc }, 0x41424344, 0x51525354, 0x61626364 },
        transactions{ transaction{ 1, inputs{ input{ point{}, script{}, witness{}, 0x01 } }, outputs{ output{ value, multisig } }, 0 } }
    };

    BC_REQUIRE(query_.set(block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(block10.hash()), true));

    // A spend of the multisig output, endorsed by the fourth key only.
    const point prevout{ block10.transactions_ptr()->front()->hash(false), 0 };
    const output out{ 1, script{ script::to_pay_key_hash_pattern(short_hash{}) } };
    const transaction spend{ 1, inputs{ input{ prevout, script{}, witness{}, 0xffffffff } }, outputs{ out }, 0 };

    endorsement endorse4{};
    BC_REQUIRE(spend.create_endorsement(endorse4, secret4, multisig, 0, value, coverage::hash_all, script_version::unversioned, flags::no_rules));

    const script partial4{ operations{ { opcode::push_size_0 }, { data_chunk{ endorse4 }, false } } };
    const transaction variant4{ 1, inputs{ input{ prevout, partial4, witness{}, 0xffffffff } }, outputs{ out }, 0 };

    const auto params = R"([[")" + encode_base16(spend.to_data(true)) + R"(",")" + encode_base16(variant4.to_data(true)) + R"("]])";
    const auto response = rpc("combinerawtransaction", params);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    data_chunk data{};
    BC_REQUIRE(decode_base16(data, as_text(response.at("result"))));

    const transaction merged{ data, true };
    BC_REQUIRE(merged.is_valid());

    // bitcoind: [0, endorse4, 0], one empty push for two missing endorsements.
    const auto& ops = merged.inputs_ptr()->front()->script().ops();
    BC_REQUIRE_EQUAL(ops.size(), 3u);
    BC_REQUIRE(ops.at(0).code() == opcode::push_size_0);
    BC_REQUIRE(ops.at(1).data() == endorse4);
    BC_REQUIRE(ops.at(2).code() == opcode::push_size_0);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinerawtransaction__script_hash_multisig_partials__merged_with_redeem_script)
{
    using namespace chain;
    const ec_secret secret1{ { 0x01 } };
    const ec_secret secret2{ { 0x02 } };
    const ec_secret secret3{ { 0x03 } };
    ec_compressed point1{};
    ec_compressed point2{};
    ec_compressed point3{};
    BC_REQUIRE(secret_to_public(point1, secret1));
    BC_REQUIRE(secret_to_public(point2, secret2));
    BC_REQUIRE(secret_to_public(point3, secret3));

    // A block paying p2sh of 2-of-3 multisig of the derived keys, confirmed at 10.
    constexpr uint64_t value = 100'000'000;
    const script multisig{ script::to_pay_multisig_pattern(2, ec_compresseds{ point1, point2, point3 }) };
    const auto redeem = multisig.to_data(false);
    const script pay{ script::to_pay_script_hash_pattern(bitcoin_short_hash(redeem)) };
    const block block10
    {
        header{ 0x31323334, test::block9_hash, hash_digest{ 0x10, 0xdd }, 0x41424344, 0x51525354, 0x61626364 },
        transactions{ transaction{ 1, inputs{ input{ point{}, script{}, witness{}, 0x01 } }, outputs{ output{ value, pay } }, 0 } }
    };

    BC_REQUIRE(query_.set(block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(block10.hash()), true));

    const point prevout{ block10.transactions_ptr()->front()->hash(false), 0 };
    const output out{ 1, script{ script::to_pay_key_hash_pattern(short_hash{}) } };
    const transaction spend{ 1, inputs{ input{ prevout, script{}, witness{}, 0xffffffff } }, outputs{ out }, 0 };

    endorsement endorse1{};
    endorsement endorse2{};
    BC_REQUIRE(spend.create_endorsement(endorse1, secret1, multisig, 0, value, coverage::hash_all, script_version::unversioned, flags::no_rules));
    BC_REQUIRE(spend.create_endorsement(endorse2, secret2, multisig, 0, value, coverage::hash_all, script_version::unversioned, flags::no_rules));

    const script partial1{ operations{ { opcode::push_size_0 }, { data_chunk{ endorse1 }, false }, { redeem, false } } };
    const script partial2{ operations{ { opcode::push_size_0 }, { data_chunk{ endorse2 }, false }, { redeem, false } } };
    const transaction variant1{ 1, inputs{ input{ prevout, partial1, witness{}, 0xffffffff } }, outputs{ out }, 0 };
    const transaction variant2{ 1, inputs{ input{ prevout, partial2, witness{}, 0xffffffff } }, outputs{ out }, 0 };

    const auto params = R"([[")" + encode_base16(variant2.to_data(true)) + R"(",")" + encode_base16(variant1.to_data(true)) + R"("]])";
    const auto response = rpc("combinerawtransaction", params);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());

    data_chunk data{};
    BC_REQUIRE(decode_base16(data, as_text(response.at("result"))));

    const transaction merged{ data, true };
    BC_REQUIRE(merged.is_valid());

    const auto& ops = merged.inputs_ptr()->front()->script().ops();
    BC_REQUIRE_EQUAL(ops.size(), 4u);
    BC_REQUIRE(ops.at(1).data() == endorse1);
    BC_REQUIRE(ops.at(2).data() == endorse2);
    BC_REQUIRE(ops.at(3).data() == redeem);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinerawtransaction__witness_script_hash_multisig_partials__merged_stack)
{
    using namespace chain;
    const ec_secret secret1{ { 0x01 } };
    const ec_secret secret2{ { 0x02 } };
    const ec_secret secret3{ { 0x03 } };
    ec_compressed point1{};
    ec_compressed point2{};
    ec_compressed point3{};
    BC_REQUIRE(secret_to_public(point1, secret1));
    BC_REQUIRE(secret_to_public(point2, secret2));
    BC_REQUIRE(secret_to_public(point3, secret3));

    // A block paying p2wsh of 2-of-3 multisig of the derived keys, confirmed at 10.
    constexpr uint64_t value = 100'000'000;
    const script multisig{ script::to_pay_multisig_pattern(2, ec_compresseds{ point1, point2, point3 }) };
    const auto witness_script = multisig.to_data(false);
    const script pay{ script::to_pay_witness_script_hash_pattern(sha256_hash(witness_script)) };
    const block block10
    {
        header{ 0x31323334, test::block9_hash, hash_digest{ 0x10, 0xee }, 0x41424344, 0x51525354, 0x61626364 },
        transactions{ transaction{ 1, inputs{ input{ point{}, script{}, witness{}, 0x01 } }, outputs{ output{ value, pay } }, 0 } }
    };

    BC_REQUIRE(query_.set(block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(block10.hash()), true));

    const point prevout{ block10.transactions_ptr()->front()->hash(false), 0 };
    const output out{ 1, script{ script::to_pay_key_hash_pattern(short_hash{}) } };
    const transaction spend{ 1, inputs{ input{ prevout, script{}, witness{}, 0xffffffff } }, outputs{ out }, 0 };

    endorsement endorse1{};
    endorsement endorse2{};
    BC_REQUIRE(spend.create_endorsement(endorse1, secret1, multisig, 0, value, coverage::hash_all, script_version::segwit, flags::bip143_rule));
    BC_REQUIRE(spend.create_endorsement(endorse2, secret2, multisig, 0, value, coverage::hash_all, script_version::segwit, flags::bip143_rule));

    const witness partial1{ chunk_cptrs{ to_shared<data_chunk>(), to_shared<data_chunk>(endorse1), to_shared<data_chunk>(witness_script) } };
    const witness partial2{ chunk_cptrs{ to_shared<data_chunk>(), to_shared<data_chunk>(endorse2), to_shared<data_chunk>(witness_script) } };
    const transaction variant1{ 1, inputs{ input{ prevout, script{}, partial1, 0xffffffff } }, outputs{ out }, 0 };
    const transaction variant2{ 1, inputs{ input{ prevout, script{}, partial2, 0xffffffff } }, outputs{ out }, 0 };

    const auto params = R"([[")" + encode_base16(variant2.to_data(true)) + R"(",")" + encode_base16(variant1.to_data(true)) + R"("]])";
    const auto response = rpc("combinerawtransaction", params);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());

    data_chunk data{};
    BC_REQUIRE(decode_base16(data, as_text(response.at("result"))));

    const transaction merged{ data, true };
    BC_REQUIRE(merged.is_valid());

    const auto& stack = merged.inputs_ptr()->front()->witness().stack();
    BC_REQUIRE_EQUAL(stack.size(), 4u);
    BC_REQUIRE(stack.at(0)->empty());
    BC_REQUIRE(*stack.at(1) == endorse1);
    BC_REQUIRE(*stack.at(2) == endorse2);
    BC_REQUIRE(*stack.at(3) == witness_script);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinerawtransaction__variant_with_fewer_inputs__unsigned_base)
{
    using namespace chain;
    const point prevout1{ test::block1.transactions_ptr()->front()->hash(false), 0 };
    const point prevout2{ test::block2.transactions_ptr()->front()->hash(false), 0 };
    const output out{ 1, script{ script::to_pay_key_hash_pattern(short_hash{}) } };
    const transaction base{ 1, inputs{ input{ prevout1, script{}, witness{}, 0xffffffff }, input{ prevout2, script{}, witness{}, 0xffffffff } }, outputs{ out }, 0 };
    const transaction variant{ 1, inputs{ input{ prevout1, script{}, witness{}, 0xffffffff } }, outputs{ out }, 0 };

    const auto params = R"([[")" + encode_base16(base.to_data(true)) + R"(",")" + encode_base16(variant.to_data(true)) + R"("]])";
    const auto response = rpc("combinerawtransaction", params);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(as_text(response.at("result")), encode_base16(base.to_data(true)));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinerawtransaction__unsigned_multisig__combined)
{
    using namespace chain;
    const ec_secret secret1{ { 0x01 } };
    const ec_secret secret2{ { 0x02 } };
    ec_compressed point1{};
    ec_compressed point2{};
    BC_REQUIRE(secret_to_public(point1, secret1));
    BC_REQUIRE(secret_to_public(point2, secret2));

    const script multisig{ script::to_pay_multisig_pattern(2, ec_compresseds{ point1, point2 }) };
    const block block10
    {
        header{ 0x31323334, test::block9_hash, hash_digest{ 0x10, 0xca }, 0x41424344, 0x51525354, 0x61626364 },
        transactions{ transaction{ 1, inputs{ input{ point{}, script{}, witness{}, 0x01 } }, outputs{ output{ 100'000'000, multisig } }, 0 } }
    };

    BC_REQUIRE(query_.set(block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(block10.hash()), true));

    const point prevout{ block10.transactions_ptr()->front()->hash(false), 0 };
    const output out{ 1, script{ script::to_pay_key_hash_pattern(short_hash{}) } };
    const transaction spend{ 1, inputs{ input{ prevout, script{}, witness{}, 0xffffffff } }, outputs{ out }, 0 };

    const auto response = rpc("combinerawtransaction", R"([[")" + encode_base16(spend.to_data(true)) + R"("]])");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());

    data_chunk data{};
    BC_REQUIRE(decode_base16(data, as_text(response.at("result"))));

    const transaction merged{ data, true };
    BC_REQUIRE(merged.is_valid());
    BC_REQUIRE(merged.inputs_ptr()->front()->point() == prevout);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinerawtransaction__multisig_undecodable_partial__merged_in_key_order)
{
    using namespace chain;
    const ec_secret secret1{ { 0x01 } };
    const ec_secret secret2{ { 0x02 } };
    const ec_secret secret3{ { 0x03 } };
    ec_compressed point1{};
    ec_compressed point2{};
    ec_compressed point3{};
    BC_REQUIRE(secret_to_public(point1, secret1));
    BC_REQUIRE(secret_to_public(point2, secret2));
    BC_REQUIRE(secret_to_public(point3, secret3));

    constexpr uint64_t value = 100'000'000;
    const script multisig{ script::to_pay_multisig_pattern(2, ec_compresseds{ point1, point2, point3 }) };
    const block block10
    {
        header{ 0x31323334, test::block9_hash, hash_digest{ 0x10, 0xcb }, 0x41424344, 0x51525354, 0x61626364 },
        transactions{ transaction{ 1, inputs{ input{ point{}, script{}, witness{}, 0x01 } }, outputs{ output{ value, multisig } }, 0 } }
    };

    BC_REQUIRE(query_.set(block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(block10.hash()), true));

    const point prevout{ block10.transactions_ptr()->front()->hash(false), 0 };
    const output out{ 1, script{ script::to_pay_key_hash_pattern(short_hash{}) } };
    const transaction spend{ 1, inputs{ input{ prevout, script{}, witness{}, 0xffffffff } }, outputs{ out }, 0 };

    endorsement endorse1{};
    endorsement endorse2{};
    BC_REQUIRE(spend.create_endorsement(endorse1, secret1, multisig, 0, value, coverage::hash_all, script_version::unversioned, flags::no_rules));
    BC_REQUIRE(spend.create_endorsement(endorse2, secret2, multisig, 0, value, coverage::hash_all, script_version::unversioned, flags::no_rules));

    const script undecodable{ operations{ { opcode::push_size_0 }, { data_chunk(71, 0x30), false } } };
    const script partial1{ operations{ { opcode::push_size_0 }, { data_chunk{ endorse1 }, false } } };
    const script partial2{ operations{ { opcode::push_size_0 }, { data_chunk{ endorse2 }, false } } };
    const transaction variant0{ 1, inputs{ input{ prevout, undecodable, witness{}, 0xffffffff } }, outputs{ out }, 0 };
    const transaction variant1{ 1, inputs{ input{ prevout, partial1, witness{}, 0xffffffff } }, outputs{ out }, 0 };
    const transaction variant2{ 1, inputs{ input{ prevout, partial2, witness{}, 0xffffffff } }, outputs{ out }, 0 };

    const auto params = R"([[")" + encode_base16(variant0.to_data(true)) + R"(",")" + encode_base16(variant1.to_data(true)) + R"(",")" + encode_base16(variant2.to_data(true)) + R"("]])";
    const auto response = rpc("combinerawtransaction", params);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());

    data_chunk data{};
    BC_REQUIRE(decode_base16(data, as_text(response.at("result"))));

    const transaction merged{ data, true };
    BC_REQUIRE(merged.is_valid());

    const auto& ops = merged.inputs_ptr()->front()->script().ops();
    BC_REQUIRE_EQUAL(ops.size(), 3u);
    BC_REQUIRE(ops.at(1).data() == endorse1);
    BC_REQUIRE(ops.at(2).data() == endorse2);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinerawtransaction__script_hash_multisig_unsigned_base__merged_with_redeem_script)
{
    using namespace chain;
    const ec_secret secret1{ { 0x01 } };
    const ec_secret secret2{ { 0x02 } };
    const ec_secret secret3{ { 0x03 } };
    ec_compressed point1{};
    ec_compressed point2{};
    ec_compressed point3{};
    BC_REQUIRE(secret_to_public(point1, secret1));
    BC_REQUIRE(secret_to_public(point2, secret2));
    BC_REQUIRE(secret_to_public(point3, secret3));

    constexpr uint64_t value = 100'000'000;
    const script multisig{ script::to_pay_multisig_pattern(2, ec_compresseds{ point1, point2, point3 }) };
    const auto redeem = multisig.to_data(false);
    const script pay{ script::to_pay_script_hash_pattern(bitcoin_short_hash(redeem)) };
    const block block10
    {
        header{ 0x31323334, test::block9_hash, hash_digest{ 0x10, 0xdc }, 0x41424344, 0x51525354, 0x61626364 },
        transactions{ transaction{ 1, inputs{ input{ point{}, script{}, witness{}, 0x01 } }, outputs{ output{ value, pay } }, 0 } }
    };

    BC_REQUIRE(query_.set(block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(block10.hash()), true));

    const point prevout{ block10.transactions_ptr()->front()->hash(false), 0 };
    const output out{ 1, script{ script::to_pay_key_hash_pattern(short_hash{}) } };
    const transaction spend{ 1, inputs{ input{ prevout, script{}, witness{}, 0xffffffff } }, outputs{ out }, 0 };

    endorsement endorse1{};
    endorsement endorse2{};
    BC_REQUIRE(spend.create_endorsement(endorse1, secret1, multisig, 0, value, coverage::hash_all, script_version::unversioned, flags::no_rules));
    BC_REQUIRE(spend.create_endorsement(endorse2, secret2, multisig, 0, value, coverage::hash_all, script_version::unversioned, flags::no_rules));

    const script partial1{ operations{ { opcode::push_size_0 }, { data_chunk{ endorse1 }, false }, { redeem, false } } };
    const script partial2{ operations{ { opcode::push_size_0 }, { data_chunk{ endorse2 }, false }, { redeem, false } } };
    const transaction variant1{ 1, inputs{ input{ prevout, partial1, witness{}, 0xffffffff } }, outputs{ out }, 0 };
    const transaction variant2{ 1, inputs{ input{ prevout, partial2, witness{}, 0xffffffff } }, outputs{ out }, 0 };

    const auto params = R"([[")" + encode_base16(spend.to_data(true)) + R"(",")" + encode_base16(variant1.to_data(true)) + R"(",")" + encode_base16(variant2.to_data(true)) + R"("]])";
    const auto response = rpc("combinerawtransaction", params);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());

    data_chunk data{};
    BC_REQUIRE(decode_base16(data, as_text(response.at("result"))));

    const transaction merged{ data, true };
    BC_REQUIRE(merged.is_valid());

    const auto& ops = merged.inputs_ptr()->front()->script().ops();
    BC_REQUIRE_EQUAL(ops.size(), 4u);
    BC_REQUIRE(ops.at(1).data() == endorse1);
    BC_REQUIRE(ops.at(2).data() == endorse2);
    BC_REQUIRE(ops.at(3).data() == redeem);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinerawtransaction__witness_script_hash_multisig_unsigned_base__merged_stack)
{
    using namespace chain;
    const ec_secret secret1{ { 0x01 } };
    const ec_secret secret2{ { 0x02 } };
    const ec_secret secret3{ { 0x03 } };
    ec_compressed point1{};
    ec_compressed point2{};
    ec_compressed point3{};
    BC_REQUIRE(secret_to_public(point1, secret1));
    BC_REQUIRE(secret_to_public(point2, secret2));
    BC_REQUIRE(secret_to_public(point3, secret3));

    constexpr uint64_t value = 100'000'000;
    const script multisig{ script::to_pay_multisig_pattern(2, ec_compresseds{ point1, point2, point3 }) };
    const auto witness_script = multisig.to_data(false);
    const script pay{ script::to_pay_witness_script_hash_pattern(sha256_hash(witness_script)) };
    const block block10
    {
        header{ 0x31323334, test::block9_hash, hash_digest{ 0x10, 0xed }, 0x41424344, 0x51525354, 0x61626364 },
        transactions{ transaction{ 1, inputs{ input{ point{}, script{}, witness{}, 0x01 } }, outputs{ output{ value, pay } }, 0 } }
    };

    BC_REQUIRE(query_.set(block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(block10.hash()), true));

    const point prevout{ block10.transactions_ptr()->front()->hash(false), 0 };
    const output out{ 1, script{ script::to_pay_key_hash_pattern(short_hash{}) } };
    const transaction spend{ 1, inputs{ input{ prevout, script{}, witness{}, 0xffffffff } }, outputs{ out }, 0 };

    endorsement endorse1{};
    endorsement endorse2{};
    BC_REQUIRE(spend.create_endorsement(endorse1, secret1, multisig, 0, value, coverage::hash_all, script_version::segwit, flags::bip143_rule));
    BC_REQUIRE(spend.create_endorsement(endorse2, secret2, multisig, 0, value, coverage::hash_all, script_version::segwit, flags::bip143_rule));

    const witness partial1{ chunk_cptrs{ to_shared<data_chunk>(), to_shared<data_chunk>(endorse1), to_shared<data_chunk>(witness_script) } };
    const witness partial2{ chunk_cptrs{ to_shared<data_chunk>(), to_shared<data_chunk>(endorse2), to_shared<data_chunk>(witness_script) } };
    const transaction variant1{ 1, inputs{ input{ prevout, script{}, partial1, 0xffffffff } }, outputs{ out }, 0 };
    const transaction variant2{ 1, inputs{ input{ prevout, script{}, partial2, 0xffffffff } }, outputs{ out }, 0 };

    const auto params = R"([[")" + encode_base16(spend.to_data(true)) + R"(",")" + encode_base16(variant1.to_data(true)) + R"(",")" + encode_base16(variant2.to_data(true)) + R"("]])";
    const auto response = rpc("combinerawtransaction", params);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());

    data_chunk data{};
    BC_REQUIRE(decode_base16(data, as_text(response.at("result"))));

    const transaction merged{ data, true };
    BC_REQUIRE(merged.is_valid());

    const auto& stack = merged.inputs_ptr()->front()->witness().stack();
    BC_REQUIRE_EQUAL(stack.size(), 4u);
    BC_REQUIRE(stack.at(0)->empty());
    BC_REQUIRE(*stack.at(1) == endorse1);
    BC_REQUIRE(*stack.at(2) == endorse2);
    BC_REQUIRE(*stack.at(3) == witness_script);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinerawtransaction__witness_script_hash_key__endorsing_witness)
{
    using namespace chain;
    const ec_secret secret{ { 0x01 } };
    ec_compressed key{};
    BC_REQUIRE(secret_to_public(key, secret));

    // A block paying p2wsh of a public key script, confirmed at 10.
    constexpr uint64_t value = 100'000'000;
    const script key_script{ script::to_pay_public_key_pattern(key) };
    const auto witness_script = key_script.to_data(false);
    const script pay{ script::to_pay_witness_script_hash_pattern(sha256_hash(witness_script)) };
    const block block10
    {
        header{ 0x31323334, test::block9_hash, hash_digest{ 0x10, 0xef }, 0x41424344, 0x51525354, 0x61626364 },
        transactions{ transaction{ 1, inputs{ input{ point{}, script{}, witness{}, 0x01 } }, outputs{ output{ value, pay } }, 0 } }
    };

    BC_REQUIRE(query_.set(block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(block10.hash()), true));

    const point prevout{ block10.transactions_ptr()->front()->hash(false), 0 };
    const output out{ 1, script{ script::to_pay_key_hash_pattern(short_hash{}) } };
    const transaction spend{ 1, inputs{ input{ prevout, script{}, witness{}, 0xffffffff } }, outputs{ out }, 0 };

    endorsement endorse{};
    BC_REQUIRE(spend.create_endorsement(endorse, secret, key_script, 0, value, coverage::hash_all, script_version::segwit, flags::bip143_rule));

    const witness endorsing{ chunk_cptrs{ to_shared<data_chunk>(endorse), to_shared<data_chunk>(witness_script) } };
    const transaction signed_tx{ 1, inputs{ input{ prevout, script{}, endorsing, 0xffffffff } }, outputs{ out }, 0 };

    const auto params = R"([[")" + encode_base16(spend.to_data(true)) + R"(",")" + encode_base16(signed_tx.to_data(true)) + R"("]])";
    const auto response = rpc("combinerawtransaction", params);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
    BC_REQUIRE_EQUAL(as_text(response.at("result")), encode_base16(signed_tx.to_data(true)));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__decoderawtransaction__iswitness_false__round_trips)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto created = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": 0.001}]");
    const auto response = rpc("decoderawtransaction", "[\"" + as_text(created.at("result")) + "\", false]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());
    BC_REQUIRE_EQUAL(response.at("result").at("vin").as_array().size(), 1u);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__decoderawtransaction__created__round_trips)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto created = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": 0.001}]");
    const auto response = rpc("decoderawtransaction", "[\"" + as_text(created.at("result")) + "\"]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());
    BC_REQUIRE_EQUAL(response.at("result").at("locktime").as_int64(), 0);
}

// Input sequence encodes locktime enforceability and replaceability: final
// sequence disables locktime and near-final does not signal bip125.
BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__default__replaceable_sequence)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto created = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": 0.001}]");
    const auto response = rpc("decoderawtransaction", "[\"" + as_text(created.at("result")) + "\"]");
    BC_REQUIRE_EQUAL(response.at("result").at("version").as_int64(), 2);
    BC_REQUIRE_EQUAL(response.at("result").at("vin").at(0).at("sequence").as_int64(), 4294967293);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__not_replaceable__final_sequence)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto created = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": 0.001}, 0, false]");
    const auto response = rpc("decoderawtransaction", "[\"" + as_text(created.at("result")) + "\"]");
    BC_REQUIRE_EQUAL(response.at("result").at("vin").at(0).at("sequence").as_int64(), 4294967295);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__locktime_not_replaceable__near_final_sequence)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto created = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": 0.001}, 500, false]");
    const auto response = rpc("decoderawtransaction", "[\"" + as_text(created.at("result")) + "\"]");
    BC_REQUIRE_EQUAL(response.at("result").at("locktime").as_int64(), 500);
    BC_REQUIRE_EQUAL(response.at("result").at("vin").at(0).at("sequence").as_int64(), 4294967294);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__explicit_sequence__overrides)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto created = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0,\"sequence\":42}], {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": 0.001}]");
    const auto response = rpc("decoderawtransaction", "[\"" + as_text(created.at("result")) + "\"]");
    BC_REQUIRE_EQUAL(response.at("result").at("vin").at(0).at("sequence").as_int64(), 42);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__array_outputs_repeated_address__invalid_parameter)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto response = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], [{\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": 0.001}, {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": 0.002}]]");
    BC_REQUIRE_MESSAGE(has_code(response, -8), serialize(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__array_outputs_repeated_data__invalid_parameter)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto response = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], [{\"data\": \"deadbeef\"}, {\"data\": \"cafe\"}]]");
    BC_REQUIRE_MESSAGE(has_code(response, -8), serialize(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__version_three__decodes)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto created = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": 0.001}, 0, true, 3]");
    const auto response = rpc("decoderawtransaction", "[\"" + as_text(created.at("result")) + "\"]");
    BC_REQUIRE_EQUAL(response.at("result").at("version").as_int64(), 3);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__replaceable__bip125_sequence)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto created = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": 0.001}, 0, true]");
    const auto response = rpc("decoderawtransaction", "[\"" + as_text(created.at("result")) + "\"]");
    BC_REQUIRE_EQUAL(response.at("result").at("vin").at(0).at("sequence").as_int64(), 4294967293);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__negative_locktime__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("createrawtransaction", "[[], {}, -1]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__version_zero__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("createrawtransaction", "[[], {}, 0, true, 0]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__version_four__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("createrawtransaction", "[[], {}, 0, true, 4]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__input_not_object__type_error)
{
    BC_REQUIRE(has_code(rpc("createrawtransaction", "[[1], {}]"), -3));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__input_without_vout__invalid_parameter)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    BC_REQUIRE(has_code(rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\"}], {}]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__negative_sequence__invalid_parameter)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    BC_REQUIRE(has_code(rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0,\"sequence\":-1}], {}]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__numeric_outputs__type_error)
{
    BC_REQUIRE(has_code(rpc("createrawtransaction", "[[], 1]"), -3));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__array_output_not_object__error)
{
    BC_REQUIRE(has_error(rpc("createrawtransaction", "[[], [1]]")));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__array_output_foreign_network__invalid_address)
{
    const wallet::payment_address testnet{ short_hash{}, 111 };
    BC_REQUIRE(has_code(rpc("createrawtransaction", "[[], [{\"" + testnet.encoded() + "\": 0.001}]]"), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__decodescript__p2kh__pubkeyhash)
{
    const auto response = rpc("decodescript", "[\"76a914000000000000000000000000000000000000000088ac\"]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());
    BC_REQUIRE_EQUAL(as_text(response.at("result").at("type")), "pubkeyhash");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__decodescript__p2kh__descriptor_and_segwit)
{
    const auto response = rpc("decodescript", "[\"76a914000000000000000000000000000000000000000088ac\"]");
    const auto& result = response.at("result");
    const auto address = as_text(result.at("address"));
    BC_REQUIRE_EQUAL(as_text(result.at("desc")), "addr(" + address + ")#" + system::wallet::descriptor::to_checksum("addr(" + address + ")"));
    const auto& segwit = result.at("segwit");
    BC_REQUIRE_EQUAL(as_text(segwit.at("type")), "witness_v0_scripthash");
    BC_REQUIRE(as_text(segwit.at("address")).starts_with("bc1q"));
    BC_REQUIRE(segwit.as_object().contains("p2sh-segwit"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__decodescript__undecodable__nonstandard)
{
    const auto response = rpc("decodescript", "[\"01\"]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("type").as_string(), "nonstandard");
    BC_REQUIRE_EQUAL(result.at("desc").as_string().substr(0, 8), "raw(01)#");
    BC_REQUIRE(!result.as_object().contains("p2sh"));
    BC_REQUIRE(!result.as_object().contains("segwit"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__decodescript__witness_program__no_segwit)
{
    const auto response = rpc("decodescript", "[\"0014751e76e8199196d454941c45d1b3a323f1433bd6\"]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(as_text(result.at("type")), "witness_v0_keyhash");
    BC_REQUIRE_EQUAL(as_text(result.at("address")), "bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kv8f3t4");
    BC_REQUIRE_EQUAL(as_text(result.at("asm")), "0 751e76e8199196d454941c45d1b3a323f1433bd6");
    BC_REQUIRE(!result.as_object().contains("hex"));
    BC_REQUIRE(!result.as_object().contains("segwit"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__validateaddress__genesis__valid)
{
    const auto response = rpc("validateaddress", "[\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\"]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").at("isvalid").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__validateaddress__genesis__expected_script)
{
    const auto response = rpc("validateaddress", "[\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\"]");
    BC_REQUIRE_EQUAL(as_text(response.at("result").at("scriptPubKey")), "76a91462e907b15cbf27d5425399ebf6f0fb50ebb88f1888ac");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__validateaddress__foreign_network__invalid)
{
    const wallet::payment_address testnet{ short_hash{}, 111 };
    const auto response = rpc("validateaddress", "[\"" + testnet.encoded() + "\"]");
    BC_REQUIRE(!response.at("result").at("isvalid").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__foreign_network__invalid_address)
{
    const wallet::payment_address testnet{ short_hash{}, 111 };
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto response = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"" + testnet.encoded() + "\": 0.001}]");
    BC_REQUIRE_MESSAGE(has_code(response, -5), response);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__validateaddress__witness__expected_script)
{
    const auto response = rpc("validateaddress", "[\"bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kv8f3t4\"]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").at("iswitness").as_bool());
    BC_REQUIRE_EQUAL(as_text(response.at("result").at("scriptPubKey")), "0014751e76e8199196d454941c45d1b3a323f1433bd6");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__validateaddress__garbage__invalid)
{
    const auto response = rpc("validateaddress", "[\"notanaddress\"]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());
    BC_REQUIRE(!response.at("result").at("isvalid").as_bool());
}

// The redeem script is deterministic: 2 <key1> <key2> 2 checkmultisig.
BC_AUTO_TEST_CASE(bitcoind_rpc__createmultisig__two_of_two__redeem_script_and_p2sh)
{
    const std::string key1 = "03789ed0bb717d88f7d321a368d905e7430207ebbd82bd342cf11ae157a7ace5fd";
    const std::string key2 = "03dbc6764b8884a92e871274b87583e6d5c2a58819473e17e107ef3f6aa5a61626";
    const auto response = rpc("createmultisig", "[2, [\"" + key1 + "\", \"" + key2 + "\"]]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(as_text(result.at("redeemScript")), "5221" + key1 + "21" + key2 + "52ae");
    BC_REQUIRE(as_text(result.at("descriptor")).starts_with("sh(multi(2," + key1));
    BC_REQUIRE(!result.as_object().contains("warnings"));

    const auto validated = rpc("validateaddress", "[\"" + as_text(result.at("address")) + "\"]");
    BC_REQUIRE(validated.at("result").at("isvalid").as_bool());
    BC_REQUIRE(validated.at("result").at("isscript").as_bool());
    BC_REQUIRE(!validated.at("result").at("iswitness").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createmultisig__bech32__witness_address)
{
    const std::string key1 = "03789ed0bb717d88f7d321a368d905e7430207ebbd82bd342cf11ae157a7ace5fd";
    const std::string key2 = "03dbc6764b8884a92e871274b87583e6d5c2a58819473e17e107ef3f6aa5a61626";
    const auto response = rpc("createmultisig", "[2, [\"" + key1 + "\", \"" + key2 + "\"], \"bech32\"]");
    const auto& result = response.at("result");
    BC_REQUIRE(as_text(result.at("descriptor")).starts_with("wsh(multi(2,"));

    const auto validated = rpc("validateaddress", "[\"" + as_text(result.at("address")) + "\"]");
    BC_REQUIRE(validated.at("result").at("isvalid").as_bool());
    BC_REQUIRE(validated.at("result").at("iswitness").as_bool());
}

// An uncompressed key downgrades the segwit address type to legacy (warning).
BC_AUTO_TEST_CASE(bitcoind_rpc__createmultisig__uncompressed_bech32__legacy_with_warning)
{
    const std::string key = "04678afdb0fe5548271967f1a67130b7105cd6a828e03909a67962e0ea1f61deb649f6bc3f4cef38c4f35504e51ec112de5c384df7ba0b8d578a4c702b6bf11d5f";
    const auto response = rpc("createmultisig", "[1, [\"" + key + "\"], \"bech32\"]");
    const auto& result = response.at("result");
    BC_REQUIRE(as_text(result.at("descriptor")).starts_with("sh(multi(1,"));
    BC_REQUIRE_EQUAL(result.at("warnings").as_array().size(), 1u);

    const auto validated = rpc("validateaddress", "[\"" + as_text(result.at("address")) + "\"]");
    BC_REQUIRE(validated.at("result").at("isvalid").as_bool());
    BC_REQUIRE(!validated.at("result").at("iswitness").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createmultisig__excess_required__error)
{
    const std::string key = "03789ed0bb717d88f7d321a368d905e7430207ebbd82bd342cf11ae157a7ace5fd";
    const auto response = rpc("createmultisig", "[2, [\"" + key + "\"]]");
    BC_REQUIRE(has_error(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createmultisig__excess_keys__invalid_parameter)
{
    const auto response = rpc("createmultisig", "[1, [\"00\",\"00\",\"00\",\"00\",\"00\",\"00\",\"00\",\"00\",\"00\",\"00\",\"00\",\"00\",\"00\",\"00\",\"00\",\"00\",\"00\"]]");
    BC_REQUIRE_MESSAGE(has_code(response, -8), response);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__rpc_discover__default__openrpc_version)
{
    const auto response = rpc("rpc.discover");
    BC_REQUIRE_EQUAL(as_text(response.at("result").at("openrpc")), "1.4.1");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__rpc_discover__methods__excludes_negotiateversion)
{
    const auto response = rpc("rpc.discover");
    BC_REQUIRE_EQUAL(serialize(response.at("result").at("methods")).find("negotiateversion"), std::string::npos);
}

// network
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(bitcoind_rpc__getnetworkinfo__fields)
{
    const auto response = rpc("getnetworkinfo");
    const auto& result = response.at("result");
    BC_REQUIRE(result.as_object().contains("version"));
    BC_REQUIRE(result.at("subversion").is_string());
    BC_REQUIRE(result.as_object().contains("protocolversion"));
    BC_REQUIRE_EQUAL(as_text(result.at("networks").at(0).at("name")), "ipv4");
    BC_REQUIRE_EQUAL(as_text(result.at("localservices")).size(), 16u);
    BC_REQUIRE(result.at("localservicesnames").is_array());
    BC_REQUIRE(result.at("connections_in").is_int64());
    BC_REQUIRE(result.at("connections_out").is_int64());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getnetworkinfo__default__maximum_version)
{
    const auto response = rpc("getnetworkinfo");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("version").as_int64(), 320000);
    BC_REQUIRE_EQUAL(as_text(result.at("subversion")), "/Satoshi:32.0.0/");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__handshake__channel_stopped__completed_once)
{
    const auto codes = stop_handshake<session_bitcoind>(config_.server.bitcoind);
    BC_REQUIRE_EQUAL(codes.size(), 1u);
    BC_REQUIRE_EQUAL(codes.front(), network::error::peer_disconnect);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__negotiateversion__no_range__maximum)
{
    BC_REQUIRE_EQUAL(rpc("negotiateversion").at("result").as_int64(), 320000);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__negotiateversion__range__floor)
{
    BC_REQUIRE_EQUAL(rpc("negotiateversion", "[0,329999]").at("result").as_int64(), 320000);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__negotiateversion__named_maximum__floor)
{
    BC_REQUIRE_EQUAL(rpc("negotiateversion", R"({"maximum":330000})").at("result").as_int64(), 320000);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__negotiateversion__range__intermediate_floor)
{
    BC_REQUIRE_EQUAL(rpc("negotiateversion", "[0,319999]").at("result").as_int64(), 310000);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__negotiateversion__below_minimum__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("negotiateversion", "[0,299999]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__negotiateversion__above_maximum__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("negotiateversion", "[320001]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__negotiateversion__fractional__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("negotiateversion", "[320000.5]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__negotiateversion__negotiated__getnetworkinfo_version)
{
    BC_REQUIRE_EQUAL(rpc("negotiateversion", "[320000,320000]").at("result").as_int64(), 320000);
    BC_REQUIRE_EQUAL(rpc("getnetworkinfo").at("result").at("version").as_int64(), 320000);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__negotiateversion__repeat__invalid_request)
{
    BC_REQUIRE_EQUAL(rpc("negotiateversion").at("result").as_int64(), 320000);
    BC_REQUIRE(has_code(rpc("negotiateversion", "[320000,320000]"), -32600));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__negotiateversion__after_request__invalid_request)
{
    BC_REQUIRE(!has_error(rpc("getblockcount")));
    BC_REQUIRE(has_code(rpc("negotiateversion", "[0,320000]"), -32600));
    BC_REQUIRE_EQUAL(rpc("getnetworkinfo").at("result").at("version").as_int64(), 320000);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__negotiateversion__after_rest__invalid_request)
{
    BC_REQUIRE_EQUAL(rest_status("/rest/chaininfo.json"), status::ok);
    BC_REQUIRE(has_code(rpc("negotiateversion"), -32600));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__negotiateversion__invalid__dropped)
{
    BC_REQUIRE(has_code(rpc("negotiateversion", "[0,299999]"), -8));
    BC_REQUIRE(rpc_body(R"({"jsonrpc":"2.0","id":1,"method":"getnetworkinfo","params":[]})").as_object().contains("dropped"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__negotiateversion__parameter_type__dropped)
{
    BC_REQUIRE(has_error(rpc("negotiateversion", R"(["x"])")));
    BC_REQUIRE(rpc_body(R"({"jsonrpc":"2.0","id":1,"method":"getnetworkinfo","params":[]})").as_object().contains("dropped"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__negotiateversion__websocket__maximum)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE_EQUAL(ws_rpc("negotiateversion", "[0,330000]").at("result").as_int64(), 320000);
    BC_REQUIRE_EQUAL(ws_rpc("getnetworkinfo").at("result").at("version").as_int64(), 320000);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__help__default__excludes_negotiateversion)
{
    BC_REQUIRE_EQUAL(as_text(rpc("help").at("result")).find("negotiateversion"), std::string::npos);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__help__negotiateversion__unknown)
{
    BC_REQUIRE_EQUAL(as_text(rpc("help", R"(["negotiateversion"])").at("result")), "help: unknown command: negotiateversion");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__batch__negotiateversion_first__latched)
{
    const auto response = rpc_body(
        R"([{"jsonrpc":"2.0","id":1,"method":"negotiateversion","params":[0,330000]},)"
        R"({"jsonrpc":"2.0","id":2,"method":"getnetworkinfo","params":[]}])");

    BC_REQUIRE(response.is_array());
    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 2u);
    BC_REQUIRE_EQUAL(batch.at(0).at("result").as_int64(), 320000);
    BC_REQUIRE_EQUAL(batch.at(1).at("result").at("version").as_int64(), 320000);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__negotiate__v30__getnetworkinfo_version)
{
    BC_REQUIRE(negotiate(interface_version::v30_0));
    const auto response = rpc("getnetworkinfo");
    BC_REQUIRE_EQUAL(response.at("result").at("version").as_int64(), 300000);
    BC_REQUIRE_EQUAL(as_text(response.at("result").at("subversion")), "/Satoshi:30.0.0/");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__negotiate__v31__getnetworkinfo_version)
{
    BC_REQUIRE(negotiate(interface_version::v31_0));
    BC_REQUIRE_EQUAL(rpc("getnetworkinfo").at("result").at("version").as_int64(), 310000);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__tcp_negotiate__v30__getnetworkinfo_version)
{
    BC_REQUIRE(tcp_negotiate(interface_version::v30_0));
    BC_REQUIRE_EQUAL(tcp_rpc("getnetworkinfo").at("result").at("version").as_int64(), 300000);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__ws_negotiate__v31__getnetworkinfo_version)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_negotiate(interface_version::v31_0));
    BC_REQUIRE_EQUAL(ws_rpc("getnetworkinfo").at("result").at("version").as_int64(), 310000);
}

// version gating
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(bitcoind_rpc__v31_methods__v30__method_not_found)
{
    BC_REQUIRE(negotiate(interface_version::v30_0));
    for (const auto& [method, params]: v31_methods)
    {
        BC_REQUIRE_MESSAGE(has_code(rpc(method, params), -32601), method);
    }
}

BC_AUTO_TEST_CASE(bitcoind_rpc__v32_methods__v30__method_not_found)
{
    BC_REQUIRE(negotiate(interface_version::v30_0));
    for (const auto& [method, params]: v32_methods)
    {
        BC_REQUIRE_MESSAGE(has_code(rpc(method, params), -32601), method);
    }
}

BC_AUTO_TEST_CASE(bitcoind_rpc__v32_methods__v31__method_not_found)
{
    BC_REQUIRE(negotiate(interface_version::v31_0));
    for (const auto& [method, params]: v32_methods)
    {
        BC_REQUIRE_MESSAGE(has_code(rpc(method, params), -32601), method);
    }
}

BC_AUTO_TEST_CASE(bitcoind_rpc__v32_methods__v31_websocket__method_not_found)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_negotiate(interface_version::v31_0));
    for (const auto& [method, params]: v32_methods)
    {
        BC_REQUIRE_MESSAGE(has_code(ws_rpc(method, params), -32601), method);
    }
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmempoolcluster__v30__method_not_found)
{
    BC_REQUIRE(negotiate(interface_version::v30_0));
    BC_REQUIRE(has_code(rpc("getmempoolcluster", R"([""])"), -32601));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmempoolcluster__v31__dispatched)
{
    BC_REQUIRE(negotiate(interface_version::v31_0));
    BC_REQUIRE(has_code(rpc("getmempoolcluster", R"([""])"), -33));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__exportasmap__v31__method_not_found)
{
    BC_REQUIRE(negotiate(interface_version::v31_0));
    BC_REQUIRE(has_code(rpc("exportasmap", R"([""])"), -32601));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__exportasmap__v32__dispatched)
{
    BC_REQUIRE(negotiate(interface_version::v32_0));
    BC_REQUIRE(has_code(rpc("exportasmap", R"([""])"), -1));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getopenrpcinfo__v32__result)
{
    BC_REQUIRE(negotiate(interface_version::v32_0));
    BC_REQUIRE_EQUAL(as_text(rpc("getopenrpcinfo").at("result").at("info").at("version")), "32.0.0");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__rpc_discover__v32__result)
{
    BC_REQUIRE(negotiate(interface_version::v32_0));
    BC_REQUIRE_EQUAL(as_text(rpc("rpc.discover").at("result").at("openrpc")), "1.4.1");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__help__v31__excludes_exportasmap)
{
    BC_REQUIRE(negotiate(interface_version::v31_0));
    BC_REQUIRE_EQUAL(as_text(rpc("help").at("result")).find("exportasmap"), std::string::npos);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__help__v32__includes_exportasmap)
{
    BC_REQUIRE(negotiate(interface_version::v32_0));
    BC_REQUIRE_NE(as_text(rpc("help").at("result")).find("exportasmap"), std::string::npos);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__help_exportasmap__v31__unknown)
{
    BC_REQUIRE(negotiate(interface_version::v31_0));
    BC_REQUIRE_EQUAL(as_text(rpc("help", R"(["exportasmap"])").at("result")), "help: unknown command: exportasmap");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__help_exportasmap__v32__usage)
{
    BC_REQUIRE(negotiate(interface_version::v32_0));
    BC_REQUIRE_EQUAL(as_text(rpc("help", R"(["exportasmap"])").at("result")), "exportasmap path");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getpeerinfo__no_channels__empty)
{
    // The fixture runs no peer sessions, so the capture round is empty.
    const auto response = rpc("getpeerinfo");
    BC_REQUIRE(response.at("result").is_array());
    BC_REQUIRE(response.at("result").as_array().empty());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getaddednodeinfo__no_channels__empty)
{
    // The fixture runs no manual sessions, so the capture round is empty.
    const auto response = rpc("getaddednodeinfo", "[]");
    BC_REQUIRE(response.at("result").is_array());
    BC_REQUIRE(response.at("result").as_array().empty());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getaddednodeinfo__node__node_not_added)
{
    BC_REQUIRE(has_code(rpc("getaddednodeinfo", R"(["1.2.3.4:8333"])"), -24));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__disconnectnode__no_parameter__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("disconnectnode", "[]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__disconnectnode__both_parameters__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("disconnectnode", R"(["1.2.3.4:8333",42])"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__disconnectnode__nodeid__node_not_connected)
{
    // The fixture runs no peer sessions, so the capture identifies no channel.
    BC_REQUIRE(has_code(rpc("disconnectnode", "[null,42]"), -29));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__disconnectnode__address__node_not_connected)
{
    BC_REQUIRE(has_code(rpc("disconnectnode", R"(["1.2.3.4:8333"])"), -29));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__disconnectnode__fractional_nodeid__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("disconnectnode", "[null,1.5]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__disconnectnode__malformed_address__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("disconnectnode", R"(["1.2.3.4:99999"])"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__addnode__v2transport__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("addnode", R"(["127.0.0.1:8333","add",true])"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__addnode__malformed_node__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("addnode", R"(["1.2.3.4:99999","onetry"])"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getnetworkinfo__networks__bip155_networks)
{
    const auto response = rpc("getnetworkinfo");
    const auto& networks = response.at("result").at("networks").as_array();
    BC_REQUIRE_EQUAL(networks.size(), 5u);
    BC_REQUIRE_EQUAL(as_text(networks.at(0).at("name")), "ipv4");
    BC_REQUIRE_EQUAL(as_text(networks.at(1).at("name")), "ipv6");
    BC_REQUIRE_EQUAL(as_text(networks.at(2).at("name")), "onion");
    BC_REQUIRE_EQUAL(as_text(networks.at(3).at("name")), "i2p");
    BC_REQUIRE_EQUAL(as_text(networks.at(4).at("name")), "cjdns");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getnetworkinfo__unproxied__gossip_reachable)
{
    const auto response = rpc("getnetworkinfo");
    const auto& networks = response.at("result").at("networks").as_array();
    BC_REQUIRE(networks.at(0).at("reachable").as_bool());
    BC_REQUIRE(!networks.at(0).at("limited").as_bool());
    BC_REQUIRE_EQUAL(as_text(networks.at(0).at("proxy")), "");
    BC_REQUIRE(!networks.at(0).at("proxy_randomize_credentials").as_bool());
    BC_REQUIRE(!networks.at(1).at("reachable").as_bool());
    BC_REQUIRE(networks.at(1).at("limited").as_bool());
    BC_REQUIRE(!networks.at(2).at("reachable").as_bool());
    BC_REQUIRE(!networks.at(4).at("reachable").as_bool());
}

BC_FIXTURE_TEST_CASE(bitcoind_rpc__getnetworkinfo__proxied__onion_reachable, bitcoind_proxied_setup_fixture)
{
    const auto response = rpc("getnetworkinfo");
    const auto& networks = response.at("result").at("networks").as_array();
    BC_REQUIRE(networks.at(2).at("reachable").as_bool());
    BC_REQUIRE_EQUAL(as_text(networks.at(2).at("proxy")), "127.0.0.1:9050");
    BC_REQUIRE_EQUAL(as_text(networks.at(0).at("proxy")), "127.0.0.1:9050");
    BC_REQUIRE(!networks.at(3).at("reachable").as_bool());
}

// not implemented
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(bitcoind_rpc__not_implemented__error)
{
    const std::vector<std::pair<std::string, std::string>> methods
    {
        { "pruneblockchain", "[1]" }
    };

    for (const auto& [method, params]: methods)
        BC_REQUIRE_MESSAGE(has_error(rpc(method, params)), method);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__rejected__expected_code)
{
    for (const auto& [method, params, code]: rejected_methods)
    {
        BC_REQUIRE_MESSAGE(has_code(rpc(method, params), code), method);
    }
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scope__method_not_found)
{
    for (const auto& [method, params]: scope_methods)
    {
        BC_REQUIRE_MESSAGE(has_code(rpc(method, params), -32601), method);
    }
}

BC_AUTO_TEST_CASE(bitcoind_rpc__pending__expected_code)
{
    for (const auto& [method, params, code]: pending_methods)
    {
        BC_REQUIRE_MESSAGE(has_code(rpc(method, params), code), method);
    }
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmempoolinfo__closed_pool__mempool_disabled)
{
    BC_REQUIRE(has_code(rpc("getmempoolinfo", "[]"), -33));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawmempool__closed_pool__mempool_disabled)
{
    BC_REQUIRE(has_code(rpc("getrawmempool", "[]"), -33));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawmempool__verbose_closed_pool__mempool_disabled)
{
    BC_REQUIRE(has_code(rpc("getrawmempool", "[true]"), -33));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawmempool__mempool_sequence_closed_pool__mempool_disabled)
{
    BC_REQUIRE(has_code(rpc("getrawmempool", "[false,true]"), -33));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__savemempool__closed_pool__mempool_disabled)
{
    BC_REQUIRE(has_code(rpc("savemempool", "[]"), -33));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmempoolentry__closed_pool__mempool_disabled)
{
    const auto txid = encode_hash(test::genesis.transactions_ptr()->front()->hash(false));
    BC_REQUIRE(has_code(rpc("getmempoolentry", "[\"" + txid + "\"]"), -33));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmempoolentry__invalid_hash__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("getmempoolentry", "[\"nothex\"]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawmempool__verbose_and_sequence__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("getrawmempool", "[true,true]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__pending__core_shaped_params__expected_code)
{
    const auto prioritise = rpc("prioritisetransaction", R"(["0000000000000000000000000000000000000000000000000000000000000001",null,100])");

    BC_REQUIRE(has_code(prioritise, -33));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__submitpackage__empty__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("submitpackage", "[[],0.1,0]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__submitpackage__undecodable__deserialization_error)
{
    BC_REQUIRE(has_code(rpc("submitpackage", R"([["00"]])"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__submitpackage__non_string__type_error)
{
    BC_REQUIRE(has_code(rpc("submitpackage", "[[42]]"), -3));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__verifychain__noop__true)
{
    const auto response = rpc("verifychain", "[]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__verifychain__null_params__true)
{
    const auto response = rpc("verifychain", "[null,null]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__verifychain__interior_null__true)
{
    const auto response = rpc("verifychain", "[null,6]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__verifychain__named_null_params__true)
{
    const auto response = rpc("verifychain", R"({"checklevel":null,"nblocks":null})");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockhash__null_required__type_error)
{
    const auto request = R"({"id":1,"method":"getblockhash","params":[null]})";
    const auto response = rpc_body(request);
    BC_REQUIRE_MESSAGE(has_code(response, -3), serialize(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockhash__named_null_required__type_error)
{
    const auto response = rpc("getblockhash", R"({"height":null})");
    BC_REQUIRE_MESSAGE(has_code(response, -3), serialize(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockhash__string_height__type_error)
{
    const auto response = rpc("getblockhash", R"(["x"])");
    BC_REQUIRE_MESSAGE(has_code(response, -3), serialize(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockhash__missing_height__misc_error)
{
    const auto response = rpc("getblockhash");
    BC_REQUIRE_MESSAGE(has_code(response, -1), serialize(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockhash__extra_positional__misc_error)
{
    const auto response = rpc("getblockhash", "[1,2]");
    BC_REQUIRE_MESSAGE(has_code(response, -1), serialize(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockhash__unknown_named__invalid_parameter)
{
    const auto response = rpc("getblockhash", R"({"height":1,"nonsense":2})");
    BC_REQUIRE_MESSAGE(has_code(response, -8), serialize(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockhash__args__block5)
{
    const auto response = rpc("getblockhash", R"({"args":[5]})");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(as_text(response.at("result")), block5);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockhash__args_and_named__invalid_parameter)
{
    const auto response = rpc("getblockhash", R"({"args":[5],"height":5})");
    BC_REQUIRE_MESSAGE(has_code(response, -8), serialize(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockhash__args_extra__misc_error)
{
    const auto response = rpc("getblockhash", R"({"args":[5,6]})");
    BC_REQUIRE_MESSAGE(has_code(response, -1), serialize(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockhash__args_not_array__invalid_parameter)
{
    const auto response = rpc("getblockhash", R"({"height":5,"args":5})");
    BC_REQUIRE_MESSAGE(has_code(response, -8), serialize(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockhash__type_error__connection_retained)
{
    BC_REQUIRE(has_code(rpc("getblockhash", R"(["x"])"), -3));
    BC_REQUIRE_EQUAL(rpc("getblockcount").at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockhash__websocket_type_error__answered)
{
    BC_REQUIRE(!ws_upgrade());
    const auto response = ws_rpc("getblockhash", R"(["x"])");
    BC_REQUIRE_MESSAGE(has_code(response, -3), serialize(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getdifficulty__ten_block_store__one)
{
    const auto response = rpc("getdifficulty");
    BC_REQUIRE_EQUAL(response.at("result").as_double(), 1.0);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__verifymessage__compressed_vector__true)
{
    const wallet::payment_address address(base16_array(
        "002688cc350a5333a87fa622eacec626c3d1c0ebf9f3793de3885fa254d7e393"));
    const auto signature = encode_base64(base16_chunk(
        "20c0ae26619db18abd1e8a84d005bafd336512eda7207cf7f4f6c36c9614ed6bc"
        "f531a954929ddc0a86578f4d28a26e19b676c890a49881d6f25e393befd6d1682"));
    const auto params = "[\"" + address.encoded() + "\", \"" + signature +
        "\", \"Compressed\"]";
    const auto response = rpc("verifymessage", params);
    BC_REQUIRE_EQUAL(response.at("result").as_bool(), true);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__verifymessage__invalid_address__error)
{
    const auto response = rpc("verifymessage", "[\"notanaddress\", \"x\", \"m\"]");
    BC_REQUIRE(has_error(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__verifymessage__malformed_signature__error)
{
    const wallet::payment_address address(base16_array(
        "002688cc350a5333a87fa622eacec626c3d1c0ebf9f3793de3885fa254d7e393"));
    const auto params = "[\"" + address.encoded() + "\", \"@@@\", \"m\"]";
    const auto response = rpc("verifymessage", params);
    BC_REQUIRE(has_error(response));
}

// The historical test store is not current, so synced is false.
BC_AUTO_TEST_CASE(bitcoind_rpc__getindexinfo__ten_block_store__txindex_not_synced)
{
    const auto response = rpc("getindexinfo");
    const auto& txindex = response.at("result").at("txindex");
    BC_REQUIRE(!txindex.at("synced").as_bool());
    BC_REQUIRE_EQUAL(txindex.at("best_block_height").as_int64(), 9);
}

// No currency window, coalesced (confirmed top is candidate top), so synced.
BC_FIXTURE_TEST_CASE(bitcoind_rpc__getindexinfo__current_coalesced__txindex_synced,
    bitcoind_current_setup_fixture)
{
    const auto response = rpc("getindexinfo");
    const auto& txindex = response.at("result").at("txindex");
    BC_REQUIRE(txindex.at("synced").as_bool());
    BC_REQUIRE_EQUAL(txindex.at("best_block_height").as_int64(), 9);
}

// estimatesmartfee

BC_AUTO_TEST_CASE(bitcoind_rpc__estimatesmartfee__zero_target__invalid_parameter)
{
    const auto response = rpc("estimatesmartfee", "[0]");
    BC_REQUIRE(has_code(response, -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__estimatesmartfee__invalid_mode__invalid_parameter)
{
    const auto response = rpc("estimatesmartfee", R"([2,"bogus"])");
    BC_REQUIRE(has_code(response, -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__estimatesmartfee__closed_pool__errors_with_blocks)
{
    const auto response = rpc("estimatesmartfee", R"([2,"CONSERVATIVE"])");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("blocks").as_int64(), 2);
    BC_REQUIRE_EQUAL(result.at("errors").as_array().size(), 1u);
    BC_REQUIRE(!result.as_object().contains("feerate"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__estimatesmartfee__one_block_target__two_blocks)
{
    const auto response = rpc("estimatesmartfee", "[1]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());
    BC_REQUIRE_EQUAL(response.at("result").at("blocks").as_int64(), 2);
}

BC_FIXTURE_TEST_CASE(bitcoind_rpc__estimatesmartfee__empty_pool__zero_feerate, bitcoind_submit_setup_fixture)
{
    const auto response = rpc("estimatesmartfee", R"([2,"CONSERVATIVE"])");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("blocks").as_int64(), 2);
    BC_REQUIRE_EQUAL(result.at("feerate").as_double(), 0.0);
    BC_REQUIRE(!result.as_object().contains("errors"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockstats__block1_by_height__coinbase_only)
{
    const auto response = rpc("getblockstats", "[1]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(as_text(result.at("blockhash")), block1);
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), 1);
    BC_REQUIRE_EQUAL(result.at("txs").as_int64(), 1);
    BC_REQUIRE_EQUAL(result.at("ins").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("outs").as_int64(), 1);
    BC_REQUIRE_EQUAL(result.at("totalfee").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("subsidy").as_int64(), 5000000000);
    BC_REQUIRE_EQUAL(result.at("utxo_increase").as_int64(), 1);
    BC_REQUIRE_EQUAL(result.at("feerate_percentiles").as_array().size(), 5u);
}

// The stats selection returns only the named subset.
BC_AUTO_TEST_CASE(bitcoind_rpc__getblockstats__by_hash_selected__subset)
{
    const auto response = rpc("getblockstats", "[\"" + block1 + "\", [\"height\", \"subsidy\"]]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.as_object().size(), 2u);
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), 1);
    BC_REQUIRE_EQUAL(result.at("subsidy").as_int64(), 5000000000);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockstats__unknown_stat__error)
{
    const auto response = rpc("getblockstats", "[1, [\"nonsense\"]]");
    BC_REQUIRE(has_error(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getchaintips__ten_block_store__active)
{
    const auto response = rpc("getchaintips");
    const auto& active = response.at("result").as_array().at(0);
    BC_REQUIRE_EQUAL(active.at("height").as_int64(), 9);
    BC_REQUIRE_EQUAL(as_text(active.at("status")), "active");
}

// A single fully-validated chainstate (assumeutxo is rejected).
BC_AUTO_TEST_CASE(bitcoind_rpc__getchainstates__ten_block_store__single_validated)
{
    const auto response = rpc("getchainstates");
    const auto& result = response.at("result");
    BC_REQUIRE(result.at("headers").is_int64());

    const auto& states = result.at("chainstates").as_array();
    BC_REQUIRE_EQUAL(states.size(), 1u);
    BC_REQUIRE_EQUAL(states.at(0).at("blocks").as_int64(), 9);
    BC_REQUIRE_EQUAL(as_text(states.at(0).at("bestblockhash")), block9);
    BC_REQUIRE_EQUAL(states.at(0).at("verificationprogress").as_double(), 1.0);
    BC_REQUIRE(states.at(0).at("validated").as_bool());
}

// Empty until the zeromq service is introduced and configured.
BC_AUTO_TEST_CASE(bitcoind_rpc__getzmqnotifications__no_publishers__empty)
{
    const auto response = rpc("getzmqnotifications");
    BC_REQUIRE(response.at("result").is_array());
    BC_REQUIRE(response.at("result").as_array().empty());
}

// Ten block store, so the default window is bounded to height - 1.
BC_AUTO_TEST_CASE(bitcoind_rpc__getchaintxstats__default__window_to_top)
{
    const auto response = rpc("getchaintxstats");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("window_final_block_height").as_int64(), 9);
    BC_REQUIRE_EQUAL(as_text(result.at("window_final_block_hash")), block9);
    BC_REQUIRE_EQUAL(result.at("window_block_count").as_int64(), 8);
    BC_REQUIRE_EQUAL(result.at("window_tx_count").as_int64(), 8);
}

// Ten blocks of one tx each, genesis included.
BC_AUTO_TEST_CASE(bitcoind_rpc__getchaintxstats__default__txcount_ten)
{
    const auto response = rpc("getchaintxstats");
    BC_REQUIRE_EQUAL(response.at("result").at("txcount").as_int64(), 10);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getchaintxstats__zero_window__no_interval)
{
    const auto response = rpc("getchaintxstats", "[0]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("window_block_count").as_int64(), 0);
    BC_REQUIRE(!result.as_object().contains("window_interval"));
    BC_REQUIRE(!result.as_object().contains("txrate"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getchaintxstats__window_five__five_txs)
{
    const auto response = rpc("getchaintxstats", "[5]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("window_block_count").as_int64(), 5);
    BC_REQUIRE_EQUAL(result.at("window_tx_count").as_int64(), 5);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getchaintxstats__window_exceeds_height__error)
{
    const auto response = rpc("getchaintxstats", "[10]");
    BC_REQUIRE(has_error(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getchaintxstats__block_hash__that_block)
{
    const auto response = rpc("getchaintxstats", "[2, \"" + block5 + "\"]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("window_final_block_height").as_int64(), 5);
    BC_REQUIRE_EQUAL(result.at("window_tx_count").as_int64(), 2);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__uptime__running__seconds)
{
    const auto response = rpc("uptime");
    BC_REQUIRE(response.at("result").is_int64());
    BC_REQUIRE(response.at("result").as_int64() >= 0);
}

// The test fixture makes no peer connections.
BC_AUTO_TEST_CASE(bitcoind_rpc__getconnectioncount__no_peers__zero)
{
    const auto response = rpc("getconnectioncount");
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), 0);
}

// No peer channels, so the capture and accumulated totals are both empty.
BC_AUTO_TEST_CASE(bitcoind_rpc__getnettotals__no_channels__zero)
{
    const auto response = rpc("getnettotals");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("totalbytesrecv").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("totalbytessent").as_int64(), 0);
    BC_REQUIRE(result.at("timemillis").as_int64() > 0);
    BC_REQUIRE_EQUAL(result.at("uploadtarget").at("target").as_int64(), 0);
    BC_REQUIRE(!result.at("uploadtarget").at("target_reached").as_bool());
}

// The fixture rate limits 2 inbound and 3 outbound at 1000 bytes/second.
BC_FIXTURE_TEST_CASE(bitcoind_rpc__getnettotals__rate_limited__effective_target, bitcoind_limited_setup_fixture)
{
    const auto response = rpc("getnettotals");
    const auto& target = response.at("result").at("uploadtarget");
    BC_REQUIRE_EQUAL(target.at("timeframe").as_int64(), 86400);
    BC_REQUIRE_EQUAL(target.at("target").as_int64(), 5 * 1000 * 86400);
    BC_REQUIRE_EQUAL(target.at("bytes_left_in_cycle").as_int64(), 5 * 1000 * 86400);
    BC_REQUIRE_EQUAL(target.at("time_left_in_cycle").as_int64(), 86400);
    BC_REQUIRE(!target.at("target_reached").as_bool());
    BC_REQUIRE(target.at("serve_historical_blocks").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrpcinfo__default__logpath_and_no_active)
{
    const auto response = rpc("getrpcinfo");
    const auto& result = response.at("result");
    BC_REQUIRE(result.at("active_commands").as_array().empty());
    BC_REQUIRE(!as_text(result.at("logpath")).empty());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmemoryinfo__default__zero_locked)
{
    const auto response = rpc("getmemoryinfo");
    const auto& locked = response.at("result").at("locked");
    BC_REQUIRE_EQUAL(locked.at("total").as_int64(), 0);
    BC_REQUIRE_EQUAL(locked.at("locked").as_int64(), 0);
    BC_REQUIRE_EQUAL(locked.at("chunks_used").as_int64(), 0);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmemoryinfo__mallocinfo__error)
{
    const auto response = rpc("getmemoryinfo", "[\"mallocinfo\"]");
    BC_REQUIRE(has_error(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__logging__default__levels)
{
    const auto response = rpc("logging");
    const auto& result = response.at("result");
    BC_REQUIRE(result.as_object().contains("application"));
    BC_REQUIRE(result.as_object().contains("verbose"));
    BC_REQUIRE(result.at("fault").is_bool());
}

// Levels are compiled in or out, so they cannot be changed at run time.
BC_AUTO_TEST_CASE(bitcoind_rpc__logging__include__error)
{
    const auto response = rpc("logging", "[[\"news\"]]");
    BC_REQUIRE(has_error(response));
}

// Proof produced by gettxoutproof verifies to proven txid (round trip over
// merkle block wire form).
BC_AUTO_TEST_CASE(bitcoind_rpc__txoutproof__round_trip__proven_txid)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto proof = rpc("gettxoutproof", "[[\"" + txid + "\"], \"" + block1 + "\"]");
    REQUIRE_NO_THROW_TRUE(proof.at("result").is_string());

    const auto verified = rpc("verifytxoutproof", "[\"" + as_text(proof.at("result")) + "\"]");
    const auto& result = verified.at("result");
    BC_REQUIRE_EQUAL(result.as_array().size(), 1u);
    BC_REQUIRE_EQUAL(as_text(result.at(0)), txid);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutproof__empty_txids__error)
{
    const auto response = rpc("gettxoutproof", "[[]]");
    BC_REQUIRE(has_error(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutproof__unknown_txid__error)
{
    const auto response = rpc("gettxoutproof", "[[\"" + encode_hash(system::one_hash) + "\"]]");
    BC_REQUIRE(has_error(response));
}

// A structurally valid proof for a block not in the store proves nothing.
BC_AUTO_TEST_CASE(bitcoind_rpc__verifytxoutproof__garbage__error)
{
    const auto response = rpc("verifytxoutproof", "[\"00\"]");
    BC_REQUIRE(has_error(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__verifytxoutproof__not_hex__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("verifytxoutproof", "[\"zz\"]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__verifytxoutproof__wrong_merkle_root__empty)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto proof = rpc("gettxoutproof", "[[\"" + txid + "\"], \"" + block1 + "\"]");
    auto tampered = as_text(proof.at("result"));
    BC_REQUIRE_EQUAL(tampered.substr(72, 2), "98");

    tampered.replace(72, 2, "00");
    const auto verified = rpc("verifytxoutproof", "[\"" + tampered + "\"]");
    BC_REQUIRE(verified.at("result").as_array().empty());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutproof__not_hash_txid__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("gettxoutproof", "[[\"nothex\"]]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutproof__duplicate_txid__invalid_parameter)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    BC_REQUIRE(has_code(rpc("gettxoutproof", "[[\"" + txid + "\", \"" + txid + "\"]]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutproof__not_hash_block__invalid_parameter)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    BC_REQUIRE(has_code(rpc("gettxoutproof", "[[\"" + txid + "\"], \"nothex\"]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutproof__txid_not_in_block__invalid_address)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    BC_REQUIRE(has_code(rpc("gettxoutproof", "[[\"" + txid + "\"], \"" + block5 + "\"]"), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getdeploymentinfo__ten_block_store__top_unactivated)
{
    const auto response = rpc("getdeploymentinfo");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), 9);
    BC_REQUIRE_EQUAL(as_text(result.at("hash")), block9);
    BC_REQUIRE_EQUAL(as_text(result.at("deployments").at("bip34").at("type")), "buried");
    BC_REQUIRE(!result.at("deployments").at("bip34").as_object().contains("height"));
    BC_REQUIRE(!result.at("deployments").at("csv").as_object().contains("height"));
    BC_REQUIRE(!result.at("deployments").at("segwit").as_object().contains("height"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getdeploymentinfo__csv_always_active__bip9_unsignaled)
{
    const auto response = rpc("getdeploymentinfo");
    const auto& csv = response.at("result").at("deployments").at("csv");
    BC_REQUIRE_EQUAL(as_text(csv.at("type")), "bip9");
    BC_REQUIRE_EQUAL(as_text(csv.at("bip9").at("status")), "active");
    BC_REQUIRE(!csv.at("bip9").as_object().contains("bit"));
    BC_REQUIRE_EQUAL(csv.at("bip9").at("start_time").as_int64(), -1);
    BC_REQUIRE(csv.at("bip9").as_object().contains("timeout"));
    BC_REQUIRE(csv.at("bip9").as_object().contains("min_activation_height"));
}

// bitcoind buried taproot and no longer reports it as a deployment.
BC_AUTO_TEST_CASE(bitcoind_rpc__getdeploymentinfo__taproot__absent)
{
    const auto response = rpc("getdeploymentinfo");
    BC_REQUIRE(!response.at("result").at("deployments").as_object().contains("taproot"));
}

// No fork activates within the ten block store, so none are active.
BC_AUTO_TEST_CASE(bitcoind_rpc__getdeploymentinfo__below_activation__inactive)
{
    const auto response = rpc("getdeploymentinfo");
    const auto& deployments = response.at("result").at("deployments");
    BC_REQUIRE(!deployments.at("bip34").at("active").as_bool());
    BC_REQUIRE(!deployments.at("segwit").at("active").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getdeploymentinfo__block_hash__that_block)
{
    const auto response = rpc("getdeploymentinfo", hash_param(test::block5_hash));
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), 5);
    BC_REQUIRE_EQUAL(as_text(result.at("hash")), block5);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getdeploymentinfo__unknown_hash__error)
{
    const auto response = rpc("getdeploymentinfo", hash_param(system::one_hash));
    BC_REQUIRE(has_error(response));
}

// batch
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(bitcoind_rpc__batch__two_requests__two_ordered_responses)
{
    const auto response = rpc_body(
        R"([{"jsonrpc":"2.0","id":1,"method":"getblockcount","params":[]},)"
        R"({"jsonrpc":"2.0","id":2,"method":"getbestblockhash","params":[]}])");

    BC_REQUIRE(response.is_array());
    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 2u);
    BC_REQUIRE_EQUAL(batch.at(0).at("id").as_int64(), 1);
    BC_REQUIRE_EQUAL(batch.at(0).at("result").as_int64(), 9);
    BC_REQUIRE_EQUAL(batch.at(1).at("id").as_int64(), 2);
    BC_REQUIRE_EQUAL(as_text(batch.at(1).at("result")), block9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__batch__single_element__array_of_one)
{
    const auto response = rpc_body(
        R"([{"jsonrpc":"2.0","id":7,"method":"getblockcount","params":[]}])");

    BC_REQUIRE(response.is_array());
    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 1u);
    BC_REQUIRE_EQUAL(batch.at(0).at("id").as_int64(), 7);
    BC_REQUIRE_EQUAL(batch.at(0).at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__batch__two_estimates__two_ordered_responses)
{
    const auto response = rpc_body(R"([{"jsonrpc":"2.0","id":1,"method":"estimatesmartfee","params":[2,"CONSERVATIVE"]},{"jsonrpc":"2.0","id":2,"method":"estimatesmartfee","params":[3,"CONSERVATIVE"]}])");
    BC_REQUIRE(response.is_array());
    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 2u);
    BC_REQUIRE_EQUAL(batch.at(0).at("id").as_int64(), 1);
    BC_REQUIRE_EQUAL(batch.at(0).at("result").at("blocks").as_int64(), 2);
    BC_REQUIRE_EQUAL(batch.at(1).at("id").as_int64(), 2);
    BC_REQUIRE_EQUAL(batch.at(1).at("result").at("blocks").as_int64(), 3);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__batch__single_estimate__array_of_one)
{
    const auto response = rpc_body(R"([{"jsonrpc":"2.0","id":7,"method":"estimatesmartfee","params":[2,"CONSERVATIVE"]}])");
    BC_REQUIRE(response.is_array());
    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 1u);
    BC_REQUIRE_EQUAL(batch.at(0).at("id").as_int64(), 7);
    BC_REQUIRE_EQUAL(batch.at(0).at("result").at("blocks").as_int64(), 2);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__batch__mempool_info_then_estimate__two_ordered_responses)
{
    const auto response = rpc_body(R"([{"jsonrpc":"2.0","id":1,"method":"getmempoolinfo","params":[]},{"jsonrpc":"2.0","id":2,"method":"estimatesmartfee","params":[2,"CONSERVATIVE"]}])");
    BC_REQUIRE(response.is_array());
    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 2u);
    BC_REQUIRE_EQUAL(batch.at(0).at("id").as_int64(), 1);
    BC_REQUIRE(has_code(batch.at(0), -33));
    BC_REQUIRE_EQUAL(batch.at(1).at("id").as_int64(), 2);
    BC_REQUIRE_EQUAL(batch.at(1).at("result").at("blocks").as_int64(), 2);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__batch__error_element__delivered_in_order)
{
    const auto unknown = hash_param(null_hash, "1");
    const auto response = rpc_body(std::format(
        R"([{{"jsonrpc":"2.0","id":1,"method":"getblockcount","params":[]}},)"
        R"({{"jsonrpc":"2.0","id":2,"method":"getrawtransaction","params":{}}},)"
        R"({{"jsonrpc":"2.0","id":3,"method":"getblockcount","params":[]}}])",
            unknown));

    BC_REQUIRE(response.is_array());
    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 3u);
    BC_REQUIRE_EQUAL(batch.at(0).at("result").as_int64(), 9);
    BC_REQUIRE_EQUAL(batch.at(1).at("id").as_int64(), 2);
    BC_REQUIRE(has_error(batch.at(1)));
    BC_REQUIRE_EQUAL(batch.at(2).at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__batch__parameter_fault__type_error_in_order)
{
    const auto response = rpc_body(R"([{"jsonrpc":"2.0","id":1,"method":"getblockcount","params":[]},{"jsonrpc":"2.0","id":2,"method":"getblockhash","params":["x"]},{"jsonrpc":"2.0","id":3,"method":"getblockcount","params":[]}])");
    BC_REQUIRE(response.is_array());
    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 3u);
    BC_REQUIRE_EQUAL(batch.at(0).at("result").as_int64(), 9);
    BC_REQUIRE_EQUAL(batch.at(1).at("id").as_int64(), 2);
    BC_REQUIRE(has_code(batch.at(1), -3));
    BC_REQUIRE_EQUAL(batch.at(2).at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__batch__query_notification__omitted)
{
    const auto response = rpc_body(
        R"([{"jsonrpc":"2.0","method":"getblockhash","params":[10]},)"
        R"({"jsonrpc":"2.0","id":1,"method":"getblockcount","params":[]}])");

    BC_REQUIRE(response.is_array());
    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 1u);
    BC_REQUIRE_EQUAL(batch.at(0).at("id").as_int64(), 1);
    BC_REQUIRE_EQUAL(batch.at(0).at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__batch__command_notification__executed_omitted)
{
    const auto response = rpc_body(
        R"([{"jsonrpc":"2.0","method":"setnetworkactive","params":[false]},)"
        R"({"jsonrpc":"2.0","id":1,"method":"getnetworkinfo","params":[]},)"
        R"({"jsonrpc":"2.0","method":"setnetworkactive","params":[true]}])");

    BC_REQUIRE(response.is_array());
    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 1u);
    BC_REQUIRE(!batch.at(0).at("result").at("networkactive").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__batch__notifications_only__ok)
{
    const auto result = rpc_body_status(
        R"([{"jsonrpc":"2.0","method":"getblockcount","params":[]},)"
        R"({"jsonrpc":"2.0","method":"getblockhash","params":[10]}])");

    BC_REQUIRE(result == bitcoind_setup_fixture::status::ok);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__batch__unversioned_second_element__results)
{
    const auto response = rpc_body(R"([{"jsonrpc":"2.0","id":1,"method":"getblockcount","params":[]},{"id":2,"method":"getblockcount","params":[]}])");
    BC_REQUIRE(response.is_array());

    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 2u);
    BC_REQUIRE_EQUAL(batch.at(0).at("id").as_int64(), 1);
    BC_REQUIRE_EQUAL(batch.at(0).at("result").as_int64(), 9);
    BC_REQUIRE_EQUAL(batch.at(1).at("id").as_int64(), 2);
    BC_REQUIRE_EQUAL(batch.at(1).at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__batch__unversioned_element__result)
{
    const auto response = rpc_body(R"([{"id":1,"method":"getblockcount","params":[]}])");
    BC_REQUIRE(response.is_array());

    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 1u);
    BC_REQUIRE_EQUAL(batch.at(0).at("id").as_int64(), 1);
    BC_REQUIRE_EQUAL(batch.at(0).at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__unversioned__result_null_error_no_jsonrpc)
{
    const auto response = rpc_body(R"({"id":1,"method":"getblockcount","params":[]})");
    BC_REQUIRE(response.is_object());

    const auto& object = response.as_object();
    BC_REQUIRE(!object.contains("jsonrpc"));
    BC_REQUIRE(object.at("error").is_null());
    BC_REQUIRE_EQUAL(object.at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__v1__result_null_error_no_jsonrpc)
{
    const auto response = rpc_body(R"({"jsonrpc":"1.0","id":1,"method":"getblockcount","params":[]})");
    BC_REQUIRE(response.is_object());

    const auto& object = response.as_object();
    BC_REQUIRE(!object.contains("jsonrpc"));
    BC_REQUIRE(object.at("error").is_null());
    BC_REQUIRE_EQUAL(object.at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__batch__empty__invalid_request)
{
    const auto response = rpc_body("[]");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE_EQUAL(as_text(response.at("jsonrpc")), "2.0");
    BC_REQUIRE(response.at("id").is_null());
    BC_REQUIRE_EQUAL(response.at("error").at("code").as_int64(), network::rpc::reserved::invalid_request);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__batch__missing_method_element__invalid_request_element_in_order)
{
    const auto response = rpc_body(R"([{"jsonrpc":"2.0","id":1,"method":"getblockcount","params":[]},{"jsonrpc":"2.0","id":2,"params":[]},{"jsonrpc":"2.0","id":3,"method":"getblockcount","params":[]}])");
    BC_REQUIRE(response.is_array());

    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 3u);
    BC_REQUIRE_EQUAL(batch.at(0).at("result").as_int64(), 9);
    BC_REQUIRE_EQUAL(batch.at(1).at("id").as_int64(), 2);
    BC_REQUIRE_EQUAL(batch.at(1).at("error").at("code").as_int64(), network::rpc::reserved::invalid_request);
    BC_REQUIRE_EQUAL(batch.at(2).at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__batch__empty__ok)
{
    BC_REQUIRE_EQUAL(rpc_body_status("[]"), status::ok);
}

// protocol violations
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(bitcoind_rpc__malformed_json__parse_error_null_id)
{
    const auto response = rpc_body(R"({"id":1,"method":})");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("error"), serialize(response));
    BC_REQUIRE(response.at("id").is_null());
    BC_REQUIRE_EQUAL(response.at("error").at("code").as_int64(), network::rpc::reserved::parse_error);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__malformed_json__internal_server_error)
{
    BC_REQUIRE_EQUAL(rpc_body_status(R"({"id":1,"method":})"), status::internal_server_error);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__missing_method__invalid_request_with_id)
{
    const auto response = rpc_body(R"({"id":5,"params":[]})");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("error"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 5);
    BC_REQUIRE_EQUAL(response.at("error").at("code").as_int64(), network::rpc::reserved::invalid_request);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__missing_method__v1__bad_request)
{
    BC_REQUIRE_EQUAL(rpc_body_status(R"({"id":5,"params":[]})"), status::bad_request);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__missing_method__v2__ok)
{
    BC_REQUIRE_EQUAL(rpc_body_status(R"({"jsonrpc":"2.0","id":5,"params":[]})"), status::ok);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__websocket_malformed_json__parse_error_null_id)
{
    BC_REQUIRE(!ws_upgrade());
    ws_notify(R"({"id":1,"method":})");

    const auto response = ws_read();
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("error"), serialize(response));
    BC_REQUIRE(response.at("id").is_null());
    BC_REQUIRE_EQUAL(response.at("error").at("code").as_int64(), network::rpc::reserved::parse_error);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__websocket_missing_method__invalid_request_with_id)
{
    BC_REQUIRE(!ws_upgrade());
    ws_notify(R"({"jsonrpc":"2.0","id":5,"params":[]})");

    const auto response = ws_read();
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("error"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 5);
    BC_REQUIRE_EQUAL(response.at("error").at("code").as_int64(), network::rpc::reserved::invalid_request);
}

// http status
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(bitcoind_rpc__status__v1_success__ok)
{
    BC_REQUIRE_EQUAL(rpc_body_status(R"({"id":1,"method":"getblockcount","params":[]})"), status::ok);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__status__v1_method_not_found__not_found)
{
    BC_REQUIRE_EQUAL(rpc_body_status(R"({"id":1,"method":"nosuchmethod","params":[]})"), status::not_found);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__status__v1_method_not_found__error_body)
{
    BC_REQUIRE(has_code(rpc_body(R"({"id":1,"method":"nosuchmethod","params":[]})"), -32601));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__status__v1_application_error__internal_server_error)
{
    BC_REQUIRE_EQUAL(rpc_body_status(R"({"id":1,"method":"getblockhash","params":[10]})"), status::internal_server_error);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__status__v1_application_error__error_body)
{
    BC_REQUIRE(has_code(rpc_body(R"({"id":1,"method":"getblockhash","params":[10]})"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__status__v2_method_not_found__ok)
{
    BC_REQUIRE_EQUAL(rpc_body_status(R"({"jsonrpc":"2.0","id":1,"method":"nosuchmethod","params":[]})"), status::ok);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__status__v2_application_error__ok)
{
    BC_REQUIRE_EQUAL(rpc_body_status(R"({"jsonrpc":"2.0","id":1,"method":"getblockhash","params":[10]})"), status::ok);
}

// v1 named params
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(bitcoind_rpc__named_params__v1_getblockhash__expected)
{
    const auto response = rpc_body(R"({"jsonrpc":"1.0","id":1,"method":"getblockhash","params":{"height":1}})");
    BC_REQUIRE(response.is_object() && response.as_object().contains("result"));
    BC_REQUIRE_EQUAL(response.at("result").as_string(), encode_hash(test::block1_hash));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__named_params__no_version_getblockhash__expected)
{
    const auto response = rpc_body(R"({"id":1,"method":"getblockhash","params":{"height":1}})");
    BC_REQUIRE(response.is_object() && response.as_object().contains("result"));
    BC_REQUIRE_EQUAL(response.at("result").as_string(), encode_hash(test::block1_hash));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__named_params__websocket_v1_getblockhash__expected)
{
    BC_REQUIRE(!ws_upgrade());

    ws_notify(R"({"jsonrpc":"1.0","id":1,"method":"getblockhash","params":{"height":1}})");
    const auto response = ws_read();
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").as_string(), encode_hash(test::block1_hash));

    const auto count = ws_rpc("getblockcount");
    BC_REQUIRE_EQUAL(count.at("result").as_int64(), 9);
}

// content type
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(bitcoind_rpc__content_type__application_json_rpc__json_rpc)
{
    const auto response = rpc_typed(R"({"jsonrpc":"2.0","id":1,"method":"getblockcount","params":[]})", "application/json-rpc");
    BC_REQUIRE(response.is_object() && response.as_object().contains("result"));
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__content_type__text_plain__json_rpc)
{
    const auto response = rpc_typed(R"({"jsonrpc":"2.0","id":1,"method":"getblockcount","params":[]})", "text/plain;");
    BC_REQUIRE(response.is_object() && response.as_object().contains("result"));
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__content_type__form_urlencoded__json_rpc)
{
    const auto response = rpc_typed(R"({"jsonrpc":"2.0","id":1,"method":"getblockcount","params":[]})", "application/x-www-form-urlencoded");
    BC_REQUIRE(response.is_object() && response.as_object().contains("result"));
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__content_type__missing__json_rpc)
{
    const auto response = rpc_typed(R"({"jsonrpc":"2.0","id":1,"method":"getblockcount","params":[]})", "");
    BC_REQUIRE(response.is_object() && response.as_object().contains("result"));
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), 9);
}

// notifications
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(bitcoind_rpc__notification__v2_missing_id__no_content)
{
    const auto result = rpc_body_status(R"({"jsonrpc":"2.0","method":"getblockcount","params":[]})");
    BC_REQUIRE(result == bitcoind_setup_fixture::status::no_content);
}

// bitcoind answers a v1 null id notification (non-compliant, reproduced).
BC_AUTO_TEST_CASE(bitcoind_rpc__notification__v1_null_id__answered)
{
    const auto response = rpc_body(R"({"id":null,"method":"getblockcount","params":[]})");
    BC_REQUIRE(response.at("id").is_null());
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__notification__v1_missing_id__answered)
{
    const auto response = rpc_body(R"({"method":"getblockcount","params":[]})");
    BC_REQUIRE(response.at("id").is_null());
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__v1_missing_params__answered)
{
    const auto response = rpc_body(R"({"id":1,"method":"getblockcount"})");
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 1);
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__v1_null_params__answered)
{
    const auto response = rpc_body(R"({"id":1,"method":"getblockcount","params":null})");
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 1);
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__notification__ws_v2_missing_id__no_response)
{
    BC_REQUIRE(!ws_upgrade());

    ws_notify(R"({"jsonrpc":"2.0","method":"getblockcount","params":[]})");
    const auto response = ws_rpc("getblockcount");
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 0);
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), 9);
}

// downgrade (tcp)
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockcount__downgraded__nine)
{
    const auto response = tcp_rpc("getblockcount");
    BC_REQUIRE(response.at("result").is_int64());
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getbestblockhash__downgraded__block9)
{
    const auto response = tcp_rpc("getbestblockhash");
    BC_REQUIRE_EQUAL(as_text(response.at("result")), block9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockcount__downgraded_second__nine)
{
    BC_REQUIRE_EQUAL(tcp_rpc("getblockcount").at("result").as_int64(), 9);

    // The downgrade is latched, so the connection remains tcp.
    BC_REQUIRE_EQUAL(tcp_rpc("getblockcount").at("result").as_int64(), 9);
}

// websocket
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockcount__websocket__nine)
{
    BC_REQUIRE(!ws_upgrade());

    const auto response = ws_rpc("getblockcount");
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getbestblockhash__websocket__block9)
{
    BC_REQUIRE(!ws_upgrade());

    const auto response = ws_rpc("getbestblockhash");
    BC_REQUIRE_EQUAL(as_text(response.at("result")), block9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockhash__websocket__block5)
{
    BC_REQUIRE(!ws_upgrade());

    const auto response = ws_rpc("getblockhash", "[5]");
    BC_REQUIRE_EQUAL(as_text(response.at("result")), block5);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockchaininfo__websocket__expected)
{
    BC_REQUIRE(!ws_upgrade());

    const auto response = ws_rpc("getblockchaininfo");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(as_text(result.at("chain")), "main");
    BC_REQUIRE_EQUAL(result.at("blocks").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__unknown_method__websocket__error_keeps_connection)
{
    BC_REQUIRE(!ws_upgrade());

    const auto unknown = ws_rpc("nosuchmethod");
    REQUIRE_NO_THROW_TRUE(unknown.at("error").is_object());

    const auto response = ws_rpc("getblockcount");
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__response__websocket__id_matches_request)
{
    BC_REQUIRE(!ws_upgrade());

    const auto response = ws_rpc("getblockcount");
    BC_REQUIRE_EQUAL(response.at("id").as_int64(), 0);
}


// descriptor activity

// Block one's coinbase output is watched via its raw script descriptor.
BC_AUTO_TEST_CASE(bitcoind_rpc__getdescriptoractivity__block1_coinbase__one_receive)
{
    const auto hash = encode_hash(test::block1.hash());
    const auto script = encode_base16(test::block1.transactions_ptr()->front()->outputs_ptr()->front()->script().to_data(false));
    const auto response = rpc("getdescriptoractivity", "[[\"" + hash + "\"], [\"raw(" + script + ")\"]]");
    const auto& activity = response.at("result").at("activity");
    BC_REQUIRE_EQUAL(activity.as_array().size(), 1u);
    BC_REQUIRE_EQUAL(as_text(activity.at(0).at("type")), "receive");
    BC_REQUIRE_EQUAL(activity.at(0).at("height").as_int64(), 1);
    BC_REQUIRE_EQUAL(activity.at(0).at("amount").as_double(), 50.0);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getdescriptoractivity__unknown_block__not_found)
{
    const auto response = rpc("getdescriptoractivity", "[[\"0000000000000000000000000000000000000000000000000000000000000001\"], []]");
    REQUIRE_NO_THROW_TRUE(response.as_object().contains("error"));
}

// scanblocks

// The fixture runs with block filters disabled.
BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__unknown_action__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("scanblocks", "[\"bogus\", []]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__status__null)
{
    const auto response = rpc("scanblocks", "[\"status\"]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_null());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__abort__false)
{
    const auto response = rpc("scanblocks", "[\"abort\"]");
    REQUIRE_NO_THROW_FALSE(response.at("result").as_bool());
}

// gettxoutsetinfo

// Genesis output excluded from utxo set.
// TODO: pin hash_serialized_3/muhash digests against bitcoind vectors.
BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutsetinfo__default__expected)
{
    const auto response = rpc("gettxoutsetinfo");
    const auto& result = response.at("result");
    BC_REQUIRE(result.is_object());
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), 9);
    BC_REQUIRE_EQUAL(as_text(result.at("bestblock")), block9);
    BC_REQUIRE_EQUAL(result.at("transactions").as_int64(), 9);
    BC_REQUIRE_EQUAL(result.at("txouts").as_int64(), 9);
    BC_REQUIRE_EQUAL(result.at("bogosize").as_int64(), 9 * (50 + 67));
    BC_REQUIRE_EQUAL(result.at("disk_size").as_int64(), 9 * (48 + 1 + 67));
    BC_REQUIRE_EQUAL(result.at("total_amount").as_double(), 450.0);
    BC_REQUIRE_EQUAL(as_text(result.at("hash_serialized_3")).size(), 64u);
    BC_REQUIRE(!result.as_object().contains("muhash"));
}

// Ten coinbase-only blocks issue 500 and retain 450, genesis coinbase excluded.
BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutsetinfo__default__genesis_unspendable)
{
    const auto response = rpc("gettxoutsetinfo");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("total_amount").as_double(), 450.0);
    BC_REQUIRE_EQUAL(result.at("total_unspendable_amount").as_double(), 50.0);

    const auto& info = result.at("block_info");
    BC_REQUIRE_EQUAL(info.at("coinbase").as_double(), 50.0);
    BC_REQUIRE_EQUAL(info.at("prevout_spent").as_double(), 0.0);
    BC_REQUIRE_EQUAL(info.at("new_outputs_ex_coinbase").as_double(), 0.0);
    BC_REQUIRE_EQUAL(info.at("unspendable").as_double(), 0.0);
    BC_REQUIRE_EQUAL(info.at("unspendables").at("scripts").as_double(), 0.0);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutsetinfo__muhash__expected)
{
    const auto response = rpc("gettxoutsetinfo", "[\"muhash\"]");
    const auto& result = response.at("result");
    BC_REQUIRE(result.is_object());
    BC_REQUIRE_EQUAL(result.at("txouts").as_int64(), 9);
    BC_REQUIRE_EQUAL(result.at("total_amount").as_double(), 450.0);
    BC_REQUIRE_EQUAL(as_text(result.at("muhash")).size(), 64u);
    BC_REQUIRE(!result.as_object().contains("hash_serialized_3"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutsetinfo__none__expected)
{
    const auto response = rpc("gettxoutsetinfo", "[\"none\"]");
    const auto& result = response.at("result");
    BC_REQUIRE(result.is_object());
    BC_REQUIRE_EQUAL(result.at("transactions").as_int64(), 9);
    BC_REQUIRE_EQUAL(result.at("txouts").as_int64(), 9);
    BC_REQUIRE_EQUAL(result.at("disk_size").as_int64(), 9 * (48 + 1 + 67));
    BC_REQUIRE(!result.as_object().contains("hash_serialized_3"));
    BC_REQUIRE(!result.as_object().contains("muhash"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutsetinfo__bad_hash_type__invalid)
{
    const auto response = rpc("gettxoutsetinfo", "[\"sha256\"]");
    BC_REQUIRE(has_error(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutsetinfo__height__expected)
{
    const auto response = rpc("gettxoutsetinfo", "[\"none\", 5]");
    const auto& result = response.at("result");
    BC_REQUIRE(result.is_object());
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), 5);
    BC_REQUIRE_EQUAL(as_text(result.at("bestblock")), block5);
    BC_REQUIRE_EQUAL(result.at("transactions").as_int64(), 5);
    BC_REQUIRE_EQUAL(result.at("txouts").as_int64(), 5);
    BC_REQUIRE_EQUAL(result.at("total_amount").as_double(), 250.0);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutsetinfo__hash__expected)
{
    const auto params = "[\"muhash\", \"" + block5 + "\"]";
    const auto response = rpc("gettxoutsetinfo", params);
    const auto& result = response.at("result");
    BC_REQUIRE(result.is_object());
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), 5);
    BC_REQUIRE_EQUAL(as_text(result.at("bestblock")), block5);
    BC_REQUIRE_EQUAL(as_text(result.at("muhash")).size(), 64u);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutsetinfo__serialized_at_height__expected)
{
    const auto response = rpc("gettxoutsetinfo", "[\"hash_serialized_3\", 5]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), 5);
    BC_REQUIRE_EQUAL(as_text(result.at("hash_serialized_3")).size(), 64u);
}

// bitcoind rejects the use_index contradiction.
BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutsetinfo__no_index_at_height__invalid)
{
    const auto response = rpc("gettxoutsetinfo", "[\"muhash\", 5, false]");
    BC_REQUIRE(has_error(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutsetinfo__not_hash__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("gettxoutsetinfo", "[\"none\", \"nothex\"]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutsetinfo__fractional_height__misc_error)
{
    BC_REQUIRE(has_code(rpc("gettxoutsetinfo", "[\"none\", 1.5]"), -1));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutsetinfo__boolean_height__type_error)
{
    BC_REQUIRE(has_code(rpc("gettxoutsetinfo", "[\"none\", true]"), -3));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutsetinfo__above_top__invalid_address)
{
    BC_REQUIRE(has_code(rpc("gettxoutsetinfo", "[\"none\", 10]"), -5));
}

// preciousblock

BC_AUTO_TEST_CASE(bitcoind_rpc__preciousblock__archived__null)
{
    const auto response = rpc("preciousblock", hash_param(test::block5_hash));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_null());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__preciousblock__unknown__invalid_address)
{
    const std::string unknown(64, '1');
    const auto response = rpc("preciousblock", "[\"" + unknown + "\"]");
    BC_REQUIRE(has_code(response, -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__preciousblock__not_hash__invalid_parameter)
{
    const auto response = rpc("preciousblock", "[\"nothex\"]");
    BC_REQUIRE(has_code(response, -8));
}

// scantxoutset

BC_AUTO_TEST_CASE(bitcoind_rpc__scantxoutset__unknown_action__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("scantxoutset", "[\"bogus\"]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scantxoutset__status__null)
{
    const auto response = rpc("scantxoutset", "[\"status\"]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_null());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scantxoutset__abort__false)
{
    const auto response = rpc("scantxoutset", "[\"abort\"]");
    REQUIRE_NO_THROW_FALSE(response.at("result").as_bool());
}

// bitcoind scans the full set when given nothing to match (success, empty).
BC_AUTO_TEST_CASE(bitcoind_rpc__scantxoutset__empty_scanobjects__empty)
{
    const auto response = rpc("scantxoutset", "[\"start\", []]");
    const auto& result = response.at("result");
    BC_REQUIRE(result.is_object());
    BC_REQUIRE(result.at("success").as_bool());
    BC_REQUIRE(result.at("unspents").as_array().empty());
    BC_REQUIRE_EQUAL(result.at("total_amount").as_double(), 0.0);
}

// The genesis output is excluded from the utxo set.
BC_AUTO_TEST_CASE(bitcoind_rpc__scantxoutset__genesis_pk__excluded)
{
    const auto response = rpc("scantxoutset", "[\"start\", [\"pk(04678afdb0fe5548271967f1a67130b7105cd6a828e03909a67962e0ea1f61deb649f6bc3f4cef38c4f35504e51ec112de5c384df7ba0b8d578a4c702b6bf11d5f)\"]]");
    const auto& result = response.at("result");
    BC_REQUIRE(result.is_object());
    BC_REQUIRE(result.at("success").as_bool());
    BC_REQUIRE(result.at("unspents").as_array().empty());
    BC_REQUIRE_EQUAL(result.at("total_amount").as_double(), 0.0);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scantxoutset__block1_script__expected)
{
    const auto& coinbase = *test::block1.transactions_ptr()->front();
    const auto txid = encode_hash(coinbase.hash(false));
    const auto script = coinbase.outputs_ptr()->front()->script().to_data(false);
    const auto params = "[\"start\", [\"raw(" + encode_base16(script) + ")\"]]";

    const auto response = rpc("scantxoutset", params);
    const auto& result = response.at("result");
    BC_REQUIRE(result.is_object());
    BC_REQUIRE(result.at("success").as_bool());
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), 9);
    BC_REQUIRE_EQUAL(as_text(result.at("bestblock")), block9);
    BC_REQUIRE_EQUAL(result.at("txouts").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("total_amount").as_double(), 50.0);

    const auto& unspents = result.at("unspents").as_array();
    BC_REQUIRE_EQUAL(unspents.size(), 1u);
    const auto& unspent = unspents.front();
    BC_REQUIRE_EQUAL(as_text(unspent.at("txid")), txid);
    BC_REQUIRE_EQUAL(unspent.at("vout").as_int64(), 0);
    BC_REQUIRE_EQUAL(as_text(unspent.at("scriptPubKey")), encode_base16(script));
    BC_REQUIRE_EQUAL(as_text(unspent.at("desc")).find("pk(04"), 0u);
    BC_REQUIRE_EQUAL(unspent.at("amount").as_double(), 50.0);
    BC_REQUIRE(unspent.at("coinbase").as_bool());
    BC_REQUIRE_EQUAL(unspent.at("height").as_int64(), 1);
    BC_REQUIRE_EQUAL(as_text(unspent.at("blockhash")), block1);
    BC_REQUIRE_EQUAL(unspent.at("confirmations").as_int64(), 9);
}

// bitcoind's maximum descriptor range (ParseDescriptorRange).
BC_AUTO_TEST_CASE(bitcoind_rpc__scantxoutset__range_too_large__invalid_parameter)
{
    const auto response = rpc("scantxoutset", "[\"start\", [{\"desc\": "
        "\"pk(04678afdb0fe5548271967f1a67130b7105cd6a828e03909a67962e0ea1f61de"
        "b649f6bc3f4cef38c4f35504e51ec112de5c384df7ba0b8d578a4c702b6bf11d5f)\","
        " \"range\": [0, 1000000]}]]");
    BC_REQUIRE_MESSAGE(has_code(response, -8), serialize(response));
}

// The scan path serves without the address index (recovery-grade).
BC_FIXTURE_TEST_CASE(bitcoind_rpc__scantxoutset__no_address_index__scans,
    bitcoind_no_address_setup_fixture)
{
    const auto& coinbase = *test::block1.transactions_ptr()->front();
    const auto txid = encode_hash(coinbase.hash(false));
    const auto script = coinbase.outputs_ptr()->front()->script().to_data(false);
    const auto params = "[\"start\", [\"raw(" + encode_base16(script) + ")\"]]";

    const auto response = rpc("scantxoutset", params);
    const auto& result = response.at("result");
    BC_REQUIRE(result.is_object());
    BC_REQUIRE(result.at("success").as_bool());

    // The scanned coin count is the full set (blocks 1-9 coinbases).
    BC_REQUIRE_EQUAL(result.at("txouts").as_int64(), 9);
    BC_REQUIRE_EQUAL(result.at("total_amount").as_double(), 50.0);

    const auto& unspents = result.at("unspents").as_array();
    BC_REQUIRE_EQUAL(unspents.size(), 1u);
    const auto& unspent = unspents.front();
    BC_REQUIRE_EQUAL(as_text(unspent.at("txid")), txid);
    BC_REQUIRE_EQUAL(unspent.at("height").as_int64(), 1);
    BC_REQUIRE_EQUAL(unspent.at("confirmations").as_int64(), 9);
}

// openrpc

BC_AUTO_TEST_CASE(bitcoind_rpc__getopenrpcinfo__always__document)
{
    const auto response = rpc("getopenrpcinfo");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(as_text(result.at("openrpc")), "1.4.1");
    BC_REQUIRE(result.at("methods").is_array());
    BC_REQUIRE(!result.at("methods").as_array().empty());
}

// help

BC_AUTO_TEST_CASE(bitcoind_rpc__help__getblock__usage_line)
{
    const auto response = rpc("help", "[\"getblock\"]");
    BC_REQUIRE_EQUAL(as_text(response.at("result")), "getblock blockhash ( verbosity )");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__help__unknown__reported)
{
    const auto response = rpc("help", "[\"nonsense\"]");
    BC_REQUIRE_EQUAL(as_text(response.at("result")), "help: unknown command: nonsense");
}

// descriptors

BC_AUTO_TEST_CASE(bitcoind_rpc__getdescriptorinfo__wpkh__expected)
{
    const auto response = rpc("getdescriptorinfo", "[\"wpkh([d34db33f/84h/0h/0h]xpub6DJ2dNUysrn5Vt36jH2KLBT2i1auw1tTSSomg8PhqNiUtx8QX2SvC9nrHu81fT41fvDUnhMjEzQgXnQjKEu3oaqMSzhSrHMxyyoEAmUHQbY/0/*)\"]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(as_text(result.at("checksum")), "cjjspncu");
    BC_REQUIRE(result.at("isrange").as_bool());
    BC_REQUIRE(result.at("issolvable").as_bool());
    BC_REQUIRE(!result.at("hasprivatekeys").as_bool());
}

// The derived address round-trips to the bip386 vector script.
BC_AUTO_TEST_CASE(bitcoind_rpc__deriveaddresses__tr_bip386__expected)
{
    const auto response = rpc("deriveaddresses", "[\"tr(a34b99f22c790c4e36b2b3c2c35a36db06226e41c692fc82b8b56ac1c540c5bd)#dh4fyxrd\"]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.as_array().size(), 1u);
    const auto address = as_text(result.at(0));
    BC_REQUIRE(address.starts_with("bc1p"));
    const auto validated = rpc("validateaddress", "[\"" + address + "\"]");
    BC_REQUIRE_EQUAL(as_text(validated.at("result").at("scriptPubKey")), "512077aab6e066f8a7419c5ab714c12c67d25007ed55a43cadcacb4d7a970a093f11");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__deriveaddresses__ranged_without_range__invalid)
{
    const auto response = rpc("deriveaddresses", "[\"pkh(xpub68Gmy5EdvgibQVfPdqkBBCHxA5htiqg55crXYuXoQRKfDBFA1WEjWgP6LHhwBZeNK1VTsfTFUHCdrfp1bgwQ9xv5ski8PX9rL2dZXvgGDnw/1/*)#8nhtvxel\"]");
    REQUIRE_NO_THROW_TRUE(response.as_object().contains("error"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__deriveaddresses__range_pair__two_addresses)
{
    const auto response = rpc("deriveaddresses", "[\"pkh(xpub68Gmy5EdvgibQVfPdqkBBCHxA5htiqg55crXYuXoQRKfDBFA1WEjWgP6LHhwBZeNK1VTsfTFUHCdrfp1bgwQ9xv5ski8PX9rL2dZXvgGDnw/1/*)#8nhtvxel\", [3, 4]]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.as_array().size(), 2u);
    BC_REQUIRE(as_text(result.at(0)).starts_with("1"));
}

// network group

BC_AUTO_TEST_CASE(bitcoind_rpc__addnode__remove_no_channels__node_not_added)
{
    // The fixture runs no peer sessions, so the terminator identifies none.
    BC_REQUIRE(has_code(rpc("addnode", R"(["127.0.0.1:8333","remove"])"), -24));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__addnode__remove_malformed__one_invalid_parameter)
{
    const auto removed = rpc("addnode", R"(["foo.bar:foobar:42","remove"])");
    const auto next = rpc("getblockcount");
    BC_REQUIRE(has_code(removed, -8));
    BC_REQUIRE(!has_error(next));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__addnode__bad_command__invalid)
{
    const auto response = rpc("addnode", "[\"127.0.0.1:8333\", \"nonsense\"]");
    REQUIRE_NO_THROW_TRUE(response.as_object().contains("error"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__exportasmap__no_embedded_data__misc_error)
{
    const auto response = rpc("exportasmap", "[\"asmap.dat\"]");
    BC_REQUIRE(has_code(response, -1));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__ping__always__null)
{
    const auto response = rpc("ping");
    BC_REQUIRE(response.at("result").is_null());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getnodeaddresses__empty_pool__empty)
{
    const auto response = rpc("getnodeaddresses");
    BC_REQUIRE(response.at("result").is_array());
    BC_REQUIRE(response.at("result").as_array().empty());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getnodeaddresses__bad_network__invalid)
{
    const auto response = rpc("getnodeaddresses", "[0, \"bogus\"]");
    REQUIRE_NO_THROW_TRUE(response.as_object().contains("error"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getaddrmaninfo__empty_pool__zero_buckets)
{
    const auto response = rpc("getaddrmaninfo");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("all_networks").at("total").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("ipv4").at("tried").as_int64(), 0);
}

BC_FIXTURE_TEST_CASE(bitcoind_rpc__getaddrmaninfo__populated_pool__expected,
    bitcoind_hosts_setup_fixture)
{
    const auto response = rpc("getaddrmaninfo");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("ipv4").at("new").as_int64(), 10);
    BC_REQUIRE_EQUAL(result.at("ipv4").at("total").as_int64(), 10);
    BC_REQUIRE_EQUAL(result.at("ipv6").at("total").as_int64(), 2);
    BC_REQUIRE_EQUAL(result.at("onion").at("total").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("i2p").at("total").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("cjdns").at("total").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("all_networks").at("tried").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("all_networks").at("total").as_int64(), 12);
}

BC_FIXTURE_TEST_CASE(bitcoind_rpc__getnodeaddresses__populated_pool__count,
    bitcoind_hosts_setup_fixture)
{
    // The dump is a randomized subset, at least 12/10 for a pool of 12.
    const auto response = rpc("getnodeaddresses", "[1]");
    BC_REQUIRE(response.at("result").is_array());
    const auto& result = response.at("result").as_array();
    BC_REQUIRE_EQUAL(result.size(), 1u);
    const auto network = std::string{ result.at(0).at("network").as_string() };
    BC_REQUIRE(network == "ipv4" || network == "ipv6");
}

BC_FIXTURE_TEST_CASE(bitcoind_rpc__getnodeaddresses__unpooled_network__empty,
    bitcoind_hosts_setup_fixture)
{
    const auto response = rpc("getnodeaddresses", "[0, \"onion\"]");
    BC_REQUIRE(response.at("result").is_array());
    BC_REQUIRE(response.at("result").as_array().empty());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__setnetworkactive__toggle__round_trips)
{
    const auto off = rpc("setnetworkactive", "[false]");
    BC_REQUIRE(!off.at("result").as_bool());
    const auto on = rpc("setnetworkactive", "[true]");
    BC_REQUIRE(on.at("result").as_bool());
}

// submit

BC_AUTO_TEST_CASE(bitcoind_rpc__submitheader__existing_header__null)
{
    const auto header = encode_base16(test::block9.header().to_data());
    const auto response = rpc("submitheader", "[\"" + header + "\"]");
    BC_REQUIRE(response.at("result").is_null());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__submitheader__not_hex__deserialization_error)
{
    BC_REQUIRE(has_code(rpc("submitheader", "[\"zz\"]"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__submitheader__truncated__deserialization_error)
{
    BC_REQUIRE(has_code(rpc("submitheader", "[\"00\"]"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__submitblock__not_hex__deserialization_error)
{
    BC_REQUIRE(has_code(rpc("submitblock", "[\"zz\"]"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__submitblock__truncated__deserialization_error)
{
    BC_REQUIRE(has_code(rpc("submitblock", "[\"00\"]"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__submitblock__existing_block__duplicate)
{
    const auto block = encode_base16(test::block9.to_data(true));
    const auto response = rpc("submitblock", "[\"" + block + "\"]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(as_text(response.at("result")), "duplicate");
}

// waitfor (all conditions immediately met or timing out on the fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__waitforblockheight__at_top__immediate_top)
{
    const auto response = rpc("waitforblockheight", "[9]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), 9);
    BC_REQUIRE_EQUAL(as_text(result.at("hash")), block9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__waitforblockheight__negative_height__immediate_top)
{
    const auto response = rpc("waitforblockheight", "[-1]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").at("height").as_int64(), 9);
    BC_REQUIRE_EQUAL(as_text(response.at("result").at("hash")), block9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__waitforblock__confirmed_hash__immediate_top)
{
    const auto response = rpc("waitforblock", "[\"" + std::string{ block9 } + "\"]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__waitfornewblock__short_timeout__times_out_with_top)
{
    const auto response = rpc("waitfornewblock", "[1]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), 9);
    BC_REQUIRE_EQUAL(as_text(result.at("hash")), block9);
}

// psbt (vectors from bip174)

#define PSBT_UPDATER "cHNidP8BAJoCAAAAAljoeiG1ba8MI76OcHBFbDNvfLqlyHV5JPVFiHuyq911AAAAAAD/////g40EJ9DsZQpoqka7CwmK6kQiwHGyyng1Kgd5WdB86h0BAAAAAP////8CcKrwCAAAAAAWABTYXCtx0AYLCcmIauuBXlCZHdoSTQDh9QUAAAAAFgAUAK6pouXw+HaliN9VRuh0LR2HAI8AAAAAAAEAuwIAAAABqtc5MQGL0l+ErkALaISL4J23BurCrBgpi6vucatlb4sAAAAASEcwRAIgWPb8fGoz4bMVSNSByCbAFb0wE1qtQs1neQ2rZtKtJDsCIEoc7SYExnNbY5PltBaR3XiwDwxZQvufdRhW+qk4FX26Af7///8CgPD6AgAAAAAXqRQPuUY0IWlrgsgzryQceMF9295JNIfQ8gonAQAAABepFCnKdPigj4GZlCgYXJe12FLkBj9hh2UAAAABBEdSIQKVg785rgpgl0etGZrd1jT6YQhVnWxc05tMIYPxq5bgfyEC2rYf9JoU22p9ArDNH7t4/EsYMStbTlTa5Nui+/71NtdSriIGApWDvzmuCmCXR60Zmt3WNPphCFWdbFzTm0whg/GrluB/ENkMak8AAACAAAAAgAAAAIAiBgLath/0mhTban0CsM0fu3j8SxgxK1tOVNrk26L7/vU21xDZDGpPAAAAgAAAAIABAACAAAEBIADC6wsAAAAAF6kUt/X69A49QKWkWbHbNTXyty+pIeiHAQQiACCMI1MXN0O1ld+0oHtyuo5C43l9p06H/n2ddJfjsgKJAwEFR1IhAwidwQx6xttU+RMpr2FzM9s4jOrQwjH3IzedG5kDCwLcIQI63ZBPPW3PWd25BrDe4jUpt/+57VDl6GFRkmhgIh8Oc1KuIgYCOt2QTz1tz1nduQaw3uI1Kbf/ue1Q5ehhUZJoYCIfDnMQ2QxqTwAAAIAAAACAAwAAgCIGAwidwQx6xttU+RMpr2FzM9s4jOrQwjH3IzedG5kDCwLcENkMak8AAACAAAAAgAIAAIAAIgIDqaTDf1mW06ol26xrVwrwZQOUSSlCRgs1R1Ptnuylh3EQ2QxqTwAAAIAAAACABAAAgAAiAgJ/Y5l1fS7/VaE2rQLGhLGDi2VW5fG2s0KCqUtrUAUQlhDZDGpPAAAAgAAAAIAFAACAAA=="
#define PSBT_SIGNER_A "cHNidP8BAJoCAAAAAljoeiG1ba8MI76OcHBFbDNvfLqlyHV5JPVFiHuyq911AAAAAAD/////g40EJ9DsZQpoqka7CwmK6kQiwHGyyng1Kgd5WdB86h0BAAAAAP////8CcKrwCAAAAAAWABTYXCtx0AYLCcmIauuBXlCZHdoSTQDh9QUAAAAAFgAUAK6pouXw+HaliN9VRuh0LR2HAI8AAAAAAAEAuwIAAAABqtc5MQGL0l+ErkALaISL4J23BurCrBgpi6vucatlb4sAAAAASEcwRAIgWPb8fGoz4bMVSNSByCbAFb0wE1qtQs1neQ2rZtKtJDsCIEoc7SYExnNbY5PltBaR3XiwDwxZQvufdRhW+qk4FX26Af7///8CgPD6AgAAAAAXqRQPuUY0IWlrgsgzryQceMF9295JNIfQ8gonAQAAABepFCnKdPigj4GZlCgYXJe12FLkBj9hh2UAAAAiAgLath/0mhTban0CsM0fu3j8SxgxK1tOVNrk26L7/vU210gwRQIhAPYQOLMI3B2oZaNIUnRvAVdyk0IIxtJEVDk82ZvfIhd3AiAFbmdaZ1ptCgK4WxTl4pB02KJam1dgvqKBb2YZEKAG6gEBAwQBAAAAAQRHUiEClYO/Oa4KYJdHrRma3dY0+mEIVZ1sXNObTCGD8auW4H8hAtq2H/SaFNtqfQKwzR+7ePxLGDErW05U2uTbovv+9TbXUq4iBgKVg785rgpgl0etGZrd1jT6YQhVnWxc05tMIYPxq5bgfxDZDGpPAAAAgAAAAIAAAACAIgYC2rYf9JoU22p9ArDNH7t4/EsYMStbTlTa5Nui+/71NtcQ2QxqTwAAAIAAAACAAQAAgAABASAAwusLAAAAABepFLf1+vQOPUClpFmx2zU18rcvqSHohyICAjrdkE89bc9Z3bkGsN7iNSm3/7ntUOXoYVGSaGAiHw5zRzBEAiBl9FulmYtZon/+GnvtAWrx8fkNVLOqj3RQql9WolEDvQIgf3JHA60e25ZoCyhLVtT/y4j3+3Weq74IqjDym4UTg9IBAQMEAQAAAAEEIgAgjCNTFzdDtZXftKB7crqOQuN5fadOh/59nXSX47ICiQMBBUdSIQMIncEMesbbVPkTKa9hczPbOIzq0MIx9yM3nRuZAwsC3CECOt2QTz1tz1nduQaw3uI1Kbf/ue1Q5ehhUZJoYCIfDnNSriIGAjrdkE89bc9Z3bkGsN7iNSm3/7ntUOXoYVGSaGAiHw5zENkMak8AAACAAAAAgAMAAIAiBgMIncEMesbbVPkTKa9hczPbOIzq0MIx9yM3nRuZAwsC3BDZDGpPAAAAgAAAAIACAACAACICA6mkw39ZltOqJdusa1cK8GUDlEkpQkYLNUdT7Z7spYdxENkMak8AAACAAAAAgAQAAIAAIgICf2OZdX0u/1WhNq0CxoSxg4tlVuXxtrNCgqlLa1AFEJYQ2QxqTwAAAIAAAACABQAAgAA="
#define PSBT_SIGNER_B "cHNidP8BAJoCAAAAAljoeiG1ba8MI76OcHBFbDNvfLqlyHV5JPVFiHuyq911AAAAAAD/////g40EJ9DsZQpoqka7CwmK6kQiwHGyyng1Kgd5WdB86h0BAAAAAP////8CcKrwCAAAAAAWABTYXCtx0AYLCcmIauuBXlCZHdoSTQDh9QUAAAAAFgAUAK6pouXw+HaliN9VRuh0LR2HAI8AAAAAAAEAuwIAAAABqtc5MQGL0l+ErkALaISL4J23BurCrBgpi6vucatlb4sAAAAASEcwRAIgWPb8fGoz4bMVSNSByCbAFb0wE1qtQs1neQ2rZtKtJDsCIEoc7SYExnNbY5PltBaR3XiwDwxZQvufdRhW+qk4FX26Af7///8CgPD6AgAAAAAXqRQPuUY0IWlrgsgzryQceMF9295JNIfQ8gonAQAAABepFCnKdPigj4GZlCgYXJe12FLkBj9hh2UAAAAiAgKVg785rgpgl0etGZrd1jT6YQhVnWxc05tMIYPxq5bgf0cwRAIgdAGK1BgAl7hzMjwAFXILNoTMgSOJEEjn282bVa1nnJkCIHPTabdA4+tT3O+jOCPIBwUUylWn3ZVE8VfBZ5EyYRGMASICAtq2H/SaFNtqfQKwzR+7ePxLGDErW05U2uTbovv+9TbXSDBFAiEA9hA4swjcHahlo0hSdG8BV3KTQgjG0kRUOTzZm98iF3cCIAVuZ1pnWm0KArhbFOXikHTYolqbV2C+ooFvZhkQoAbqAQEDBAEAAAABBEdSIQKVg785rgpgl0etGZrd1jT6YQhVnWxc05tMIYPxq5bgfyEC2rYf9JoU22p9ArDNH7t4/EsYMStbTlTa5Nui+/71NtdSriIGApWDvzmuCmCXR60Zmt3WNPphCFWdbFzTm0whg/GrluB/ENkMak8AAACAAAAAgAAAAIAiBgLath/0mhTban0CsM0fu3j8SxgxK1tOVNrk26L7/vU21xDZDGpPAAAAgAAAAIABAACAAAEBIADC6wsAAAAAF6kUt/X69A49QKWkWbHbNTXyty+pIeiHIgIDCJ3BDHrG21T5EymvYXMz2ziM6tDCMfcjN50bmQMLAtxHMEQCIGLrelVhB6fHP0WsSrWh3d9vcHX7EnWWmn84Pv/3hLyyAiAMBdu3Rw2/LwhVfdNWxzJcHtMJE+mWzThAlF2xIijaXwEiAgI63ZBPPW3PWd25BrDe4jUpt/+57VDl6GFRkmhgIh8Oc0cwRAIgZfRbpZmLWaJ//hp77QFq8fH5DVSzqo90UKpfVqJRA70CIH9yRwOtHtuWaAsoS1bU/8uI9/t1nqu+CKow8puFE4PSAQEDBAEAAAABBCIAIIwjUxc3Q7WV37Sge3K6jkLjeX2nTof+fZ10l+OyAokDAQVHUiEDCJ3BDHrG21T5EymvYXMz2ziM6tDCMfcjN50bmQMLAtwhAjrdkE89bc9Z3bkGsN7iNSm3/7ntUOXoYVGSaGAiHw5zUq4iBgI63ZBPPW3PWd25BrDe4jUpt/+57VDl6GFRkmhgIh8OcxDZDGpPAAAAgAAAAIADAACAIgYDCJ3BDHrG21T5EymvYXMz2ziM6tDCMfcjN50bmQMLAtwQ2QxqTwAAAIAAAACAAgAAgAAiAgOppMN/WZbTqiXbrGtXCvBlA5RJKUJGCzVHU+2e7KWHcRDZDGpPAAAAgAAAAIAEAACAACICAn9jmXV9Lv9VoTatAsaEsYOLZVbl8bazQoKpS2tQBRCWENkMak8AAACAAAAAgAUAAIAA"
#define PSBT_COMBINED "cHNidP8BAJoCAAAAAljoeiG1ba8MI76OcHBFbDNvfLqlyHV5JPVFiHuyq911AAAAAAD/////g40EJ9DsZQpoqka7CwmK6kQiwHGyyng1Kgd5WdB86h0BAAAAAP////8CcKrwCAAAAAAWABTYXCtx0AYLCcmIauuBXlCZHdoSTQDh9QUAAAAAFgAUAK6pouXw+HaliN9VRuh0LR2HAI8AAAAAAAEAuwIAAAABqtc5MQGL0l+ErkALaISL4J23BurCrBgpi6vucatlb4sAAAAASEcwRAIgWPb8fGoz4bMVSNSByCbAFb0wE1qtQs1neQ2rZtKtJDsCIEoc7SYExnNbY5PltBaR3XiwDwxZQvufdRhW+qk4FX26Af7///8CgPD6AgAAAAAXqRQPuUY0IWlrgsgzryQceMF9295JNIfQ8gonAQAAABepFCnKdPigj4GZlCgYXJe12FLkBj9hh2UAAAAiAgKVg785rgpgl0etGZrd1jT6YQhVnWxc05tMIYPxq5bgf0cwRAIgdAGK1BgAl7hzMjwAFXILNoTMgSOJEEjn282bVa1nnJkCIHPTabdA4+tT3O+jOCPIBwUUylWn3ZVE8VfBZ5EyYRGMASICAtq2H/SaFNtqfQKwzR+7ePxLGDErW05U2uTbovv+9TbXSDBFAiEA9hA4swjcHahlo0hSdG8BV3KTQgjG0kRUOTzZm98iF3cCIAVuZ1pnWm0KArhbFOXikHTYolqbV2C+ooFvZhkQoAbqAQEDBAEAAAABBEdSIQKVg785rgpgl0etGZrd1jT6YQhVnWxc05tMIYPxq5bgfyEC2rYf9JoU22p9ArDNH7t4/EsYMStbTlTa5Nui+/71NtdSriIGApWDvzmuCmCXR60Zmt3WNPphCFWdbFzTm0whg/GrluB/ENkMak8AAACAAAAAgAAAAIAiBgLath/0mhTban0CsM0fu3j8SxgxK1tOVNrk26L7/vU21xDZDGpPAAAAgAAAAIABAACAAAEBIADC6wsAAAAAF6kUt/X69A49QKWkWbHbNTXyty+pIeiHIgIDCJ3BDHrG21T5EymvYXMz2ziM6tDCMfcjN50bmQMLAtxHMEQCIGLrelVhB6fHP0WsSrWh3d9vcHX7EnWWmn84Pv/3hLyyAiAMBdu3Rw2/LwhVfdNWxzJcHtMJE+mWzThAlF2xIijaXwEiAgI63ZBPPW3PWd25BrDe4jUpt/+57VDl6GFRkmhgIh8Oc0cwRAIgZfRbpZmLWaJ//hp77QFq8fH5DVSzqo90UKpfVqJRA70CIH9yRwOtHtuWaAsoS1bU/8uI9/t1nqu+CKow8puFE4PSAQEDBAEAAAABBCIAIIwjUxc3Q7WV37Sge3K6jkLjeX2nTof+fZ10l+OyAokDAQVHUiEDCJ3BDHrG21T5EymvYXMz2ziM6tDCMfcjN50bmQMLAtwhAjrdkE89bc9Z3bkGsN7iNSm3/7ntUOXoYVGSaGAiHw5zUq4iBgI63ZBPPW3PWd25BrDe4jUpt/+57VDl6GFRkmhgIh8OcxDZDGpPAAAAgAAAAIADAACAIgYDCJ3BDHrG21T5EymvYXMz2ziM6tDCMfcjN50bmQMLAtwQ2QxqTwAAAIAAAACAAgAAgAAiAgOppMN/WZbTqiXbrGtXCvBlA5RJKUJGCzVHU+2e7KWHcRDZDGpPAAAAgAAAAIAEAACAACICAn9jmXV9Lv9VoTatAsaEsYOLZVbl8bazQoKpS2tQBRCWENkMak8AAACAAAAAgAUAAIAA"
#define PSBT_FINALIZED "cHNidP8BAJoCAAAAAljoeiG1ba8MI76OcHBFbDNvfLqlyHV5JPVFiHuyq911AAAAAAD/////g40EJ9DsZQpoqka7CwmK6kQiwHGyyng1Kgd5WdB86h0BAAAAAP////8CcKrwCAAAAAAWABTYXCtx0AYLCcmIauuBXlCZHdoSTQDh9QUAAAAAFgAUAK6pouXw+HaliN9VRuh0LR2HAI8AAAAAAAEAuwIAAAABqtc5MQGL0l+ErkALaISL4J23BurCrBgpi6vucatlb4sAAAAASEcwRAIgWPb8fGoz4bMVSNSByCbAFb0wE1qtQs1neQ2rZtKtJDsCIEoc7SYExnNbY5PltBaR3XiwDwxZQvufdRhW+qk4FX26Af7///8CgPD6AgAAAAAXqRQPuUY0IWlrgsgzryQceMF9295JNIfQ8gonAQAAABepFCnKdPigj4GZlCgYXJe12FLkBj9hh2UAAAABB9oARzBEAiB0AYrUGACXuHMyPAAVcgs2hMyBI4kQSOfbzZtVrWecmQIgc9Npt0Dj61Pc76M4I8gHBRTKVafdlUTxV8FnkTJhEYwBSDBFAiEA9hA4swjcHahlo0hSdG8BV3KTQgjG0kRUOTzZm98iF3cCIAVuZ1pnWm0KArhbFOXikHTYolqbV2C+ooFvZhkQoAbqAUdSIQKVg785rgpgl0etGZrd1jT6YQhVnWxc05tMIYPxq5bgfyEC2rYf9JoU22p9ArDNH7t4/EsYMStbTlTa5Nui+/71NtdSrgABASAAwusLAAAAABepFLf1+vQOPUClpFmx2zU18rcvqSHohwEHIyIAIIwjUxc3Q7WV37Sge3K6jkLjeX2nTof+fZ10l+OyAokDAQjaBABHMEQCIGLrelVhB6fHP0WsSrWh3d9vcHX7EnWWmn84Pv/3hLyyAiAMBdu3Rw2/LwhVfdNWxzJcHtMJE+mWzThAlF2xIijaXwFHMEQCIGX0W6WZi1mif/4ae+0BavHx+Q1Us6qPdFCqX1aiUQO9AiB/ckcDrR7blmgLKEtW1P/LiPf7dZ6rvgiqMPKbhROD0gFHUiEDCJ3BDHrG21T5EymvYXMz2ziM6tDCMfcjN50bmQMLAtwhAjrdkE89bc9Z3bkGsN7iNSm3/7ntUOXoYVGSaGAiHw5zUq4AIgIDqaTDf1mW06ol26xrVwrwZQOUSSlCRgs1R1Ptnuylh3EQ2QxqTwAAAIAAAACABAAAgAAiAgJ/Y5l1fS7/VaE2rQLGhLGDi2VW5fG2s0KCqUtrUAUQlhDZDGpPAAAAgAAAAIAFAACAAA=="
#define PSBT_EXTRACTED_TX "0200000000010258e87a21b56daf0c23be8e7070456c336f7cbaa5c8757924f545887bb2abdd7500000000da00473044022074018ad4180097b873323c0015720b3684cc8123891048e7dbcd9b55ad679c99022073d369b740e3eb53dcefa33823c8070514ca55a7dd9544f157c167913261118c01483045022100f61038b308dc1da865a34852746f015772934208c6d24454393cd99bdf2217770220056e675a675a6d0a02b85b14e5e29074d8a25a9b5760bea2816f661910a006ea01475221029583bf39ae0a609747ad199addd634fa6108559d6c5cd39b4c2183f1ab96e07f2102dab61ff49a14db6a7d02b0cd1fbb78fc4b18312b5b4e54dae4dba2fbfef536d752aeffffffff838d0427d0ec650a68aa46bb0b098aea4422c071b2ca78352a077959d07cea1d01000000232200208c2353173743b595dfb4a07b72ba8e42e3797da74e87fe7d9d7497e3b2028903ffffffff0270aaf00800000000160014d85c2b71d0060b09c9886aeb815e50991dda124d00e1f5050000000016001400aea9a2e5f0f876a588df5546e8742d1d87008f000400473044022062eb7a556107a7c73f45ac4ab5a1dddf6f7075fb1275969a7f383efff784bcb202200c05dbb7470dbf2f08557dd356c7325c1ed30913e996cd3840945db12228da5f01473044022065f45ba5998b59a27ffe1a7bed016af1f1f90d54b3aa8f7450aa5f56a25103bd02207f724703ad1edb96680b284b56d4ffcb88f7fb759eabbe08aa30f29b851383d20147522103089dc10c7ac6db54f91329af617333db388cead0c231f723379d1b99030b02dc21023add904f3d6dcf59ddb906b0dee23529b7ffb9ed50e5e86151926860221f0e7352ae00000000"

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__data_output__op_return)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto created = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"data\": \"deadbeef\"}]");
    const auto response = rpc("decoderawtransaction", "[\"" + as_text(created.at("result")) + "\"]");
    const auto& out = response.at("result").at("vout").at(0);
    BC_REQUIRE_EQUAL(out.at("value").as_double(), 0.0);
    BC_REQUIRE_EQUAL(as_text(out.at("scriptPubKey").at("hex")), "6a04deadbeef");
    BC_REQUIRE_EQUAL(as_text(out.at("scriptPubKey").at("asm")), "OP_RETURN -1874767326");
    BC_REQUIRE_EQUAL(as_text(out.at("scriptPubKey").at("type")), "nulldata");
    BC_REQUIRE(!out.at("scriptPubKey").as_object().contains("address"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createrawtransaction__data_output_above_null_data_size__op_return)
{
    const std::string data(two * add1(chain::max_null_data_size), '0');
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto created = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"data\": \"" + data + "\"}]");
    const auto response = rpc("decoderawtransaction", "[\"" + as_text(created.at("result")) + "\"]");
    const auto& out = response.at("result").at("vout").at(0);
    BC_REQUIRE_EQUAL(as_text(out.at("scriptPubKey").at("hex")), "6a4c51" + data);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createpsbt__data_output__decodes)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto created = rpc("createpsbt", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"data\": \"deadbeef\"}]");
    const auto response = rpc("decodepsbt", "[\"" + as_text(created.at("result")) + "\"]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("psbt_version").as_int64(), 2);
    BC_REQUIRE_EQUAL(as_text(result.at("inputs").at(0).at("previous_txid")), txid);
    BC_REQUIRE_EQUAL(result.at("inputs").at(0).at("output_index").as_int64(), 0);
    BC_REQUIRE_EQUAL(as_text(result.at("outputs").at(0).at("script").at("hex")), "6a04deadbeef");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createpsbt__version_0__decodes_unsigned_tx)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto created = rpc("createpsbt", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"data\": \"deadbeef\"}, 0, true, 2, 0]");
    const auto response = rpc("decodepsbt", "[\"" + as_text(created.at("result")) + "\"]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("psbt_version").as_int64(), 0);
    const auto& out = result.at("tx").at("vout").at(0);
    BC_REQUIRE_EQUAL(as_text(out.at("scriptPubKey").at("hex")), "6a04deadbeef");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__decodepsbt__updater__expected_scripts)
{
    const auto response = rpc("decodepsbt", "[\"" PSBT_UPDATER "\"]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("psbt_version").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("inputs").as_array().size(), 2u);
    BC_REQUIRE(result.at("inputs").at(0).as_object().contains("non_witness_utxo"));
    BC_REQUIRE(result.at("inputs").at(0).as_object().contains("redeem_script"));
    BC_REQUIRE(result.at("inputs").at(1).as_object().contains("witness_utxo"));
    BC_REQUIRE_EQUAL(result.at("outputs").as_array().size(), 2u);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinepsbt__two_signed__combined)
{
    const auto response = rpc("combinepsbt", "[[\"" PSBT_SIGNER_A "\", \"" PSBT_SIGNER_B "\"]]");
    const auto decoded = rpc("decodepsbt", "[\"" + as_text(response.at("result")) + "\"]");
    const auto& sigs = decoded.at("result").at("inputs").at(0).at("partial_signatures");
    BC_REQUIRE_EQUAL(sigs.as_object().size(), 2u);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__finalizepsbt__combined__extracted_transaction)
{
    const auto response = rpc("finalizepsbt", "[\"" PSBT_COMBINED "\"]");
    const auto& result = response.at("result");
    BC_REQUIRE(result.at("complete").as_bool());
    BC_REQUIRE_EQUAL(as_text(result.at("hex")), PSBT_EXTRACTED_TX);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__finalizepsbt__no_extract__psbt)
{
    const auto response = rpc("finalizepsbt", "[\"" PSBT_COMBINED "\", false]");
    const auto& result = response.at("result");
    BC_REQUIRE(result.at("complete").as_bool());
    BC_REQUIRE(result.as_object().contains("psbt"));
    BC_REQUIRE(!result.as_object().contains("hex"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__finalizepsbt__unsigned__incomplete)
{
    const auto response = rpc("finalizepsbt", "[\"" PSBT_UPDATER "\"]");
    const auto& result = response.at("result");
    BC_REQUIRE(!result.at("complete").as_bool());
    BC_REQUIRE(result.as_object().contains("psbt"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__analyzepsbt__finalized__extractor_next)
{
    const auto response = rpc("analyzepsbt", "[\"" PSBT_FINALIZED "\"]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(as_text(result.at("next")), "extractor");
    BC_REQUIRE(result.as_object().contains("estimated_vsize"));
    BC_REQUIRE(result.at("inputs").at(0).at("is_final").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__analyzepsbt__updater__signer_next)
{
    const auto response = rpc("analyzepsbt", "[\"" PSBT_UPDATER "\"]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(as_text(result.at("next")), "signer");
    BC_REQUIRE(result.at("inputs").at(0).at("has_utxo").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__joinpsbts__single__invalid)
{
    const auto response = rpc("joinpsbts", "[[\"" PSBT_UPDATER "\"]]");
    REQUIRE_NO_THROW_TRUE(response.as_object().contains("error"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__converttopsbt__created_raw__psbt)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto created = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": 0.001}]");
    const auto response = rpc("converttopsbt", "[\"" + as_text(created.at("result")) + "\"]");
    const auto decoded = rpc("decodepsbt", "[\"" + as_text(response.at("result")) + "\"]");
    BC_REQUIRE_EQUAL(decoded.at("result").at("inputs").as_array().size(), 1u);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__converttopsbt__signed__deserialization_error)
{
    const auto hex = encode_base16(test::block1.transactions_ptr()->front()->to_data(true));
    BC_REQUIRE(has_code(rpc("converttopsbt", "[\"" + hex + "\"]"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__converttopsbt__signed_permitted__stripped)
{
    const auto hex = encode_base16(test::block1.transactions_ptr()->front()->to_data(true));
    const auto response = rpc("converttopsbt", "[\"" + hex + "\", true, null, 0]");
    const auto decoded = rpc("decodepsbt", "[\"" + as_text(response.at("result")) + "\"]");
    const auto& input = decoded.at("result").at("tx").at("vin").at(0);
    BC_REQUIRE_EQUAL(as_text(input.at("coinbase")), "");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__converttopsbt__version_one__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("converttopsbt", "[\"00\", false, null, 1]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__converttopsbt__default__version_2)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto created = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0,\"sequence\":7}], {\"data\": \"deadbeef\"}, 42]");
    const auto response = rpc("converttopsbt", "[\"" + as_text(created.at("result")) + "\"]");
    const auto decoded = rpc("decodepsbt", "[\"" + as_text(response.at("result")) + "\"]");
    const auto& result = decoded.at("result");
    BC_REQUIRE_EQUAL(result.at("psbt_version").as_int64(), 2);
    BC_REQUIRE_EQUAL(result.at("fallback_locktime").as_int64(), 42);
    BC_REQUIRE_EQUAL(as_text(result.at("inputs").at(0).at("previous_txid")), txid);
    BC_REQUIRE_EQUAL(result.at("inputs").at(0).at("sequence").as_int64(), 7);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__converttopsbt__not_hex__deserialization_error)
{
    BC_REQUIRE(has_code(rpc("converttopsbt", "[\"zz\"]"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__converttopsbt__not_transaction__deserialization_error)
{
    BC_REQUIRE(has_code(rpc("converttopsbt", "[\"0000\"]"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createpsbt__version_one__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("createpsbt", "[[], {}, 0, true, 2, 1]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createpsbt__fractional_version__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("createpsbt", "[[], {}, 0, true, 2, 1.5]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createpsbt__invalid_input__error)
{
    BC_REQUIRE(has_error(rpc("createpsbt", "[[{\"txid\":\"nothex\",\"vout\":0}], {}]")));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__analyzepsbt__garbage__deserialization_error)
{
    BC_REQUIRE(has_code(rpc("analyzepsbt", "[\"garbage\"]"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__decodepsbt__garbage__deserialization_error)
{
    BC_REQUIRE(has_code(rpc("decodepsbt", "[\"garbage\"]"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__finalizepsbt__garbage__deserialization_error)
{
    BC_REQUIRE(has_code(rpc("finalizepsbt", "[\"garbage\"]"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__utxoupdatepsbt__garbage__deserialization_error)
{
    BC_REQUIRE(has_code(rpc("utxoupdatepsbt", "[\"garbage\"]"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinepsbt__numeric__type_error)
{
    BC_REQUIRE(has_code(rpc("combinepsbt", "[[1]]"), -3));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinepsbt__garbage__deserialization_error)
{
    BC_REQUIRE(has_code(rpc("combinepsbt", "[[\"garbage\"]]"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinepsbt__empty__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("combinepsbt", "[[]]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__joinpsbts__numeric__type_error)
{
    BC_REQUIRE(has_code(rpc("joinpsbts", "[[1, 1]]"), -3));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__joinpsbts__garbage__deserialization_error)
{
    BC_REQUIRE(has_code(rpc("joinpsbts", "[[\"garbage\", \"garbage\"]]"), -22));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__utxoupdatepsbt__invalid_descriptor__invalid_address)
{
    const auto response = rpc("utxoupdatepsbt", "[\"" PSBT_UPDATER "\", [\"wpkh(abc)\"]]");
    BC_REQUIRE(has_code(response, -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__utxoupdatepsbt__no_matching_utxos__round_trips)
{
    const auto response = rpc("utxoupdatepsbt", "[\"" PSBT_UPDATER "\"]");
    BC_REQUIRE_EQUAL(as_text(response.at("result")), PSBT_UPDATER);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__utxoupdatepsbt__matching_input_descriptor__derivation)
{
    using namespace chain;
    using namespace wallet;

    // The block1 coinbase pays p2pk, matched by its pk() descriptor.
    const auto& coinbase = *test::block1.transactions_ptr()->front();
    const auto& point = coinbase.outputs_ptr()->front()->script().ops().front().data();
    const auto txid = encode_hash(coinbase.hash(false));

    const auto created = rpc("createpsbt", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": 0.001}]");
    const auto request = "[\"" + as_text(created.at("result")) + "\", [\"pk(" + encode_base16(point) + ")\"]]";
    const auto response = rpc("utxoupdatepsbt", request);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());

    const psbt::transaction updated{ as_text(response.at("result")) };
    BC_REQUIRE(updated);
    BC_REQUIRE_EQUAL(updated.inputs().size(), 1u);

    // A bare key is its own fingerprint, with an empty path.
    const auto& derivations = updated.inputs().front().derivations;
    BC_REQUIRE_EQUAL(derivations.size(), 1u);
    BC_REQUIRE(derivations.front().point == point);
    BC_REQUIRE(derivations.front().origin.path.empty());
    BC_REQUIRE_EQUAL(derivations.front().origin.fingerprint,
        from_little_endian<uint32_t>(bitcoin_short_hash(point)));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__utxoupdatepsbt__matching_output_descriptor__witness_script)
{
    using namespace chain;
    using namespace wallet;

    const ec_secret secret{ { 0x07 } };
    ec_compressed point{};
    BC_REQUIRE(secret_to_public(point, secret));

    // A wsh output paying 1-of-1 multisig, matched by its descriptor.
    const script multisig{ script::to_pay_multisig_pattern(1, ec_compresseds{ point }) };
    const auto address = witness_address{ multisig, "bc" }.encoded();
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));

    const auto created = rpc("createpsbt", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"" + address + "\": 0.001}]");
    const auto request = "[\"" + as_text(created.at("result")) + "\", [\"wsh(multi(1," + encode_base16(point) + "))\"]]";
    const auto response = rpc("utxoupdatepsbt", request);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());

    const psbt::transaction updated{ as_text(response.at("result")) };
    BC_REQUIRE(updated);
    BC_REQUIRE_EQUAL(updated.outputs().size(), 1u);

    const auto& out = updated.outputs().front();
    BC_REQUIRE(out.witness_script);
    BC_REQUIRE(*out.witness_script == multisig);
    BC_REQUIRE_EQUAL(out.derivations.size(), 1u);
    BC_REQUIRE(out.derivations.front().point == to_chunk(point));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__utxoupdatepsbt__matching_output_script_hash_descriptor__embedded_script)
{
    using namespace chain;
    using namespace wallet;

    const ec_secret secret{ { 0x07 } };
    ec_compressed point{};
    BC_REQUIRE(secret_to_public(point, secret));

    // An sh output paying wpkh, matched by its descriptor.
    const script embedded{ script::to_pay_witness_key_hash_pattern(bitcoin_short_hash(point)) };
    const auto address = payment_address{ bitcoin_short_hash(embedded.to_data(false)), 0x05 }.encoded();
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));

    const auto created = rpc("createpsbt", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"" + address + "\": 0.001}]");
    const auto request = "[\"" + as_text(created.at("result")) + "\", [\"sh(wpkh(" + encode_base16(point) + "))\"]]";
    const auto response = rpc("utxoupdatepsbt", request);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());

    const psbt::transaction updated{ as_text(response.at("result")) };
    BC_REQUIRE(updated);
    BC_REQUIRE_EQUAL(updated.outputs().size(), 1u);

    const auto& out = updated.outputs().front();
    BC_REQUIRE(out.embedded_script);
    BC_REQUIRE(*out.embedded_script == embedded);
    BC_REQUIRE(!out.witness_script);
    BC_REQUIRE_EQUAL(out.derivations.size(), 1u);
    BC_REQUIRE(out.derivations.front().point == to_chunk(point));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__utxoupdatepsbt__unknown_prevout__round_trips)
{
    const auto created = rpc("createpsbt", "[[{\"txid\":\"" + encode_hash(one_hash) + "\",\"vout\":0}], {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": 0.001}]");
    const auto response = rpc("utxoupdatepsbt", "[\"" + as_text(created.at("result")) + "\"]");
    BC_REQUIRE_EQUAL(as_text(response.at("result")), as_text(created.at("result")));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__utxoupdatepsbt__witness_prevout__witness_utxo)
{
    using namespace chain;
    using namespace wallet;

    const ec_secret secret{ { 0x07 } };
    ec_compressed key{};
    BC_REQUIRE(secret_to_public(key, secret));

    // A block paying wpkh of the derived key, confirmed at 10.
    constexpr uint64_t value = 100'000'000;
    const script pay{ script::to_pay_witness_key_hash_pattern(bitcoin_short_hash(key)) };
    const block block10
    {
        header{ 0x31323334, test::block9_hash, hash_digest{ 0x10, 0xab }, 0x41424344, 0x51525354, 0x61626364 },
        transactions{ transaction{ 1, inputs{ input{ point{}, script{}, witness{}, 0x01 } }, outputs{ output{ value, pay } }, 0 } }
    };

    BC_REQUIRE(query_.set(block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(block10.hash()), true));

    const auto txid = encode_hash(block10.transactions_ptr()->front()->hash(false));
    const auto created = rpc("createpsbt", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": 0.001}]");
    const auto request = "[\"" + as_text(created.at("result")) + "\", [\"wpkh(" + encode_base16(key) + ")\"]]";
    const auto response = rpc("utxoupdatepsbt", request);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());

    const psbt::transaction updated{ as_text(response.at("result")) };
    BC_REQUIRE(updated);
    BC_REQUIRE_EQUAL(updated.inputs().size(), 1u);

    const auto& in = updated.inputs().front();
    BC_REQUIRE(in.witness_utxo);
    BC_REQUIRE_EQUAL(in.witness_utxo->value(), value);
    BC_REQUIRE(in.witness_utxo->script() == pay);
    BC_REQUIRE_EQUAL(in.derivations.size(), 1u);
    BC_REQUIRE(in.derivations.front().point == to_chunk(key));
}

// scanblocks (the store holds only the genesis filter)

static const std::string genesis_pk{ "pk(04678afdb0fe5548271967f1a67130b7105cd6a828e03909a67962e0ea1f61deb649f6bc3f4cef38c4f35504e51ec112de5c384df7ba0b8d578a4c702b6bf11d5f)" };

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__genesis_key__genesis_block)
{
    const auto response = rpc("scanblocks", "[\"start\", [\"" + genesis_pk + "\"], 0, 0]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("from_height").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("to_height").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("relevant_blocks").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(as_text(result.at("relevant_blocks").at(0)), block0);
    BC_REQUIRE(result.at("completed").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__unmatched_script__no_blocks)
{
    const auto response = rpc("scanblocks", "[\"start\", [\"raw(51)\"], 0, 0]");
    const auto& result = response.at("result");
    BC_REQUIRE(result.at("relevant_blocks").as_array().empty());
    BC_REQUIRE(result.at("completed").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__unknown_filtertype__invalid_address)
{
    BC_REQUIRE(has_code(rpc("scanblocks", "[\"start\", [\"" + genesis_pk + "\"], 0, 0, \"extended\"]"), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__no_scanobjects__misc_error)
{
    BC_REQUIRE(has_code(rpc("scanblocks", "[\"start\"]"), -1));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__negative_start__misc_error)
{
    BC_REQUIRE(has_code(rpc("scanblocks", "[\"start\", [\"" + genesis_pk + "\"], -1]"), -1));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__stop_below_start__misc_error)
{
    BC_REQUIRE(has_code(rpc("scanblocks", "[\"start\", [\"" + genesis_pk + "\"], 5, 2]"), -1));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__stop_above_top__misc_error)
{
    BC_REQUIRE(has_code(rpc("scanblocks", "[\"start\", [\"" + genesis_pk + "\"], 0, 1000]"), -1));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__empty_scanobjects__no_blocks)
{
    const auto response = rpc("scanblocks", "[\"start\", [], 0, 0]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE(response.at("result").at("relevant_blocks").as_array().empty());
    BC_REQUIRE(response.at("result").at("completed").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__invalid_descriptor__invalid_address)
{
    BC_REQUIRE(has_code(rpc("scanblocks", "[\"start\", [\"bogus\"], 0, 0]"), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__invalid_address_descriptor__invalid_address)
{
    BC_REQUIRE(has_code(rpc("scanblocks", "[\"start\", [\"addr(bogus)\"], 0, 0]"), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__numeric_range__genesis_block)
{
    const auto response = rpc("scanblocks", "[\"start\", [{\"desc\": \"" + genesis_pk + "\", \"range\": 5}], 0, 0]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("relevant_blocks").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(as_text(result.at("relevant_blocks").at(0)), block0);
    BC_REQUIRE(result.at("completed").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__scan_object_without_desc__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("scanblocks", "[\"start\", [{\"range\": 5}], 0, 0]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__numeric_scan_object__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("scanblocks", "[\"start\", [1], 0, 0]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__descending_range__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("scanblocks", "[\"start\", [{\"desc\": \"" + genesis_pk + "\", \"range\": [5, 1]}], 0, 0]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__string_range__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("scanblocks", "[\"start\", [{\"desc\": \"" + genesis_pk + "\", \"range\": \"5\"}], 0, 0]"), -8));
}

// scantxoutset

BC_AUTO_TEST_CASE(bitcoind_rpc__scantxoutset__repeated_script__one_unspent)
{
    const auto& coinbase = *test::block1.transactions_ptr()->front();
    const auto raw = "\"raw(" + encode_base16(coinbase.outputs_ptr()->front()->script().to_data(false)) + ")\"";
    const auto response = rpc("scantxoutset", "[\"start\", [" + raw + ", " + raw + "]]");
    const auto& result = response.at("result");
    BC_REQUIRE(result.at("success").as_bool());
    BC_REQUIRE_EQUAL(result.at("unspents").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(as_text(result.at("unspents").at(0).at("txid")), encode_hash(coinbase.hash(false)));
    BC_REQUIRE_EQUAL(result.at("total_amount").as_double(), 50.0);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scantxoutset__unspendable_script__empty)
{
    const auto response = rpc("scantxoutset", "[\"start\", [\"raw(6a)\"]]");
    const auto& result = response.at("result");
    BC_REQUIRE(result.at("success").as_bool());
    BC_REQUIRE(result.at("unspents").as_array().empty());
    BC_REQUIRE_EQUAL(result.at("total_amount").as_double(), 0.0);
}

// verifytxoutproof

BC_AUTO_TEST_CASE(bitcoind_rpc__verifytxoutproof__unknown_block__invalid_address)
{
    const auto& header = test::mock_block10.header();
    const auto proof = encode_base16(header.to_data()) + "01000000" + "01" + encode_base16(header.merkle_root()) + "01" + "01";
    BC_REQUIRE(has_code(rpc("verifytxoutproof", "[\"" + proof + "\"]"), -5));
}

// getdeploymentinfo

BC_AUTO_TEST_CASE(bitcoind_rpc__getdeploymentinfo__not_hash__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("getdeploymentinfo", "[\"nothex\"]"), -8));
}

// getdescriptoractivity

BC_AUTO_TEST_CASE(bitcoind_rpc__getdescriptoractivity__not_hash__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("getdescriptoractivity", "[[\"nothex\"], []]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getdescriptoractivity__invalid_descriptor__invalid_address)
{
    BC_REQUIRE(has_code(rpc("getdescriptoractivity", "[[\"" + block1 + "\"], [\"bogus\"]]"), -5));
}

// waitfor

BC_AUTO_TEST_CASE(bitcoind_rpc__waitforblock__not_hash__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("waitforblock", "[\"nothex\"]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__waitforblockheight__negative_timeout__misc_error)
{
    BC_REQUIRE(has_code(rpc("waitforblockheight", "[100, -1]"), -1));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__waitfornewblock__stale_tip__immediate_top)
{
    const auto response = rpc("waitfornewblock", "[60000, \"" + block5 + "\"]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), 9);
    BC_REQUIRE_EQUAL(as_text(result.at("hash")), block9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__waitforblockheight__organized__new_top)
{
    BC_REQUIRE(!ws_upgrade());
    ws_notify(R"({"jsonrpc":"2.0","id":0,"method":"waitforblockheight","params":[10, 60000]})");

    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));
    notify(node::chases::organized{ 10 });

    const auto response = ws_read();
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), 10);
    BC_REQUIRE_EQUAL(as_text(result.at("hash")), encode_hash(test::mock_block10.hash()));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__waitforblock__organized__new_top)
{
    BC_REQUIRE(!ws_upgrade());
    ws_notify(R"({"jsonrpc":"2.0","id":0,"method":"waitforblock","params":[")" + encode_hash(test::mock_block10.hash()) + R"(", 60000]})");

    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block10.hash()), true));
    notify(node::chases::organized{ 10 });

    const auto response = ws_read();
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), 10);
    BC_REQUIRE_EQUAL(as_text(result.at("hash")), encode_hash(test::mock_block10.hash()));
}

// psbt combine and join

static std::string create_psbt_v0(const chain::block& block,
    const std::string& data) NOEXCEPT
{
    return "{\"jsonrpc\":\"2.0\",\"id\":0,\"method\":\"createpsbt\",\"params\":[[{\"txid\":\"" + encode_hash(block.transactions_ptr()->front()->hash(false)) + "\",\"vout\":0}], {\"data\": \"" + data + "\"}, 0, true, 2, 0]}";
}

BC_AUTO_TEST_CASE(bitcoind_rpc__combinepsbt__different_transactions__invalid_parameter)
{
    const auto created = rpc_body(create_psbt_v0(test::block1, "deadbeef"));
    BC_REQUIRE(has_code(rpc("combinepsbt", "[[\"" PSBT_UPDATER "\", \"" + as_text(created.at("result")) + "\"]]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__joinpsbts__distinct_inputs__all_inputs_and_outputs)
{
    const auto first = as_text(rpc_body(create_psbt_v0(test::block1, "deadbeef")).at("result"));
    const auto second = as_text(rpc_body(create_psbt_v0(test::block2, "cafe")).at("result"));
    const auto joined = rpc("joinpsbts", "[[\"" + first + "\", \"" + second + "\"]]");
    const auto response = rpc("decodepsbt", "[\"" + as_text(joined.at("result")) + "\"]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("psbt_version").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("inputs").as_array().size(), 2u);
    BC_REQUIRE_EQUAL(result.at("outputs").as_array().size(), 2u);
    BC_REQUIRE_EQUAL(result.at("tx").at("vin").as_array().size(), 2u);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__joinpsbts__repeated_input__invalid_parameter)
{
    const auto created = as_text(rpc_body(create_psbt_v0(test::block1, "deadbeef")).at("result"));
    BC_REQUIRE(has_code(rpc("joinpsbts", "[[\"" + created + "\", \"" + created + "\"]]"), -8));
}

// decodepsbt global xpubs (bitcoind test/functional/data/rpc_psbt.json)

#define PSBT_GLOBAL_XPUBS "cHNidP8BAFICAAAAAZ38ZijCbFiZ/hvT3DOGZb/VXXraEPYiCXPfLTht7BJ2AQAAAAD/////AfA9zR0AAAAAFgAUezoAv9wU0neVwrdJAdCdpu8TNXkAAAAATwEENYfPAto/0AiAAAAAlwSLGtBEWx7IJ1UXcnyHtOTrwYogP/oPlMAVZr046QADUbdDiH7h1A3DKmBDck8tZFmztaTXPa7I+64EcvO8Q+IM2QxqT64AAIAAAACATwEENYfPAto/0AiAAAABuQRSQnE5zXjCz/JES+NTzVhgXj5RMoXlKLQH+uP2FzUD0wpel8itvFV9rCrZp+OcFyLrrGnmaLbyZnzB1nHIPKsM2QxqT64AAIABAACAAAEBKwBlzR0AAAAAIgAgLFSGEmxJeAeagU4TcV1l82RZ5NbMre0mbQUIZFuvpjIBBUdSIQKdoSzbWyNWkrkVNq/v5ckcOrlHPY5DtTODarRWKZyIcSEDNys0I07Xz5wf6l0F1EFVeSe+lUKxYusC4ass6AIkwAtSriIGAp2hLNtbI1aSuRU2r+/lyRw6uUc9jkO1M4NqtFYpnIhxENkMak+uAACAAAAAgAAAAAAiBgM3KzQjTtfPnB/qXQXUQVV5J76VQrFi6wLhqyzoAiTACxDZDGpPrgAAgAEAAIAAAAAAACICA57/H1R6HV+S36K6evaslxpL0DukpzSwMVaiVritOh75EO3kXMUAAACAAAAAgAEAAIAA"

BC_AUTO_TEST_CASE(bitcoind_rpc__decodepsbt__global_xpubs__expected)
{
    const auto response = rpc("decodepsbt", "[\"" PSBT_GLOBAL_XPUBS "\"]");
    const auto& xpubs = response.at("result").at("global_xpubs");
    BC_REQUIRE_EQUAL(xpubs.as_array().size(), 2u);
    BC_REQUIRE_EQUAL(as_text(xpubs.at(0).at("xpub")), "tpubDBkJeJo2X94Yq3RVz65DoUgyLUkaDrkfyrn2VcgyCRSKCRonvKvCF2FpYDGJWDkdRHBajXJGpc63GnumUt63ySvqCu2XaTRGVTKMYGuFk9H");
    BC_REQUIRE_EQUAL(as_text(xpubs.at(0).at("master_fingerprint")), "d90c6a4f");
    BC_REQUIRE_EQUAL(as_text(xpubs.at(1).at("xpub")), "tpubDBkJeJo2X94YsvtBEU1eKoibEWiNv51nW5iHhs6VZp59jsE6nen8KZMFyGHuGbCvqjRqirgeMcfpVBkttpUUT6brm4duzSGoZeTbhqCNUu6");
    BC_REQUIRE_EQUAL(as_text(xpubs.at(1).at("master_fingerprint")), "d90c6a4f");
    BC_REQUIRE_EQUAL(as_text(xpubs.at(0).at("path")), "m/174h/0h");
    BC_REQUIRE_EQUAL(as_text(xpubs.at(1).at("path")), "m/174h/1h");
}

// The bip174 updater vector with an unknown global key (0x0a) of value 0x01.
#define PSBT_UNKNOWN_GLOBAL "cHNidP8BAJoCAAAAAljoeiG1ba8MI76OcHBFbDNvfLqlyHV5JPVFiHuyq911AAAAAAD/////g40EJ9DsZQpoqka7CwmK6kQiwHGyyng1Kgd5WdB86h0BAAAAAP////8CcKrwCAAAAAAWABTYXCtx0AYLCcmIauuBXlCZHdoSTQDh9QUAAAAAFgAUAK6pouXw+HaliN9VRuh0LR2HAI8AAAAAAQoBAQABALsCAAAAAarXOTEBi9JfhK5AC2iEi+CdtwbqwqwYKYur7nGrZW+LAAAAAEhHMEQCIFj2/HxqM+GzFUjUgcgmwBW9MBNarULNZ3kNq2bSrSQ7AiBKHO0mBMZzW2OT5bQWkd14sA8MWUL7n3UYVvqpOBV9ugH+////AoDw+gIAAAAAF6kUD7lGNCFpa4LIM68kHHjBfdveSTSH0PIKJwEAAAAXqRQpynT4oI+BmZQoGFyXtdhS5AY/YYdlAAAAAQRHUiEClYO/Oa4KYJdHrRma3dY0+mEIVZ1sXNObTCGD8auW4H8hAtq2H/SaFNtqfQKwzR+7ePxLGDErW05U2uTbovv+9TbXUq4iBgKVg785rgpgl0etGZrd1jT6YQhVnWxc05tMIYPxq5bgfxDZDGpPAAAAgAAAAIAAAACAIgYC2rYf9JoU22p9ArDNH7t4/EsYMStbTlTa5Nui+/71NtcQ2QxqTwAAAIAAAACAAQAAgAABASAAwusLAAAAABepFLf1+vQOPUClpFmx2zU18rcvqSHohwEEIgAgjCNTFzdDtZXftKB7crqOQuN5fadOh/59nXSX47ICiQMBBUdSIQMIncEMesbbVPkTKa9hczPbOIzq0MIx9yM3nRuZAwsC3CECOt2QTz1tz1nduQaw3uI1Kbf/ue1Q5ehhUZJoYCIfDnNSriIGAjrdkE89bc9Z3bkGsN7iNSm3/7ntUOXoYVGSaGAiHw5zENkMak8AAACAAAAAgAMAAIAiBgMIncEMesbbVPkTKa9hczPbOIzq0MIx9yM3nRuZAwsC3BDZDGpPAAAAgAAAAIACAACAACICA6mkw39ZltOqJdusa1cK8GUDlEkpQkYLNUdT7Z7spYdxENkMak8AAACAAAAAgAQAAIAAIgICf2OZdX0u/1WhNq0CxoSxg4tlVuXxtrNCgqlLa1AFEJYQ2QxqTwAAAIAAAACABQAAgAA="

BC_AUTO_TEST_CASE(bitcoind_rpc__decodepsbt__unknown_global__unknown)
{
    const auto response = rpc("decodepsbt", "[\"" PSBT_UNKNOWN_GLOBAL "\"]");
    const auto& unknown = response.at("result").at("unknown");
    BC_REQUIRE_EQUAL(unknown.as_object().size(), 1u);
    BC_REQUIRE_EQUAL(as_text(unknown.at("0a")), "01");
}

// bip174 updater vector with sighash types (0x82, 0x03),
// output 0 redeem and witness scripts (OP_1), and unknown key (0x3f)
// of value 0x01 in input 0 and output 0.
#define PSBT_ANNOTATED "cHNidP8BAJoCAAAAAljoeiG1ba8MI76OcHBFbDNvfLqlyHV5JPVFiHuyq911AAAAAAD/////g40EJ9DsZQpoqka7CwmK6kQiwHGyyng1Kgd5WdB86h0BAAAAAP////8CcKrwCAAAAAAWABTYXCtx0AYLCcmIauuBXlCZHdoSTQDh9QUAAAAAFgAUAK6pouXw+HaliN9VRuh0LR2HAI8AAAAAAAEDBIIAAAABPwEBAQC7AgAAAAGq1zkxAYvSX4SuQAtohIvgnbcG6sKsGCmLq+5xq2VviwAAAABIRzBEAiBY9vx8ajPhsxVI1IHIJsAVvTATWq1CzWd5Datm0q0kOwIgShztJgTGc1tjk+W0FpHdeLAPDFlC+591GFb6qTgVfboB/v///wKA8PoCAAAAABepFA+5RjQhaWuCyDOvJBx4wX3b3kk0h9DyCicBAAAAF6kUKcp0+KCPgZmUKBhcl7XYUuQGP2GHZQAAAAEER1IhApWDvzmuCmCXR60Zmt3WNPphCFWdbFzTm0whg/GrluB/IQLath/0mhTban0CsM0fu3j8SxgxK1tOVNrk26L7/vU211KuIgYClYO/Oa4KYJdHrRma3dY0+mEIVZ1sXNObTCGD8auW4H8Q2QxqTwAAAIAAAACAAAAAgCIGAtq2H/SaFNtqfQKwzR+7ePxLGDErW05U2uTbovv+9TbXENkMak8AAACAAAAAgAEAAIAAAQMEAwAAAAEBIADC6wsAAAAAF6kUt/X69A49QKWkWbHbNTXyty+pIeiHAQQiACCMI1MXN0O1ld+0oHtyuo5C43l9p06H/n2ddJfjsgKJAwEFR1IhAwidwQx6xttU+RMpr2FzM9s4jOrQwjH3IzedG5kDCwLcIQI63ZBPPW3PWd25BrDe4jUpt/+57VDl6GFRkmhgIh8Oc1KuIgYCOt2QTz1tz1nduQaw3uI1Kbf/ue1Q5ehhUZJoYCIfDnMQ2QxqTwAAAIAAAACAAwAAgCIGAwidwQx6xttU+RMpr2FzM9s4jOrQwjH3IzedG5kDCwLcENkMak8AAACAAAAAgAIAAIAAAQABUQEBAVEBPwEBIgIDqaTDf1mW06ol26xrVwrwZQOUSSlCRgs1R1Ptnuylh3EQ2QxqTwAAAIAAAACABAAAgAAiAgJ/Y5l1fS7/VaE2rQLGhLGDi2VW5fG2s0KCqUtrUAUQlhDZDGpPAAAAgAAAAIAFAACAAA=="

BC_AUTO_TEST_CASE(bitcoind_rpc__decodepsbt__annotated__expected)
{
    const auto response = rpc("decodepsbt", "[\"" PSBT_ANNOTATED "\"]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(as_text(result.at("inputs").at(0).at("sighash")), "NONE|ANYONECANPAY");
    BC_REQUIRE_EQUAL(as_text(result.at("inputs").at(1).at("sighash")), "SINGLE");
    BC_REQUIRE_EQUAL(as_text(result.at("inputs").at(0).at("unknown").at("3f")), "01");
    BC_REQUIRE_EQUAL(as_text(result.at("outputs").at(0).at("redeem_script").at("hex")), "51");
    BC_REQUIRE_EQUAL(as_text(result.at("outputs").at(0).at("witness_script").at("hex")), "51");
    BC_REQUIRE_EQUAL(as_text(result.at("outputs").at(0).at("unknown").at("3f")), "01");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__decodepsbt__annotated__empty_global_maps)
{
    const auto response = rpc("decodepsbt", "[\"" PSBT_ANNOTATED "\"]");
    const auto& result = response.at("result");
    BC_REQUIRE(result.at("global_xpubs").as_array().empty());
    BC_REQUIRE(result.at("proprietary").as_array().empty());
    BC_REQUIRE(result.at("unknown").as_object().empty());
}

// PSBT_ANNOTATED with the sighash type of input 0 set to zero (undefined).
#define PSBT_SIGHASH_ZERO "cHNidP8BAJoCAAAAAljoeiG1ba8MI76OcHBFbDNvfLqlyHV5JPVFiHuyq911AAAAAAD/////g40EJ9DsZQpoqka7CwmK6kQiwHGyyng1Kgd5WdB86h0BAAAAAP////8CcKrwCAAAAAAWABTYXCtx0AYLCcmIauuBXlCZHdoSTQDh9QUAAAAAFgAUAK6pouXw+HaliN9VRuh0LR2HAI8AAAAAAAEDBAAAAAABPwEBAQC7AgAAAAGq1zkxAYvSX4SuQAtohIvgnbcG6sKsGCmLq+5xq2VviwAAAABIRzBEAiBY9vx8ajPhsxVI1IHIJsAVvTATWq1CzWd5Datm0q0kOwIgShztJgTGc1tjk+W0FpHdeLAPDFlC+591GFb6qTgVfboB/v///wKA8PoCAAAAABepFA+5RjQhaWuCyDOvJBx4wX3b3kk0h9DyCicBAAAAF6kUKcp0+KCPgZmUKBhcl7XYUuQGP2GHZQAAAAEER1IhApWDvzmuCmCXR60Zmt3WNPphCFWdbFzTm0whg/GrluB/IQLath/0mhTban0CsM0fu3j8SxgxK1tOVNrk26L7/vU211KuIgYClYO/Oa4KYJdHrRma3dY0+mEIVZ1sXNObTCGD8auW4H8Q2QxqTwAAAIAAAACAAAAAgCIGAtq2H/SaFNtqfQKwzR+7ePxLGDErW05U2uTbovv+9TbXENkMak8AAACAAAAAgAEAAIAAAQMEAwAAAAEBIADC6wsAAAAAF6kUt/X69A49QKWkWbHbNTXyty+pIeiHAQQiACCMI1MXN0O1ld+0oHtyuo5C43l9p06H/n2ddJfjsgKJAwEFR1IhAwidwQx6xttU+RMpr2FzM9s4jOrQwjH3IzedG5kDCwLcIQI63ZBPPW3PWd25BrDe4jUpt/+57VDl6GFRkmhgIh8Oc1KuIgYCOt2QTz1tz1nduQaw3uI1Kbf/ue1Q5ehhUZJoYCIfDnMQ2QxqTwAAAIAAAACAAwAAgCIGAwidwQx6xttU+RMpr2FzM9s4jOrQwjH3IzedG5kDCwLcENkMak8AAACAAAAAgAIAAIAAAQABUQEBAVEBPwEBIgIDqaTDf1mW06ol26xrVwrwZQOUSSlCRgs1R1Ptnuylh3EQ2QxqTwAAAIAAAACABAAAgAAiAgJ/Y5l1fS7/VaE2rQLGhLGDi2VW5fG2s0KCqUtrUAUQlhDZDGpPAAAAgAAAAIAFAACAAA=="

BC_AUTO_TEST_CASE(bitcoind_rpc__decodepsbt__undefined_sighash__empty_name)
{
    const auto response = rpc("decodepsbt", "[\"" PSBT_SIGHASH_ZERO "\"]");
    BC_REQUIRE_EQUAL(as_text(response.at("result").at("inputs").at(0).at("sighash")), "");
}

// PSBT_ANNOTATED with a global proprietary key (identifier "bs", subtype 1,
// key 0x02) of value 0x03.
#define PSBT_PROPRIETARY "cHNidP8BAJoCAAAAAljoeiG1ba8MI76OcHBFbDNvfLqlyHV5JPVFiHuyq911AAAAAAD/////g40EJ9DsZQpoqka7CwmK6kQiwHGyyng1Kgd5WdB86h0BAAAAAP////8CcKrwCAAAAAAWABTYXCtx0AYLCcmIauuBXlCZHdoSTQDh9QUAAAAAFgAUAK6pouXw+HaliN9VRuh0LR2HAI8AAAAABvwCYnMBAgEDAAEDBIIAAAABPwEBAQC7AgAAAAGq1zkxAYvSX4SuQAtohIvgnbcG6sKsGCmLq+5xq2VviwAAAABIRzBEAiBY9vx8ajPhsxVI1IHIJsAVvTATWq1CzWd5Datm0q0kOwIgShztJgTGc1tjk+W0FpHdeLAPDFlC+591GFb6qTgVfboB/v///wKA8PoCAAAAABepFA+5RjQhaWuCyDOvJBx4wX3b3kk0h9DyCicBAAAAF6kUKcp0+KCPgZmUKBhcl7XYUuQGP2GHZQAAAAEER1IhApWDvzmuCmCXR60Zmt3WNPphCFWdbFzTm0whg/GrluB/IQLath/0mhTban0CsM0fu3j8SxgxK1tOVNrk26L7/vU211KuIgYClYO/Oa4KYJdHrRma3dY0+mEIVZ1sXNObTCGD8auW4H8Q2QxqTwAAAIAAAACAAAAAgCIGAtq2H/SaFNtqfQKwzR+7ePxLGDErW05U2uTbovv+9TbXENkMak8AAACAAAAAgAEAAIAAAQMEAwAAAAEBIADC6wsAAAAAF6kUt/X69A49QKWkWbHbNTXyty+pIeiHAQQiACCMI1MXN0O1ld+0oHtyuo5C43l9p06H/n2ddJfjsgKJAwEFR1IhAwidwQx6xttU+RMpr2FzM9s4jOrQwjH3IzedG5kDCwLcIQI63ZBPPW3PWd25BrDe4jUpt/+57VDl6GFRkmhgIh8Oc1KuIgYCOt2QTz1tz1nduQaw3uI1Kbf/ue1Q5ehhUZJoYCIfDnMQ2QxqTwAAAIAAAACAAwAAgCIGAwidwQx6xttU+RMpr2FzM9s4jOrQwjH3IzedG5kDCwLcENkMak8AAACAAAAAgAIAAIAAAQABUQEBAVEBPwEBIgIDqaTDf1mW06ol26xrVwrwZQOUSSlCRgs1R1Ptnuylh3EQ2QxqTwAAAIAAAACABAAAgAAiAgJ/Y5l1fS7/VaE2rQLGhLGDi2VW5fG2s0KCqUtrUAUQlhDZDGpPAAAAgAAAAIAFAACAAA=="

BC_AUTO_TEST_CASE(bitcoind_rpc__decodepsbt__global_proprietary__proprietary)
{
    const auto response = rpc("decodepsbt", "[\"" PSBT_PROPRIETARY "\"]");
    const auto& result = response.at("result");
    const auto& proprietary = result.at("proprietary");
    BC_REQUIRE_EQUAL(proprietary.as_array().size(), 1u);
    BC_REQUIRE_EQUAL(as_text(proprietary.at(0).at("identifier")), "6273");
    BC_REQUIRE_EQUAL(proprietary.at(0).at("subtype").as_int64(), 1);
    BC_REQUIRE_EQUAL(as_text(proprietary.at(0).at("key")), "fc0262730102");
    BC_REQUIRE_EQUAL(as_text(proprietary.at(0).at("value")), "03");
    BC_REQUIRE(result.at("unknown").as_object().empty());
}

// PSBT_PROPRIETARY with an identifier length of 2^63 - 1 in a 10 byte key.
#define PSBT_PROPRIETARY_OVERSIZED "cHNidP8BAJoCAAAAAljoeiG1ba8MI76OcHBFbDNvfLqlyHV5JPVFiHuyq911AAAAAAD/////g40EJ9DsZQpoqka7CwmK6kQiwHGyyng1Kgd5WdB86h0BAAAAAP////8CcKrwCAAAAAAWABTYXCtx0AYLCcmIauuBXlCZHdoSTQDh9QUAAAAAFgAUAK6pouXw+HaliN9VRuh0LR2HAI8AAAAACvz//////////38BAwABAwSCAAAAAT8BAQEAuwIAAAABqtc5MQGL0l+ErkALaISL4J23BurCrBgpi6vucatlb4sAAAAASEcwRAIgWPb8fGoz4bMVSNSByCbAFb0wE1qtQs1neQ2rZtKtJDsCIEoc7SYExnNbY5PltBaR3XiwDwxZQvufdRhW+qk4FX26Af7///8CgPD6AgAAAAAXqRQPuUY0IWlrgsgzryQceMF9295JNIfQ8gonAQAAABepFCnKdPigj4GZlCgYXJe12FLkBj9hh2UAAAABBEdSIQKVg785rgpgl0etGZrd1jT6YQhVnWxc05tMIYPxq5bgfyEC2rYf9JoU22p9ArDNH7t4/EsYMStbTlTa5Nui+/71NtdSriIGApWDvzmuCmCXR60Zmt3WNPphCFWdbFzTm0whg/GrluB/ENkMak8AAACAAAAAgAAAAIAiBgLath/0mhTban0CsM0fu3j8SxgxK1tOVNrk26L7/vU21xDZDGpPAAAAgAAAAIABAACAAAEDBAMAAAABASAAwusLAAAAABepFLf1+vQOPUClpFmx2zU18rcvqSHohwEEIgAgjCNTFzdDtZXftKB7crqOQuN5fadOh/59nXSX47ICiQMBBUdSIQMIncEMesbbVPkTKa9hczPbOIzq0MIx9yM3nRuZAwsC3CECOt2QTz1tz1nduQaw3uI1Kbf/ue1Q5ehhUZJoYCIfDnNSriIGAjrdkE89bc9Z3bkGsN7iNSm3/7ntUOXoYVGSaGAiHw5zENkMak8AAACAAAAAgAMAAIAiBgMIncEMesbbVPkTKa9hczPbOIzq0MIx9yM3nRuZAwsC3BDZDGpPAAAAgAAAAIACAACAAAEAAVEBAQFRAT8BASICA6mkw39ZltOqJdusa1cK8GUDlEkpQkYLNUdT7Z7spYdxENkMak8AAACAAAAAgAQAAIAAIgICf2OZdX0u/1WhNq0CxoSxg4tlVuXxtrNCgqlLa1AFEJYQ2QxqTwAAAIAAAACABQAAgAA="

BC_AUTO_TEST_CASE(bitcoind_rpc__decodepsbt__oversized_proprietary_identifier__unknown)
{
    const auto response = rpc("decodepsbt", "[\"" PSBT_PROPRIETARY_OVERSIZED "\"]");
    const auto& result = response.at("result");
    BC_REQUIRE(result.at("proprietary").as_array().empty());
    BC_REQUIRE_EQUAL(as_text(result.at("unknown").at("fcffffffffffffffff7f")), "03");
}

// bitcoind test/functional/data/rpc_psbt.json valid[44] (psbt v2 modifiable 0x06).
#define PSBT_MODIFIABLE "cHNidP8BAgQCAAAAAQQBAQEFAQIBBgEGAfsEAgAAAAABAFICAAAAAcGqJW4hS5ahgi+T3kK/87Xz/40FGTBuNRXXUVpegFsSAAAAAAD/////ARjGmjsAAAAAFgAUsKOvFEIIQSaTyn0WaFK1LbCu8G4AAAAAAQEfGMaaOwAAAAAWABSwo68UQghBJpPKfRZoUrUtsK7wbgEOIAsK2SFBnByHGXNdctxzn56p4GONH+TB7vD5lECEgV/IAQ8EAAAAAAAiAgLWAfhIRqZ1X3dr4A49nej7EKzJNfuDxF+wFi1MrVq3khj2nYc+VAAAgAEAAIAAAACAAAAAACoAAAABAwgACK8vAAAAAAEEFgAUxDD2TEdW2jENvRoIVXLvKZkmJywAIgIC42+/9T3VNAcM+P05ZhRoDzV6m4Xbc0C/HPp0XSrXs0AY9p2HPlQAAIABAACAAAAAgAEAAABkAAAAAQMIi73rCwAAAAABBBYAFE3Rk6yWSlasG54cyoRU/i9HT4UTAA=="

BC_AUTO_TEST_CASE(bitcoind_rpc__decodepsbt__v2_modifiable__flags)
{
    const auto response = rpc("decodepsbt", "[\"" PSBT_MODIFIABLE "\"]");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("input_count").as_int64(), 1);
    BC_REQUIRE_EQUAL(result.at("output_count").as_int64(), 2);
    BC_REQUIRE(!result.at("inputs_modifiable").as_bool());
    BC_REQUIRE(result.at("outputs_modifiable").as_bool());
    BC_REQUIRE(result.at("has_sighash_single").as_bool());
    BC_REQUIRE(!result.as_object().contains("tx_modifiable"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__decodepsbt__finalized__final_scripts)
{
    const chain::transaction tx{ base16_chunk(PSBT_EXTRACTED_TX), true };
    const auto response = rpc("decodepsbt", "[\"" PSBT_FINALIZED "\"]");
    const auto& inputs = response.at("result").at("inputs");
    BC_REQUIRE_EQUAL(as_text(inputs.at(0).at("final_scriptSig").at("hex")), encode_base16(tx.inputs_ptr()->at(0)->script().to_data(false)));
    BC_REQUIRE_EQUAL(inputs.at(1).at("final_scriptwitness").as_array().size(), 4u);
    BC_REQUIRE_EQUAL(as_text(inputs.at(1).at("final_scriptwitness").at(0)), "");
    BC_REQUIRE_EQUAL(as_text(inputs.at(1).at("final_scriptwitness").at(3)), encode_base16(*tx.inputs_ptr()->at(1)->witness().stack().at(3)));
}

// bitcoind test/functional/data/rpc_psbt.json valid[37] (psbt v2 required locktimes).
#define PSBT_REQUIRED_LOCKTIMES "cHNidP8BAgQCAAAAAQMEAAAAAAEEAQEBBQECAfsEAgAAAAABAFICAAAAAcGqJW4hS5ahgi+T3kK/87Xz/40FGTBuNRXXUVpegFsSAAAAAAD/////ARjGmjsAAAAAFgAUsKOvFEIIQSaTyn0WaFK1LbCu8G4AAAAAAQEfGMaaOwAAAAAWABSwo68UQghBJpPKfRZoUrUtsK7wbgEOIAsK2SFBnByHGXNdctxzn56p4GONH+TB7vD5lECEgV/IAQ8EAAAAAAEQBP7///8BEQSMjcRiARIEECcAAAAiAgLWAfhIRqZ1X3dr4A49nej7EKzJNfuDxF+wFi1MrVq3khj2nYc+VAAAgAEAAIAAAACAAAAAACoAAAABAwgACK8vAAAAAAEEFgAUxDD2TEdW2jENvRoIVXLvKZkmJywAIgIC42+/9T3VNAcM+P05ZhRoDzV6m4Xbc0C/HPp0XSrXs0AY9p2HPlQAAIABAACAAAAAgAEAAABkAAAAAQMIi73rCwAAAAABBBYAFE3Rk6yWSlasG54cyoRU/i9HT4UTAA=="

BC_AUTO_TEST_CASE(bitcoind_rpc__decodepsbt__required_locktimes__expected)
{
    const auto response = rpc("decodepsbt", "[\"" PSBT_REQUIRED_LOCKTIMES "\"]");
    const auto& input = response.at("result").at("inputs").at(0);
    BC_REQUIRE_EQUAL(input.at("time_locktime").as_int64(), 1657048460);
    BC_REQUIRE_EQUAL(input.at("height_locktime").as_int64(), 10000);
}
// utility

BC_AUTO_TEST_CASE(bitcoind_rpc__decodescript__not_hex__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("decodescript", "[\"zz\"]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createmultisig__unknown_address_type__invalid_address)
{
    BC_REQUIRE(has_code(rpc("createmultisig", "[1, [\"03789ed0bb717d88f7d321a368d905e7430207ebbd82bd342cf11ae157a7ace5fd\"], \"bogus\"]"), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__createmultisig__invalid_key__invalid_address)
{
    BC_REQUIRE(has_code(rpc("createmultisig", "[1, [\"00\"]]"), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getdescriptorinfo__invalid__invalid_address)
{
    BC_REQUIRE(has_code(rpc("getdescriptorinfo", "[\"bogus\"]"), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__deriveaddresses__invalid__invalid_address)
{
    BC_REQUIRE(has_code(rpc("deriveaddresses", "[\"bogus\"]"), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__deriveaddresses__missing_checksum__invalid_address)
{
    BC_REQUIRE(has_code(rpc("deriveaddresses", "[\"tr(a34b99f22c790c4e36b2b3c2c35a36db06226e41c692fc82b8b56ac1c540c5bd)\"]"), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__deriveaddresses__no_address__invalid_address)
{
    BC_REQUIRE(has_code(rpc("deriveaddresses", "[\"raw(6a)#4mhr9ur5\"]"), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__deriveaddresses__begin_after_end__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("deriveaddresses", "[\"pkh(xpub68Gmy5EdvgibQVfPdqkBBCHxA5htiqg55crXYuXoQRKfDBFA1WEjWgP6LHhwBZeNK1VTsfTFUHCdrfp1bgwQ9xv5ski8PX9rL2dZXvgGDnw/1/*)#8nhtvxel\", [5, 1]]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__deriveaddresses__range_too_large__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("deriveaddresses", "[\"pkh(xpub68Gmy5EdvgibQVfPdqkBBCHxA5htiqg55crXYuXoQRKfDBFA1WEjWgP6LHhwBZeNK1VTsfTFUHCdrfp1bgwQ9xv5ski8PX9rL2dZXvgGDnw/1/*)#8nhtvxel\", [0, 1000000]]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__deriveaddresses__private_end_hardened__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("deriveaddresses", "[\"pkh(xprv9uHRZZhk6KAJC1avXpDAp4MDc3sQKNxDiPvvkX8Br5ngLNv1TxvUxt4cV1rGL5hj6KCesnDYUhd7oWgT11eZG7XnxHrnYeSvkzY7d2bhkJ7/1/*)\", [2147483648, 2147483648]]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__deriveaddresses__public_end_hardened__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("deriveaddresses", "[\"pkh(xpub68Gmy5EdvgibQVfPdqkBBCHxA5htiqg55crXYuXoQRKfDBFA1WEjWgP6LHhwBZeNK1VTsfTFUHCdrfp1bgwQ9xv5ski8PX9rL2dZXvgGDnw/1/*)\", [2147483648, 2147483648]]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__deriveaddresses__private_end_maximum__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("deriveaddresses", "[\"pkh(xprv9uHRZZhk6KAJC1avXpDAp4MDc3sQKNxDiPvvkX8Br5ngLNv1TxvUxt4cV1rGL5hj6KCesnDYUhd7oWgT11eZG7XnxHrnYeSvkzY7d2bhkJ7/1/*)\", [4294967295, 4294967295]]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__deriveaddresses__range_above_derivation_limit__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("deriveaddresses", "[\"pkh(xpub68Gmy5EdvgibQVfPdqkBBCHxA5htiqg55crXYuXoQRKfDBFA1WEjWgP6LHhwBZeNK1VTsfTFUHCdrfp1bgwQ9xv5ski8PX9rL2dZXvgGDnw/1/*)#8nhtvxel\", [5, 10005]]"), -8));
}

// network

BC_AUTO_TEST_CASE(bitcoind_rpc__addnode__onetry__null)
{
    const auto response = rpc("addnode", R"(["127.0.0.1:1","onetry"])");
    BC_REQUIRE(response.at("result").is_null());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__addnode__add__null)
{
    const auto response = rpc("addnode", R"(["127.0.0.1:1","add"])");
    BC_REQUIRE(response.at("result").is_null());
}

// origin policy (no origins configured)

BC_AUTO_TEST_CASE(bitcoind_rpc__options__opaque_origin__ok)
{
    BC_REQUIRE_EQUAL(options_origin_status("/", "null"), status::ok);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__post__opaque_origin__ok)
{
    BC_REQUIRE_EQUAL(rpc_origin_status("getblockcount", "null"), status::ok);
}

BC_AUTO_TEST_SUITE_END()

// advertised inbound addresses
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(bitcoind_utxo_disabled_tests, bitcoind_utxo_disabled_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutsetinfo__utxo_disabled__method_not_found)
{
    BC_REQUIRE(has_code(rpc("gettxoutsetinfo"), -32601));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scantxoutset__utxo_disabled_address_index__empty)
{
    const auto response = rpc("scantxoutset", "[\"start\", []]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE(response.at("result").is_object());
}

BC_AUTO_TEST_SUITE_END()

// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(bitcoind_selfs_tests, bitcoind_selfs_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getnetworkinfo__selfs__localaddresses)
{
    const auto response = rpc("getnetworkinfo");
    const auto& locals = response.at("result").at("localaddresses");
    BC_REQUIRE_EQUAL(locals.as_array().size(), 1u);
    BC_REQUIRE_EQUAL(as_text(locals.at(0).at("address")), "1.2.3.4");
    BC_REQUIRE_EQUAL(locals.at(0).at("port").as_int64(), 8333);
}

BC_AUTO_TEST_SUITE_END()

// zmq bindings
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(zmq_bound_tests, zmq_bound_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getzmqnotifications__one_binding__five_publishers)
{
    const auto response = rpc("getzmqnotifications");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.as_array().size(), 5u);
    BC_REQUIRE_EQUAL(as_text(result.at(0).at("type")), "pubhashblock");
    BC_REQUIRE_EQUAL(as_text(result.at(0).at("address")), "tcp://127.0.0.1:28332");
}

BC_AUTO_TEST_SUITE_END()

// block filters disabled
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(bitcoind_unfiltered_tests, bitcoind_unfiltered_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockfilter__unfiltered__misc_error)
{
    BC_REQUIRE(has_code(rpc("getblockfilter", hash_param(test::block0_hash)), -1));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__unfiltered__misc_error)
{
    BC_REQUIRE(has_code(rpc("scanblocks", "[\"start\", [\"raw(51)\"]]"), -1));
}

BC_AUTO_TEST_SUITE_END()

// candidate above confirmed
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(bitcoind_candidate_tests, bitcoind_candidate_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getchaintips__candidate_block__valid_headers)
{
    const auto response = rpc("getchaintips");
    const auto& tips = response.at("result").as_array();
    BC_REQUIRE_EQUAL(tips.size(), 2u);
    BC_REQUIRE_EQUAL(tips.at(0).at("height").as_int64(), 9);
    BC_REQUIRE_EQUAL(as_text(tips.at(0).at("status")), "active");
    BC_REQUIRE_EQUAL(tips.at(1).at("height").as_int64(), 10);
    BC_REQUIRE_EQUAL(as_text(tips.at(1).at("hash")), encode_hash(test::mock_block10.hash()));
    BC_REQUIRE_EQUAL(tips.at(1).at("branchlen").as_int64(), 1);
    BC_REQUIRE_EQUAL(as_text(tips.at(1).at("status")), "valid-headers");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getchainstates__candidate_block__unvalidated_second_state)
{
    const auto response = rpc("getchainstates");
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("headers").as_int64(), 10);

    const auto& states = result.at("chainstates").as_array();
    BC_REQUIRE_EQUAL(states.size(), 2u);
    BC_REQUIRE_EQUAL(states.at(0).at("blocks").as_int64(), 9);
    BC_REQUIRE(states.at(0).at("validated").as_bool());
    BC_REQUIRE_EQUAL(states.at(1).at("blocks").as_int64(), 10);
    BC_REQUIRE_EQUAL(as_text(states.at(1).at("bestblockhash")), encode_hash(test::mock_block10.hash()));
    BC_REQUIRE(!states.at(1).at("validated").as_bool());
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(bitcoind_candidate_header_tests, bitcoind_candidate_header_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getchaintips__candidate_header__headers_only)
{
    const auto response = rpc("getchaintips");
    const auto& tips = response.at("result").as_array();
    BC_REQUIRE_EQUAL(tips.size(), 2u);
    BC_REQUIRE_EQUAL(tips.at(1).at("height").as_int64(), 10);
    BC_REQUIRE_EQUAL(tips.at(1).at("branchlen").as_int64(), 1);
    BC_REQUIRE_EQUAL(as_text(tips.at(1).at("status")), "headers-only");
}

BC_AUTO_TEST_SUITE_END()

// websocket authorization
// ----------------------------------------------------------------------------

// ws frames carry no headers, so authorization established by basic auth on
// upgrade request and latched on channel for connection. Unauthorized upgrade
// refused (401), as bitcoind has no in-band method.
BC_FIXTURE_TEST_SUITE(bitcoind_credentialed_tests,
    bitcoind_credentialed_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__websocket__credentialed_upgrade__dispatches)
{
    BC_REQUIRE(!ws_upgrade(BITCOIND_TEST_USERNAME, BITCOIND_TEST_PASSWORD));

    const auto response = ws_rpc("getblockcount");
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__websocket__uncredentialed_upgrade__refused)
{
    BC_REQUIRE(ws_upgrade());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__websocket__wrong_password_upgrade__refused)
{
    BC_REQUIRE(ws_upgrade(BITCOIND_TEST_USERNAME, "wrong"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__websocket__wrong_username_upgrade__refused)
{
    BC_REQUIRE(ws_upgrade("wrong", BITCOIND_TEST_PASSWORD));
}

BC_AUTO_TEST_SUITE_END()

// scoped credential
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(bitcoind_scoped_credential_tests,
    bitcoind_scoped_credential_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_scoped_credential__post_listed_method__ok)
{
    const auto result = rpc_status(BITCOIND_TEST_SCOPED_METHOD, BITCOIND_TEST_USERNAME, BITCOIND_TEST_PASSWORD);
    BC_REQUIRE_EQUAL(result, status::ok);
}

BC_AUTO_TEST_CASE(bitcoind_scoped_credential__post_unlisted_method__forbidden)
{
    const auto result = rpc_status("getbestblockhash", BITCOIND_TEST_USERNAME, BITCOIND_TEST_PASSWORD);
    BC_REQUIRE_EQUAL(result, status::forbidden);
}

BC_AUTO_TEST_CASE(bitcoind_scoped_credential__post_unknown_method__forbidden)
{
    const auto result = rpc_status("nosuchmethod", BITCOIND_TEST_USERNAME, BITCOIND_TEST_PASSWORD);
    BC_REQUIRE_EQUAL(result, status::forbidden);
}

BC_AUTO_TEST_CASE(bitcoind_scoped_credential__websocket_listed_method__result)
{
    BC_REQUIRE(!ws_upgrade(BITCOIND_TEST_USERNAME, BITCOIND_TEST_PASSWORD));

    const auto response = ws_rpc(BITCOIND_TEST_SCOPED_METHOD);
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(bitcoind_scoped_credential__websocket_unlisted_method__unauthorized)
{
    BC_REQUIRE(!ws_upgrade(BITCOIND_TEST_USERNAME, BITCOIND_TEST_PASSWORD));

    const auto response = ws_rpc("getbestblockhash");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("error"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("error").at("code").as_int64(), code{ network::error::unauthorized }.value());
}

BC_AUTO_TEST_CASE(bitcoind_scoped_credential__websocket_unknown_method__unauthorized)
{
    BC_REQUIRE(!ws_upgrade(BITCOIND_TEST_USERNAME, BITCOIND_TEST_PASSWORD));

    const auto response = ws_rpc("nosuchmethod");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("error"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("error").at("code").as_int64(), code{ network::error::unauthorized }.value());
}

BC_AUTO_TEST_SUITE_END()

// witness
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(bitcoind_witness_tests, bitcoind_witness_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawtransaction__witness_tx__wtxid_differs)
{
    const auto& tx = *test::block1a.transactions_ptr()->front();
    const auto txid = tx.hash(false);
    const auto txid_hex = encode_hash(txid);
    const auto response = rpc("getrawtransaction", hash_param(txid, "1"));
    const auto& result = response.at("result");

    BC_REQUIRE_EQUAL(as_text(result.at("txid")), txid_hex);
    BC_REQUIRE_NE(as_text(result.at("hash")), txid_hex);

    const auto weight = result.at("weight").as_int64();
    BC_REQUIRE_EQUAL(result.at("vsize").as_int64(), (weight + 3) / 4);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockstats__missing_prevouts__internal_error)
{
    BC_REQUIRE(has_code(rpc("getblockstats", "[2]"), -32603));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getdescriptoractivity__missing_prevouts__internal_error)
{
    BC_REQUIRE(has_code(rpc("getdescriptoractivity", "[[\"" + encode_hash(test::block2a.hash()) + "\"], []]"), -32603));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutsetinfo__missing_prevouts__internal_error)
{
    BC_REQUIRE(has_code(rpc("gettxoutsetinfo"), -32603));
}

BC_AUTO_TEST_SUITE_END()

// rival
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(bitcoind_rival_tests, bitcoind_rival_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawtransaction__rival_chosen__hex)
{
    BC_REQUIRE_EQUAL(as_text(rpc("getrawtransaction", hash_param(test::rival_low.hash(false), "0")).at("result")), encode_base16(test::rival_low.to_data(true)));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawtransaction__rival_unchosen__invalid_address_or_key)
{
    BC_REQUIRE(has_code(rpc("getrawtransaction", hash_param(test::rival_high.hash(false), "0")), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawtransaction__unpooled__invalid_address_or_key)
{
    BC_REQUIRE(query_.set(test::mock_block10, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(has_code(rpc("getrawtransaction", hash_param(test::mock_block10.transactions_ptr()->front()->hash(false), "1")), -5));
}

BC_AUTO_TEST_SUITE_END()

// unassociated
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(bitcoind_unassociated_tests, bitcoind_unassociated_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockstats__unassociated__internal_error)
{
    BC_REQUIRE(has_code(rpc("getblockstats", "[3]"), -32603));
}

BC_AUTO_TEST_SUITE_END()

// dangling
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(bitcoind_dangling_tests, bitcoind_dangling_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxoutsetinfo__dangling__internal_error)
{
    BC_REQUIRE(has_code(rpc("gettxoutsetinfo"), -32603));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getdifficulty__dangling__internal_error)
{
    BC_REQUIRE(has_code(rpc("getdifficulty"), -32603));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockchaininfo__dangling__internal_error)
{
    BC_REQUIRE(has_code(rpc("getblockchaininfo"), -32603));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getchainstates__dangling__internal_error)
{
    BC_REQUIRE(has_code(rpc("getchainstates"), -32603));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scantxoutset__dangling__internal_error)
{
    BC_REQUIRE(has_code(rpc("scantxoutset", "[\"start\", [\"addr(1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa)\"]]"), -32603));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getdeploymentinfo__dangling__internal_error)
{
    BC_REQUIRE(has_code(rpc("getdeploymentinfo"), -32603));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__scanblocks__dangling__internal_error)
{
    BC_REQUIRE(has_code(rpc("scanblocks", "[\"start\", [\"raw(51)\"]]"), -32603));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getnetworkhashps__dangling__internal_error)
{
    BC_REQUIRE(has_code(rpc("getnetworkhashps"), -32603));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmininginfo__dangling__internal_error)
{
    BC_REQUIRE(has_code(rpc("getmininginfo"), -32603));
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(bitcoind_dangling_no_address_tests, bitcoind_dangling_no_address_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__scantxoutset__dangling_no_address__internal_error)
{
    BC_REQUIRE(has_code(rpc("scantxoutset", "[\"start\", [\"addr(1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa)\"]]"), -32603));
}

BC_AUTO_TEST_SUITE_END()

// dangling candidate
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(bitcoind_dangling_candidate_tests, bitcoind_dangling_candidate_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getchainstates__dangling_candidate__internal_error)
{
    BC_REQUIRE(has_code(rpc("getchainstates"), -32603));
}

BC_AUTO_TEST_SUITE_END()

// unrooted
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(bitcoind_unrooted_tests, bitcoind_unrooted_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getnetworkhashps__unrooted__internal_error)
{
    BC_REQUIRE(has_code(rpc("getnetworkhashps"), -32603));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmininginfo__unrooted__internal_error)
{
    BC_REQUIRE(has_code(rpc("getmininginfo"), -32603));
}

BC_AUTO_TEST_SUITE_END()

// simultaneous
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(bitcoind_simultaneous_tests, bitcoind_simultaneous_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getnetworkhashps__equal_timestamps__zero)
{
    const auto response = rpc("getnetworkhashps", "[1]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").to_number<double>(), 0.0);
}

BC_AUTO_TEST_SUITE_END()

// submission
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(bitcoind_submit_tests, bitcoind_submit_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__submitheader__unacceptable_header__error)
{
    const auto header = encode_base16(test::mock_block10.header().to_data());
    BC_REQUIRE(has_error(rpc("submitheader", "[\"" + header + "\"]")));
}

// Mainnet block 10 header with the block 9 coinbase.
BC_AUTO_TEST_CASE(bitcoind_rpc__submitblock__mismatched_body__bad_txnmrklroot)
{
    const auto coinbase = encode_base16(test::block9.transactions_ptr()->front()->to_data(true));
    const auto response = rpc("submitblock", "[\"010000000508085c47cc849eb80ea905cc7800a3be674ffc57263cf210c59d8d00000000112ba175a1e04b14ba9e7ea5f76ab640affeef5ec98173ac9799a852fa39add320cd6649ffff001d1e2de56501" + coinbase + "\"]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(as_text(response.at("result")), "bad-txnmrklroot");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblocktemplate__first__no_rig)
{
    const auto response = rpc("getblocktemplate", R"([{"rules":["segwit"]}])");
    const auto tally = pool_tally();
    const auto rigs = mining_rigs();
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(tally.rigs, 0u);
    BC_REQUIRE(rigs.empty());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__submitblock__mismatched_body__no_rig)
{
    const auto coinbase = encode_base16(test::block9.transactions_ptr()->front()->to_data(true));
    const auto response = rpc("submitblock", "[\"010000000508085c47cc849eb80ea905cc7800a3be674ffc57263cf210c59d8d00000000112ba175a1e04b14ba9e7ea5f76ab640affeef5ec98173ac9799a852fa39add320cd6649ffff001d1e2de56501" + coinbase + "\"]");
    const auto tally = pool_tally();
    const auto rigs = mining_rigs();
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(tally.rigs, 0u);
    BC_REQUIRE_EQUAL(tally.rejected, 0u);
    BC_REQUIRE(rigs.empty());
}

// Mainnet block 10 header with an unknown previous block.
BC_AUTO_TEST_CASE(bitcoind_rpc__submitblock__unknown_parent__prev_blk_not_found)
{
    const auto coinbase = encode_base16(test::block9.transactions_ptr()->front()->to_data(true));
    const auto response = rpc("submitblock", "[\"010000000608085c47cc849eb80ea905cc7800a3be674ffc57263cf210c59d8d00000000112ba175a1e04b14ba9e7ea5f76ab640affeef5ec98173ac9799a852fa39add320cd6649ffff001d1e2de56501" + coinbase + "\"]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(as_text(response.at("result")), "prev-blk-not-found");
}

// Mainnet block 10 header (000000002c05cc2e78923c34df87fd108b22221ac6076c18f3ade378a4d915e9).
BC_AUTO_TEST_CASE(bitcoind_rpc__submitheader__mainnet_block10__null)
{
    const auto response = rpc("submitheader", "[\"010000000508085c47cc849eb80ea905cc7800a3be674ffc57263cf210c59d8d00000000112ba175a1e04b14ba9e7ea5f76ab640affeef5ec98173ac9799a852fa39add320cd6649ffff001d1e2de565\"]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE(response.at("result").is_null());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__sendrawtransaction__archived_unpooled__verify_rejected)
{
    const auto& tx = *test::mock_block10.transactions_ptr()->at(1);
    BC_REQUIRE(query_.set(tx));

    const auto response = rpc("sendrawtransaction", "[\"" + encode_base16(tx.to_data(true)) + "\"]");
    BC_REQUIRE_MESSAGE(has_code(response, -26), response);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__sendrawtransaction__confirmed_spent__verify_error)
{
    BC_REQUIRE(query_.set(test::mock_block13, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block13.hash()), true));

    const auto response = rpc("sendrawtransaction", "[\"" + encode_base16(test::mock_tx13.to_data(true)) + "\"]");
    BC_REQUIRE_MESSAGE(has_code(response, -25), response);
    BC_REQUIRE_EQUAL(response.at("error").at("message").as_string(), "Inputs missing or spent");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__testmempoolaccept__confirmed_spent__missing_inputs_token)
{
    BC_REQUIRE(query_.set(test::mock_block13, database::context{ 0, 10, 0 }, {}, false, false));
    BC_REQUIRE(query_.push_confirmed(query_.to_header(test::mock_block13.hash()), true));

    const auto response = rpc("testmempoolaccept", "[[\"" + encode_base16(test::mock_tx13.to_data(true)) + "\"]]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").at(0).at("reject-reason").as_string(), "missing-inputs");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__testmempoolaccept__unsigned__not_allowed_with_reason)
{
    const auto txid = encode_hash(test::block1.transactions_ptr()->front()->hash(false));
    const auto created = rpc("createrawtransaction", "[[{\"txid\":\"" + txid + "\",\"vout\":0}], {\"1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa\": 0.001}]");
    const auto response = rpc("testmempoolaccept", "[[\"" + as_text(created.at("result")) + "\"]]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());
    BC_REQUIRE(!response.at("result").at(0).at("allowed").as_bool());
    BC_REQUIRE(response.at("result").at(0).as_object().contains("reject-reason"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__testmempoolaccept__empty__error)
{
    const auto response = rpc("testmempoolaccept", "[[]]");
    BC_REQUIRE(has_error(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__testmempoolaccept__above_maximum_package__invalid_parameter)
{
    const string_list rawtxs(add1(server::protocol::maximum_package), "\"0000\"");
    const auto response = rpc("testmempoolaccept", "[[" + system::join(rawtxs, ",") + "]]");
    BC_REQUIRE_MESSAGE(has_code(response, -8), serialize(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__testmempoolaccept__coinbase__coinbase_token)
{
    const auto tx0 = encode_base16(test::genesis.transactions_ptr()->front()->to_data(true));
    const auto response = rpc("testmempoolaccept", "[[\"" + tx0 + "\"]]");
    BC_REQUIRE_EQUAL(response.at("result").at(0).at("reject-reason").as_string(), "coinbase");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__testmempoolaccept__unknown_inputs__missing_inputs_token)
{
    const chain::input input{ chain::point{ one_hash, 0 }, {}, 0xffffffff };
    const chain::output output{ 1, chain::script{ chain::script::to_pay_key_hash_pattern({ 0x42 }) } };
    const chain::transaction missing{ 1, { input }, { output }, 0 };
    const auto hex = encode_base16(missing.to_data(true));
    const auto response = rpc("testmempoolaccept", "[[\"" + hex + "\"]]");
    BC_REQUIRE_EQUAL(response.at("result").at(0).at("reject-reason").as_string(), "missing-inputs");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__sendrawtransaction__unknown_inputs__verify_error)
{
    const chain::input input{ chain::point{ one_hash, 0 }, {}, 0xffffffff };
    const chain::output output{ 1, chain::script{ chain::script::to_pay_key_hash_pattern({ 0x42 }) } };
    const chain::transaction missing{ 1, { input }, { output }, 0 };
    const auto hex = encode_base16(missing.to_data(true));
    const auto response = rpc("sendrawtransaction", "[\"" + hex + "\"]");
    BC_REQUIRE_MESSAGE(has_code(response, -25), response);
    BC_REQUIRE_EQUAL(response.at("error").at("message").as_string(), "Inputs missing or spent");
}

BC_AUTO_TEST_SUITE_END()

// broadcast
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(bitcoind_broadcast_tests, bitcoind_broadcast_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__sendrawtransaction__spendable__txid)
{
    const auto response = rpc("sendrawtransaction", "[\"" + encode_base16(test::tx1c.to_data(true)) + "\"]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(as_text(response.at("result")), encode_hash(test::tx1c.hash(false)));
}

// tx1c pays a 10 satoshi fee from a 100 satoshi input (62 bytes).
BC_AUTO_TEST_CASE(bitcoind_rpc__sendrawtransaction__fee_below_maxfeerate__txid)
{
    const auto response = rpc("sendrawtransaction", "[\"" + encode_base16(test::tx1c.to_data(true)) + "\", 0.000008]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(as_text(response.at("result")), encode_hash(test::tx1c.hash(false)));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__sendrawtransaction__fee_above_maxfeerate__verify_error)
{
    const auto response = rpc("sendrawtransaction", "[\"" + encode_base16(test::tx1c.to_data(true)) + "\", 0.000001]");
    BC_REQUIRE_MESSAGE(has_code(response, -25), response);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__sendrawtransaction__pooled__txid)
{
    const auto hex = encode_base16(test::tx1c.to_data(true));
    BC_REQUIRE(rpc("sendrawtransaction", "[\"" + hex + "\"]").as_object().contains("result"));

    const auto response = rpc("sendrawtransaction", "[\"" + hex + "\"]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(as_text(response.at("result")), encode_hash(test::tx1c.hash(false)));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__testmempoolaccept__pooled__txn_already_in_mempool)
{
    const auto hex = encode_base16(test::tx1c.to_data(true));
    BC_REQUIRE(rpc("sendrawtransaction", "[\"" + hex + "\"]").as_object().contains("result"));

    const auto response = rpc("testmempoolaccept", "[[\"" + hex + "\"]]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE(!response.at("result").at(0).at("allowed").as_bool());
    BC_REQUIRE_EQUAL(response.at("result").at(0).at("reject-reason").as_string(), "txn-already-in-mempool");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblocktemplate__inactive_segwit_undeclared__template)
{
    const auto response = rpc("getblocktemplate", R"([{"rules":["csv"]}])");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblocktemplate__optional_rule_undeclared__template)
{
    const auto response = rpc("getblocktemplate", R"([{}])");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(as_text(response.at("result").at("rules").as_array().front()), "csv");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblocktemplate__proposal_mode__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("getblocktemplate", R"([{"mode":"proposal","rules":["segwit"]}])"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblocktemplate__empty_pool__next_block_without_transactions)
{
    const auto best = rpc("getbestblockhash");
    const auto count = rpc("getblockcount");
    const auto response = rpc("getblocktemplate", R"([{"rules":["segwit"]}])");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& result = response.at("result");
    BC_REQUIRE(result.at("transactions").as_array().empty());
    BC_REQUIRE_EQUAL(as_text(result.at("previousblockhash")), as_text(best.at("result")));
    BC_REQUIRE_EQUAL(result.at("height").as_int64(), add1(count.at("result").as_int64()));
    BC_REQUIRE_EQUAL(result.at("coinbasevalue").as_int64(), 5'000'000'000);
    BC_REQUIRE_EQUAL(as_text(result.at("noncerange")), "00000000ffffffff");
    BC_REQUIRE_EQUAL(result.at("mutable").as_array().size(), 3u);
    BC_REQUIRE_EQUAL(result.at("vbrequired").as_int64(), 0);
    BC_REQUIRE(result.at("curtime").as_int64() >= result.at("mintime").as_int64());
    BC_REQUIRE_EQUAL(result.at("version").as_int64(), 0x20000000);
    BC_REQUIRE(result.at("vbavailable").as_object().empty());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblocktemplate__before_segwit__csv_rule_and_legacy_limits)
{
    const auto response = rpc("getblocktemplate", R"([{"rules":["segwit"]}])");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("rules").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(as_text(result.at("rules").as_array().front()), "csv");
    BC_REQUIRE_EQUAL(result.at("sigoplimit").as_int64(), 20'000);
    BC_REQUIRE_EQUAL(result.at("sizelimit").as_int64(), 1'000'000);
    BC_REQUIRE(!result.as_object().contains("default_witness_commitment"));
    BC_REQUIRE(!result.as_object().contains("weightlimit"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblocktemplate__broadcast__transaction_with_fee)
{
    const auto sent = rpc("sendrawtransaction", "[\"" + encode_base16(test::tx1c.to_data(true)) + "\"]");
    BC_REQUIRE_MESSAGE(sent.is_object() && sent.as_object().contains("result"), serialize(sent));

    const auto response = rpc("getblocktemplate", R"([{"rules":["segwit"]}])");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& result = response.at("result");
    const auto& txs = result.at("transactions").as_array();
    BC_REQUIRE_EQUAL(txs.size(), 1u);
    BC_REQUIRE_EQUAL(as_text(txs.front().at("txid")), encode_hash(test::tx1c.hash(false)));
    BC_REQUIRE_EQUAL(as_text(txs.front().at("hash")), encode_hash(test::tx1c.hash(true)));
    BC_REQUIRE_EQUAL(as_text(txs.front().at("data")), encode_base16(test::tx1c.to_data(false)));
    BC_REQUIRE_EQUAL(txs.front().at("fee").as_int64(), 10);
    BC_REQUIRE_EQUAL(txs.front().at("weight").as_int64(), to_signed(test::tx1c.weight()));
    BC_REQUIRE(txs.front().at("depends").as_array().empty());
    BC_REQUIRE_EQUAL(result.at("coinbasevalue").as_int64(), 5'000'000'010);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmempoolentry__broadcast__expected)
{
    const auto sent = rpc("sendrawtransaction", "[\"" + encode_base16(test::tx1c.to_data(true)) + "\"]");
    BC_REQUIRE_MESSAGE(sent.is_object() && sent.as_object().contains("result"), serialize(sent));

    const auto response = rpc("getmempoolentry", "[\"" + encode_hash(test::tx1c.hash(false)) + "\"]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& entry = response.at("result");
    const auto fee = 10.0 / chain::satoshi_per_bitcoin;
    BC_REQUIRE_EQUAL(entry.at("vsize").as_int64(), to_signed(test::tx1c.virtual_size()));
    BC_REQUIRE_EQUAL(entry.at("weight").as_int64(), to_signed(test::tx1c.weight()));
    BC_REQUIRE_EQUAL(entry.at("height").as_int64(), 1);
    BC_REQUIRE(entry.at("time").as_int64() > 0);
    BC_REQUIRE_EQUAL(as_text(entry.at("wtxid")), encode_hash(test::tx1c.hash(true)));
    BC_REQUIRE_EQUAL(entry.at("descendantcount").as_int64(), 1);
    BC_REQUIRE_EQUAL(entry.at("descendantsize").as_int64(), to_signed(test::tx1c.virtual_size()));
    BC_REQUIRE_EQUAL(entry.at("ancestorcount").as_int64(), 1);
    BC_REQUIRE_EQUAL(entry.at("ancestorsize").as_int64(), to_signed(test::tx1c.virtual_size()));
    BC_REQUIRE_EQUAL(entry.at("fees").at("base").as_double(), fee);
    BC_REQUIRE_EQUAL(entry.at("fees").at("modified").as_double(), fee);
    BC_REQUIRE_EQUAL(entry.at("fees").at("ancestor").as_double(), fee);
    BC_REQUIRE_EQUAL(entry.at("fees").at("descendant").as_double(), fee);
    BC_REQUIRE(entry.at("depends").as_array().empty());
    BC_REQUIRE(entry.at("spentby").as_array().empty());
    BC_REQUIRE(!entry.at("bip125-replaceable").as_bool());
    BC_REQUIRE(!entry.at("unbroadcast").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmempoolentry__not_pooled__invalid_address_or_key)
{
    const auto txid = encode_hash(test::genesis.transactions_ptr()->front()->hash(false));
    BC_REQUIRE(has_code(rpc("getmempoolentry", "[\"" + txid + "\"]"), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawmempool__broadcast_verbose__entry)
{
    const auto sent = rpc("sendrawtransaction", "[\"" + encode_base16(test::tx1c.to_data(true)) + "\"]");
    BC_REQUIRE_MESSAGE(sent.is_object() && sent.as_object().contains("result"), serialize(sent));

    const auto response = rpc("getrawmempool", "[true]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& entries = response.at("result").as_object();
    BC_REQUIRE_EQUAL(entries.size(), 1u);

    const auto& entry = entries.at(encode_hash(test::tx1c.hash(false)));
    BC_REQUIRE_EQUAL(entry.at("vsize").as_int64(), to_signed(test::tx1c.virtual_size()));
    BC_REQUIRE_EQUAL(as_text(entry.at("wtxid")), encode_hash(test::tx1c.hash(true)));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmempoolinfo__broadcast__expected)
{
    const auto sent = rpc("sendrawtransaction", "[\"" + encode_base16(test::tx1c.to_data(true)) + "\"]");
    BC_REQUIRE_MESSAGE(sent.is_object() && sent.as_object().contains("result"), serialize(sent));

    const auto response = rpc("getmempoolinfo", "[]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("size").as_int64(), 1);
    BC_REQUIRE_EQUAL(result.at("bytes").as_int64(), to_signed(test::tx1c.virtual_size()));
    BC_REQUIRE_EQUAL(result.at("total_fee").as_double(), 10.0 / chain::satoshi_per_bitcoin);
    BC_REQUIRE(result.at("usage").as_int64() > 0);
    BC_REQUIRE(result.at("maxmempool").as_int64() > 0);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmininginfo__broadcast__pooledtx)
{
    const auto sent = rpc("sendrawtransaction", "[\"" + encode_base16(test::tx1c.to_data(true)) + "\"]");
    BC_REQUIRE_MESSAGE(sent.is_object() && sent.as_object().contains("result"), serialize(sent));

    const auto response = rpc("getmininginfo");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").at("pooledtx").as_int64(), 1);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxout__broadcast_spent__null)
{
    const auto sent = rpc("sendrawtransaction", "[\"" + encode_base16(test::tx1c.to_data(true)) + "\"]");
    BC_REQUIRE_MESSAGE(sent.is_object() && sent.as_object().contains("result"), serialize(sent));

    const auto prevout = test::block1c.transactions_ptr()->front()->hash(false);
    const auto included = rpc("gettxout", hash_param(prevout, "0"));
    const auto excluded = rpc("gettxout", hash_param(prevout, "0, false"));
    REQUIRE_NO_THROW_TRUE(included.at("result").is_null());
    REQUIRE_NO_THROW_TRUE(excluded.at("result").is_object());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxout__broadcast_output__zero_confirmations)
{
    const auto sent = rpc("sendrawtransaction", "[\"" + encode_base16(test::tx1c.to_data(true)) + "\"]");
    BC_REQUIRE_MESSAGE(sent.is_object() && sent.as_object().contains("result"), serialize(sent));

    const auto included = rpc("gettxout", hash_param(test::tx1c.hash(false), "0"));
    const auto excluded = rpc("gettxout", hash_param(test::tx1c.hash(false), "0, false"));
    BC_REQUIRE_EQUAL(included.at("result").at("confirmations").as_int64(), 0);
    BC_REQUIRE_EQUAL(included.at("result").at("value").as_double(), 90.0 / chain::satoshi_per_bitcoin);
    REQUIRE_NO_THROW_TRUE(excluded.at("result").is_null());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getdescriptoractivity__broadcast__mempool_receive)
{
    const auto sent = rpc("sendrawtransaction", "[\"" + encode_base16(test::tx1c.to_data(true)) + "\"]");
    BC_REQUIRE_MESSAGE(sent.is_object() && sent.as_object().contains("result"), serialize(sent));

    const auto script = encode_base16(test::tx1c.outputs_ptr()->front()->script().to_data(false));
    const auto included = rpc("getdescriptoractivity", "[[], [\"raw(" + script + ")\"]]");
    const auto excluded = rpc("getdescriptoractivity", "[[], [\"raw(" + script + ")\"], false]");
    const auto& activity = included.at("result").at("activity");
    BC_REQUIRE_EQUAL(activity.as_array().size(), 1u);
    BC_REQUIRE_EQUAL(as_text(activity.at(0).at("type")), "receive");
    BC_REQUIRE_EQUAL(as_text(activity.at(0).at("txid")), encode_hash(test::tx1c.hash(false)));
    BC_REQUIRE(!activity.at(0).as_object().contains("blockhash"));
    BC_REQUIRE(!activity.at(0).as_object().contains("height"));
    BC_REQUIRE(excluded.at("result").at("activity").as_array().empty());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawmempool__broadcast__txid)
{
    const auto sent = rpc("sendrawtransaction", "[\"" + encode_base16(test::tx1c.to_data(true)) + "\"]");
    BC_REQUIRE_MESSAGE(sent.is_object() && sent.as_object().contains("result"), serialize(sent));

    const auto response = rpc("getrawmempool", "[]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& txids = response.at("result").as_array();
    BC_REQUIRE_EQUAL(txids.size(), 1u);
    BC_REQUIRE_EQUAL(as_text(txids.front()), encode_hash(test::tx1c.hash(false)));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawmempool__broadcast_mempool_sequence__txid_with_sequence)
{
    const auto sent = rpc("sendrawtransaction", "[\"" + encode_base16(test::tx1c.to_data(true)) + "\"]");
    BC_REQUIRE_MESSAGE(sent.is_object() && sent.as_object().contains("result"), serialize(sent));

    const auto response = rpc("getrawmempool", "[false,true]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& result = response.at("result");
    const auto& txids = result.at("txids").as_array();
    BC_REQUIRE_EQUAL(txids.size(), 1u);
    BC_REQUIRE_EQUAL(as_text(txids.front()), encode_hash(test::tx1c.hash(false)));
    BC_REQUIRE_EQUAL(result.at("mempool_sequence").as_int64(), 0);
}

static std::string send_param(const chain::transaction& tx) NOEXCEPT
{
    return "[\"" + encode_base16(tx.to_data(true)) + "\"]";
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmempoolancestors__broadcast_child__parent)
{
    const auto parent = rpc("sendrawtransaction", send_param(test::tx1c));
    const auto child = rpc("sendrawtransaction", send_param(test::tx1c_child));
    BC_REQUIRE_MESSAGE(parent.is_object() && parent.as_object().contains("result"), serialize(parent));
    BC_REQUIRE_MESSAGE(child.is_object() && child.as_object().contains("result"), serialize(child));

    const auto response = rpc("getmempoolancestors", "[\"" + encode_hash(test::tx1c_child.hash(false)) + "\"]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& txids = response.at("result").as_array();
    BC_REQUIRE_EQUAL(txids.size(), 1u);
    BC_REQUIRE_EQUAL(as_text(txids.front()), encode_hash(test::tx1c.hash(false)));

    const auto none = rpc("getmempoolancestors", "[\"" + encode_hash(test::tx1c.hash(false)) + "\"]");
    BC_REQUIRE(none.at("result").as_array().empty());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmempoolancestors__broadcast_child_verbose__parent_entry)
{
    const auto parent = rpc("sendrawtransaction", send_param(test::tx1c));
    const auto child = rpc("sendrawtransaction", send_param(test::tx1c_child));
    BC_REQUIRE_MESSAGE(parent.is_object() && parent.as_object().contains("result"), serialize(parent));
    BC_REQUIRE_MESSAGE(child.is_object() && child.as_object().contains("result"), serialize(child));

    const auto response = rpc("getmempoolancestors", "[\"" + encode_hash(test::tx1c_child.hash(false)) + "\", true]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& entries = response.at("result").as_object();
    BC_REQUIRE_EQUAL(entries.size(), 1u);

    const auto& entry = entries.at(encode_hash(test::tx1c.hash(false)));
    BC_REQUIRE_EQUAL(entry.at("vsize").as_int64(), to_signed(test::tx1c.virtual_size()));
    BC_REQUIRE_EQUAL(entry.at("descendantcount").as_int64(), 2);
    BC_REQUIRE_EQUAL(entry.at("spentby").as_array().size(), 1u);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmempooldescendants__broadcast_parent__child)
{
    const auto parent = rpc("sendrawtransaction", send_param(test::tx1c));
    const auto child = rpc("sendrawtransaction", send_param(test::tx1c_child));
    BC_REQUIRE_MESSAGE(parent.is_object() && parent.as_object().contains("result"), serialize(parent));
    BC_REQUIRE_MESSAGE(child.is_object() && child.as_object().contains("result"), serialize(child));

    const auto response = rpc("getmempooldescendants", "[\"" + encode_hash(test::tx1c.hash(false)) + "\"]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& txids = response.at("result").as_array();
    BC_REQUIRE_EQUAL(txids.size(), 1u);
    BC_REQUIRE_EQUAL(as_text(txids.front()), encode_hash(test::tx1c_child.hash(false)));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmempooldescendants__not_pooled__invalid_address_or_key)
{
    const auto response = rpc("getmempooldescendants", "[\"" + encode_hash(test::tx1c.hash(false)) + "\"]");
    BC_REQUIRE(has_code(response, -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmempoolancestors__invalid_txid__invalid_parameter)
{
    const auto response = rpc("getmempoolancestors", "[\"bogus\"]");
    BC_REQUIRE(has_code(response, -8));
}

static std::string prevout_param(const hash_digest& hash, uint32_t index,
    const std::string& tail) NOEXCEPT
{
    return "[[{\"txid\":\"" + encode_hash(hash) + "\",\"vout\":" + std::to_string(index) + "}]" + tail + "]";
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxspendingprevout__unspent__echoed)
{
    const auto funder = test::block1c.transactions_ptr()->front()->hash(false);
    const auto response = rpc("gettxspendingprevout", prevout_param(funder, 0, ""));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& results = response.at("result").as_array();
    BC_REQUIRE_EQUAL(results.size(), 1u);

    const auto& result = results.front().as_object();
    BC_REQUIRE_EQUAL(result.size(), 2u);
    BC_REQUIRE_EQUAL(as_text(result.at("txid")), encode_hash(funder));
    BC_REQUIRE_EQUAL(result.at("vout").as_int64(), 0);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxspendingprevout__broadcast_spender__spending_tx)
{
    const auto sent = rpc("sendrawtransaction", send_param(test::tx1c));
    BC_REQUIRE_MESSAGE(sent.is_object() && sent.as_object().contains("result"), serialize(sent));

    const auto funder = test::block1c.transactions_ptr()->front()->hash(false);
    const auto response = rpc("gettxspendingprevout", prevout_param(funder, 0, ", {\"return_spending_tx\":true}"));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& result = response.at("result").as_array().front().as_object();
    BC_REQUIRE_EQUAL(as_text(result.at("spendingtxid")), encode_hash(test::tx1c.hash(false)));
    BC_REQUIRE_EQUAL(as_text(result.at("spendingtx")), encode_base16(test::tx1c.to_data(true)));
    BC_REQUIRE(!result.contains("blockhash"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxspendingprevout__named_option__spending_tx)
{
    const auto sent = rpc("sendrawtransaction", send_param(test::tx1c));
    BC_REQUIRE_MESSAGE(sent.is_object() && sent.as_object().contains("result"), serialize(sent));

    const auto funder = test::block1c.transactions_ptr()->front()->hash(false);
    const auto outputs = "[{\"txid\":\"" + encode_hash(funder) + "\",\"vout\":0}]";
    const auto response = rpc("gettxspendingprevout", "{\"outputs\":" + outputs + ",\"return_spending_tx\":true}");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& result = response.at("result").as_array().front().as_object();
    BC_REQUIRE_EQUAL(as_text(result.at("spendingtx")), encode_base16(test::tx1c.to_data(true)));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxspendingprevout__named_option_and_options__invalid_parameter)
{
    const auto funder = test::block1c.transactions_ptr()->front()->hash(false);
    const auto outputs = "[{\"txid\":\"" + encode_hash(funder) + "\",\"vout\":0}]";
    const auto response = rpc("gettxspendingprevout", "{\"outputs\":" + outputs + ",\"options\":{},\"mempool_only\":true}");
    BC_REQUIRE_MESSAGE(has_code(response, -8), serialize(response));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxspendingprevout__confirmed_spender__blockhash)
{
    const auto funder = test::block1c.transactions_ptr()->front()->hash(false);
    const auto response = rpc("gettxspendingprevout", prevout_param(one_hash, 0x18, ""));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& result = response.at("result").as_array().front().as_object();
    BC_REQUIRE_EQUAL(as_text(result.at("spendingtxid")), encode_hash(funder));
    BC_REQUIRE_EQUAL(as_text(result.at("blockhash")), encode_hash(test::block1c.hash()));
    BC_REQUIRE(!result.contains("spendingtx"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxspendingprevout__confirmed_spender_mempool_only__echoed)
{
    const auto response = rpc("gettxspendingprevout", prevout_param(one_hash, 0x18, ", {\"mempool_only\":true}"));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").as_array().front().as_object().size(), 2u);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__submitpackage__parent_and_child__success)
{
    const auto package = "[[\"" + encode_base16(test::tx1c.to_data(true)) + "\", \"" + encode_base16(test::tx1c_child.to_data(true)) + "\"]]";
    const auto response = rpc("submitpackage", package);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(as_text(result.at("package_msg")), "success");
    BC_REQUIRE(result.at("replaced-transactions").as_array().empty());

    const auto& results = result.at("tx-results").as_object();
    BC_REQUIRE_EQUAL(results.size(), 2u);

    const auto& parent = results.at(encode_hash(test::tx1c.hash(true)));
    const auto vsize = to_signed(test::tx1c.virtual_size());
    BC_REQUIRE_EQUAL(as_text(parent.at("txid")), encode_hash(test::tx1c.hash(false)));
    BC_REQUIRE_EQUAL(parent.at("vsize").as_int64(), vsize);
    BC_REQUIRE_EQUAL(parent.at("fees").at("base").as_double(), 10.0 / chain::satoshi_per_bitcoin);

    const auto pooled = rpc("getrawmempool", "[]");
    BC_REQUIRE_EQUAL(pooled.at("result").as_array().size(), 2u);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__submitpackage__orphan__failed)
{
    const auto package = "[[\"" + encode_base16(test::tx1c_child.to_data(true)) + "\"]]";
    const auto response = rpc("submitpackage", package);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(as_text(result.at("package_msg")), "transaction failed");

    const auto& child = result.at("tx-results").at(encode_hash(test::tx1c_child.hash(true)));
    BC_REQUIRE(child.as_object().contains("error"));
    BC_REQUIRE(!child.as_object().contains("fees"));
}

// The mempool.dat content of one tx (version 1).
static data_chunk mempool_data(const chain::transaction& tx) NOEXCEPT
{
    data_chunk data{};
    write::bytes::data sink{ data };
    sink.write_8_bytes_little_endian(1);
    sink.write_8_bytes_little_endian(1);
    tx.to_data(sink, true);
    sink.write_8_bytes_little_endian(0);
    sink.write_8_bytes_little_endian(0);
    sink.write_variable(0);
    sink.write_variable(0);
    sink.flush();
    return data;
}

// The mempool.dat content of one tx (version 2), obfuscated by position.
static data_chunk obfuscated_mempool_data(const chain::transaction& tx) NOEXCEPT
{
    constexpr data_array<8> key{ 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08 };
    const auto body = mempool_data(tx);

    data_chunk data{};
    write::bytes::data sink{ data };
    sink.write_8_bytes_little_endian(2);
    sink.write_variable(key.size());
    sink.write_bytes(key);
    sink.write_bytes(body.data() + 8, body.size() - 8);
    sink.flush();

    for (size_t index = 17; index < data.size(); ++index)
        data.at(index) ^= key.at(index % 8);

    return data;
}

static std::string write_file(const std::string& name, const data_chunk& data) NOEXCEPT
{
    const auto path = TEST_DIRECTORY + "/" + name;
    std::ofstream file(path, std::ios::binary);
    file.write(pointer_cast<const char>(data.data()), data.size());
    return path;
}

static std::string import_param(const std::string& path) NOEXCEPT
{
    system::json::array params{ system::json::string{ path } };
    return system::json::serialize(params);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__savemempool__broadcast__written)
{
    const auto sent = rpc("sendrawtransaction", send_param(test::tx1c));
    BC_REQUIRE_MESSAGE(sent.is_object() && sent.as_object().contains("result"), serialize(sent));

    const auto response = rpc("savemempool", "[]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const std::filesystem::path path{ as_text(response.at("result").at("filename")) };
    const auto expected = mempool_data(test::tx1c).size();
    BC_REQUIRE_EQUAL(path.filename().string(), "mempool.dat");
    BC_REQUIRE_EQUAL(std::filesystem::file_size(path), expected);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__importmempool__unobfuscated__pooled)
{
    const auto path = write_file("import.dat", mempool_data(test::tx1c));
    const auto response = rpc("importmempool", import_param(path));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE(response.at("result").as_object().empty());

    const auto pooled = rpc("getrawmempool", "[]");
    BC_REQUIRE_EQUAL(pooled.at("result").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(as_text(pooled.at("result").at(0)), encode_hash(test::tx1c.hash(false)));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__importmempool__obfuscated__pooled)
{
    const auto path = write_file("import.dat", obfuscated_mempool_data(test::tx1c));
    const auto response = rpc("importmempool", import_param(path));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto pooled = rpc("getrawmempool", "[]");
    BC_REQUIRE_EQUAL(pooled.at("result").as_array().size(), 1u);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__importmempool__invalid_tx__skipped)
{
    const auto path = write_file("import.dat", mempool_data(test::tx1c_child));
    const auto response = rpc("importmempool", import_param(path));
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto pooled = rpc("getrawmempool", "[]");
    BC_REQUIRE(pooled.at("result").as_array().empty());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__importmempool__missing_file__misc_error)
{
    BC_REQUIRE(has_code(rpc("importmempool", import_param(TEST_DIRECTORY + "/missing.dat")), -1));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__importmempool__truncated__misc_error)
{
    const auto path = write_file("import.dat", data_chunk{ 0x01, 0x00 });
    BC_REQUIRE(has_code(rpc("importmempool", import_param(path)), -1));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__importmempool__non_boolean_option__type_error)
{
    BC_REQUIRE(has_code(rpc("importmempool", R"(["x", {"use_current_time":1}])"), -3));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxspendingprevout__empty__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("gettxspendingprevout", "[[]]"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxspendingprevout__unknown_option__type_error)
{
    BC_REQUIRE(has_code(rpc("gettxspendingprevout", prevout_param(one_hash, 0, ", {\"bogus\":true}")), -3));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__gettxspendingprevout__missing_vout__type_error)
{
    BC_REQUIRE(has_code(rpc("gettxspendingprevout", "[[{\"txid\":\"" + encode_hash(one_hash) + "\"}]]"), -3));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getmempoolinfo__empty_pool__loaded)
{
    const auto response = rpc("getmempoolinfo", "[]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& result = response.at("result");
    BC_REQUIRE(result.at("loaded").as_bool());
    BC_REQUIRE_EQUAL(result.at("size").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("bytes").as_int64(), 0);
    BC_REQUIRE_EQUAL(result.at("unbroadcastcount").as_int64(), 0);
    BC_REQUIRE(!result.at("fullrbf").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawmempool__empty_pool__empty_array)
{
    const auto response = rpc("getrawmempool", "[]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array() && response.at("result").as_array().empty());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawmempool__verbose_empty_pool__empty_object)
{
    const auto response = rpc("getrawmempool", "[true]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object() && response.at("result").as_object().empty());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawmempool__mempool_sequence_empty_pool__empty_with_sequence)
{
    const auto response = rpc("getrawmempool", "[false,true]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto& result = response.at("result");
    REQUIRE_NO_THROW_TRUE(result.at("txids").is_array() && result.at("txids").as_array().empty());
    BC_REQUIRE_EQUAL(result.at("mempool_sequence").as_int64(), 0);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__batch__two_templates__two_ordered_responses)
{
    const auto response = rpc_body(R"([{"jsonrpc":"2.0","id":1,"method":"getblocktemplate","params":[{"rules":["segwit"]}]},{"jsonrpc":"2.0","id":2,"method":"getblocktemplate","params":[{"rules":["segwit"]}]}])");
    BC_REQUIRE(response.is_array());
    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 2u);
    BC_REQUIRE_EQUAL(batch.at(0).at("id").as_int64(), 1);
    BC_REQUIRE(batch.at(0).at("result").at("transactions").as_array().empty());
    BC_REQUIRE_EQUAL(batch.at(1).at("id").as_int64(), 2);
    BC_REQUIRE(batch.at(1).at("result").at("transactions").as_array().empty());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__batch__two_broadcasts__two_ordered_responses)
{
    const auto hex = encode_base16(test::tx1c.to_data(true));
    const auto response = rpc_body(R"([{"jsonrpc":"2.0","id":1,"method":"sendrawtransaction","params":[")" + hex + R"("]},{"jsonrpc":"2.0","id":2,"method":"sendrawtransaction","params":[")" + hex + R"("]}])");
    BC_REQUIRE(response.is_array());
    const auto& batch = response.as_array();
    BC_REQUIRE_EQUAL(batch.size(), 2u);
    BC_REQUIRE_EQUAL(batch.at(0).at("id").as_int64(), 1);
    BC_REQUIRE_EQUAL(as_text(batch.at(0).at("result")), encode_hash(test::tx1c.hash(false)));
    BC_REQUIRE_EQUAL(batch.at(1).at("id").as_int64(), 2);
    BC_REQUIRE_EQUAL(as_text(batch.at(1).at("result")), encode_hash(test::tx1c.hash(false)));
}

BC_AUTO_TEST_SUITE_END()

// long poll
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(bitcoind_longpoll_tests, bitcoind_longpoll_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getblocktemplate__stale_longpollid__immediate_template)
{
    const auto response = rpc("getblocktemplate", R"([{"rules":["segwit"],"longpollid":"00000000000000000000000000000000000000000000000000000000000000001"}])");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE(response.at("result").at("transactions").as_array().empty());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblocktemplate__malformed_longpollid__immediate_template)
{
    const auto response = rpc("getblocktemplate", R"([{"rules":["segwit"],"longpollid":"bogus"}])");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE(response.at("result").at("transactions").as_array().empty());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblocktemplate__current_longpollid__replaced_template)
{
    BC_REQUIRE(!ws_upgrade());
    const auto first = ws_rpc("getblocktemplate", R"([{"rules":["segwit"]}])");
    BC_REQUIRE_MESSAGE(first.is_object() && first.as_object().contains("result"), serialize(first));
    const auto longpollid = as_text(first.at("result").at("longpollid"));

    ws_notify(R"({"jsonrpc":"2.0","id":0,"method":"getblocktemplate","params":[{"rules":["segwit"],"longpollid":")" + longpollid + R"("}]})");
    BC_REQUIRE(!submit(test::tx1c));

    const auto response = ws_read();
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("transactions").as_array().size(), 1u);
    BC_REQUIRE_NE(as_text(result.at("longpollid")), longpollid);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblocktemplate__numeric_longpollid__replaced_template)
{
    BC_REQUIRE(!ws_upgrade());
    ws_notify(R"({"jsonrpc":"2.0","id":0,"method":"getblocktemplate","params":[{"rules":["segwit"],"longpollid":42}]})");
    BC_REQUIRE(!submit(test::tx1c));

    const auto response = ws_read();
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").at("transactions").as_array().size(), 1u);
}

BC_AUTO_TEST_SUITE_END()

// closed tx pool
// ----------------------------------------------------------------------------
// Tx chaser refuses submission and testing while pool closed.

BC_FIXTURE_TEST_SUITE(bitcoind_closed_tests, bitcoind_closed_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__sendrawtransaction__closed_pool__verify_rejected)
{
    const chain::input input{ chain::point{ one_hash, 0 }, {}, 0xffffffff };
    const chain::output output{ 1, chain::script{ chain::script::to_pay_key_hash_pattern({ 0x42 }) } };
    const chain::transaction missing{ 1, { input }, { output }, 0 };
    const auto hex = encode_base16(missing.to_data(true));
    const auto response = rpc("sendrawtransaction", "[\"" + hex + "\"]");
    BC_REQUIRE_MESSAGE(has_code(response, -26), response);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__testmempoolaccept__closed_pool__not_allowed)
{
    const auto tx0 = encode_base16(test::genesis.transactions_ptr()->front()->to_data(true));
    const auto response = rpc("testmempoolaccept", "[[\"" + tx0 + "\"]]");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE(!response.at("result").at(0).at("allowed").as_bool());
    BC_REQUIRE(response.at("result").at(0).as_object().contains("reject-reason"));
}

BC_AUTO_TEST_SUITE_END()

// bip54 active
// ----------------------------------------------------------------------------
// The bip54 coinbase rule active above genesis.

BC_FIXTURE_TEST_SUITE(bitcoind_bip54_active_tests, bitcoind_bip54_active_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getblocktemplate__consensuscleanup_undeclared__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("getblocktemplate", R"([{"rules":["segwit"]}])"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblocktemplate__consensuscleanup_declared__required_rule)
{
    const auto response = rpc("getblocktemplate", R"([{"rules":["segwit","consensuscleanup"]}])");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    const auto& rules = response.at("result").at("rules").as_array();
    BC_REQUIRE_EQUAL(rules.size(), 2u);
    BC_REQUIRE_EQUAL(as_text(rules.at(0)), "csv");
    BC_REQUIRE_EQUAL(as_text(rules.at(1)), "!consensuscleanup");
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getdeploymentinfo__bip54_coinbase__consensuscleanup)
{
    const auto response = rpc("getdeploymentinfo");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE(response.at("result").at("deployments").as_object().contains("consensuscleanup"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getdeploymentinfo__bip54_always_active__bip9_active)
{
    const auto response = rpc("getdeploymentinfo");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    const auto& cleanup = response.at("result").at("deployments").at("consensuscleanup");
    BC_REQUIRE_EQUAL(as_text(cleanup.at("type")), "bip9");
    BC_REQUIRE_EQUAL(as_text(cleanup.at("bip9").at("status")), "active");
    BC_REQUIRE_EQUAL(cleanup.at("bip9").at("start_time").as_int64(), -1);
}

BC_AUTO_TEST_SUITE_END()

// regtest
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(bitcoind_regtest_tests, bitcoind_regtest_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__submitblock__next_block__credited_as_block)
{
    const auto block = encode_base16(regtest_block().to_data(true));
    const auto response = rpc("submitblock", "[\"" + block + "\"]");
    const auto rigs = mining_rigs();
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_MESSAGE(response.at("result").is_null(), serialize(response));
    BC_REQUIRE_EQUAL(rigs.size(), 1u);
    BC_REQUIRE_EQUAL(rigs.front().service, "bitcoind");
    BC_REQUIRE_EQUAL(rigs.front().blocks, 1u);
}

BC_AUTO_TEST_CASE(bitcoind_rpc__submitblock__next_block_twice__duplicate_not_rejected)
{
    const auto block = encode_base16(regtest_block().to_data(true));
    const auto first = rpc("submitblock", "[\"" + block + "\"]");
    const auto second = rpc("submitblock", "[\"" + block + "\"]");
    const auto rigs = mining_rigs();
    const auto tally = pool_tally();
    BC_REQUIRE_MESSAGE(first.is_object() && first.as_object().contains("result"), serialize(first));
    BC_REQUIRE_MESSAGE(second.is_object() && second.as_object().contains("result"), serialize(second));
    BC_REQUIRE_EQUAL(as_text(second.at("result")), "duplicate");
    BC_REQUIRE_EQUAL(rigs.front().blocks, 1u);
    BC_REQUIRE_EQUAL(tally.rejected, 0u);
}

BC_AUTO_TEST_SUITE_END()

// archived header
// ----------------------------------------------------------------------------
// Block9 archived as a header only, off the candidate chain.

BC_FIXTURE_TEST_SUITE(bitcoind_archived_header_tests, bitcoind_archived_header_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__submitblock__archived_header_off_candidate__inconclusive_archived)
{
    const auto block = encode_base16(test::block9.to_data(true));
    const auto response = rpc("submitblock", "[\"" + block + "\"]");
    const auto link = query_.to_header(test::block9_hash);
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(as_text(response.at("result")), "inconclusive");
    BC_REQUIRE(query_.is_associated(link));
}

BC_AUTO_TEST_SUITE_END()

// bip54 never active
// ----------------------------------------------------------------------------
// The bip54 coinbase rule under a deployment that is never signaled.

BC_FIXTURE_TEST_SUITE(bitcoind_bip54_never_tests, bitcoind_bip54_never_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getdeploymentinfo__bip54_never_active__bip9_failed)
{
    const auto response = rpc("getdeploymentinfo");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    const auto& cleanup = response.at("result").at("deployments").at("consensuscleanup");
    BC_REQUIRE_EQUAL(as_text(cleanup.at("bip9").at("status")), "failed");
    BC_REQUIRE_EQUAL(cleanup.at("bip9").at("start_time").as_int64(), -2);
    BC_REQUIRE(!cleanup.at("bip9").as_object().contains("bit"));
    BC_REQUIRE(!cleanup.at("active").as_bool());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getdeploymentinfo__panic_unsignaled__bip9_failed)
{
    const auto response = rpc("getdeploymentinfo");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    const auto& panic = response.at("result").at("deployments").at("panic");
    BC_REQUIRE_EQUAL(as_text(panic.at("type")), "bip9");
    BC_REQUIRE_EQUAL(as_text(panic.at("bip9").at("status")), "failed");
    BC_REQUIRE(!panic.at("active").as_bool());
}

BC_AUTO_TEST_SUITE_END()

// signet
// ----------------------------------------------------------------------------
// Signet with a challenge of OP_TRUE.

BC_FIXTURE_TEST_SUITE(bitcoind_signet_tests, bitcoind_signet_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getblocktemplate__signet_undeclared__invalid_parameter)
{
    BC_REQUIRE(has_code(rpc("getblocktemplate", R"([{"rules":["segwit"]}])"), -8));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblocktemplate__signet_declared__required_rule_and_challenge)
{
    const auto response = rpc("getblocktemplate", R"([{"rules":["segwit","signet"]}])");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    const auto& result = response.at("result");
    const auto& rules = result.at("rules").as_array();
    BC_REQUIRE_EQUAL(rules.size(), 2u);
    BC_REQUIRE_EQUAL(as_text(rules.at(1)), "!signet");
    BC_REQUIRE_EQUAL(as_text(result.at("signet_challenge")), "51");
}

BC_AUTO_TEST_SUITE_END()

// taproot started
// ----------------------------------------------------------------------------
// Taproot signaling started, in periods of two blocks.

BC_FIXTURE_TEST_SUITE(bitcoind_taproot_started_tests, bitcoind_taproot_started_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getblocktemplate__taproot_started__signaled_and_available)
{
    const auto response = rpc("getblocktemplate", R"([{"rules":["segwit"]}])");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    const auto& result = response.at("result");
    BC_REQUIRE_EQUAL(result.at("version").as_int64(), 0x20000004);
    BC_REQUIRE_EQUAL(result.at("vbavailable").as_object().size(), 1u);
    BC_REQUIRE_EQUAL(result.at("vbavailable").at("taproot").as_int64(), 2);
}

BC_AUTO_TEST_SUITE_END()

// taproot active
// ----------------------------------------------------------------------------
// Taproot flagged in top header context.

BC_FIXTURE_TEST_SUITE(bitcoind_taproot_active_tests, bitcoind_taproot_active_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockchaininfo__bip9_softforks_taproot__active__present)
{
    const auto response = rpc("getblockchaininfo");
    const auto& result = response.at("result");
    BC_REQUIRE(result.at("bip9_softforks").as_object().contains("taproot"));
    BC_REQUIRE_EQUAL(as_text(result.at("bip9_softforks").at("taproot").at("status")), "active");
    BC_REQUIRE_EQUAL(result.at("bip9_softforks").at("taproot").at("since").as_int64(), 9);
}

BC_AUTO_TEST_SUITE_END()

// csv active
// ----------------------------------------------------------------------------
// Csv flagged in top header context and activated there.

BC_FIXTURE_TEST_SUITE(bitcoind_csv_active_tests, bitcoind_csv_active_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getdeploymentinfo__csv_activated__top_height)
{
    const auto response = rpc("getdeploymentinfo");
    const auto& csv = response.at("result").at("deployments").at("csv");
    BC_REQUIRE_EQUAL(as_text(csv.at("type")), "bip9");
    BC_REQUIRE(csv.at("active").as_bool());
    BC_REQUIRE_EQUAL(csv.at("height").as_int64(), 9);
    BC_REQUIRE(!response.at("result").at("deployments").at("segwit").as_object().contains("height"));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getdeploymentinfo__csv_activated_above_block__inactive)
{
    const auto response = rpc("getdeploymentinfo", hash_param(test::block5_hash));
    const auto& csv = response.at("result").at("deployments").at("csv");
    BC_REQUIRE(!csv.at("active").as_bool());
    BC_REQUIRE_EQUAL(csv.at("height").as_int64(), 9);
}

BC_AUTO_TEST_SUITE_END()

// csv unconfirmed
// ----------------------------------------------------------------------------
// Csv activated at height whose confirmed header is not flagged.

BC_FIXTURE_TEST_SUITE(bitcoind_csv_unconfirmed_tests, bitcoind_csv_unconfirmed_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getdeploymentinfo__csv_activation_unflagged__no_height)
{
    const auto response = rpc("getdeploymentinfo");
    const auto& csv = response.at("result").at("deployments").at("csv");
    BC_REQUIRE(!csv.at("active").as_bool());
    BC_REQUIRE(!csv.as_object().contains("height"));
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(bitcoind_credentialed_tcp_tests, bitcoind_credentialed_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockcount__downgraded_credentials_configured__unauthorized)
{
    const auto response = tcp_rpc("getblockcount");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("error"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("error").at("code").as_int64(), code{ network::error::unauthorized }.value());
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(bitcoind_pruned_tests, bitcoind_pruned_setup_fixture)

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__pruned_hex__misc_error)
{
    BC_REQUIRE(has_code(rpc("getblock", hash_param(test::pruned_block10.hash(), "0")), -1));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__pruned_verbose__misc_error)
{
    BC_REQUIRE(has_code(rpc("getblock", hash_param(test::pruned_block10.hash(), "2")), -1));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblockstats__pruned__misc_error)
{
    BC_REQUIRE(has_code(rpc("getblockstats", hash_param(test::pruned_block10.hash())), -1));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getdescriptoractivity__pruned__misc_error)
{
    const auto hash = encode_hash(test::pruned_block10.hash());
    const auto script = encode_base16(test::pruned_block10.transactions_ptr()->back()->outputs_ptr()->front()->script().to_data(false));
    BC_REQUIRE(has_code(rpc("getdescriptoractivity", "[[\"" + hash + "\"], [\"raw(" + script + ")\"]]"), -1));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__pruned_genesis_hex__hex)
{
    BC_REQUIRE(rpc("getblock", hash_param(test::block0_hash, "0")).at("result").is_string());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawtransaction__pruned_raw__invalid_address_or_key)
{
    const auto txid = test::pruned_block10.transactions_ptr()->back()->hash(false);
    BC_REQUIRE(has_code(rpc("getrawtransaction", hash_param(txid, "0")), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawtransaction__pruned_verbose__invalid_address_or_key)
{
    const auto txid = test::pruned_block10.transactions_ptr()->back()->hash(false);
    BC_REQUIRE(has_code(rpc("getrawtransaction", hash_param(txid, "1")), -5));
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getblock__pruned_coinbase_only_hex__hex)
{
    BC_REQUIRE(rpc("getblock", hash_param(test::block1_hash, "0")).at("result").is_string());
}

BC_AUTO_TEST_CASE(bitcoind_rpc__getrawtransaction__pruned_coinbase_raw__hex)
{
    const auto txid = test::pruned_block10.transactions_ptr()->front()->hash(false);
    BC_REQUIRE(rpc("getrawtransaction", hash_param(txid, "0")).at("result").is_string());
}

BC_AUTO_TEST_SUITE_END()
