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
#ifndef LIBBITCOIN_SERVER_CHANNELS_CHANNEL_ADMIN_HPP
#define LIBBITCOIN_SERVER_CHANNELS_CHANNEL_ADMIN_HPP

#include <bitcoin/server/channels/channel_html.hpp>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

/// Channel for the admin service, holds the switch of its mining feed.
class BCS_API channel_admin
  : public channel_html,
    protected network::tracker<channel_admin>
{
public:
    typedef std::shared_ptr<channel_admin> ptr;
    using interest_t = network::logger::interest;

    inline channel_admin(const std::shared_ptr<server::session>& session,
        const network::logger& log,
        const network::socket::ptr& socket, uint64_t identifier,
        const node::configuration& config, const options_t& options) NOEXCEPT
      : channel_html(session, log, socket, identifier, config, options),
        network::tracker<channel_admin>(log),
        feed_(system::emplace_shared<interest_t>(log, zero,
            network::logger::topic::events))
    {
    }

    /// The interest of the mining feed, empty when off (thread safe).
    inline const interest_t::ptr& feed() const NOEXCEPT
    {
        return feed_;
    }

    /// Turn the mining feed on or off (thread safe).
    inline void set_feed(bool on) NOEXCEPT
    {
        feed_->set(on ? mining_events : zero);
    }

private:
    // The events of the mining pool.
    static constexpr uint64_t mining_events =
        system::bit_right<uint64_t>(node::events::rig_registered) |
        system::bit_right<uint64_t>(node::events::rig_deregistered) |
        system::bit_right<uint64_t>(node::events::share_accepted) |
        system::bit_right<uint64_t>(node::events::share_rejected) |
        system::bit_right<uint64_t>(node::events::block_found);

    // This is thread safe.
    const interest_t::ptr feed_;
};

} // namespace server
} // namespace libbitcoin

#endif
