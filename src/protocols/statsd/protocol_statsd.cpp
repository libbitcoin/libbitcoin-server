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
#include <bitcoin/server/protocols/protocol_statsd.hpp>

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

#define CLASS protocol_statsd

using namespace system;
using namespace network;
using namespace std::placeholders;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

// Start/stop.
// ----------------------------------------------------------------------------

void protocol_statsd::start() NOEXCEPT
{
    BC_ASSERT(stranded());

    if (started())
        return;

    timer_->start(BIND(handle_timer, _1), interval());
    network::protocol::start();
}

void protocol_statsd::stopping(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    timer_->stop();
    network::protocol::stopping(ec);
}

// Handlers.
// ----------------------------------------------------------------------------

void protocol_statsd::handle_timer(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (canceled(ec))
        return;

    get_snapshots(sent_, BIND(handle_snapshots, _1, _2, _3));
}

void protocol_statsd::handle_snapshots(const code& ec,
    const snapshot_cptr& latest, const snapshot_cptr& prior) NOEXCEPT
{
    POST(do_snapshots, ec, latest, prior);
}

void protocol_statsd::do_snapshots(const code& ec,
    const snapshot_cptr& latest, const snapshot_cptr& prior) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec)
    {
        stop(ec);
        return;
    }

    if (latest && latest->number != sent_)
        send(latest, prior);

    timer_->start(BIND(handle_timer, _1), interval());
}

// Datagram loss is not reported, and a hard failure stops the channel.
void protocol_statsd::handle_send(const code&) NOEXCEPT
{
    BC_ASSERT(stranded());
}

// Senders.
// ----------------------------------------------------------------------------

void protocol_statsd::send(const snapshot_cptr& latest,
    const snapshot_cptr& prior) NOEXCEPT
{
    BC_ASSERT(stranded());

    const auto& prefix = options_.prefix;
    const auto families = to_families(*latest);
    const auto lines = prior ?
        statsd::to_lines(families, to_families(*prior), prefix) :
        statsd::to_lines(families, prefix);

    for (const auto& datagram: statsd::to_datagrams(lines))
        channel_->send(to_shared<data_chunk>(to_chunk(datagram)),
            BIND(handle_send, _1));

    sent_ = latest->number;
}

// Properties.
// ----------------------------------------------------------------------------

// private
steady_clock::duration protocol_statsd::interval() const NOEXCEPT
{
    return std::max(options_.interval(), node_settings().metrics.diagnostics());
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
