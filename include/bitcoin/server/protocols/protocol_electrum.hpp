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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_ELECTRUM_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_ELECTRUM_HPP

#include <map>
#include <bitcoin/server/channels/channels.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/interfaces.hpp>
#include <bitcoin/server/parsers/parsers.hpp>
#include <bitcoin/server/serializers/serializers.hpp>
#include <bitcoin/server/utilities/utilities.hpp>
#include <bitcoin/server/protocols/protocol_rpc.hpp>

namespace libbitcoin {
namespace server {

class BCS_API protocol_electrum
  : public protocol_rpc<interface::electrum>,
    protected network::tracker<protocol_electrum>
{
public:
    typedef std::shared_ptr<protocol_electrum> ptr;
    using rpc_interface = interface::electrum;
    using channel_t = channel_electrum;
    using options_t = channel_t::options_t;

    inline protocol_electrum(const auto& session,
        const network::channel::ptr& channel,
        const options_t& options) NOEXCEPT
      : protocol_rpc<interface::electrum>(session, channel, options),
        network::tracker<protocol_electrum>(session->log),
        options_(options),
        turbo_(session->database_settings().turbo),
        p2kh_(session->system_settings().prefix.p2kh),
        p2sh_(session->system_settings().prefix.p2sh),
        flags_(session->system_settings().flags()),
        witness_(session->system_settings().prefix.p2w),
        donate_(session->server_settings().wallet.donate_address.encoded()),
        ping_timer_(std::make_shared<network::deadline>(session->log,
            channel->strand())),
        channel_(std::dynamic_pointer_cast<channel_t>(channel)),
        notification_strand_(channel_->service().get_executor())
    {
    }

    void start() NOEXCEPT override;
    void stopping(const code& ec) NOEXCEPT override;

protected:
    void start_ping() NOEXCEPT;
    void handle_ping(const code& ec) NOEXCEPT;

    /// Terminal responder (attached last) for unclaimed methods.
    void handle_unclaimed(
        const network::rpc::request_t& request) NOEXCEPT override;

    /// Override to decorate the server.features response (see sparrow).
    virtual void add_features(
        network::rpc::object_t& features) const NOEXCEPT;

    /// Event handlers.
    virtual bool handle_chase(const code&, node::event_value) NOEXCEPT;

    /// Handlers (headers).
    void handle_blockchain_number_of_blocks_subscribe(const code& ec,
        rpc_interface::blockchain_number_of_blocks_subscribe) NOEXCEPT;
    void handle_blockchain_block_get_chunk(const code& ec,
        rpc_interface::blockchain_block_get_chunk, double index) NOEXCEPT;
    void handle_blockchain_block_get_header(const code& ec,
        rpc_interface::blockchain_block_get_header, double height) NOEXCEPT;
    void handle_blockchain_block_header(const code& ec,
        rpc_interface::blockchain_block_header, double height,
        double cp_height) NOEXCEPT;
    void handle_blockchain_block_headers(const code& ec,
        rpc_interface::blockchain_block_headers, double start_height,
        double count, double cp_height) NOEXCEPT;
    void handle_blockchain_headers_subscribe(const code& ec,
        rpc_interface::blockchain_headers_subscribe, bool raw) NOEXCEPT;

    /// Handlers (fees).
    void handle_blockchain_estimate_fee(const code& ec,
        rpc_interface::blockchain_estimate_fee, double number,
        const std::string& mode) NOEXCEPT;
    void handle_blockchain_relay_fee(const code& ec,
        rpc_interface::blockchain_relay_fee) NOEXCEPT;

    /// Handlers (outputs).
    void handle_blockchain_utxo_get_address(const code& ec,
        rpc_interface::blockchain_utxo_get_address,
        const std::string& tx_hash, double index) NOEXCEPT;
    void handle_blockchain_outpoint_get_status(const code& ec,
        rpc_interface::blockchain_outpoint_get_status,
        const std::string& tx_hash, double index,
        const std::string& spk_hint) NOEXCEPT;
    void handle_blockchain_outpoint_subscribe(const code& ec,
        rpc_interface::blockchain_outpoint_subscribe,
        const std::string& tx_hash, double index,
        const std::string& spk_hint) NOEXCEPT;
    void handle_blockchain_outpoint_unsubscribe(const code& ec,
        rpc_interface::blockchain_outpoint_unsubscribe,
        const std::string& tx_hash, double index) NOEXCEPT;

    /// Handlers (addresses).
    void handle_blockchain_address_get_balance(const code& ec,
        rpc_interface::blockchain_address_get_balance,
        const std::string& address) NOEXCEPT;
    void handle_blockchain_address_get_history(const code& ec,
        rpc_interface::blockchain_address_get_history,
        const std::string& address) NOEXCEPT;
    void handle_blockchain_address_get_mempool(const code& ec,
        rpc_interface::blockchain_address_get_mempool,
        const std::string& address) NOEXCEPT;
    void handle_blockchain_address_list_unspent(const code& ec,
        rpc_interface::blockchain_address_list_unspent,
        const std::string& address) NOEXCEPT;
    void handle_blockchain_address_subscribe(const code& ec,
        rpc_interface::blockchain_address_subscribe,
        const std::string& address) NOEXCEPT;

    /// Handlers (scripthash).
    void handle_blockchain_scripthash_get_balance(const code& ec,
        rpc_interface::blockchain_scripthash_get_balance,
        const std::string& scripthash) NOEXCEPT;
    void handle_blockchain_scripthash_get_history(const code& ec,
        rpc_interface::blockchain_scripthash_get_history,
        const std::string& scripthash) NOEXCEPT;
    void handle_blockchain_scripthash_get_mempool(const code& ec,
        rpc_interface::blockchain_scripthash_get_mempool,
        const std::string& scripthash) NOEXCEPT;
    void handle_blockchain_scripthash_list_unspent(const code& ec,
        rpc_interface::blockchain_scripthash_list_unspent,
        const std::string& scripthash) NOEXCEPT;
    void handle_blockchain_scripthash_subscribe(const code& ec,
        rpc_interface::blockchain_scripthash_subscribe,
        const std::string& scripthash) NOEXCEPT;
    void handle_blockchain_scripthash_unsubscribe(const code& ec,
        rpc_interface::blockchain_scripthash_unsubscribe,
        const std::string& scripthash) NOEXCEPT;

    /// Handlers (scriptpubkey).
    void handle_blockchain_scriptpubkey_get_balance(const code& ec,
        rpc_interface::blockchain_scriptpubkey_get_balance,
        const std::string& scriptpubkey) NOEXCEPT;
    void handle_blockchain_scriptpubkey_get_history(const code& ec,
        rpc_interface::blockchain_scriptpubkey_get_history,
        const std::string& scriptpubkey) NOEXCEPT;
    void handle_blockchain_scriptpubkey_get_mempool(const code& ec,
        rpc_interface::blockchain_scriptpubkey_get_mempool,
        const std::string& scriptpubkey) NOEXCEPT;
    void handle_blockchain_scriptpubkey_list_unspent(const code& ec,
        rpc_interface::blockchain_scriptpubkey_list_unspent,
        const std::string& scriptpubkey) NOEXCEPT;
    void handle_blockchain_scriptpubkey_subscribe(const code& ec,
        rpc_interface::blockchain_scriptpubkey_subscribe,
        const std::string& scriptpubkey) NOEXCEPT;
    void handle_blockchain_scriptpubkey_unsubscribe(const code& ec,
        rpc_interface::blockchain_scriptpubkey_unsubscribe,
        const std::string& scriptpubkey) NOEXCEPT;

    /// Handlers (transactions).
    void handle_blockchain_transaction_broadcast(const code& ec,
        rpc_interface::blockchain_transaction_broadcast,
        const std::string& raw_tx) NOEXCEPT;
    void handle_blockchain_transaction_broadcast_package(const code& ec,
        rpc_interface::blockchain_transaction_broadcast_package,
        const interface::value_t& raw_txs, bool verbose) NOEXCEPT;
    void handle_blockchain_transaction_get(const code& ec,
        rpc_interface::blockchain_transaction_get, const std::string& tx_hash,
        bool verbose) NOEXCEPT;
    void handle_blockchain_transaction_get_merkle(const code& ec,
        rpc_interface::blockchain_transaction_get_merkle,
        const std::string& tx_hash, double height) NOEXCEPT;
    void handle_blockchain_transaction_testmempoolaccept(const code& ec,
        rpc_interface::blockchain_transaction_testmempoolaccept,
        const interface::value_t& raw_txs) NOEXCEPT;
    void handle_blockchain_transaction_id_from_position(const code& ec,
        rpc_interface::blockchain_transaction_id_from_position, double height,
        double tx_pos, bool merkle) NOEXCEPT;

    /// Handlers (server).
    void handle_server_add_peer(const code& ec,
        rpc_interface::server_add_peer,
        const interface::object_t& features) NOEXCEPT;
    void handle_server_banner(const code& ec,
        rpc_interface::server_banner) NOEXCEPT;
    void handle_server_donation_address(const code& ec,
        rpc_interface::server_donation_address) NOEXCEPT;
    void handle_server_features(const code& ec,
        rpc_interface::server_features) NOEXCEPT;
    void handle_server_peers_subscribe(const code& ec,
        rpc_interface::server_peers_subscribe) NOEXCEPT;
    void handle_server_ping(const code& ec,
        rpc_interface::server_ping, double pong_len,
        const std::string& data) NOEXCEPT;

    /// Handlers (mempool).
    void handle_mempool_get_fee_histogram(const code& ec,
        rpc_interface::mempool_get_fee_histogram) NOEXCEPT;
    void handle_mempool_recent(const code& ec,
        rpc_interface::mempool_recent) NOEXCEPT;
    void handle_mempool_get_info(const code& ec,
        rpc_interface::mempool_get_info) NOEXCEPT;

protected:
    // Aliases (protected, as derived services build the same responses).
    using array_t = network::rpc::array_t;
    using object_t = network::rpc::object_t;

    using point = system::chain::point;
    using hash_digest = system::hash_digest;
    using history = database::history;
    using unspent_outputs = database::unspent_outputs;
    using histories = database::histories;
    using histories_ptr = std::shared_ptr<histories>;
    using unspent_outputs_ptr = std::shared_ptr<unspent_outputs>;
    using pending_outputs_ptr = std::shared_ptr<database::pending_outputs>;
    using cursor_t = database::height_link;
    using midstate = system::accumulator<system::sha256>;
    enum class notify_t { address, scripthash, scriptpubkey };

    // Subscription to address/scripthash/scruptpubkey.
    struct address_subscription final
    {
        notify_t type{};

        // An address subscription is notified by its address (1.0, 1.1).
        std::string address{};
        cursor_t cursor{};
        hash_digest status{};
        midstate accumulator{};
        uint64_t id{};
        bool confirmed{};
    };

    // History of a subscription not confirmed, pending pool state of its txs.
    struct address_pending final
    {
        hash_digest key{};
        uint64_t id{};
        bool confirmed{};
        midstate accumulator{};
        histories history{};
        database::tx_links unconfirmed{};
    };

    using address_pendings = std::vector<address_pending>;
    using address_pendings_ptr = std::shared_ptr<address_pendings>;

    // Subscription to outpoint.
    struct outpoint_subscription final
    {
        database::history outpoint{};
        database::histories spenders{};
        bool operator==(const outpoint_subscription& other) const NOEXCEPT
        {
            return outpoint == other.outpoint && spenders == other.spenders;
        }
    };

    // Outpoint tx and spender history, pending pool state of those not
    // confirmed.
    struct outpoint_pending final
    {
        point prevout{};
        histories outpoint{};
        histories spenders{};
        database::tx_links outpoint_unconfirmed{};
        database::tx_links spenders_unconfirmed{};
    };

    using outpoint_pendings = std::vector<outpoint_pending>;
    using outpoint_pendings_ptr = std::shared_ptr<outpoint_pendings>;

    /// Common implementation for block_header/s.
    void blockchain_block_headers(size_t starting, size_t quantity,
        size_t waypoint, bool single) NOEXCEPT;

    /// Common implementation for headers.subscribe and its notifications.
    bool get_header_value(system::json::value& out,
        const database::header_link& link, size_t height,
        bool raw) const NOEXCEPT;

    /// Completion handlers (for long-running or other async queries).
    /// -----------------------------------------------------------------------

    void get_balance(const hash_digest& hash) NOEXCEPT;
    void get_history(const hash_digest& hash, bool wrap=false) NOEXCEPT;
    void get_mempool(const hash_digest& hash, bool wrap=false) NOEXCEPT;
    void list_unspent(const hash_digest& hash, bool wrap=false) NOEXCEPT;

    void do_get_balance(const hash_digest& hash,
        const gate_t::ptr& gate) NOEXCEPT;
    void do_get_history(const hash_digest& hash, bool wrap,
        const gate_t::ptr& gate) NOEXCEPT;
    void do_get_mempool(const hash_digest& hash, bool wrap,
        const gate_t::ptr& gate) NOEXCEPT;
    void do_list_unspent(const hash_digest& hash, bool wrap,
        const gate_t::ptr& gate) NOEXCEPT;

    void complete_get_receipts(const code& ec, uint64_t confirmed,
        const node::pool_receipts_cptr& receipts,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_get_totals(const code& ec,
        const database::address_totals& totals, size_t txs,
        size_t confirmable, uint64_t confirmed,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_balance(const code& ec, uint64_t confirmed,
        int64_t unconfirmed, const gate_t::ptr& gate) NOEXCEPT;
    void finish_get_history(const code& ec,
        const node::pool_states_cptr& states, const histories_ptr& histories,
        const node::tx_links_cptr& unconfirmed, bool wrap,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_history(const code& ec, const histories_ptr& histories,
        bool wrap, const gate_t::ptr& gate) NOEXCEPT;
    void finish_list_unspent(const code& ec,
        const node::pool_states_cptr& states,
        const unspent_outputs_ptr& unspents,
        const pending_outputs_ptr& pending, bool wrap,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_list_unspent(const code& ec,
        const unspent_outputs_ptr& unspents, bool wrap,
        const gate_t::ptr& gate) NOEXCEPT;

    void handle_estimate_fee(const code& ec, uint64_t fee,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_estimate_fee(const code& ec, uint64_t fee,
        const gate_t::ptr& gate) NOEXCEPT;

    void handle_fee_histogram(const code& ec,
        const node::fee_rates_cptr& rates, const gate_t::ptr& gate) NOEXCEPT;
    void complete_fee_histogram(const code& ec,
        const node::fee_rates_cptr& rates, const gate_t::ptr& gate) NOEXCEPT;
    void handle_recent(const code& ec, const node::tx_links_cptr& links,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_recent_states(const code& ec,
        const node::pool_states_cptr& states,
        const node::tx_links_cptr& links, const gate_t::ptr& gate) NOEXCEPT;
    void complete_recent(const code& ec, const node::tx_links_cptr& links,
        const node::pool_states_cptr& states,
        const gate_t::ptr& gate) NOEXCEPT;

    void complete_transaction_get(const code& ec,
        const node::pool_states_cptr& states, const database::tx_link& link,
        bool verbose, const gate_t::ptr& gate) NOEXCEPT;
    void send_transaction(const database::tx_link& link, bool verbose) NOEXCEPT;

    /// Notification event handlers.
    /// -----------------------------------------------------------------------

    void do_height(node::header_t link) NOEXCEPT;
    void do_header(node::header_t link) NOEXCEPT;
    void do_outpoint(node::header_t link) NOEXCEPT;
    void do_scripthash(node::header_t link) NOEXCEPT;
    void do_reorganized(node::header_t link) NOEXCEPT;

    /// Address.
    /// -----------------------------------------------------------------------

    void scripthash_subscribe(const hash_digest& hash, notify_t type,
        const std::string& address={}) NOEXCEPT;
    void do_scripthash_subscribe(const hash_digest& hash, notify_t type,
        const std::string& address, const gate_t::ptr& gate) NOEXCEPT;
    void complete_scripthash_subscribe(const code& ec,
        const hash_digest& status, const gate_t::ptr& gate) NOEXCEPT;
    void scripthash_unsubscribe(const hash_digest& hash) NOEXCEPT;
    void do_scripthash_unsubscribe(const hash_digest& hash,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_scripthash_unsubscribe(bool found,
        const gate_t::ptr& gate) NOEXCEPT;
    void scripthash_notify(const hash_digest& status, const std::string& key,
        notify_t type) NOEXCEPT;

    void handle_scripthash_subscribe_states(const code& ec,
        const node::pool_states_cptr& states,
        const address_pendings_ptr& pendings,
        const gate_t::ptr& gate) NOEXCEPT;
    void finish_scripthash_subscribe(const code& ec,
        const node::pool_states_cptr& states,
        const address_pendings_ptr& pendings,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_scripthash_states(const code& ec,
        const node::pool_states_cptr& states,
        const address_pendings_ptr& pendings) NOEXCEPT;
    void finish_scripthash(const code& ec,
        const node::pool_states_cptr& states,
        const address_pendings_ptr& pendings) NOEXCEPT;

    code get_scripthash_history(address_pending& out,
        address_subscription& sub, const hash_digest& hash,
        size_t limit) NOEXCEPT;
    bool set_scripthash_status(address_subscription& sub,
        address_pending& pending,
        const database::pool_states& states) NOEXCEPT;

    /// Outpoint.
    /// -----------------------------------------------------------------------

    void do_outpoint_subscribe(const point& prevout,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_outpoint_subscribe(const code& ec,
        const outpoint_subscription& sub, const point& prevout,
        const gate_t::ptr& gate) NOEXCEPT;
    void do_outpoint_unsubscribe(const point& prevout,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_outpoint_unsubscribe(bool found,
        const gate_t::ptr& gate) NOEXCEPT;
    void outpoint_notify(const std::unique_ptr<interface::object_t>& status,
        const point& prevout) NOEXCEPT;

    void complete_outpoint_get_status(const code& ec,
        const node::pool_states_cptr& states,
        const outpoint_pendings_ptr& pendings,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_outpoint_subscribe_states(const code& ec,
        const node::pool_states_cptr& states,
        const outpoint_pendings_ptr& pendings, bool added,
        const gate_t::ptr& gate) NOEXCEPT;
    void finish_outpoint_subscribe(const code& ec,
        const node::pool_states_cptr& states,
        const outpoint_pendings_ptr& pendings, bool added,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_outpoint_states(const code& ec,
        const node::pool_states_cptr& states,
        const outpoint_pendings_ptr& pendings) NOEXCEPT;
    void finish_outpoint(const code& ec,
        const node::pool_states_cptr& states,
        const outpoint_pendings_ptr& pendings) NOEXCEPT;

    node::tx_links_cptr get_outpoint_history(outpoint_pendings& out,
        const point& prevout) const NOEXCEPT;
    static bool set_outpoint_history(outpoint_subscription& out,
        outpoint_pending& pending,
        const database::pool_states& states) NOEXCEPT;

    /// Utilities.
    /// -----------------------------------------------------------------------

    /// The negotiated version is at least the specified level.
    inline bool at_least(server::electrum::version version) const NOEXCEPT
    {
        return channel_->version() >= version;
    }

    /// Configuration options.
    inline const options_t& options() const NOEXCEPT
    {
        return options_;
    }

    /// Notifications require a full duplex transport.
    inline bool is_duplex() const NOEXCEPT
    {
        return channel_->websocket() || channel_->downgraded();
    }

    /// Running on the notification strand.
    inline bool notifying() const NOEXCEPT
    {
        return notification_strand_.running_in_this_thread();
    }

    /// Post to notification strand.
    template <class Derived, typename Method, typename... Args>
    inline auto notify(Method&& method, Args&&... args) NOEXCEPT
    {
        return network::io::post(notification_strand_,
            BIND_SAFE(BIND_SHARED(method, args)));
    }

private:
    // Transformations.
    static array_t transform(const unspent_outputs& unspents) NOEXCEPT;
    static array_t transform(const histories& histories) NOEXCEPT;
    static void write_status(midstate& accumulator,
        const history& history) NOEXCEPT;
    static bool is_valid_hint(const std::string& hint) NOEXCEPT;
    static std::string to_method_name(notify_t type) NOEXCEPT;
    static object_t to_outpoint_status(size_t output_height) NOEXCEPT;
    static object_t to_outpoint_status(size_t output_height,
        const history& history) NOEXCEPT;
    static object_t to_outpoint_status(
        const outpoint_subscription& sub) NOEXCEPT;
    static bool is_lost(const histories& from,
        const histories& to) NOEXCEPT;
    std::unique_ptr<object_t> make_status(
        size_t output_height) const NOEXCEPT;
    std::unique_ptr<object_t> make_status(size_t output_height,
        const history& history) const NOEXCEPT;

    // Compute server.features.hosts value from config.
    object_t self_hosts() const NOEXCEPT;
    array_t more_hosts() const NOEXCEPT;

    // Convert between legacy bitcoin payment address and scripthash.
    hash_digest extract_scripthash(const std::string& address) const NOEXCEPT;
    system::wallet::payment_address extract_address(
        const system::chain::script& script) const NOEXCEPT;

    // Submit a transaction to the tx chaser, which archives and relays it.
    void handle_submit_tx(const code& ec, size_t link,
        const system::chain::transaction::cptr& tx,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_submit_tx(const code& ec,
        const system::chain::transaction::cptr& tx,
        const gate_t::ptr& gate) NOEXCEPT;

    void handle_test_package(const code& ec, size_t index,
        const system::chain::transactions_cptr& txs,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_test_package(const code& ec,
        const system::chain::transactions_cptr& txs,
        const gate_t::ptr& gate) NOEXCEPT;

    void handle_submit_package(const code& ec, size_t index,
        const system::chain::transactions_cptr& txs,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_submit_package(const code& ec, size_t index,
        const system::chain::transactions_cptr& txs,
        const gate_t::ptr& gate) NOEXCEPT;

    static network::rpc::value_t wrapped(array_t&& out,
        const network::rpc::string_t& key, bool wrap) NOEXCEPT;

    // These are thread safe.
    const options_t& options_;
    const bool turbo_;
    const uint8_t p2kh_;
    const uint8_t p2sh_;
    const uint32_t flags_;
    const std::string witness_;
    const std::string donate_;
    network::deadline::ptr ping_timer_;
    std::atomic_bool subscribed_height_{};
    std::atomic_bool subscribed_header_{};
    std::atomic_bool subscribed_raw_header_{};
    std::atomic_bool subscribed_address_{};
    std::atomic_bool subscribed_outpoint_{};
    std::atomic_bool queued_address_{};
    std::atomic_bool queued_outpoint_{};

    // This is mostly thread safe, and used in a thread safe manner.
    const channel_t::ptr channel_;

    // This is thread safe, uses network threadpool.
    network::io::strand notification_strand_;

    // These are protected by notification strand.
    std::map<point, outpoint_subscription> outpoint_subscriptions_{};
    std::map<hash_digest, address_subscription> address_subscriptions_{};
    uint64_t address_subscription_id_{};

protected:
    // This is thread safe.
    std::atomic_bool stopping_{};
};

} // namespace server
} // namespace libbitcoin

#endif
