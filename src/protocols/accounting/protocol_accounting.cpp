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
#include <bitcoin/server/protocols/protocol_accounting.hpp>

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/serializers/serializers.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using namespace network;
using namespace std::placeholders;

#define CLASS protocol_accounting

// Shared pointers required in handler parameters so closures control lifetime.
BC_PUSH_WARNING(NO_VALUE_OR_CONST_REF_SHARED_PTR)
BC_PUSH_WARNING(SMART_PTR_NOT_NEEDED)
BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

// The name of a mining pool event.
static std::string to_name(uint8_t event_) NOEXCEPT
{
    switch (event_)
    {
        case node::events::rig_registered: return "registered";
        case node::events::rig_deregistered: return "deregistered";
        case node::events::share_accepted: return "accepted";
        case node::events::share_rejected: return "rejected";
        case node::events::block_found: return "found";
        default: return {};
    }
}

// Requests are not subscribed, another protocol of the channel takes them.
void protocol_accounting::start() NOEXCEPT
{
    BC_ASSERT(stranded());

    if (started())
        return;

    // log outlives node, so cannot hold shared_ptr to the protocol.
    log.subscribe_events(feed_, BIND_WEAK(handle_feed, _1, _2, _3, _4));
    network::protocol::start();
}

void protocol_accounting::stopping(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    feed_->set(zero);
    protocol_html::stopping(ec);
}

bool protocol_accounting::handle_feed(const code& ec, uint8_t event_,
    const logger::event_value& value, const logger::time&) NOEXCEPT
{
    if (stopped(ec))
        return false;

    POST(do_feed, event_, std::get<logger::object>(value));
    return true;
}

void protocol_accounting::do_feed(uint8_t event_,
    const logger::object& value) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped() || !websocket())
        return;

    notify_json("mining", { { to_name(event_), value_from(*value) } });
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

#undef CLASS

} // namespace server
} // namespace libbitcoin
