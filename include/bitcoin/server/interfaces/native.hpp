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
#ifndef LIBBITCOIN_SERVER_INTERFACES_NATIVE_HPP
#define LIBBITCOIN_SERVER_INTERFACES_NATIVE_HPP

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/types.hpp>
#include <bitcoin/server/utilities/native_watcher.hpp>

namespace libbitcoin {
namespace server {
namespace interface {

struct native_methods
{
    static constexpr std::tuple methods
    {
        method<"configuration", uint8_t, uint8_t>{ "version", "media" },

        method<"top", uint8_t, uint8_t>{ "version", "media" },
        method<"top_subscribe", uint8_t, uint8_t, optional<false>>{ "version", "media", "stop" },
        method<"top_chain", uint8_t, uint8_t, optional<false>>{ "version", "media", "candidate" },
        method<"top_height", uint8_t, uint8_t, optional<false>>{ "version", "media", "candidate" },

        method<"block", uint8_t, uint8_t, nullable<system::hash_cptr>, nullable<uint32_t>, optional<true>, optional<false>>{ "version", "media", "hash", "height", "witness", "candidate" },
        method<"block_header", uint8_t, uint8_t, nullable<system::hash_cptr>, nullable<uint32_t>, optional<false>>{ "version", "media", "hash", "height", "candidate" },
        method<"block_header_context", uint8_t, uint8_t, nullable<system::hash_cptr>, nullable<uint32_t>, optional<false>>{ "version", "media", "hash", "height", "candidate" },
        method<"block_details", uint8_t, uint8_t, nullable<system::hash_cptr>, nullable<uint32_t>, optional<false>>{ "version", "media", "hash", "height", "candidate" },
        method<"block_txs", uint8_t, uint8_t, nullable<system::hash_cptr>, nullable<uint32_t>, optional<false>>{ "version", "media", "hash", "height", "candidate" },
        method<"block_txs_details", uint8_t, uint8_t, nullable<system::hash_cptr>, nullable<uint32_t>, optional<false>>{ "version", "media", "hash", "height", "candidate" },
        method<"block_filter", uint8_t, uint8_t, uint8_t, nullable<system::hash_cptr>, nullable<uint32_t>, optional<false>>{ "version", "media", "type", "hash", "height", "candidate" },
        method<"block_filter_hash", uint8_t, uint8_t, uint8_t, nullable<system::hash_cptr>, nullable<uint32_t>, optional<false>>{ "version", "media", "type", "hash", "height", "candidate" },
        method<"block_filter_header", uint8_t, uint8_t, uint8_t, nullable<system::hash_cptr>, nullable<uint32_t>, optional<false>>{ "version", "media", "type", "hash", "height", "candidate" },
        method<"block_tx", uint8_t, uint8_t, uint32_t, nullable<system::hash_cptr>, nullable<uint32_t>, optional<true>, optional<false>>{ "version", "media", "position", "hash", "height", "witness", "candidate" },
        method<"block_tx_input_script", uint8_t, uint8_t, uint32_t, uint32_t, nullable<system::hash_cptr>, nullable<uint32_t>, optional<false>>{ "version", "media", "position", "index", "hash", "height", "candidate" },
        method<"block_tx_output_script", uint8_t, uint8_t, uint32_t, uint32_t, nullable<system::hash_cptr>, nullable<uint32_t>, optional<false>>{ "version", "media", "position", "index", "hash", "height", "candidate" },
        method<"block_subscribe", uint8_t, uint8_t, optional<false>>{ "version", "media", "stop" },

        method<"tx", uint8_t, uint8_t, system::hash_cptr, optional<true>>{ "version", "media", "hash", "witness" },
        method<"tx_header", uint8_t, uint8_t, system::hash_cptr>{ "version", "media", "hash" },
        method<"tx_details", uint8_t, uint8_t, system::hash_cptr>{ "version", "media", "hash" },
        method<"tx_subscribe", uint8_t, uint8_t, optional<false>>{ "version", "media", "stop" },
        method<"tx_broadcast", uint8_t, uint8_t, system::chain::transaction::cptr>{ "version", "media", "transaction" },
        method<"tx_test", uint8_t, uint8_t, system::chain::transaction::cptr>{ "version", "media", "transaction" },

        method<"inputs", uint8_t, uint8_t, system::hash_cptr, optional<true>>{ "version", "media", "hash", "witness" },
        method<"input", uint8_t, uint8_t, system::hash_cptr, uint32_t, optional<true>>{ "version", "media", "hash", "index", "witness" },
        method<"input_script", uint8_t, uint8_t, system::hash_cptr, uint32_t>{ "version", "media", "hash", "index" },
        method<"input_witness", uint8_t, uint8_t, system::hash_cptr, uint32_t>{ "version", "media", "hash", "index" },
 
        method<"outputs", uint8_t, uint8_t, system::hash_cptr>{ "version", "media", "hash" },
        method<"output", uint8_t, uint8_t, system::hash_cptr, uint32_t>{ "version", "media", "hash", "index" },
        method<"output_script", uint8_t, uint8_t, system::hash_cptr, uint32_t>{ "version", "media", "hash", "index" },
        method<"output_spender", uint8_t, uint8_t, system::hash_cptr, uint32_t>{ "version", "media", "hash", "index" },
        method<"output_spenders", uint8_t, uint8_t, system::hash_cptr, uint32_t>{ "version", "media", "hash", "index" },
        method<"output_subscribe", uint8_t, uint8_t, system::hash_cptr, uint32_t, optional<false>>{ "version", "media", "hash", "index", "stop" },

        method<"address", uint8_t, uint8_t, system::hash_cptr, optional<true>>{ "version", "media", "hash", "turbo" },
        method<"address_confirmed", uint8_t, uint8_t, system::hash_cptr, optional<true>>{ "version", "media", "hash", "turbo" },
        method<"address_unconfirmed", uint8_t, uint8_t, system::hash_cptr, optional<true>>{ "version", "media", "hash", "turbo" },
        method<"address_balance", uint8_t, uint8_t, system::hash_cptr, optional<true>>{ "version", "media", "hash", "turbo" },
        method<"address_subscribe", uint8_t, uint8_t, system::hash_cptr, optional<true>, optional<false>>{ "version", "media", "hash", "turbo", "stop" },

        method<"account", uint8_t, uint8_t, string_t, optional<watch_gap>, optional<true>>{ "version", "media", "descriptor", "gap", "turbo" },
        method<"account_confirmed", uint8_t, uint8_t, string_t, optional<watch_gap>, optional<true>>{ "version", "media", "descriptor", "gap", "turbo" },
        method<"account_unconfirmed", uint8_t, uint8_t, string_t, optional<watch_gap>, optional<true>>{ "version", "media", "descriptor", "gap", "turbo" },
        method<"account_balance", uint8_t, uint8_t, string_t, optional<watch_gap>, optional<true>>{ "version", "media", "descriptor", "gap", "turbo" },
        method<"account_subscribe", uint8_t, uint8_t, string_t, optional<watch_gap>, optional<true>, optional<false>>{ "version", "media", "descriptor", "gap", "turbo", "stop" },

        method<"template", uint8_t, uint8_t, uint32_t>{ "version", "media", "height" },
        method<"template_txs", uint8_t, uint8_t, uint32_t>{ "version", "media", "height" },
        method<"template_txs_details", uint8_t, uint8_t, uint32_t>{ "version", "media", "height" },
        method<"template_subscribe", uint8_t, uint8_t, optional<false>>{ "version", "media", "stop" },
        method<"fees", uint8_t, uint8_t>{ "version", "media" },
        method<"fees_recommended", uint8_t, uint8_t>{ "version", "media" },
        method<"retarget", uint8_t, uint8_t>{ "version", "media" },

        method<"headers", uint8_t, uint8_t>{ "version", "media" },
        method<"headers_confirmed", uint8_t, uint8_t>{ "version", "media" },
        method<"headers_candidate", uint8_t, uint8_t>{ "version", "media" },
        method<"headers_top", uint8_t, uint8_t>{ "version", "media" },

        method<"txs", uint8_t, uint8_t>{ "version", "media" },
        method<"txs_details", uint8_t, uint8_t>{ "version", "media" },
        method<"txs_confirmed", uint8_t, uint8_t>{ "version", "media" },
        method<"txs_confirmed_details", uint8_t, uint8_t>{ "version", "media" },
        method<"txs_unconfirmed", uint8_t, uint8_t>{ "version", "media" },
        method<"txs_unconfirmed_details", uint8_t, uint8_t>{ "version", "media" },

        method<"faucet", uint8_t, uint8_t, string_t>{ "version", "media", "payee" },
        method<"faucet_balance", uint8_t, uint8_t>{ "version", "media" }
    };

