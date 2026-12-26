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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_MEMPOOL_SPACE_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_MEMPOOL_SPACE_HPP

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/interfaces.hpp>
#include <bitcoin/server/protocols/protocol_esplora.hpp>

namespace libbitcoin {
namespace server {

/// mempool.space interface, added to inherited esplora interface, as
/// protocol_sparrow adds sparrow interface to electrum.
class BCS_API protocol_mempool_space
  : public server::protocol_esplora,
    protected network::tracker<protocol_mempool_space>
{
public:
    typedef std::shared_ptr<protocol_mempool_space> ptr;
    using mempool_space_interface = server::interface::mempool_space;
    using mempool_space_dispatcher =
        network::rpc::dispatcher<mempool_space_interface>;

    inline protocol_mempool_space(const auto& session,
        const network::channel::ptr& channel,
        const options_t& options) NOEXCEPT
      : server::protocol_esplora(session, channel, options),
        network::tracker<protocol_mempool_space>(session->log)
    {
    }

    void start() NOEXCEPT override;
    void stopping(const code& ec) NOEXCEPT override;

protected:
    /// Dispatch.
    code parse_target(network::rpc::request_t& out,
        const std::string_view& target) const NOEXCEPT override;
    code notify_request(
        const network::rpc::request_t& model) NOEXCEPT override;

    /// Interface handlers.
    /// -----------------------------------------------------------------------

    void handle_get_fees_recommended(const code& ec,
        mempool_space_interface::fees_recommended, uint8_t media) NOEXCEPT;
    void handle_get_difficulty_adjustment(const code& ec,
        mempool_space_interface::difficulty_adjustment,
        uint8_t media) NOEXCEPT;

private:
    static constexpr uint8_t json =
        to_value(network::http::media_type::application_json);

    template <class Derived, typename Method, typename... Args>
    inline void mempool_space_subscribe(Method&& method,
        Args&&... args) NOEXCEPT
    {
        mempool_space_dispatcher_.subscribe(BIND_SHARED(method, args));
    }

    void handle_fees_recommended(const code& ec,
        const node::pool_blocks_cptr& blocks, const gate_t::ptr& gate) NOEXCEPT;
    void complete_fees_recommended(const code& ec,
        const node::pool_blocks_cptr& blocks, const gate_t::ptr& gate) NOEXCEPT;

    // This is protected by strand.
    mempool_space_dispatcher mempool_space_dispatcher_{};
};

} // namespace server
} // namespace libbitcoin

#endif
