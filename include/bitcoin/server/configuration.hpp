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
#ifndef LIBBITCOIN_SERVER_CONFIGURATION_HPP
#define LIBBITCOIN_SERVER_CONFIGURATION_HPP

#include <optional>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/settings.hpp>

namespace libbitcoin {
namespace server {

/// Server node configuration, thread safe.
class BCS_API configuration
  : public node::configuration
{
public:
    configuration(system::chain::selection context,
        const server::settings::embedded_pages& native,
        const server::settings::embedded_pages& admin) NOEXCEPT;

    /// Read files and pack derived settings, must follow configuration parse.
    code initialize() NOEXCEPT override;

    /// Environment.
    system::config::path file{};
    system::config::selection net{};

    /// Information.
    bool help{};
    bool hardware{};
    bool settings{};
    bool version{};

    /// Prompts.
    bool accept{};

    /// Actions.
    bool make{};
    bool backup{};
    bool restore{};
    bool transform{};

    /// Service (unset implies no service action).
    std::optional<bool> daemon{};
    std::optional<network::config::credential> user{};

    /// Chain scans.
    bool flags{};
    bool information{};
    bool buckets{};
    bool collisions{};

    /// Ad-hoc Testing.
    system::config::hash256 get{};
    system::config::hash256 put{};

    /// Settings.
    log::settings log;
    server::settings server;

protected:
    /// Any stratum server is enabled.
    bool stratum() const NOEXCEPT;

    /// Decode signet keys, stratum on a solution challenge requires keys.
    virtual code initialize_signet() NOEXCEPT;

    /// Stratum requires relay, as the tx pool is closed without it.
    virtual code initialize_mining() NOEXCEPT;

    /// Parse wallet accounts, each must be a canonical public descriptor.
    virtual code initialize_wallet() NOEXCEPT;
};

} // namespace server
} // namespace libbitcoin

#endif
