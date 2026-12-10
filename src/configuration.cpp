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

    if (const auto ec = server.initialize())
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

    using namespace system::wallet;
    const auto& wallet = server.wallet;
    const auto versions = ec_private::to_versions(wallet.p2kh_prefix,
        wallet.wif_prefix);

    auto ec = server.signet.initialize(bitcoin.signet_challenge, versions);
    const auto stratum = server.stratum_v1.enabled() ||
        server.stratum_v2.enabled() || server.stratum_sl.enabled();

    if (!ec && stratum && server.signet.secrets.empty() &&
        !is_open_challenge(bitcoin.signet_challenge))
        ec = network::error::invalid_configuration;

    if (ec)
        server.failure = "signet";

    return ec;
}

code configuration::initialize_wallet() NOEXCEPT
{
    const auto& wallet = server.wallet;
    const auto context = wallet.to_context();
    const auto valid = [&](const std::string& account) NOEXCEPT
    {
        const system::wallet::descriptor watched{ account, context };
        return watched && !watched.has_private_keys();
    };

    if ((!wallet.donate_address.empty() &&
        !valid("addr(" + wallet.donate_address + ")")) ||
        !std::all_of(wallet.accounts.cbegin(), wallet.accounts.cend(), valid))
    {
        server.failure = "wallet";
        return network::error::invalid_configuration;
    }

    return error::success;
}

} // namespace server
} // namespace libbitcoin
