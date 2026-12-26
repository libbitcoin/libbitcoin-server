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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_ESPLORA_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_ESPLORA_HPP

#include <bitcoin/server/channels/channels.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/interfaces.hpp>
#include <bitcoin/server/protocols/protocol_http.hpp>
#include <bitcoin/server/settings.hpp>

namespace libbitcoin {
namespace server {
namespace esplora
{
    /// A method and the version that introduced it.
    struct introduction
    {
        std::string_view name;
        version since;
    };

    /// The methods introduced after the minimum version, by name.
    inline constexpr std::array introductions
    {
        introduction{ "tx_merkleblock_proof", version::v3_0 },
        introduction{ "broadcast", version::v3_0 },
        introduction{ "broadcast_package", version::v3_0 },
        introduction{ "block_header", version::v3_0 },
        introduction{ "block_txid", version::v3_0 }
    };

    /// The version that introduced the method (the minimum if not listed).
    constexpr version introduced(std::string_view name) NOEXCEPT
    {
        for (const auto& entry: introductions)
            if (entry.name == name)
                return entry.since;

        return versions.front();
    }
} // namespace esplora

class BCS_API protocol_esplora
  : public server::protocol_http,
    protected network::tracker<protocol_esplora>
{
public:
    typedef std::shared_ptr<protocol_esplora> ptr;
    using interface = server::interface::esplora;
    using dispatcher = network::rpc::dispatcher<interface>;
    using options_t = server::settings::esplora_server;
    using channel_t = channel_html;

    inline protocol_esplora(const auto& session,
        const network::channel::ptr& channel,
        const options_t& options) NOEXCEPT
      : server::protocol_http(session, channel, options),
        network::tracker<protocol_esplora>(session->log),
        options_(options),
        p2kh_(session->system_settings().prefix.p2kh),
        p2sh_(session->system_settings().prefix.p2sh),
        flags_(session->system_settings().flags()),
        witness_(session->system_settings().prefix.p2w)
    {
    }

    void start() NOEXCEPT override;
    void stopping(const code& ec) NOEXCEPT override;

protected:
    /// The http verbs allowed for the target of the request.
    std::string allowed(
        const network::http::request& request) const NOEXCEPT override;

    /// The esplora service settings.
    inline const options_t& options() const NOEXCEPT
    {
        return options_;
    }

    /// The interface version of the service (as configured).
    inline server::esplora::version interface_version() const NOEXCEPT
    {
        return server::esplora::version_floor(options_.protocol_version);
    }

    /// The interface version of the service is at least the specified version.
    inline bool at_least(server::esplora::version version) const NOEXCEPT
    {
        return interface_version() >= version;
    }

    /// The method exists at the interface version of the service.
    inline bool is_active(std::string_view method) const NOEXCEPT
    {
        return at_least(server::esplora::introduced(method));
    }

    template <class Derived, typename Method, typename... Args>
    inline void subscribe(Method&& method, Args&&... args) NOEXCEPT
    {
        dispatcher_.subscribe(BIND_SHARED(method, args));
    }

    /// Message handlers by http method.
    void handle_receive_get(const code& ec,
        const network::http::method::get::cptr& get) NOEXCEPT override;
    void handle_receive_post(const code& ec,
        const network::http::method::post::cptr& post) NOEXCEPT override;

    /// Dispatch.
    virtual code parse_target(network::rpc::request_t& out,
        const std::string_view& target) const NOEXCEPT;
    virtual code notify_request(
        const network::rpc::request_t& model) NOEXCEPT;
    virtual bool try_dispatch_object(
        const network::http::request& request) NOEXCEPT;
    void dispatch_websocket(
        const network::http::request& request) NOEXCEPT override;

    /// Senders.
    virtual void send_rejected(const code& reason) NOEXCEPT;

    /// Interface handlers.
    /// -----------------------------------------------------------------------

    void handle_get_address(const code& ec, interface::address,
        uint8_t media, std::optional<system::hash_cptr> hash,
        std::optional<std::string> address) NOEXCEPT;
    void handle_get_address_txs(const code& ec, interface::address_txs,
        uint8_t media, std::optional<system::hash_cptr> hash,
        std::optional<std::string> address) NOEXCEPT;
    void handle_get_address_txs_chain(const code& ec,
        interface::address_txs_chain, uint8_t media,
        std::optional<system::hash_cptr> hash,
        std::optional<std::string> address,
        std::optional<system::hash_cptr> last_seen) NOEXCEPT;
    void handle_get_address_txs_mempool(const code& ec,
        interface::address_txs_mempool, uint8_t media,
        std::optional<system::hash_cptr> hash,
        std::optional<std::string> address) NOEXCEPT;
    void handle_get_address_utxo(const code& ec, interface::address_utxo,
        uint8_t media, std::optional<system::hash_cptr> hash,
        std::optional<std::string> address) NOEXCEPT;

    void handle_get_tx(const code& ec, interface::tx,
        uint8_t media, const system::hash_cptr& hash) NOEXCEPT;
    void handle_get_tx_status(const code& ec, interface::tx_status,
        uint8_t media, const system::hash_cptr& hash) NOEXCEPT;
    void handle_get_tx_merkleblock_proof(const code& ec,
        interface::tx_merkleblock_proof, uint8_t media,
        const system::hash_cptr& hash) NOEXCEPT;
    void handle_get_tx_merkle_proof(const code& ec, interface::tx_merkle_proof,
        uint8_t media, const system::hash_cptr& hash) NOEXCEPT;
    void handle_get_tx_outspend(const code& ec, interface::tx_outspend,
        uint8_t media, const system::hash_cptr& hash, uint32_t index) NOEXCEPT;
    void handle_get_tx_outspends(const code& ec, interface::tx_outspends,
        uint8_t media, const system::hash_cptr& hash) NOEXCEPT;
    void handle_broadcast(const code& ec, interface::broadcast,
        uint8_t media, const std::string& transaction) NOEXCEPT;
    void handle_broadcast_package(const code& ec,
        interface::broadcast_package, uint8_t media,
        const network::rpc::array_t& transactions,
        const std::optional<double>& maxfeerate,
        const std::optional<double>& maxburnamount) NOEXCEPT;

    void handle_get_block(const code& ec, interface::block,
        uint8_t media, const system::hash_cptr& hash) NOEXCEPT;
    void handle_get_block_txs(const code& ec, interface::block_txs,
        uint8_t media, const system::hash_cptr& hash, uint32_t start) NOEXCEPT;
    void handle_get_block_header(const code& ec, interface::block_header,
        uint8_t media, const system::hash_cptr& hash) NOEXCEPT;
    void handle_get_block_status(const code& ec, interface::block_status,
        uint8_t media, const system::hash_cptr& hash) NOEXCEPT;
    void handle_get_block_txids(const code& ec, interface::block_txids,
        uint8_t media, const system::hash_cptr& hash) NOEXCEPT;
    void handle_get_block_txid(const code& ec, interface::block_txid,
        uint8_t media, const system::hash_cptr& hash, uint32_t index) NOEXCEPT;
    void handle_get_block_height(const code& ec, interface::block_height,
        uint8_t media, uint32_t height) NOEXCEPT;
    void handle_get_blocks(const code& ec, interface::blocks,
        uint8_t media, std::optional<uint32_t> height) NOEXCEPT;
    void handle_get_tip_height(const code& ec, interface::tip_height,
        uint8_t media) NOEXCEPT;
    void handle_get_tip_hash(const code& ec, interface::tip_hash,
        uint8_t media) NOEXCEPT;

    void handle_get_mempool(const code& ec, interface::mempool,
        uint8_t media) NOEXCEPT;
    void handle_get_mempool_txids(const code& ec, interface::mempool_txids,
        uint8_t media) NOEXCEPT;
    void handle_get_mempool_recent(const code& ec, interface::mempool_recent,
        uint8_t media) NOEXCEPT;
    void handle_get_fee_estimates(const code& ec, interface::fee_estimates,
        uint8_t media) NOEXCEPT;

private:
    using media_type = network::http::media_type;
    static constexpr uint8_t text = to_value(media_type::text_plain);
    static constexpr uint8_t json = to_value(media_type::application_json);
    static constexpr uint8_t data = to_value(media_type::application_octet_stream);

    static bool takes_body(const std::string& method) NOEXCEPT;
    static void set_body(network::rpc::request_t& model,
        const std::string& body) NOEXCEPT;
    static void set_body(network::rpc::request_t& model,
        const system::json::value& body) NOEXCEPT;

    void handle_submit_tx(const code& ec, size_t link,
        const system::chain::transaction::cptr& tx,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_submit_tx(const code& ec,
        const system::chain::transaction::cptr& tx,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_submit_package(const code& ec, size_t index,
        const system::chain::transactions_cptr& txs,
        const gate_t::ptr& gate) NOEXCEPT;
    void get_package_states(const code& ec, size_t index,
        const system::chain::transactions_cptr& txs,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_submit_package(const code& ec,
        const node::pool_states_cptr& states, const code& status,
        size_t index, const system::chain::transactions_cptr& txs,
        const gate_t::ptr& gate) NOEXCEPT;

    bool to_key(system::hash_digest& out,
        const std::optional<system::hash_cptr>& hash,
        const std::optional<std::string>& address) NOEXCEPT;
    void get_address_txs(uint8_t media,
        const std::optional<system::hash_cptr>& hash,
        const std::optional<std::string>& address,
        const std::optional<system::hash_cptr>& last_seen, bool mempool,
        bool chain) NOEXCEPT;

    // Serializers.
    // ------------------------------------------------------------------------

    static std::string to_script_type(
        const system::chain::script& script) NOEXCEPT;
    system::json::object to_output(
        const system::chain::output& output) NOEXCEPT;
    system::json::object to_input(const system::chain::input& input,
        bool coinbase) NOEXCEPT;
    system::json::object to_status(const database::tx_link& link) NOEXCEPT;
    bool to_tx(system::json::object& out,
        const database::tx_link& link) NOEXCEPT;
    bool to_outspend(system::json::object& out,
        const system::hash_digest& hash, uint32_t index,
        const database::pool_states& states) NOEXCEPT;
    void send_tx(const database::tx_link& link, uint8_t media) NOEXCEPT;
    void complete_get_tx(const code& ec, const node::pool_states_cptr& states,
        const database::tx_link& link, uint8_t media,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_tx_status(const code& ec,
        const node::pool_states_cptr& states, const database::tx_link& link,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_tx_outspend(const code& ec,
        const node::pool_states_cptr& states, const system::hash_cptr& hash,
        uint32_t index, const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_tx_outspends(const code& ec,
        const node::pool_states_cptr& states, const system::hash_cptr& hash,
        uint32_t count, const gate_t::ptr& gate) NOEXCEPT;
    bool to_block(system::json::object& out,
        const database::header_link& link) NOEXCEPT;

    // Completion handlers (for asynchronous query).
    // ------------------------------------------------------------------------

    void do_get_address(const system::hash_digest& key,
        const std::optional<std::string>& address,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_receipts(const code& ec,
        const database::address_totals& chain, size_t chain_txs,
        const node::pool_receipts_cptr& receipts,
        const system::hash_digest& key,
        const std::optional<std::string>& address,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_get_totals(const code& ec,
        const database::address_totals& mempool, size_t txs,
        size_t confirmable,
        const database::address_totals& chain, size_t chain_txs,
        const system::hash_digest& key,
        const std::optional<std::string>& address,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_address(const code& ec,
        const database::address_totals& chain, size_t chain_txs,
        const database::address_totals& mempool, size_t mempool_txs,
        const system::hash_digest& key,
        const std::optional<std::string>& address,
        const gate_t::ptr& gate) NOEXCEPT;

    void do_get_address_txs(const system::hash_digest& key,
        const std::optional<system::hash_cptr>& last_seen, bool mempool,
        bool chain, const gate_t::ptr& gate) NOEXCEPT;
    void finish_get_address_txs(const code& ec,
        const node::pool_states_cptr& states,
        const std::shared_ptr<database::histories>& unconfirmed,
        const node::tx_links_cptr& links,
        const std::shared_ptr<database::histories>& confirmed,
        const std::optional<system::hash_cptr>& last_seen,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_address_txs(const code& ec,
        const database::histories& unconfirmed,
        const database::histories& confirmed,
        const std::optional<system::hash_cptr>& last_seen,
        const gate_t::ptr& gate) NOEXCEPT;

    void do_get_address_utxo(const system::hash_digest& key,
        const gate_t::ptr& gate) NOEXCEPT;
    void finish_get_address_utxo(const code& ec,
        const node::pool_states_cptr& states,
        const std::shared_ptr<database::unspent_outputs>& unspent,
        const std::shared_ptr<database::pending_outputs>& pending,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_address_utxo(const code& ec,
        const database::unspent_outputs& unspent,
        const gate_t::ptr& gate) NOEXCEPT;

    void handle_mempool(const code& ec, const node::fee_rates_cptr& rates,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_mempool(const code& ec,
        const node::fee_rates_cptr& rates, const gate_t::ptr& gate) NOEXCEPT;
    void handle_mempool_txids(const code& ec,
        const node::tx_links_cptr& links, const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_mempool_txids(const code& ec,
        const node::tx_links_cptr& links, const gate_t::ptr& gate) NOEXCEPT;
    void handle_mempool_recent(const code& ec,
        const node::tx_links_cptr& links, const gate_t::ptr& gate) NOEXCEPT;
    void handle_mempool_recent_states(const code& ec,
        const node::pool_states_cptr& states,
        const node::tx_links_cptr& links, const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_mempool_recent(const code& ec,
        const node::tx_links_cptr& links,
        const node::pool_states_cptr& states,
        const gate_t::ptr& gate) NOEXCEPT;
    bool send_closed(const code& ec) NOEXCEPT;

    using estimates_ptr = std::shared_ptr<system::json::object>;
    void next_estimate(size_t index, const estimates_ptr& estimates,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_estimate(const code& ec, uint64_t fee, size_t index,
        const estimates_ptr& estimates, const gate_t::ptr& gate) NOEXCEPT;
    void complete_estimate(const code& ec, uint64_t fee, size_t index,
        const estimates_ptr& estimates, const gate_t::ptr& gate) NOEXCEPT;
    // These are thread safe.
    const options_t& options_;
    std::atomic_bool stopping_{};
    const uint8_t p2kh_;
    const uint8_t p2sh_;
    const uint32_t flags_;
    const std::string witness_;

    // These are protected by strand.
    dispatcher dispatcher_{};
};

} // namespace server
} // namespace libbitcoin

#endif
