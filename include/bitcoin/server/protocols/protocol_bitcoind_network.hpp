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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_BITCOIND_NETWORK_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_BITCOIND_NETWORK_HPP

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/interfaces.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind_dispatch.hpp>

namespace libbitcoin {

// The dispatch metaprogramming is isolated to the subgroup translation unit.
extern template class BCS_EXTERN network::rpc::dispatcher<
    server::interface::bitcoind_network>;

namespace server {

extern template class BCS_EXTERN protocol_bitcoind_dispatch<
    interface::bitcoind_network>;

class BCS_API protocol_bitcoind_network
  : public protocol_bitcoind_dispatch<interface::bitcoind_network>,
    protected network::tracker<protocol_bitcoind_network>
{
public:
    typedef std::shared_ptr<protocol_bitcoind_network> ptr;
    using rpc_interface = interface::bitcoind_network;

    inline protocol_bitcoind_network(const auto& session,
        const network::channel::ptr& channel,
        const options_t& options) NOEXCEPT
      : protocol_bitcoind_dispatch<rpc_interface>(session, channel, options),
        network::tracker<protocol_bitcoind_network>(session->log)
    {
    }

    void start() NOEXCEPT override;

protected:
    /// Answer a node removal or disconnection that matched no peer.
    virtual void send_absent(const code& absent) NOEXCEPT;

    /// Complete the getpeerinfo entry of a peer.
    virtual void finish_peer(network::rpc::object_t& out,
        const network::diagnostics::row& row) const NOEXCEPT;

    /// Handlers.
    void handle_get_network_info(const code& ec,
        rpc_interface::get_network_info) NOEXCEPT;
    void handle_clear_banned(const code& ec,
        rpc_interface::clear_banned) NOEXCEPT;
    void handle_list_banned(const code& ec,
        rpc_interface::list_banned) NOEXCEPT;
    void handle_set_ban(const code& ec,
        rpc_interface::set_ban) NOEXCEPT;
    void handle_add_node(const code& ec,
        rpc_interface::add_node, const std::string& node,
        const std::string& command, bool v2transport) NOEXCEPT;
    void handle_disconnect_node(const code& ec,
        rpc_interface::disconnect_node,
        const std::optional<std::string>& address,
        const std::optional<double>& nodeid) NOEXCEPT;
    void handle_export_asmap(const code& ec,
        rpc_interface::export_asmap, const std::string&) NOEXCEPT;
    void handle_get_added_node_info(const code& ec,
        rpc_interface::get_added_node_info,
        const std::optional<std::string>& node) NOEXCEPT;
    void handle_get_addrman_info(const code& ec,
        rpc_interface::get_addrman_info) NOEXCEPT;
    void handle_get_node_addresses(const code& ec,
        rpc_interface::get_node_addresses, double count,
        const std::string& network) NOEXCEPT;
    void handle_ping(const code& ec, rpc_interface::ping) NOEXCEPT;
    void handle_set_network_active(const code& ec,
        rpc_interface::set_network_active, bool state) NOEXCEPT;
    void handle_get_connection_count(const code& ec,
        rpc_interface::get_connection_count) NOEXCEPT;
    void handle_get_net_totals(const code& ec,
        rpc_interface::get_net_totals) NOEXCEPT;
    void handle_get_peer_info(const code& ec,
        rpc_interface::get_peer_info) NOEXCEPT;

private:
    /// Address dump completion (bounced to the channel strand).
    void handle_dump_nodes(const code& ec,
        const network::address_cptr& message, size_t limit,
        const std::string& network_name, const gate_t::ptr& gate) NOEXCEPT;
    void do_send_nodes(const code& ec,
        const network::address_cptr& message, size_t limit,
        const std::string& network_name, const gate_t::ptr& gate) NOEXCEPT;

    /// Diagnostic capture completion (bounced to the channel strand).
    void handle_captured(const code& ec,
        const network::diagnostics::rows_ptr& captured,
        const gate_t::ptr& gate) NOEXCEPT;
    void do_send_peer_info(
        const network::diagnostics::rows_ptr& captured,
        const gate_t::ptr& gate) NOEXCEPT;

    /// Channel stop completion (bounced to the channel strand).
    void handle_stopped(const code& ec,
        error::bitcoind::error_t absent, const gate_t::ptr& gate) NOEXCEPT;
    void do_send_stopped(const code& ec,
        error::bitcoind::error_t absent, const gate_t::ptr& gate) NOEXCEPT;

    /// Manual capture completion (bounced to the channel strand).
    void handle_captured_manual(const code& ec,
        const network::diagnostics::rows_ptr& captured,
        const std::string& address, const gate_t::ptr& gate) NOEXCEPT;
    void do_send_added_node_info(
        const network::diagnostics::rows_ptr& captured,
        const std::string& address, const gate_t::ptr& gate) NOEXCEPT;

    /// Peer byte totals completion (invoked on the channel strand).
    void do_send_net_totals(const code& ec, uint64_t sent,
        uint64_t received, const gate_t::ptr& gate) NOEXCEPT;
};

} // namespace server
} // namespace libbitcoin

#endif
