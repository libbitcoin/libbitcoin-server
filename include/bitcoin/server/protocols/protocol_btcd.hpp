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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_BTCD_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_BTCD_HPP

#include <atomic>
#include <map>
#include <set>
#include <bitcoin/server/channels/channels.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/interfaces.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind.hpp>

namespace libbitcoin {
namespace server {
namespace btcd
{
    /// Three part release number (major.minor.patch).
    struct release
    {
        uint32_t major;
        uint32_t minor;
        uint32_t patch;
    };

    /// Btcd release and json-rpc api presented from interface version.
    struct presentation
    {
        bitcoind::version since;
        release btcd;
        release api;
    };

    /// Presentations, ascending by interface version.
    inline constexpr std::array presentations
    {
        presentation{ bitcoind::version::v30_0, { 0, 26, 2 }, { 1, 3, 0 } }
    };

    /// Presentation of interface version.
    constexpr const presentation& presented(bitcoind::version value) NOEXCEPT
    {
        auto found = presentations.begin();
        for (auto it = found; it != presentations.end(); ++it)
            if (it->since <= value)
                found = it;

        return *found;
    }

    /// Dotted form of release (major.minor.patch).
    inline std::string to_string(const release& value) NOEXCEPT
    {
        return std::to_string(value.major) + "." +
            std::to_string(value.minor) + "." +
            std::to_string(value.patch);
    }