    template <typename... Args>
    using subscriber = network::subscriber<Args...>;

    template <size_t Index>
    using at = method_at<methods, Index>;

    // Derive this from above in c++26 using reflection.

    using configuration = at<0>;

    using top = at<1>;
    using top_subscribe = at<2>;
    using top_chain = at<3>;
    using top_height = at<4>;

    using block = at<5>;
    using block_header = at<6>;
    using block_header_context = at<7>;
    using block_details = at<8>;
    using block_txs = at<9>;
    using block_txs_details = at<10>;
    using block_filter = at<11>;
    using block_filter_hash = at<12>;
    using block_filter_header = at<13>;
    using block_tx = at<14>;
    using block_tx_input_script = at<15>;
    using block_tx_output_script = at<16>;
    using block_subscribe = at<17>;

    using tx = at<18>;
    using tx_header = at<19>;
    using tx_details = at<20>;
    using tx_subscribe = at<21>;
    using tx_broadcast = at<22>;
    using tx_test = at<23>;

    using inputs = at<24>;
    using input = at<25>;
    using input_script = at<26>;
    using input_witness = at<27>;

    using outputs = at<28>;
    using output = at<29>;
    using output_script = at<30>;
    using output_spender = at<31>;
    using output_spenders = at<32>;
    using output_subscribe = at<33>;

