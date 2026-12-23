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
#ifndef LIBBITCOIN_SERVER_CHANNELS_CHANNEL_STRATUM_SL_HPP
#define LIBBITCOIN_SERVER_CHANNELS_CHANNEL_STRATUM_SL_HPP

#include <bitcoin/server/channels/channel.hpp>
#include <bitcoin/server/channels/channel_mining.hpp>
#include <bitcoin/server/configuration.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

/// Channel for stratum local service, served over tcp/s and ws/s.
class BCS_API channel_stratum_sl
  : public server::channel,
    public network::channel_sl,
    public channel_mining,
    protected network::tracker<channel_stratum_sl>
{
public:
    typedef std::shared_ptr<channel_stratum_sl> ptr;
    using options_t = settings::stratum_sl_server;

    inline channel_stratum_sl(const std::shared_ptr<server::session>& session,
        const network::logger& log,
        const network::socket::ptr& socket, uint64_t identifier,
        const node::configuration& config, const options_t& options) NOEXCEPT
      : server::channel(session, log, socket, identifier, config),
        network::channel_sl(log, socket, identifier, config.network, options),
        channel_mining(session, log, *this, options),
        network::tracker<channel_stratum_sl>(log),
        options_(options)
    {
    }

    inline size_t extranonce_size() const NOEXCEPT override
    {
        return options_.coinbase_extranonce_size();
    }

    /// A signed job is of the extranonce of its rig.
    inline bool is_common() const NOEXCEPT override
    {
        return !is_signed();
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
    // This is thread safe.
    const options_t& options_;

    // This is protected by strand.
    std::string client_{};
};

} // namespace server
} // namespace libbitcoin

#endif
