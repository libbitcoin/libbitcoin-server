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
#ifndef LIBBITCOIN_SERVER_CHANNELS_CHANNEL_ACCOUNTING_HPP
#define LIBBITCOIN_SERVER_CHANNELS_CHANNEL_ACCOUNTING_HPP

#include <bitcoin/server/channels/channel_admin.hpp>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

/// Channel for the accounting service, websocket only, its feed on.
class BCS_API channel_accounting
  : public channel_admin,
    protected network::tracker<channel_accounting>
{
public:
    typedef std::shared_ptr<channel_accounting> ptr;

    inline channel_accounting(const std::shared_ptr<server::session>& session,
        const network::logger& log,
        const network::socket::ptr& socket, uint64_t identifier,
        const node::configuration& config, const options_t& options) NOEXCEPT
      : channel_admin(session, log, socket, identifier, config, options),
        network::tracker<channel_accounting>(log)
    {
        set_feed(true);
    }

protected:
    /// Overridden to refuse a request and to drop a message.
    void dispatch(const network::http::request_ptr& request) NOEXCEPT override;

private:
    void handle_refused(const code& ec) NOEXCEPT;
};

} // namespace server
} // namespace libbitcoin

#endif
