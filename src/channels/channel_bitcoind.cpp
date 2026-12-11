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
#include <bitcoin/server/channels/channel_bitcoind.hpp>

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/sessions/session.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using namespace std::placeholders;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
BC_PUSH_WARNING(SMART_PTR_NOT_NEEDED)
BC_PUSH_WARNING(NO_VALUE_OR_CONST_REF_SHARED_PTR)

// Pool.
// ----------------------------------------------------------------------------

// The worker is named for the credential username that authorized the channel.
void channel_bitcoind::credit_share(const work& share,
    network::result_handler&& handler) NOEXCEPT
{
    BC_ASSERT(stranded());
    using transport = node::mining_pool::transport_t;
    constexpr auto client = database::schema::rig::client;
    constexpr auto name = database::schema::worker::name;

    if (!worker_.is_terminal())
    {
        session()->credit_share(worker_, share,
            std::bind(&channel_bitcoind::handle_credited,
                shared_from_base<channel_bitcoind>(), _1,
                std::move(handler)));
        return;
    }

    const auto clear = websocket() ? transport::ws : transport::http;
    const auto sealed = websocket() ? transport::wss : transport::https;
    session()->register_rig(
        { node::mining_pool::service_t::bitcoind, secure() ? sealed : clear,
            address(), rig::truncate(client_, client), {}, connected_,
            rejected_ },
        { rig::truncate(username_, name), {}, {} }, share,
        std::bind(&channel_bitcoind::handle_registered,
            shared_from_base<channel_bitcoind>(), _1, _2, _3,
            std::move(handler)));
}

// private
void channel_bitcoind::handle_registered(const code& ec,
    const database::rig_link& link, const database::worker_link& worker,
    const network::result_handler& handler) NOEXCEPT
{
    network::io::post(strand(),
        std::bind(&channel_bitcoind::do_registered,
            shared_from_base<channel_bitcoind>(), ec, link, worker,
            handler));
}

// private
void channel_bitcoind::do_registered(const code& ec,
    const database::rig_link& link, const database::worker_link& worker,
    const network::result_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (ec)
    {
        do_credited(ec, handler);
        return;
    }

    if (stopped())
    {
        session()->deregister_rigs({ link.value },
            network::error::channel_stopped);
        handler(network::error::channel_stopped);
        return;
    }

    rig_ = link;
    worker_ = worker;
    if (!watching_)
    {
        watching_ = true;
        subscribe_stop(std::bind(&channel_bitcoind::handle_stop,
            shared_from_base<channel_bitcoind>(), _1));
    }

    handler(ec);
}

// private
void channel_bitcoind::handle_credited(const code& ec,
    const network::result_handler& handler) NOEXCEPT
{
    network::io::post(strand(),
        std::bind(&channel_bitcoind::do_credited,
            shared_from_base<channel_bitcoind>(), ec, handler));
}

// private
// A block not archived is a rejected share, unless it is a duplicate.
void channel_bitcoind::do_credited(const code& ec,
    const network::result_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (ec && ec != node::error::duplicate_header)
    {
        if (rig_.is_terminal())
            rejected_ = ceilinged_add(rejected_, 1_u32);
        else
            session()->reject_share(rig_, {},
                node::mining_pool::rejection::invalid);
    }

    handler(ec);
}

// private
void channel_bitcoind::handle_stop(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (!rig_.is_terminal())
        session()->deregister_rigs({ rig_.value }, ec);
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
