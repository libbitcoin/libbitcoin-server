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
#ifndef LIBBITCOIN_SERVER_CHANNELS_CHANNEL_HPP
#define LIBBITCOIN_SERVER_CHANNELS_CHANNEL_HPP

#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

class session;

/// Intermediate base class for server injection.
class BCS_API channel
  : public node::channel
{
public:
    typedef std::shared_ptr<channel> ptr;
    using base = node::channel;

protected:
    inline channel(const std::shared_ptr<server::session>& session,
        const network::logger& log, const network::socket::ptr& socket,
        uint64_t identifier, const node::configuration& config) NOEXCEPT
      : base(log, socket, identifier, config), session_(session)
    {
    }

    /// The session of the channel.
    inline const std::shared_ptr<server::session>& session() const NOEXCEPT
    {
        return session_;
    }

private:
    // This is thread safe.
    const std::shared_ptr<server::session> session_;
};

} // namespace server
} // namespace libbitcoin

#endif
