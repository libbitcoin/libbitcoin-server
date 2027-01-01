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
#include <bitcoin/server/protocols/protocol_native.hpp>

#include <atomic>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

using namespace std::placeholders;

#define CLASS protocol_native

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

void protocol_native::handle_get_configuration(const code& ec,
    interface::configuration, uint8_t, uint8_t media) NOEXCEPT
{
    if (stopped(ec))
        return;

    if (media != json)
    {
        send_not_acceptable();
        return;
    }

    using namespace system;
    using selection = config::selection;
    const auto chain = selection::to_word(system_settings().genesis_network);
    const auto& query = archive();
    const auto& node = node_settings();
    const auto& peer = network_settings();
    const auto& fork = system_settings().forks;
    const auto& prefix = system_settings().prefix;
    const auto& wallet = server_settings().wallet;
    const auto silent = query.silent_enabled() ?
        json::value(query.silent_start_height()) : json::value(nullptr);

    const auto nullable = [](const std::string& value) NOEXCEPT
    {
        return value.empty() ? json::value(nullptr) : json::value(value);
    };

    json::object server{};
    const auto advertise = [&](const std::string& name, const auto& service,
        json::object&& model) NOEXCEPT
    {
        if (!service.enabled() || service.advertise.empty())
            return;

        json::array urls{};
        for (const auto& url: service.advertise)
            urls.emplace_back(url.to_uri());

        model.emplace("advertise", std::move(urls));
        server.emplace(name, std::move(model));
    };

    const auto mining = [&](const auto& service) NOEXCEPT
    {
        return json::object
        {
            { "payout_address", nullable(service.payout_address.encoded()) },
            { "coinbase_tag", nullable(service.coinbase_tag) }
        };
    };

    const auto& services = server_settings();
    if (administrative())
        advertise("native", services.native, {});

    advertise("admin", services.admin, {});
    advertise("bitcoind", services.bitcoind, {});
    advertise("btcd", services.btcd, {});
    advertise("electrum", services.electrum, {});
    advertise("sparrow", services.sparrow, {});
    advertise("esplora", services.esplora, {});
    advertise("stratum_v1", services.stratum_v1, mining(services.stratum_v1));
    advertise("stratum_v2", services.stratum_v2, mining(services.stratum_v2));
    auto local = mining(services.stratum_sl);
    local.emplace("graffiti_budget",
        uint64_t{ services.stratum_sl.graffiti_budget });
    local.emplace("miner_outputs",
        uint64_t{ services.stratum_sl.miner_outputs });
    advertise("stratum_sl", services.stratum_sl, std::move(local));

