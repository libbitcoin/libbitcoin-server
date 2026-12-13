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
#include <bitcoin/server/configuration.hpp>

#include <cmath>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/settings.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

// Construct with defaults derived from given context.
configuration::configuration(system::chain::selection context,
    const server::settings::embedded_pages& native,
    const server::settings::embedded_pages& admin) NOEXCEPT
  : node::configuration(context),
    log(context),
    server(context, native, admin)
{
}

code configuration::initialize() NOEXCEPT
{
    if (const auto ec = node::configuration::initialize())
        return ec;

    if (const auto ec = server.initialize(bitcoin.prefix))
        return ec;

    if (const auto ec = initialize_signet())
        return ec;

    return initialize_wallet();
}

// Stratum on a signet that requires a solution requires keys that sign it.
code configuration::initialize_signet() NOEXCEPT
{
    if (!bitcoin.forks.signet)
        return error::success;

    auto ec = server.signet.initialize(bitcoin.signet_challenge,
        bitcoin.prefix.versions());
    const auto stratum = server.stratum_v1.enabled() ||
        server.stratum_v2.enabled() || server.stratum_sl.enabled();

    if (!ec && stratum && server.signet.keys.empty() &&
        !is_open_challenge(bitcoin.signet_challenge))
        ec = network::error::invalid_configuration;

    if (ec)
        server.failure = "signet";

    return ec;
}

code configuration::initialize_wallet() NOEXCEPT
{
    auto& wallet = server.wallet;
    const auto& prefix = bitcoin.prefix;
    const auto failed = [&]() NOEXCEPT
    {
        server.failure = "wallet";
        return network::error::invalid_configuration;
    };

    wallet.donate_address = {};
    wallet.donate_account = {};
    if (!wallet.donate_address_.empty())
    {
        const auto& text = wallet.donate_address_;
        if (const system::wallet::address address{ text })
        {
            if (!address.matches(prefix))
                return failed();

            wallet.donate_address = address;
            if (!address.is_silent())
                wallet.donate_account = system::wallet::descriptor
                {
                    "addr(" + text + ")", prefix, false
                };
        }
        else
        {
            const system::wallet::descriptor account{ text, prefix, false };
            if (!account || account.ranged() || account.has_private_keys())
                return failed();

            auto encoded = account.silent_address();
            if (encoded.empty())
            {
                const auto scripts = account.scripts(zero);
                if (scripts.size() != one)
                    return failed();

                encoded = to_address(scripts.front(), prefix.p2kh,
                    prefix.p2sh, prefix.p2w);
            }

            wallet.donate_address = system::wallet::address{ encoded };
            if (!wallet.donate_address)
                return failed();

            wallet.donate_account = account;
        }
    }

    wallet.accounts.clear();
    for (const auto& account: wallet.accounts_)
    {
        const system::wallet::descriptor watched{ account, prefix, false };
        if (!watched || watched.has_private_keys())
            return failed();

        wallet.accounts.push_back(watched);
    }

    // The faucet pays from and to the witness key hash address of its key.
    wallet.faucet_private_key = {};
    wallet.faucet_address = {};
    if (!wallet.faucet_private_key_.empty())
    {
        const system::wallet::ec_private key
        {
            wallet.faucet_private_key_, prefix.versions()
        };

        if (!key || !key.compressed() || is_zero(wallet.faucet_amount) ||
            !std::isfinite(wallet.faucet_fee_rate) ||
            std::signbit(wallet.faucet_fee_rate))
            return failed();

        using script = system::chain::script;
        const auto hash = system::bitcoin_short_hash(key.to_public().point());
        const auto output = script::to_pay_witness_key_hash_pattern(hash);
        wallet.faucet_address = system::wallet::address
        {
            to_address(output, prefix.p2kh, prefix.p2sh, prefix.p2w)
        };

        if (!wallet.faucet_address)
            return failed();

        wallet.faucet_private_key = key.secret();
    }

    return error::success;
}

} // namespace server
} // namespace libbitcoin
