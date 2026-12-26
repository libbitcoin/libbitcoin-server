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
#ifndef LIBBITCOIN_SERVER_SESSIONS_SESSION_HPP
#define LIBBITCOIN_SERVER_SESSIONS_SESSION_HPP

#include <bitcoin/server/configuration.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/settings.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

class server_node;

/// The client-server services.
enum class service : uint8_t
{
    admin,
    native,
    bitcoind,
    btcd,
    electrum,
    sparrow,
    esplora,
    mempool_space,
    stratum_v1,
    stratum_v2,
    stratum_sl,
    zmq,
    accounting
};

/// Intermediate base class for future server injection.
class BCS_API session
  : public node::session,
    protected network::tracker<session>
{
public:
    typedef std::shared_ptr<session> ptr;

    /// Construct an instance (network should be started).
    inline session(server_node& node, const configuration& config) NOEXCEPT
      : node::session((node::full_node&)node),
        network::tracker<session>((network::net&)node), config_(config),
        node_(node)
    {
    }

    /// Configuration settings for all server libraries.
    inline const configuration& server_config() const NOEXCEPT
    {
        return config_;
    }

    /// Server config settings.
    inline const settings& server_settings() const NOEXCEPT
    {
        return server_config().server;
    }

    /// The number of host pool addresses by address type.
    network::config::address_counts address_counts() const NOEXCEPT;

    /// Get a randomized subset of pooled addresses.
    void dump_addresses(network::address_handler&& handler) const NOEXCEPT;

    /// Get the closed channel byte totals with the active identifiers.
    void fetch_totals(network::net::totals::handler&& handler) const NOEXCEPT;

    /// Count a channel demand for wire tx|block broadcasts (or uncount).
    void demand_wire_tx(bool demand) const NOEXCEPT;
    void demand_wire_block(bool demand) const NOEXCEPT;

    /// The node metrics collector.
    const node::chaser_metrics& metrics() const NOEXCEPT;

    /// Open a claim of the client paying the payee.
    void open_claim(const std::string& client,
        const system::hash_digest& payee,
        faucet::open_handler&& handler) const NOEXCEPT;

    /// Hold the unspent outputs that fund the open claim.
    void fund_claim(size_t claim,
        const std::shared_ptr<database::unspent_outputs>& unspent, size_t top,
        const system::chain::script& payee,
        faucet::fund_handler&& handler) const NOEXCEPT;

    /// Close the open claim, paid or not.
    void close_claim(size_t claim, bool paid) const NOEXCEPT;

    /// The satoshis of the claims of the day, paid or open.
    void fetch_claimed(faucet::paid_handler&& handler) const NOEXCEPT;

    /// The latest metrics snapshot, null if none.
    void get_snapshot(
        node::chaser_metrics::snapshot_handler&& handler) const NOEXCEPT;

    /// The latest metrics snapshot and the numbered one, null if not retained.
    void get_snapshots(uint64_t number,
        node::chaser_metrics::snapshots_handler&& handler) const NOEXCEPT;

private:
    // These are thread safe.
    const configuration& config_;
    server_node& node_;
};

} // namespace server
} // namespace libbitcoin

#endif