    json::object model
    {
        { "store", json::object
            {
                { "address", query.address_enabled() },
                { "filter", query.filter_enabled() },
                { "silent", silent },
                { "turbo", database_settings().turbo },
                { "pruned", get_pruned_height() }
            }
        },
        { "node", json::object
            {
                { "network", std::string{ chain } },
                { "limited", node.limited_blocks },
                { "delay", node.delay_inbound },
                { "window", node.currency_window_minutes },
                { "blocks", node.provide_blocks },
                { "witness", node.provide_witness },
                { "filters", node.provide_filters },
                { "privacy", node.provide_privacy }
            }
        },
        { "prefix", json::object
            {
                { "p2kh", prefix.p2kh },
                { "p2sh", prefix.p2sh },
                { "wif", prefix.wif },
                { "witness", prefix.p2w },
                { "silent", prefix.sp },
                { "silent_scan", prefix.sp_scan },
                { "silent_spend", prefix.sp_spend },
                { "hd_private", prefix.hd.prv },
                { "hd_public", prefix.hd.pub }
            }
        },
        { "wallet", json::object
            {
                { "donate_address", nullable(wallet.donate_address.encoded()) },
                { "donate_name", nullable(wallet.donate_name) },
                { "donate_message", nullable(wallet.donate_message) },
                { "faucet_address", nullable(wallet.faucet_address.encoded()) },
                { "faucet_amount", wallet.faucet_amount },
                { "faucet_fee_rate", wallet.faucet_fee_rate },
                { "faucet_cooldown_minutes", wallet.faucet_cooldown_minutes },
                { "faucet_daily_limit", wallet.faucet_daily_limit }
            }
        },
        { "network", json::object
            {
                { "relay", peer.enable_relay },
                { "alert", peer.enable_alert },
                { "reject", peer.enable_reject },
                { "compact", peer.enable_compact },
                { "address", peer.enable_address },
                { "witness_tx", peer.enable_witness_tx },
                { "memory_pool", peer.enable_memory_pool },
                { "not_found", peer.enable_not_found },
                { "protocol_maximum", peer.protocol_maximum },
                { "protocol_minimum", peer.protocol_minimum }
            }
        },
        { "forks", json::object
            {
                { "bip16", fork.bip16 },
                { "bip90", fork.bip90 },
                { "bip30", fork.bip30 },
                { "bip42", fork.bip42 },
                { "bip34", fork.bip34 },
                { "bip65", fork.bip65 },
                { "bip66", fork.bip66 },
                { "bip68", fork.bip68 },
                { "bip112", fork.bip112 },
                { "bip113", fork.bip113 },
                { "bip141", fork.bip141 },
                { "bip143", fork.bip143 },
                { "bip147", fork.bip147 },
                { "bip341", fork.bip341 },
                { "bip342", fork.bip342 },
                { "bip54_timewarp", fork.bip54_timewarp },
                { "bip54_timespan", fork.bip54_timespan },
                { "bip54_sigops", fork.bip54_sigops },
                { "bip54_txsize", fork.bip54_txsize },
                { "bip54_coinbase", fork.bip54_coinbase },
                { "bip360", fork.bip360 },
                { "bip_csmux", fork.bip_csmux },
                { "bip_panic", fork.bip_panic },
                { "bip_p521", fork.bip_p521 },
                { "retarget", fork.retarget },
                { "difficult", fork.difficult },
                { "time_warp_patch", fork.time_warp_patch },
                { "block_storm_patch", fork.block_storm_patch },
                { "signet", fork.signet },
                { "ltc_time_warp_patch", fork.ltc_time_warp_patch },
                { "ltc_retarget_overflow_patch", fork.ltc_retarget_overflow_patch },
                { "ltc_scrypt_proof_of_work", fork.ltc_scrypt_proof_of_work }
            }
        },
        { "server", std::move(server) }
    };

    if (administrative())
    {
        json::object accounts{};
        if (wallet.donate_account)
            accounts.emplace("donate", wallet.donate_account.encoded());

        if (wallet.faucet_address)
            accounts.emplace("faucet",
                "addr(" + wallet.faucet_address.encoded() + ")");

        const auto payout = [&](std::string_view name,
            const auto& service) NOEXCEPT
        {
            if (service.enabled() && service.payout_address)
                accounts.emplace(name,
                    "addr(" + service.payout_address.encoded() + ")");
        };

        payout("stratum_v1", services.stratum_v1);
        payout("stratum_v2", services.stratum_v2);
        payout("stratum_sl", services.stratum_sl);
        for (size_t index{}; index < wallet.accounts.size(); ++index)
            accounts.emplace("account" + std::to_string(add1(index)),
                wallet.accounts.at(index).encoded());

        uint64_t capacity{};
        const auto disk = database::file::capacity(capacity,
            database_settings().path) ? json::value(capacity) :
            json::value(nullptr);

        model.emplace("admin", json::object
        {
            { "accounts", std::move(accounts) },
            { "cores", database::cores() },
            { "memory", database::physical_memory() },
            { "disk", disk }
        });
    }

    send_json(std::move(model));
}

bool protocol_native::administrative() const NOEXCEPT
{
    return false;
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
