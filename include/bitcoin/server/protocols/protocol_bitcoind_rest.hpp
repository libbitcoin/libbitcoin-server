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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_BITCOIND_REST_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_BITCOIND_REST_HPP

#include <bitcoin/server/channels/channels.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/interfaces.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind.hpp>

namespace libbitcoin {
namespace server {

class BCS_API protocol_bitcoind_rest
  : public protocol_bitcoind,
    protected network::tracker<protocol_bitcoind_rest>
{
public:
    typedef std::shared_ptr<protocol_bitcoind_rest> ptr;
    using rest_interface = interface::bitcoind_rest;
    using rest_dispatcher = network::rpc::dispatcher<rest_interface>;

    inline protocol_bitcoind_rest(const auto& session,
        const network::channel::ptr& channel,
        const options_t& options) NOEXCEPT
      : protocol_bitcoind(session, channel, options),
        network::tracker<protocol_bitcoind_rest>(session->log)
    {
    }

    void start() NOEXCEPT override;
    void stopping(const code& ec) NOEXCEPT override;

protected:
    using get = network::http::method::get;
    using chain_state_cptr = system::chain::chain_state::cptr;

    /// Dispatch.
    void handle_receive_get(const code& ec,
        const get::cptr& get) NOEXCEPT override;

    /// REST interface handlers.
    void handle_get_block(const code& ec, rest_interface::block,
        uint8_t media, const system::hash_cptr& hash) NOEXCEPT;
    void handle_get_tx(const code& ec, rest_interface::tx,
        uint8_t media, const system::hash_cptr& hash) NOEXCEPT;
    void handle_get_block_hash(const code& ec, rest_interface::block_hash,
        uint8_t media, uint32_t height) NOEXCEPT;
    void handle_get_block_txs(const code& ec, rest_interface::block_txs,
        uint8_t media, const system::hash_cptr& hash) NOEXCEPT;
    void handle_get_block_headers(const code& ec, rest_interface::block_headers,
        uint8_t media, const system::hash_cptr& hash, uint32_t count) NOEXCEPT;
    void handle_get_block_part(const code& ec, rest_interface::block_part,
        uint8_t media, const system::hash_cptr& hash, uint32_t offset,
        uint32_t size) NOEXCEPT;
    void handle_get_block_spent_tx_outputs(const code& ec,
        rest_interface::block_spent_tx_outputs, uint8_t media,
        const system::hash_cptr& hash) NOEXCEPT;
    void handle_get_block_filter(const code& ec, rest_interface::block_filter,
        uint8_t media, const system::hash_cptr& hash, uint8_t type) NOEXCEPT;
    void handle_get_block_filter_headers(const code& ec,
        rest_interface::block_filter_headers, uint8_t media,
        const system::hash_cptr& hash, uint8_t type,
        uint32_t count) NOEXCEPT;
    void handle_get_chain_information(const code& ec,
        rest_interface::chain_information) NOEXCEPT;
    void handle_get_utxos(const code& ec, rest_interface::get_utxos,
        uint8_t media, const network::rpc::array_t& outpoints,
        bool mempool) NOEXCEPT;
    void handle_get_mempool(const code& ec, rest_interface::mempool,
        bool verbose, bool mempool_sequence) NOEXCEPT;
    void handle_get_mempool_information(const code& ec,
        rest_interface::mempool_information) NOEXCEPT;
    void handle_get_deployment_info(const code& ec,
        rest_interface::deployment_info,
        const std::optional<system::hash_cptr>& hash) NOEXCEPT;

    /// Send text with a trailing newline.
    void send_text(std::string&& text) NOEXCEPT;

    /// Send the tx in the media.
    void send_tx(const database::tx_link& link, uint8_t media) NOEXCEPT;

    /// Completion handlers.
    void complete_get_tx(const code& ec, const node::pool_states_cptr& states,
        const database::tx_link& link, uint8_t media,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_utxos(const code& ec,
        const node::pool_states_cptr& states, uint8_t media,
        const std::shared_ptr<database::output_links>& outputs, bool mempool,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_deployment_info(const code& ec,
        const chain_state_cptr& state, const gate_t::ptr& gate) NOEXCEPT;
    void complete_deployment_info(const chain_state_cptr& state,
        const gate_t::ptr& gate) NOEXCEPT;
    void send_deployment_info(const chain_state_cptr& state) NOEXCEPT;
    void handle_mempool(const code& ec, const node::tx_links_cptr& links,
        bool sequence, const gate_t::ptr& gate) NOEXCEPT;
    void complete_mempool(const code& ec, const node::tx_links_cptr& links,
        bool sequence, const gate_t::ptr& gate) NOEXCEPT;
    void handle_mempool_entries(const code& ec,
        const node::pool_entries_cptr& entries,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_mempool_entries(const code& ec,
        const node::pool_entries_cptr& entries,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_mempool_information(const code& ec,
        const node::fee_rates_cptr& rates, uint64_t minimum, uint64_t relay,
        uint64_t increment, const gate_t::ptr& gate) NOEXCEPT;
    void complete_mempool_information(const code& ec,
        const node::fee_rates_cptr& rates, uint64_t minimum, uint64_t relay,
        uint64_t increment, const gate_t::ptr& gate) NOEXCEPT;

private:
    template <class Derived, typename Method, typename... Args>
    inline void subscribe(Method&& method, Args&&... args) NOEXCEPT
    {
        rest_dispatcher_.subscribe(BIND_SHARED(method, args));
    }

    // This is protected by strand.
    rest_dispatcher rest_dispatcher_{};
};

} // namespace server
} // namespace libbitcoin

#endif
