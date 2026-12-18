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

    if (const auto ec = initialize_mining())
        return ec;

    return initialize_wallet();
}

bool configuration::stratum() const NOEXCEPT
{
    return server.stratum_v1.enabled() || server.stratum_v2.enabled() ||
        server.stratum_sl.enabled();
}

// Stratum on a signet that requires a solution requires keys that sign it.
code configuration::initialize_signet() NOEXCEPT
{
    if (!bitcoin.forks.signet)
        return error::success;

    auto ec = server.signet.initialize(bitcoin.signet_challenge,
        bitcoin.prefix.versions());

    if (!ec && stratum() && server.signet.keys.empty() &&
        !is_open_challenge(bitcoin.signet_challenge))
        ec = network::error::invalid_configuration;

    if (ec)
        server.failure = "signet";

    return ec;
}

// Stratum serves templates of the tx pool, which is closed without relay.
code configuration::initialize_mining() NOEXCEPT
{
    if (!stratum() || network.enable_relay)
        return error::success;

    server.failure = "stratum";
    return network::error::invalid_configuration;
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

    return error::success;
}

} // namespace server
} // namespace libbitcoin
