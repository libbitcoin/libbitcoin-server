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
#include <bitcoin/server/channels/channel_accounting.hpp>

#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

using namespace network;
using namespace std::placeholders;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
BC_PUSH_WARNING(SMART_PTR_NOT_NEEDED)
BC_PUSH_WARNING(NO_VALUE_OR_CONST_REF_SHARED_PTR)

void channel_accounting::dispatch(const http::request_ptr& request) NOEXCEPT
{
    BC_ASSERT(stranded());

    // The feed takes no message.
    if (websocket())
    {
        receive();
        return;
    }

    // The service is websocket only, a request without upgrade is refused.
    http::response out{ http::status::upgrade_required, request->version() };
    out.keep_alive(false);
    out.prepare_payload();
    network::channel_http::send(std::move(out),
        std::bind(&channel_accounting::handle_refused,
            shared_from_base<channel_accounting>(), _1));
}

// private
void channel_accounting::handle_refused(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    stop(ec ? ec : code{ network::error::channel_dropped });
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
