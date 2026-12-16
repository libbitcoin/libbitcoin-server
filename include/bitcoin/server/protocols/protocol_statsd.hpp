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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_STATSD_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_STATSD_HPP

#include <bitcoin/server/channels/channels.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/protocols/protocol.hpp>

namespace libbitcoin {
namespace server {

/// Statsd metrics pushed to a client on an interval, no shorter than the
/// metrics collection cycle. Each push sends the gauges of the latest
/// snapshot and counter increments since the snapshot last sent, gauges
/// only if that snapshot is no longer retained.
class BCS_API protocol_statsd
  : public server::protocol,
    public network::protocol,
    protected network::tracker<protocol_statsd>
{
public:
    typedef std::shared_ptr<protocol_statsd> ptr;
    using channel_t = channel_statsd;
    using options_t = channel_t::options_t;

    inline protocol_statsd(const auto& session,
        const network::channel::ptr& channel,
        const options_t& options) NOEXCEPT
      : server::protocol(session, channel),
        network::protocol(session, channel),
        network::tracker<protocol_statsd>(session->log),
        options_(options),
        channel_(std::dynamic_pointer_cast<channel_t>(channel)),
        timer_(std::make_shared<network::deadline>(session->log,
            channel->strand()))
    {
    }

    void start() NOEXCEPT override;
    void stopping(const code& ec) NOEXCEPT override;

protected:
    using snapshot_cptr = node::chaser_metrics::snapshot_cptr;

    /// Handlers.
    void handle_timer(const code& ec) NOEXCEPT;
    void handle_snapshots(const code& ec, const snapshot_cptr& latest,
        const snapshot_cptr& prior) NOEXCEPT;
    void do_snapshots(const code& ec, const snapshot_cptr& latest,
        const snapshot_cptr& prior) NOEXCEPT;
    void handle_send(const code& ec) NOEXCEPT override;

    /// Send the snapshot, with increments since prior if not null.
    void send(const snapshot_cptr& latest,
        const snapshot_cptr& prior) NOEXCEPT;

private:
    network::steady_clock::duration interval() const NOEXCEPT;

    // These are thread safe.
    const options_t& options_;
    const channel_t::ptr channel_;
    const network::deadline::ptr timer_;

    // This is protected by strand.
    uint64_t sent_{};
};

} // namespace server
} // namespace libbitcoin

#endif
