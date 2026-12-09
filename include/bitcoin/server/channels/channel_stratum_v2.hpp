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
#ifndef LIBBITCOIN_SERVER_CHANNELS_CHANNEL_STRATUM_V2_HPP
#define LIBBITCOIN_SERVER_CHANNELS_CHANNEL_STRATUM_V2_HPP

#include <bitcoin/server/channels/channel.hpp>
#include <bitcoin/server/channels/channel_mining.hpp>
#include <bitcoin/server/configuration.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

/// Channel for stratum v2 service, served over ws/s.
class BCS_API channel_stratum_v2
  : public server::channel,
    public network::channel_sv2,
    public channel_mining,
    protected network::tracker<channel_stratum_v2>
{
public:
    typedef std::shared_ptr<channel_stratum_v2> ptr;
    using options_t = settings::stratum_v2_server;

    inline channel_stratum_v2(const std::shared_ptr<server::session>& session,
        const network::logger& log,
        const network::socket::ptr& socket, uint64_t identifier,
        const node::configuration& config, const options_t& options) NOEXCEPT
      : server::channel(session, log, socket, identifier, config),
        network::channel_sv2(log, socket, identifier, config.network, options),
        channel_mining(session, log, *this, options),
        network::tracker<channel_stratum_v2>(log),
        options_(options),
        setup_timer_(system::emplace_shared<network::deadline>(log, strand(),
            network::seconds(options.authorize_timeout_seconds)))
    {
    }

    inline size_t extranonce_size() const NOEXCEPT override
    {
        return options_.coinbase_extranonce_size();
    }

    /// The timer of connection setup (thread safe).
    inline const network::deadline::ptr& setup_timer() const NOEXCEPT
    {
        return setup_timer_;
    }

    /// The next identifier not that of a rig, never zero (requires strand).
    inline uint32_t next_rig() NOEXCEPT
    {
        do { ++next_; } while (is_zero(next_) || find_rig(next_));
        return next_;
    }

    /// The vendor and firmware of the miner, truncated (requires strand).
    inline void set_client(const std::string& client) NOEXCEPT
    {
        client_ = server::rig::truncate(client, server::rig::maximum_client);
    }

    inline const std::string& client() const NOEXCEPT
    {
        return client_;
    }

private:
    // These are thread safe.
    const options_t& options_;
    const network::deadline::ptr setup_timer_;

    // These are protected by strand.
    std::string client_{};
    uint32_t next_{};
};

} // namespace server
} // namespace libbitcoin

#endif
