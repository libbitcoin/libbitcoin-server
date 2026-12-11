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
#ifndef LIBBITCOIN_SERVER_SESSIONS_SESSION_UDP_HPP
#define LIBBITCOIN_SERVER_SESSIONS_SESSION_UDP_HPP

#include <bitcoin/server/configuration.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/sessions/session.hpp>

namespace libbitcoin {
namespace server {

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

class server_node;

/// Declare a concrete instance of this type for client-server protocols built
/// on udp/ip, one channel per configured client. First protocol must declare
/// options_t and channel_t. Each protocol is constructed and attached to a
/// constructed instance of channel_t.
template <typename ...Protocols>
class session_udp
  : public server::session,
    public network::session_udp,
    protected network::tracker<session_udp<Protocols...>>
{
public:
    typedef std::shared_ptr<session_udp<Protocols...>> ptr;

    /// Extract the first protocol type from the pack.
    template <typename Protocol, typename...>
    struct first_protocol { using type = Protocol; };

    /// The first protocol must define these public types.
    using first = typename first_protocol<Protocols...>::type;
    using options_t = typename first::options_t;
    using channel_t = typename first::channel_t;

    /// Construct an instance (network should be started).
    inline session_udp(server_node& node, uint64_t identifier,
        const configuration& config, const options_t& options) NOEXCEPT
      : server::session(node, config),
        network::session_udp((network::net&)node, identifier, options),
        network::tracker<session_udp<Protocols...>>(node),
        options_(options)
    {
    }

protected:
    using socket_ptr = network::socket::ptr;
    using channel_ptr = network::channel::ptr;

    /// Override to construct channel.
    inline channel_ptr create_channel(
        const socket_ptr& socket) NOEXCEPT override
    {
        const auto channel = std::make_shared<channel_t>(
            this->template shared_from_base<session_udp>(), log, socket,
            this->create_key(), this->node_config(), this->options_);

        return std::static_pointer_cast<network::channel>(channel);
    }

    template <typename ...Rest, bool_if<is_zero(sizeof...(Rest))> = true>
    inline void attach_rest(const channel_ptr&, const ptr&) NOEXCEPT{}

    inline void attach_rest(const channel_ptr& channel, const ptr& self) NOEXCEPT
    {
        if constexpr (!is_zero(sizeof...(Protocols)))
        {
            ((channel->template attach<Protocols>(self,
                this->options_)->start(), void()), ...);
        }
    }

    /// Overridden to set channel protocols.
    inline void attach_protocols(const channel_ptr& channel) NOEXCEPT override
    {
        using own = session_udp<Protocols...>;
        const auto self = this->template shared_from_base<own>();
        attach_rest(channel, self);
    }

protected:
    // This is thread safe.
    const options_t& options_;
};

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin

#endif
