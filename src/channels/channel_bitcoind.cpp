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

void channel_bitcoind::register_rig() NOEXCEPT
{
    BC_ASSERT(stranded());
    using transport = node::mining_pool::transport_t;
    constexpr auto width = database::schema::rig::client;

    if (registering_ || !rig_.is_terminal())
        return;

    registering_ = true;
    const auto clear = websocket() ? transport::ws : transport::http;
    const auto sealed = websocket() ? transport::wss : transport::https;
    session()->register_rig(
        { node::mining_pool::service_t::bitcoind, secure() ? sealed : clear,
            address(), rig::truncate(client_, width) }, zero,
        std::bind(&channel_bitcoind::handle_registered,
            shared_from_base<channel_bitcoind>(), _1, _2));
}

void channel_bitcoind::credit_share(bool accepted,
    const work& share) NOEXCEPT
{
    BC_ASSERT(stranded());
    register_rig();
    forward({ false, accepted, share });
}

void channel_bitcoind::found_block(const work& block) NOEXCEPT
{
    BC_ASSERT(stranded());
    register_rig();
    forward({ true, true, block });
}

// private
void channel_bitcoind::forward(const credit& item) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (worker_.is_terminal())
        credits_.push_back(item);
    else if (item.block)
        session()->found_block(worker_, item.value);
    else
        session()->credit_share(worker_, item.accepted, item.value);
}

// private
void channel_bitcoind::handle_registered(const code& ec,
    const database::rig_link& link) NOEXCEPT
{
    network::io::post(strand(),
        std::bind(&channel_bitcoind::do_registered,
            shared_from_base<channel_bitcoind>(), ec, link));
}

// private
// The worker is named for the credential username that authorized the channel.
// Work held is dropped if the pool does not register the channel.
void channel_bitcoind::do_registered(const code& ec,
    const database::rig_link& link) NOEXCEPT
{
    BC_ASSERT(stranded());
    constexpr auto width = database::schema::worker::name;

    if (ec)
    {
        registering_ = false;
        credits_.clear();
        return;
    }

    if (stopped())
    {
        session()->deregister_rigs({ link.value });
        return;
    }

    rig_ = link;
    if (!watching_)
    {
        watching_ = true;
        subscribe_stop(std::bind(&channel_bitcoind::handle_stop,
            shared_from_base<channel_bitcoind>(), _1));
    }

    session()->authorize_worker(link, rig::truncate(username_, width), {}, {},
        std::bind(&channel_bitcoind::handle_authorized,
            shared_from_base<channel_bitcoind>(), _1, _2));
}

// private
void channel_bitcoind::handle_authorized(const code& ec,
    const database::worker_link& link) NOEXCEPT
{
    network::io::post(strand(),
        std::bind(&channel_bitcoind::do_authorized,
            shared_from_base<channel_bitcoind>(), ec, link));
}

// private
void channel_bitcoind::do_authorized(const code& ec,
    const database::worker_link& link) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped())
        return;

    registering_ = false;
    if (ec)
    {
        session()->deregister_rigs({ rig_.value });
        rig_ = {};
        credits_.clear();
        return;
    }

    worker_ = link;
    const auto credits = std::exchange(credits_, {});
    for (const auto& item: credits)
        forward(item);
}

// private
void channel_bitcoind::handle_stop(const code&) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (!rig_.is_terminal())
        session()->deregister_rigs({ rig_.value });
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