    /// Btcd encoding of release (1'000'000 major, 10'000 minor, 100 patch).
    constexpr uint32_t to_number(const release& value) NOEXCEPT
    {
        return 1'000'000 * value.major + 10'000 * value.minor +
            100 * value.patch;
    }
} // namespace btcd

/// btcd interface, added to the inherited bitcoind interface.
class BCS_API protocol_btcd
  : public server::protocol_bitcoind,
    protected network::tracker<protocol_btcd>
{
public:
    // Replace base class channel_t (authenticate authorizes in-band).
    using channel_t = channel_btcd;

    // Replace base class options_t (btcd settings derive bitcoind settings).
    using options_t = settings::btcd_server;

    typedef std::shared_ptr<protocol_btcd> ptr;
    using btcd_interface = interface::btcd;
    using btcd_dispatcher = network::rpc::dispatcher<btcd_interface>;

    inline protocol_btcd(const auto& session,
        const network::channel::ptr& channel,
        const options_t& options) NOEXCEPT
      : server::protocol_bitcoind(session, channel, options),
        network::tracker<protocol_btcd>(session->log),
        btcd_options_(options),
        turbo_(session->database_settings().turbo),
        notification_strand_(channel->service().get_executor())
    {
    }

    void start() NOEXCEPT override;
    void stopping(const code& ec) NOEXCEPT override;

protected:
    /// Dispatch.
    void handle_receive_post(const code& ec,
        const post::cptr& post) NOEXCEPT override;
    void dispatch_websocket(
        const network::http::request& request) NOEXCEPT override;
    code to_parameter_error(const code& ec) const NOEXCEPT override;

    /// Handlers (administrative).
    void handle_authenticate(const code& ec, btcd_interface::authenticate,
        const std::string& username, const std::string& passphrase) NOEXCEPT;
    void handle_session(const code& ec, btcd_interface::session) NOEXCEPT;

    /// Handlers (getters).
    void handle_estimate_fee(const code& ec, btcd_interface::estimate_fee,
        double numblocks) NOEXCEPT;
    void handle_get_best_block(const code& ec,
        btcd_interface::get_best_block) NOEXCEPT;
    void handle_get_block_chain_info(const code& ec,
        btcd_interface::get_block_chain_info) NOEXCEPT;
    void handle_get_cfilter(const code& ec, btcd_interface::get_cfilter,
        const std::string& hash, double filtertype) NOEXCEPT;
    void handle_get_cfilter_header(const code& ec,
        btcd_interface::get_cfilter_header, const std::string& hash,
        double filtertype) NOEXCEPT;
    void handle_get_current_net(const code& ec,
        btcd_interface::get_current_net) NOEXCEPT;
    void handle_get_difficulty(const code& ec,
        btcd_interface::get_difficulty) NOEXCEPT;
    void handle_get_headers(const code& ec, btcd_interface::get_headers,
        const network::rpc::array_t& blocklocators,
        const std::string& hashstop) NOEXCEPT;
    void handle_get_info(const code& ec, btcd_interface::get_info) NOEXCEPT;
    void handle_get_net_totals(const code& ec,
        btcd_interface::get_net_totals) NOEXCEPT;
    void do_send_net_totals(const code& ec, uint64_t sent,
        uint64_t received, const gate_t::ptr& gate) NOEXCEPT;
    void handle_node(const code& ec, btcd_interface::node,
        const std::string& subcmd, const std::string& target,
        const std::string& connectsubcmd) NOEXCEPT;
    void handle_stopped(const code& ec, const gate_t::ptr& gate) NOEXCEPT;
    void do_send_stopped(const code& ec, const gate_t::ptr& gate) NOEXCEPT;
    void handle_search_raw_transactions(const code& ec,
        btcd_interface::search_raw_transactions, const std::string& address,
        double verbose, double skip, double count, double prevouts,
        bool reverse, const network::rpc::array_t& filteraddrs) NOEXCEPT;
    void handle_version(const code& ec, btcd_interface::version) NOEXCEPT;
    void handle_generate(const code& ec, btcd_interface::generate,
        double numblocks) NOEXCEPT;
    void handle_get_generate(const code& ec,
        btcd_interface::get_generate) NOEXCEPT;
    void handle_get_hashes_per_sec(const code& ec,
        btcd_interface::get_hashes_per_sec) NOEXCEPT;
    void handle_set_generate(const code& ec, btcd_interface::set_generate,
        bool generate, double genproclimit) NOEXCEPT;

    /// Handlers (subscription).
    void handle_notify_blocks(const code& ec,
        btcd_interface::notify_blocks) NOEXCEPT;
    void handle_stop_notify_blocks(const code& ec,
        btcd_interface::stop_notify_blocks) NOEXCEPT;
    void handle_notify_new_transactions(const code& ec,
        btcd_interface::notify_new_transactions, bool verbose) NOEXCEPT;
    void handle_stop_notify_new_transactions(const code& ec,
        btcd_interface::stop_notify_new_transactions) NOEXCEPT;

    /// Handlers (filters).
    void handle_load_tx_filter(const code& ec,
        btcd_interface::load_tx_filter, bool reload,
        const std::optional<network::rpc::value_t>& addresses,
        const std::optional<network::rpc::value_t>& outpoints) NOEXCEPT;
    void handle_rescan_blocks(const code& ec,
        btcd_interface::rescan_blocks,
        const std::optional<network::rpc::value_t>& blockhashes) NOEXCEPT;

    /// Handlers (deprecated).
    void handle_notify_received(const code& ec,
        btcd_interface::notify_received,
        const std::optional<network::rpc::value_t>& addresses) NOEXCEPT;
    void handle_stop_notify_received(const code& ec,
        btcd_interface::stop_notify_received,
        const std::optional<network::rpc::value_t>& addresses) NOEXCEPT;
    void handle_notify_spent(const code& ec,
        btcd_interface::notify_spent,
        const std::optional<network::rpc::value_t>& outpoints) NOEXCEPT;
    void handle_stop_notify_spent(const code& ec,
        btcd_interface::stop_notify_spent,
        const std::optional<network::rpc::value_t>& outpoints) NOEXCEPT;
    void handle_rescan(const code& ec, btcd_interface::rescan,
        const std::string& beginblock,
        const std::optional<network::rpc::value_t>& addresses,
        const std::optional<network::rpc::value_t>& outpoints,
        const std::string& endblock) NOEXCEPT;

    /// Event handlers.
    bool handle_chase(const code& ec, node::event_value value) NOEXCEPT;

    /// Estimate completion (node strand to channel strand).
    void handle_estimate(const code& ec, uint64_t fee,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_estimate(const code& ec, uint64_t fee,
        const gate_t::ptr& gate) NOEXCEPT;

    /// Sender (server push, no id).
    void send_notification(const std::string& method,
        network::rpc::array_t&& params) NOEXCEPT;

protected:
    using point = system::chain::point;
    using hash_digest = system::hash_digest;
    using header_cptr = system::chain::header::cptr;
    using hashes_ptr = std::shared_ptr<system::hashes>;
    using array_ptr = std::shared_ptr<network::rpc::array_t>;
    using text_ptr = std::shared_ptr<std::string>;
    using legacy_ptr = std::shared_ptr<std::vector<network::rpc::array_t>>;
    using notification = std::pair<std::string, network::rpc::array_t>;
    using notifications = std::vector<notification>;
    using notifications_ptr = std::shared_ptr<notifications>;
    using history = database::history;
    using histories = database::histories;
    using pending_histories = std::vector<std::pair<histories,
        database::tx_links>>;
    using cursor_t = database::height_link;

    struct address_watch final
    {
        cursor_t cursor{};
    };

    struct outpoint_watch final
    {
        database::histories spenders{};
    };

    /// Completion handlers (for long-running or other async queries).
    /// -----------------------------------------------------------------------

    void do_load_tx_filter(bool reload, const system::hashes& keys,
        const system::chain::points& points,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_load_tx_filter(const code& ec,
        const gate_t::ptr& gate) NOEXCEPT;

    void do_notify_received(const system::hashes& keys,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_notify_received(const code& ec,
        const gate_t::ptr& gate) NOEXCEPT;
    void do_stop_notify_received(const system::hashes& keys) NOEXCEPT;

    void do_notify_spent(const system::chain::points& points,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_notify_spent(const code& ec,
        const gate_t::ptr& gate) NOEXCEPT;
    void do_stop_notify_spent(const system::chain::points& points) NOEXCEPT;

    void do_rescan_blocks(const hashes_ptr& hashes,
        const gate_t::ptr& gate) NOEXCEPT;
    void do_rescan_watches(const hashes_ptr& hashes,
        const system::hashes& keys, const system::chain::points& points,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_rescan_blocks(const code& ec,
        const array_ptr& discovered, const gate_t::ptr& gate) NOEXCEPT;

    void do_rescan(const system::hashes& keys,
        const system::chain::points& points, size_t begin, size_t end,
        const database::header_link& last, const gate_t::ptr& gate) NOEXCEPT;
    void complete_rescan(const code& ec, const notifications_ptr& found,
        const array_ptr& finished, const gate_t::ptr& gate) NOEXCEPT;

    void do_search_raw_transactions(const system::hashes& keys, bool verbose,
        size_t skip, size_t count, bool prevouts, bool reverse,
        const std::set<std::string>& filter,
        const gate_t::ptr& gate) NOEXCEPT;
    void finish_search_raw_transactions(const code& ec,
        const node::pool_states_cptr& states,
        const std::shared_ptr<database::tx_links>& confirmed,
        const std::shared_ptr<pending_histories>& pending, bool verbose,
        size_t skip, size_t count, bool prevouts, bool reverse,
        const std::set<std::string>& filter,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_search_raw_transactions(const code& ec,
        const array_ptr& found, const gate_t::ptr& gate) NOEXCEPT;

    /// Notification event handlers.
    /// -----------------------------------------------------------------------

    void do_connected(node::header_t link) NOEXCEPT;
    void do_disconnected(node::header_t link) NOEXCEPT;
    void do_transaction(node::transaction_t link) NOEXCEPT;
    void handle_transaction_states(const code& ec,
        const node::pool_states_cptr& states,
        const database::tx_link& link) NOEXCEPT;
    void finish_transaction(const code& ec,
        const node::pool_states_cptr& states,
        const database::tx_link& link) NOEXCEPT;
    void publish_transaction(const database::tx_link& link) NOEXCEPT;
    void notify_connected(const header_cptr& header, size_t height,
        const array_ptr& txs, const legacy_ptr& received,
        const legacy_ptr& redeemed) NOEXCEPT;
    void notify_disconnected(const header_cptr& header,
        size_t height) NOEXCEPT;
    void notify_transaction(bool verbose, const array_ptr& params) NOEXCEPT;
    void notify_pool(const text_ptr& tx, bool relevant, bool redeemed,
        bool received) NOEXCEPT;

    /// Utilities.
    /// -----------------------------------------------------------------------
    using matched_txs = std::map<size_t, database::tx_link>;
    using matches = std::map<size_t, matched_txs>;
    using sizes = std::set<size_t>;

    code match_filters(network::rpc::array_t& out, size_t height,
        const sizes& heights) NOEXCEPT;
    code match_receives(std::vector<network::rpc::array_t>& out,
        const header_cptr& header, size_t height,
        const sizes& heights) NOEXCEPT;
    code match_spends(std::vector<network::rpc::array_t>& out,
        const header_cptr& header, size_t height,
        const sizes& heights) NOEXCEPT;

    code match_addresses(matches& out, address_watch& sub,
        const hash_digest& key, const sizes& heights) NOEXCEPT;
    database::histories get_confirmed_spenders(
        const system::chain::point& prevout) const NOEXCEPT;
    void match_outpoints(matches& out, outpoint_watch& sub,
        const point& prevout, const sizes& heights) NOEXCEPT;
    bool serialize_matches(network::rpc::array_t& out,
        const matched_txs& txs) NOEXCEPT;

    // Posts txaccepted or txacceptedverbose for a pool tx.
    void post_accepted(const system::chain::transaction& tx,
        const database::tx_link& link) NOEXCEPT;

    // Pool tx notifications, without block details.
    code match_pool(const system::chain::transaction& tx,
        const database::tx_link& link) NOEXCEPT;
    bool is_filtered(const system::chain::transaction& tx) const NOEXCEPT;
    bool is_redeeming(const system::chain::transaction& tx) const NOEXCEPT;

    // Base16 of the tx as stored, with witness.
    bool get_tx_text(std::string& out,
        const database::tx_link& link) const NOEXCEPT;

    /// Legacy (notifyreceived/notifyspent) individual notifications.
    /// -----------------------------------------------------------------------

    // Arms a one-shot spent-watch on each output a receive watch matched.
    code arm_spent_watches(bool& paid, const system::chain::transaction& tx,
        const hash_digest& hash) NOEXCEPT;

    // Drops the channel on auto-armed spent-watch overflow.
    void complete_overflow(const code& ec) NOEXCEPT;

    // Builds [txHex, blockDetails] params for a recvtx/redeemingtx.
    network::rpc::array_t serialize_legacy(std::string&& tx,
        const header_cptr& header, size_t height, size_t position) NOEXCEPT;

    // Combined DoS budget across all watch-list maps.
    size_t watch_count() const NOEXCEPT;

private:
    template <class Derived, typename Method, typename... Args>
    inline void btcd_subscribe(Method&& method, Args&&... args) NOEXCEPT
    {
        btcd_dispatcher_.subscribe(BIND_SHARED(method, args));
    }

    // Post to notification strand.
    template <class Derived, typename Method, typename... Args>
    inline auto notify(Method&& method, Args&&... args) NOEXCEPT
    {
        return network::io::post(notification_strand_,
            BIND_SAFE(BIND_SHARED(method, args)));
    }

    /// Configuration options of the btcd service.
    inline const options_t& btcd_options() const NOEXCEPT
    {
        return btcd_options_;
    }

    // These are thread safe.
    const options_t& btcd_options_;
    const bool turbo_;
    std::atomic_bool stopping_{};
    std::atomic_bool subscribed_blocks_{};
    std::atomic_bool subscribed_transactions_{};
    std::atomic_bool verbose_transactions_{};

    // Set once a legacy watch arms, so handle_chase posts do_connected
    // even without notifyblocks (unlike loadtxfilter, not required here).
    std::atomic_bool watching_legacy_{};

    // Set while a loadtxfilter filter is loaded, so handle_chase posts
    // do_transaction for relevanttxaccepted.
    std::atomic_bool filtering_{};

    // This is protected by strand.
    btcd_dispatcher btcd_dispatcher_{};

    // This is thread safe, uses network threadpool.
    network::io::strand notification_strand_;

    // These are protected by notification strand.
    std::map<point, outpoint_watch> outpoint_watches_{};
    std::map<hash_digest, address_watch> address_watches_{};

    // Legacy (notifyreceived/notifyspent) watches: notifyspent (explicit or
    // auto-armed) is one-shot, kept separate from loadtxfilter's permanent maps.
    std::map<hash_digest, address_watch> receive_watches_{};
    std::map<point, outpoint_watch> spent_watches_{};
};

} // namespace server
} // namespace libbitcoin

#endif
