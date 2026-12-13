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
#include "../test.hpp"

using namespace interface;

// setup
// -----------------------------------------------------------------------------

// Keyed by name, so assertions independent of interface order. Misspelled name
// matches neither, failing both served and unserved.
template <typename Methods>
constexpr bool declared(const std::string_view& name,
    bool implemented) NOEXCEPT
{
    auto result = false;
    std::apply([&](const auto&... items) NOEXCEPT
    {
        ((result = result || (items.name == name &&
            items.implemented() == implemented)), ...);
    }, Methods::methods);

    return result;
}

// The bitcoind interface is the union of the subgroup interfaces.
constexpr bool bitcoind_declared(const std::string_view& name,
    bool implemented) NOEXCEPT
{
    return
        declared<bitcoind_blockchain_methods>(name, implemented) ||
        declared<bitcoind_control_methods>(name, implemented) ||
        declared<bitcoind_mining_methods>(name, implemented) ||
        declared<bitcoind_network_methods>(name, implemented) ||
        declared<bitcoind_notifications_methods>(name, implemented) ||
        declared<bitcoind_test_methods>(name, implemented) ||
        declared<bitcoind_transaction_methods>(name, implemented) ||
        declared<bitcoind_utility_methods>(name, implemented) ||
        declared<bitcoind_wallet_methods>(name, implemented);
}

constexpr bool bitcoind_served(const std::string_view& name) NOEXCEPT
{
    return bitcoind_declared(name, true);
}

constexpr bool bitcoind_unserved(const std::string_view& name) NOEXCEPT
{
    return bitcoind_declared(name, false);
}

// implemented
// -----------------------------------------------------------------------------

// These are dispatchable but answer not_implemented (see protocol).
static_assert(bitcoind_served("getchaintxstats"));
static_assert(bitcoind_served("gettxoutsetinfo"));
static_assert(bitcoind_unserved("pruneblockchain"));
static_assert(bitcoind_served("scantxoutset"));

// no-op that returns true (store is reliable, see protocol).
static_assert(bitcoind_served("verifychain"));

// Implemented from the wip backlog.
static_assert(bitcoind_served("getblockstats"));
static_assert(bitcoind_served("getchainstates"));
static_assert(bitcoind_served("getzmqnotifications"));
static_assert(bitcoind_served("getmininginfo"));
static_assert(bitcoind_served("createmultisig"));
static_assert(bitcoind_served("getdeploymentinfo"));
static_assert(bitcoind_served("getchaintips"));
static_assert(bitcoind_served("getdifficulty"));
static_assert(bitcoind_served("getmempoolancestors"));
static_assert(bitcoind_served("getmempooldescendants"));
static_assert(bitcoind_served("getmempoolentry"));
static_assert(bitcoind_served("getmempoolinfo"));
static_assert(bitcoind_served("getrawmempool"));
static_assert(bitcoind_served("gettxspendingprevout"));
static_assert(bitcoind_served("importmempool"));
static_assert(bitcoind_served("savemempool"));
static_assert(bitcoind_served("verifymessage"));
static_assert(bitcoind_served("getindexinfo"));

// Moved from the btcd interface (btcd serves them by session attachment).
static_assert(bitcoind_served("help"));
static_assert(bitcoind_served("getnetworkhashps"));
static_assert(bitcoind_served("createrawtransaction"));
static_assert(bitcoind_served("decoderawtransaction"));
static_assert(bitcoind_served("decodescript"));
static_assert(bitcoind_served("testmempoolaccept"));
static_assert(bitcoind_served("submitpackage"));
static_assert(bitcoind_served("validateaddress"));

// A name absent from the interface satisfies neither.
static_assert(!bitcoind_served("getcurrentnet") && !bitcoind_unserved("getcurrentnet"));

// A name is declared by exactly one subgroup interface.
static_assert(declared<bitcoind_blockchain_methods>("getblockcount", true));
static_assert(!declared<bitcoind_utility_methods>("getblockcount", true));
static_assert(declared<bitcoind_utility_methods>("getindexinfo", true));
static_assert(!declared<bitcoind_blockchain_methods>("getindexinfo", true));

// names
// -----------------------------------------------------------------------------

// Published lists are served subsets, in interface order. Subgroups with only
// unimplemented methods publish no names.
static_assert(bitcoind_blockchain_methods::names ==
    "getbestblockhash getblock getblockchaininfo getblockcount "
    "getblockfilter getblockhash getblockheader getblockstats "
    "getchaintxstats gettxout gettxoutsetinfo savemempool scantxoutset "
    "verifychain gettxoutproof verifytxoutproof getchainstates "
    "getchaintips getdeploymentinfo getdescriptoractivity getdifficulty "
    "preciousblock scanblocks waitforblock waitforblockheight "
    "waitfornewblock getmempoolancestors getmempooldescendants "
    "getmempoolentry getmempoolinfo getrawmempool gettxspendingprevout "
    "importmempool");
static_assert(bitcoind_control_methods::names ==
    "help getmemoryinfo getopenrpcinfo getrpcinfo logging uptime "
    "rpc.discover");
static_assert(bitcoind_mining_methods::names ==
    "getnetworkhashps getmininginfo submitblock submitheader "
    "getblocktemplate");
static_assert(bitcoind_network_methods::names ==
    "getnetworkinfo addnode disconnectnode exportasmap getaddednodeinfo "
    "getaddrmaninfo getconnectioncount getnettotals getnodeaddresses "
    "getpeerinfo ping setnetworkactive");
static_assert(bitcoind_handshake_methods::names == "negotiateversion");
static_assert(bitcoind_notifications_methods::names == "getzmqnotifications");
static_assert(bitcoind_test_methods::names == "");
static_assert(bitcoind_transaction_methods::names ==
    "createrawtransaction decoderawtransaction getrawtransaction "
    "sendrawtransaction testmempoolaccept analyzepsbt combinepsbt "
    "converttopsbt createpsbt decodepsbt finalizepsbt joinpsbts "
    "utxoupdatepsbt submitpackage combinerawtransaction");
static_assert(bitcoind_utility_methods::names ==
    "decodescript validateaddress createmultisig deriveaddresses "
    "getdescriptorinfo verifymessage getindexinfo estimatesmartfee");
static_assert(bitcoind_wallet_methods::names ==
    "createwallet getaddressesbylabel getaddressinfo getbalance getbalances "
    "getnewaddress getrawchangeaddress getreceivedbyaddress "
    "getreceivedbylabel gettransaction getwalletinfo importdescriptors "
    "listdescriptors listlabels listreceivedbyaddress listreceivedbylabel "
    "listsinceblock listtransactions listunspent listwalletdir listwallets "
    "loadwallet rescanblockchain setlabel unloadwallet");
