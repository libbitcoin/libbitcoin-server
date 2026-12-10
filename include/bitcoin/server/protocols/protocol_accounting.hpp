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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_ACCOUNTING_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_ACCOUNTING_HPP

#include <bitcoin/server/channels/channels.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/protocols/protocol_html.hpp>

namespace libbitcoin {
namespace server {

/// Feed of the mining pool events to the websocket of its channel, sent while
/// the feed of the channel holds them. Takes no request.
class BCS_API protocol_accounting
  : public protocol_html,
    protected network::tracker<protocol_accounting>
{
public:
    // Replace base class delayed (the pool precedes chain currency).
    static constexpr bool delayed{ false };

    typedef std::shared_ptr<protocol_accounting> ptr;
    using channel_t = channel_accounting;
    using interest_t = network::logger::interest;

    inline protocol_accounting(const auto& session,
        const network::channel::ptr& channel,
        const options_t& options) NOEXCEPT
      : protocol_html(session, channel, options),
        network::tracker<protocol_accounting>(session->log),
        feed_(std::dynamic_pointer_cast<channel_admin>(channel)->feed())
    {
    }

    void start() NOEXCEPT override;
    void stopping(const code& ec) NOEXCEPT override;

protected:
    bool handle_feed(const code& ec, uint8_t event_,
        const network::logger::event_value& value,
        const network::logger::time& point) NOEXCEPT;
    void do_feed(uint8_t event_,
        const network::logger::object& value) NOEXCEPT;

private:
    // This is thread safe.
    const interest_t::ptr feed_;
};

} // namespace server
} // namespace libbitcoin

#endif
