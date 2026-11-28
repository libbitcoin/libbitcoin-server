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
#ifndef LIBBITCOIN_SERVER_INTERFACES_BTCD_HPP
#define LIBBITCOIN_SERVER_INTERFACES_BTCD_HPP

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/types.hpp>

namespace libbitcoin {
namespace server {
namespace interface {

struct btcd_methods
{
    /// BTCD protocol (json-rpc v2.0 over http/ws). Named arguments required by
    /// v2.0, but btcd does not support them (supported here).
    static constexpr std::tuple methods
    {
        /// Administrative.
        method<"authenticate", string_t, string_t>{ "username", "passphrase" },
        method<"node", string_t, string_t, nullopt<""_t>>{ "subcmd", "target", "connectsubcmd" },
        method<"session">{},

        /// Getters.
        method<"estimatefee", number_t>{ "numblocks" },
        method<"getbestblock">{},

        /// Overrides bitcoind method, adding bip9_softforks (real btcd reports
        /// it, and lnd requires taproot key to accept a backend).
        method<"getblockchaininfo">{},

        method<"getcfilter", string_t, number_t>{ "hash", "filtertype" },
        method<"getcfilterheader", string_t, number_t>{ "hash", "filtertype" },
        method<"getcurrentnet">{},
        method<"getdifficulty">{},
        method<"getheaders", array_t, string_t>{ "blocklocators", "hashstop" },
        method<"getinfo">{},
        method<"getnettotals">{},
        method<"searchrawtransactions", string_t, nullopt<1.0>, nullopt<0.0>, nullopt<100.0>, nullopt<0.0>, nullopt<false>, nullopt<empty::array>>{ "address", "verbose", "skip", "count", "vinextra", "reverse", "filteraddrs" },
        method<"version">{},

        /// Subscription.
        method<"notifyblocks">{},
        method<"stopnotifyblocks">{},
        method<"notifynewtransactions", nullopt<false>>{ "verbose" },
        method<"stopnotifynewtransactions">{},

        /// Filters.
        method<"loadtxfilter", boolean_t, nullable<value_t>, nullable<value_t>>{ "reload", "addresses", "outpoints" },
        method<"rescanblocks", nullable<value_t>>{ "blockhashes" },

        /// Deprecated (confirmed matching only, no mempool in v4).
        method<"notifyreceived", nullable<value_t>>{ "addresses" },
        method<"stopnotifyreceived", nullable<value_t>>{ "addresses" },
        method<"notifyspent", nullable<value_t>>{ "outpoints" },
        method<"stopnotifyspent", nullable<value_t>>{ "outpoints" },
        method<"rescan", string_t, nullable<value_t>, nullable<value_t>, nullopt<""_t>>{ "beginblock", "addresses", "outpoints", "endblock" },

        /// Generation (no cpu miner).
        method<"generate", number_t>{ "numblocks" },
        method<"getgenerate">{},
        method<"gethashespersec">{},
        method<"setgenerate", boolean_t, nullopt<-1.0>>{ "generate", "genproclimit" }
    };

    /// Method names as reported by help.
    static constexpr auto name_data = method_names<methods>();
    static constexpr std::string_view names
    {
        name_data.data(), name_data.size()
    };

    template <typename... Args>
    using subscriber = network::subscriber<Args...>;

    template <size_t Index>
    using at = method_at<methods, Index>;

    // Derive this from above in c++26 using reflection.
    using authenticate = at<0>;
    using node = at<1>;
    using session = at<2>;

    using estimate_fee = at<3>;
    using get_best_block = at<4>;
    using get_block_chain_info = at<5>;
    using get_cfilter = at<6>;
    using get_cfilter_header = at<7>;
    using get_current_net = at<8>;
    using get_difficulty = at<9>;
    using get_headers = at<10>;
    using get_info = at<11>;
    using get_net_totals = at<12>;
    using search_raw_transactions = at<13>;
    using version = at<14>;

    using notify_blocks = at<15>;
    using stop_notify_blocks = at<16>;
    using notify_new_transactions = at<17>;
    using stop_notify_new_transactions = at<18>;

    using load_tx_filter = at<19>;
    using rescan_blocks = at<20>;

    using notify_received = at<21>;
    using stop_notify_received = at<22>;
    using notify_spent = at<23>;
    using stop_notify_spent = at<24>;
    using rescan = at<25>;
    using generate = at<26>;
    using get_generate = at<27>;
    using get_hashes_per_sec = at<28>;
    using set_generate = at<29>;
};

} // namespace interface
} // namespace server
} // namespace libbitcoin

#endif