    using address = at<34>;
    using address_confirmed = at<35>;
    using address_unconfirmed = at<36>;
    using address_balance = at<37>;
    using address_subscribe = at<38>;

    using account = at<39>;
    using account_confirmed = at<40>;
    using account_unconfirmed = at<41>;
    using account_balance = at<42>;
    using account_subscribe = at<43>;

    using template_ = at<44>;
    using template_txs = at<45>;
    using template_txs_details = at<46>;
    using template_subscribe = at<47>;
    using fees = at<48>;
    using fees_recommended = at<49>;
    using retarget = at<50>;

    using headers = at<51>;
    using headers_confirmed = at<52>;
    using headers_candidate = at<53>;
    using headers_top = at<54>;

    using txs = at<55>;
    using txs_details = at<56>;
    using txs_confirmed = at<57>;
    using txs_confirmed_details = at<58>;
    using txs_unconfirmed = at<59>;
    using txs_unconfirmed_details = at<60>;

    using faucet = at<61>;
    using faucet_balance = at<62>;
};

/// ?format=data|text|json (via query string).
/// ---------------------------------------------------------------------------

/// /v1/configuration {1}

/// /v1/top {1}
/// /v1/top/confirmed {1}
/// /v1/top/candidate {1}
/// /v1/top/confirmed/height {1}
/// /v1/top/candidate/height {1}

/// /v1/block/hash/[bkhash] {1}
/// /v1/block/confirmed/[height] {1}
/// /v1/block/candidate/[height] {1}

/// /v1/block/hash/[bkhash]/header {1}
/// /v1/block/confirmed/[height]/header {1}
/// /v1/block/candidate/[height]/header {1}

/// /v1/block/hash/[bkhash]/header/context {1}
/// /v1/block/confirmed/[height]/header/context {1}
/// /v1/block/candidate/[height]/header/context {1}

/// /v1/block/hash/[bkhash]/details {1}
/// /v1/block/confirmed/[height]/details {1}
/// /v1/block/candidate/[height]/details {1}

/// /v1/block/hash/[bkhash]/filter/[type] {1}
/// /v1/block/confirmed/[height]/filter/[type] {1}
/// /v1/block/candidate/[height]/filter/[type] {1}

/// /v1/block/hash/[bkhash]/filter/[type]/hash {1}
/// /v1/block/confirmed/[height]/filter/[type]/hash {1}
/// /v1/block/candidate/[height]/filter/[type]/hash {1}

/// /v1/block/hash/[bkhash]/filter/[type]/header {1}
/// /v1/block/confirmed/[height]/filter/[type]/header {1}
/// /v1/block/candidate/[height]/filter/[type]/header {1}

/// /v1/block/hash/[bkhash]/txs {all txs in the block}
/// /v1/block/confirmed/[height]/txs {all txs in the block}
/// /v1/block/candidate/[height]/txs {all txs in the block}

/// /v1/block/hash/[bkhash]/txs/details {1}
/// /v1/block/confirmed/[height]/txs/details {1}
/// /v1/block/candidate/[height]/txs/details {1}

/// /v1/block/hash/[bkhash]/tx/[position] {1}
/// /v1/block/confirmed/[height]/tx/[position] {1}
/// /v1/block/candidate/[height]/tx/[position] {1}

/// /v1/block/hash/[bkhash]/tx/[position]/input/[index]/script {1}
/// /v1/block/confirmed/[height]/tx/[position]/input/[index]/script {1}
/// /v1/block/candidate/[height]/tx/[position]/input/[index]/script {1}

/// /v1/block/hash/[bkhash]/tx/[position]/output/[index]/script {1}
/// /v1/block/confirmed/[height]/tx/[position]/output/[index]/script {1}
/// /v1/block/candidate/[height]/tx/[position]/output/[index]/script {1}

/// ---------------------------------------------------------------------------

/// /v1/tx/[txhash] {1}
/// /v1/tx/[txhash]/header {1 - if confirmed}
/// /v1/tx/[txhash]/details {1}

/// ---------------------------------------------------------------------------

/// /v1/input/[txhash] {all inputs in the tx}
/// /v1/input/[txhash]/[index] {1}
/// /v1/input/[txhash]/[index]/script {1}
/// /v1/input/[txhash]/[index]/witness {1}

/// ---------------------------------------------------------------------------

/// /v1/output/[txhash] {all outputs in the tx}
/// /v1/output/[txhash]/[index] {1}
/// /v1/output/[txhash]/[index]/script {1}
/// /v1/output/[txhash]/[index]/spender {1 - if confirmed}
/// /v1/output/[txhash]/[index]/spenders {all}

/// ---------------------------------------------------------------------------

/// /v1/address/[output-script-hash] {all}
/// /v1/address/[output-script-hash]/unconfirmed {all unconfirmed}
/// /v1/address/[output-script-hash]/confirmed {all confirmed}
/// /v1/address/[output-script-hash]/balance {all confirmed}
/// /v1/address/[output-script-hash]/subscribe {hash of touched tx}

/// ---------------------------------------------------------------------------

/// /v1/account/[descriptor] {all}
/// /v1/account/[descriptor]/confirmed {all confirmed}
/// /v1/account/[descriptor]/unconfirmed {all unconfirmed}
/// /v1/account/[descriptor]/balance {confirmed}
/// /v1/account/[descriptor]/subscribe {hash of touched tx}

/// ---------------------------------------------------------------------------

/// /v1/template/[height] {1}
/// /v1/template/[height]/txs {all txs in the template}
/// /v1/template/[height]/txs/details {1}
/// /v1/template/subscribe {height of each replaced template}

/// /v1/fees {1}
/// /v1/fees/recommended {1}
/// /v1/retarget {1}

/// /v1/headers {all headers, not implemented}
/// /v1/headers/confirmed {not implemented}
/// /v1/headers/candidate {not implemented}
/// /v1/headers/confirmed/top {1}
/// /v1/headers/candidate/top {1}
/// /v1/headers/top {strong tops and tops of weak branches}

/// /v1/txs[/details] {all txs, not implemented}
/// /v1/txs/confirmed[/details] {not implemented}
/// /v1/txs/unconfirmed[/details] {confirmable pooled txs}

/// /v1/faucet {spendable and immature balance of the faucet}
/// /v1/faucet/[address] {post, hash of the tx paying the address}

} // namespace interface
} // namespace server
} // namespace libbitcoin

#endif
