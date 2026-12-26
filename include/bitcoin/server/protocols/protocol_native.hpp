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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_NATIVE_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_NATIVE_HPP

#include <atomic>
#include <optional>
#include <unordered_set>
#include <bitcoin/server/channels/channels.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/interfaces.hpp>
#include <bitcoin/server/protocols/protocol_html.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

class BCS_API protocol_native
  : public protocol_html,
    protected network::tracker<protocol_native>
{
public:
    typedef std::shared_ptr<protocol_native> ptr;
    using options_t = server::settings::native_server;
    using interface = server::interface::native;
    using dispatcher = network::rpc::dispatcher<interface>;

    inline protocol_native(const auto& session,
        const network::channel::ptr& channel,
        const options_t& options) NOEXCEPT
      : protocol_html(session, channel, options),
        network::tracker<protocol_native>(session->log),
        options_(options),
        notification_strand_(channel->service().get_executor()),
        turbo_(session->database_settings().turbo)
    {
    }

    void start() NOEXCEPT override;
    void stopping(const code& ec) NOEXCEPT override;

protected:
    /// Configured native service options.
    inline const options_t& options() const NOEXCEPT
    {
        return options_;
    }

    template <class Derived, typename Method, typename... Args>
    inline void subscribe(Method&& method, Args&&... args) NOEXCEPT
    {
        dispatcher_.subscribe(BIND_SHARED(method, args));
    }

    /// The http verbs allowed for the target of the request.
    std::string allowed(
        const network::http::request& request) const NOEXCEPT override;

    /// Message handlers by http method.
    void handle_receive_post(const code& ec,
        const network::http::method::post::cptr& post) NOEXCEPT override;

    /// Dispatch.
    bool try_dispatch_object(
        const network::http::request& request) NOEXCEPT override;
    void dispatch_websocket(
        const network::http::request& request) NOEXCEPT override;

    /// True if the request resolves to html media (a page request).
    bool is_page_request(
        const network::http::request& request) const NOEXCEPT;

    /// Senders.
    using protocol_html::send_not_found;
    void send_not_found(
        const network::http::request& request) NOEXCEPT override;
    virtual void send_rejected(const code& reason) NOEXCEPT;

    /// True if the configuration presents the admin section.
    virtual bool administrative() const NOEXCEPT;


    /// Event handlers.
    /// -----------------------------------------------------------------------

    virtual bool handle_chase(const code&, node::event_value) NOEXCEPT;

    /// Interface handlers.
    /// -----------------------------------------------------------------------

    void handle_get_configuration(const code& ec, interface::configuration,
        uint8_t version, uint8_t media) NOEXCEPT;

    void handle_get_top(const code& ec, interface::top,
        uint8_t version, uint8_t media) NOEXCEPT;
    void handle_get_top_subscribe(const code& ec, interface::top_subscribe,
        uint8_t version, uint8_t media, bool stop) NOEXCEPT;
    void handle_get_top_chain(const code& ec, interface::top_chain,
        uint8_t version, uint8_t media, bool candidate) NOEXCEPT;
    void handle_get_top_height(const code& ec, interface::top_height,
        uint8_t version, uint8_t media, bool candidate) NOEXCEPT;

    void handle_get_block(const code& ec, interface::block,
        uint8_t version, uint8_t media, std::optional<system::hash_cptr> hash,
        std::optional<uint32_t> height, bool witness, bool candidate) NOEXCEPT;
    void handle_get_block_header(const code& ec, interface::block_header,
        uint8_t version, uint8_t media, std::optional<system::hash_cptr> hash,
        std::optional<uint32_t> height, bool candidate) NOEXCEPT;
    void handle_get_block_header_context(const code& ec,
        interface::block_header_context, uint8_t version, uint8_t media,
        std::optional<system::hash_cptr> hash, std::optional<uint32_t> height,
        bool candidate) NOEXCEPT;
    void handle_get_block_details(const code& ec, interface::block_details,
        uint8_t version, uint8_t media, std::optional<system::hash_cptr> hash,
        std::optional<uint32_t> height, bool candidate) NOEXCEPT;
    void handle_get_block_txs(const code& ec, interface::block_txs,
        uint8_t version, uint8_t media, std::optional<system::hash_cptr> hash,
        std::optional<uint32_t> height, bool candidate) NOEXCEPT;
    void handle_get_block_txs_details(const code& ec,
        interface::block_txs_details, uint8_t version, uint8_t media,
        std::optional<system::hash_cptr> hash, std::optional<uint32_t> height,
        bool candidate) NOEXCEPT;
    void handle_get_block_filter(const code& ec, interface::block_filter,
        uint8_t version, uint8_t media, uint8_t type,
        std::optional<system::hash_cptr> hash,
        std::optional<uint32_t> height, bool candidate) NOEXCEPT;
    void handle_get_block_filter_hash(const code& ec,
        interface::block_filter_hash, uint8_t version, uint8_t media,
        uint8_t type, std::optional<system::hash_cptr> hash,
        std::optional<uint32_t> height, bool candidate) NOEXCEPT;
    void handle_get_block_filter_header(const code& ec,
        interface::block_filter_header, uint8_t version, uint8_t media,
        uint8_t type, std::optional<system::hash_cptr> hash,
        std::optional<uint32_t> height, bool candidate) NOEXCEPT;
    void handle_get_block_tx(const code& ec, interface::block_tx,
        uint8_t version, uint8_t media, uint32_t position,
        std::optional<system::hash_cptr> hash,
        std::optional<uint32_t> height, bool witness, bool candidate) NOEXCEPT;
    void handle_get_block_tx_input_script(const code& ec,
        interface::block_tx_input_script, uint8_t version, uint8_t media,
        uint32_t position, uint32_t index,
        std::optional<system::hash_cptr> hash,
        std::optional<uint32_t> height, bool candidate) NOEXCEPT;
    void handle_get_block_tx_output_script(const code& ec,
        interface::block_tx_output_script, uint8_t version, uint8_t media,
        uint32_t position, uint32_t index,
        std::optional<system::hash_cptr> hash,
        std::optional<uint32_t> height, bool candidate) NOEXCEPT;
    void handle_get_block_subscribe(const code& ec, interface::block_subscribe,
        uint8_t version, uint8_t media, bool stop) NOEXCEPT;

    void handle_get_tx(const code& ec, interface::tx,
        uint8_t version, uint8_t media, const system::hash_cptr& hash,
        bool witness) NOEXCEPT;
    void handle_get_tx_header(const code& ec, interface::tx_header,
        uint8_t version, uint8_t media,
        const system::hash_cptr& hash) NOEXCEPT;
    void handle_get_tx_details(const code& ec, interface::tx_details,
        uint8_t version, uint8_t media,
        const system::hash_cptr& hash) NOEXCEPT;
    void handle_get_tx_subscribe(const code& ec, interface::tx_subscribe,
        uint8_t version, uint8_t media, bool stop) NOEXCEPT;
    void handle_post_tx_broadcast(const code& ec, interface::tx_broadcast,
        uint8_t version, uint8_t media,
        const system::chain::transaction::cptr& tx) NOEXCEPT;
    void handle_post_tx_test(const code& ec, interface::tx_test,
        uint8_t version, uint8_t media,
        const system::chain::transaction::cptr& tx) NOEXCEPT;

    void handle_get_inputs(const code& ec, interface::inputs,
        uint8_t version, uint8_t media, const system::hash_cptr& hash,
        bool witness) NOEXCEPT;
    void handle_get_input(const code& ec, interface::input,
        uint8_t version, uint8_t media, const system::hash_cptr& hash,
        uint32_t index, bool witness) NOEXCEPT;
    void handle_get_input_script(const code& ec, interface::input_script,
        uint8_t version, uint8_t media, const system::hash_cptr& hash,
        uint32_t index) NOEXCEPT;
    void handle_get_input_witness(const code& ec, interface::input_witness,
        uint8_t version, uint8_t media, const system::hash_cptr& hash,
        uint32_t index) NOEXCEPT;

    void handle_get_outputs(const code& ec, interface::outputs,
        uint8_t version, uint8_t media,
        const system::hash_cptr& hash) NOEXCEPT;
    void handle_get_output(const code& ec, interface::output,
        uint8_t version, uint8_t media, const system::hash_cptr& hash,
        uint32_t index) NOEXCEPT;
    void handle_get_output_script(const code& ec, interface::output_script,
        uint8_t version, uint8_t media, const system::hash_cptr& hash,
        uint32_t index) NOEXCEPT;
    void handle_get_output_spender(const code& ec, interface::output_spender,
        uint8_t version, uint8_t media, const system::hash_cptr& hash,
        uint32_t index) NOEXCEPT;
    void handle_get_output_spenders(const code& ec, interface::output_spenders,
        uint8_t version, uint8_t media, const system::hash_cptr& hash,
        uint32_t index) NOEXCEPT;
    void handle_get_output_subscribe(const code& ec,
        interface::output_subscribe, uint8_t version, uint8_t media,
        const system::hash_cptr& hash, uint32_t index, bool stop) NOEXCEPT;

    void handle_get_address(const code& ec, interface::address,
        uint8_t version, uint8_t media, const system::hash_cptr& hash,
        bool turbo) NOEXCEPT;
    void handle_get_address_confirmed(const code& ec,
        interface::address_confirmed, uint8_t version, uint8_t media,
        const system::hash_cptr& hash, bool turbo) NOEXCEPT;
    void handle_get_address_unconfirmed(const code& ec,
        interface::address_unconfirmed, uint8_t version, uint8_t media,
        const system::hash_cptr& hash, bool turbo) NOEXCEPT;
    void handle_get_address_balance(const code& ec,
        interface::address_balance, uint8_t version, uint8_t media,
        const system::hash_cptr& hash, bool turbo) NOEXCEPT;
    void handle_get_address_subscribe(const code& ec,
        interface::address_subscribe, uint8_t version, uint8_t media,
        const system::hash_cptr& hash, bool turbo, bool stop) NOEXCEPT;

    void handle_get_account(const code& ec, interface::account,
        uint8_t version, uint8_t media, const std::string& descriptor,
        uint32_t gap, bool turbo) NOEXCEPT;
    void handle_get_account_confirmed(const code& ec,
        interface::account_confirmed, uint8_t version, uint8_t media,
        const std::string& descriptor, uint32_t gap, bool turbo) NOEXCEPT;
    void handle_get_account_unconfirmed(const code& ec,
        interface::account_unconfirmed, uint8_t version, uint8_t media,
        const std::string& descriptor, uint32_t gap, bool turbo) NOEXCEPT;
    void handle_get_account_balance(const code& ec,
        interface::account_balance, uint8_t version, uint8_t media,
        const std::string& descriptor, uint32_t gap, bool turbo) NOEXCEPT;
    void handle_get_account_subscribe(const code& ec,
        interface::account_subscribe, uint8_t version, uint8_t media,
        const std::string& descriptor, uint32_t gap, bool turbo,
        bool stop) NOEXCEPT;

    void handle_get_template(const code& ec, interface::template_,
        uint8_t version, uint8_t media, uint32_t height) NOEXCEPT;
    void handle_get_template_txs(const code& ec, interface::template_txs,
        uint8_t version, uint8_t media, uint32_t height) NOEXCEPT;
    void handle_get_template_txs_details(const code& ec,
        interface::template_txs_details, uint8_t version, uint8_t media,
        uint32_t height) NOEXCEPT;
    void handle_get_template_subscribe(const code& ec,
        interface::template_subscribe, uint8_t version, uint8_t media,
        bool stop) NOEXCEPT;
    void handle_get_fees(const code& ec, interface::fees,
        uint8_t version, uint8_t media) NOEXCEPT;
    void handle_get_fees_recommended(const code& ec,
        interface::fees_recommended, uint8_t version, uint8_t media) NOEXCEPT;
    void handle_get_retarget(const code& ec, interface::retarget,
        uint8_t version, uint8_t media) NOEXCEPT;

    void handle_get_headers(const code& ec, interface::headers,
        uint8_t version, uint8_t media) NOEXCEPT;
    void handle_get_headers_confirmed(const code& ec,
        interface::headers_confirmed, uint8_t version,
        uint8_t media) NOEXCEPT;
    void handle_get_headers_candidate(const code& ec,
        interface::headers_candidate, uint8_t version,
        uint8_t media) NOEXCEPT;
    void handle_get_headers_top(const code& ec, interface::headers_top,
        uint8_t version, uint8_t media) NOEXCEPT;

    void handle_get_txs(const code& ec, interface::txs,
        uint8_t version, uint8_t media) NOEXCEPT;
    void handle_get_txs_details(const code& ec, interface::txs_details,
        uint8_t version, uint8_t media) NOEXCEPT;
    void handle_get_txs_confirmed(const code& ec, interface::txs_confirmed,
        uint8_t version, uint8_t media) NOEXCEPT;
    void handle_get_txs_confirmed_details(const code& ec,
        interface::txs_confirmed_details, uint8_t version,
        uint8_t media) NOEXCEPT;
    void handle_get_txs_unconfirmed(const code& ec,
        interface::txs_unconfirmed, uint8_t version, uint8_t media) NOEXCEPT;
    void handle_get_txs_unconfirmed_details(const code& ec,
        interface::txs_unconfirmed_details, uint8_t version,
        uint8_t media) NOEXCEPT;

    void handle_post_faucet(const code& ec, interface::faucet,
        uint8_t version, uint8_t media, const std::string& payee) NOEXCEPT;
    void handle_get_faucet_balance(const code& ec, interface::faucet_balance,
        uint8_t version, uint8_t media) NOEXCEPT;

protected:
    using media_type = network::http::media_type;

    /// Notification event handlers.
    /// -----------------------------------------------------------------------
    void do_top(media_type media) NOEXCEPT;
    void do_block(node::header_t link, media_type media) NOEXCEPT;
    void do_transaction(node::transaction_t link, media_type media) NOEXCEPT;
    void do_template(node::height_t height, media_type media) NOEXCEPT;
    void do_address(const database::tx_links& txs) NOEXCEPT;
    void do_address_block(node::header_t link) NOEXCEPT;
    void do_settled() NOEXCEPT;

private:
    static constexpr uint8_t text = to_value(media_type::text_plain);
    static constexpr uint8_t json = to_value(media_type::application_json);
    static constexpr uint8_t data = to_value(media_type::application_octet_stream);

    enum class template_view : uint8_t { summary, txs, details };
    enum class account_view : uint8_t
    {
        all, confirmed, unconfirmed, balance, subscribe, unsubscribe
    };

    struct account_state
    {
        account_state(const std::string& expression, uint32_t gap,
            bool turbo, const system::wallet::context& context) NOEXCEPT;
        bool is_valid() const NOEXCEPT;

        std::string descriptor{};
        uint32_t gap{};
        bool turbo{};
        uint64_t id{};
        size_t height{};
        uint64_t balance{};
        watched_account account{};
        std::vector<watched_tx> txs{};
        std::vector<watched_conflict> conflicts{};
        watched_spends spends{};
    };

    using account_ptr = std::shared_ptr<account_state>;
    using branch_ptr = std::shared_ptr<watched_branch>;
    using hashes_ptr = std::shared_ptr<system::hashes>;

    struct account_subscription
    {
        std::string descriptor{};
        watched_branch branch{};
        uint32_t gap{};
        bool turbo{};
        uint64_t id{};
        uint32_t pending{};
        bool expanding{};
        bool rescan{};
        bool updating{};
        bool queued{};
        system::hashes touched{};
        std::unordered_set<database::tx_link::integer> unconfirmed{};
        std::vector<system::hashes> conflicts{};
        watched_spends spends{};
    };

    struct account_update
    {
        std::string name{};
        uint64_t id{};
        bool turbo{};
        watched_account account{};
        system::hashes touched{};
        database::tx_links unconfirmed{};
        size_t touches{};
        size_t height{};
        std::vector<watched_tx> txs{};
        std::vector<watched_conflict> conflicts{};
        watched_spends spends{};
    };

    struct address_subscription
    {
        uint64_t id{};
        bool turbo{};
        database::outpoints outpoints{};
        bool unconfirmed{};
        bool scanning{};
        bool queued{};
    };

    struct output_subscription
    {
        uint64_t id{};
        system::json::value value{};
        bool scanning{};
        bool queued{};
    };

    using update_ptr = std::shared_ptr<account_update>;

    struct tx_detail
    {
        uint32_t nominal;
        uint32_t maximal;
        uint64_t value;
        uint64_t spend;
        uint64_t fee;
        uint32_t cluster;
        uint32_t time;
    };

    using tx_details = std::vector<tx_detail>;

    ////// Post to notification strand (use POST_NOTIFY()).
    ////template <class Derived, typename Method, typename... Args>
    ////inline auto notify(Method&& method, Args&&... args) NOEXCEPT
    ////{
    ////    return network::io::post(notification_strand_,
    ////        BIND_SAFE(BIND_SHARED(method, args)));
    ////}

    // Serializers.
    // ------------------------------------------------------------------------
    // private/static

    inline static system::data_chunk to_bin(uint64_t value) NOEXCEPT;
    template <typename Object, typename ...Args>
    inline static system::data_chunk to_bin(const Object& object, size_t size,
        Args&&... args) NOEXCEPT;
    template <typename Object, typename ...Args>
    inline static std::string to_hex(const Object& object, size_t size,
        Args&&... args) NOEXCEPT;
    template <typename Collection, typename ...Args>
    inline static system::data_chunk to_bin_array(const Collection& collection,
        size_t size, Args&&... args) NOEXCEPT;
    template <typename Collection, typename ...Args>
    inline static std::string to_hex_array(const Collection& collection,
        size_t size, Args&&... args) NOEXCEPT;
    template <typename Collection, typename ...Args>
    inline static system::data_chunk to_bin_ptr_array(
        const Collection& collection, size_t size, Args&&... args) NOEXCEPT;
    template <typename Collection, typename ...Args>
    inline static std::string to_hex_ptr_array(const Collection& collection,
        size_t size, Args&&... args) NOEXCEPT;

    // Completion handlers (for asynchronous query).
    // ------------------------------------------------------------------------

    void do_get_address(uint8_t media, bool turbo,
        const system::hash_cptr& hash, const system::hash_cptr& subscribed,
        uint64_t id, const gate_t::ptr& gate) NOEXCEPT;
    void do_get_address_confirmed(uint8_t media, bool turbo,
        const system::hash_cptr& hash, const gate_t::ptr& gate) NOEXCEPT;
    void do_get_address_unconfirmed(uint8_t media, bool turbo,
        const system::hash_cptr& hash, const gate_t::ptr& gate) NOEXCEPT;
    void finish_get_address(const code& ec,
        const node::pool_states_cptr& states, uint8_t media,
        const std::shared_ptr<database::outpoints>& set,
        const std::shared_ptr<database::pending_outputs>& pending,
        const system::hash_cptr& subscribed, uint64_t id,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_address(const code& ec, uint8_t media,
        const database::outpoints& set, bool unconfirmed,
        const system::hash_cptr& subscribed, uint64_t id,
        const gate_t::ptr& gate) NOEXCEPT;
    void subscribed_address(const code& ec, const system::hash_digest& key,
        uint64_t id, const database::outpoints& set,
        bool unconfirmed) NOEXCEPT;
    void update_address(const system::hash_digest& key) NOEXCEPT;
    void do_update_address(const system::hash_cptr& key, uint64_t id,
        bool turbo) NOEXCEPT;
    void finish_update_address(const code& ec,
        const node::pool_states_cptr& states, const system::hash_cptr& key,
        uint64_t id, const std::shared_ptr<database::outpoints>& set,
        const std::shared_ptr<database::pending_outputs>& pending) NOEXCEPT;
    void complete_update_address(const code& ec, const system::hash_cptr& key,
        uint64_t id, const database::outpoints& set,
        const std::vector<address_removal>& states, bool unconfirmed) NOEXCEPT;

    void update_outputs() NOEXCEPT;
    void update_output(const system::chain::point& point) NOEXCEPT;
    void do_output_tx(node::transaction_t link) NOEXCEPT;
    void notify_output_tx(const system::hash_digest& hash,
        const system::chain::points& points) NOEXCEPT;
    void do_scan_output(const system::chain::point& point, uint64_t id,
        const gate_t::ptr& gate) NOEXCEPT;
    void finish_scan_output(const code& ec,
        const node::pool_states_cptr& states,
        const system::chain::point& point, uint64_t id,
        const std::shared_ptr<output_snapshot>& output,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_scan_output(const code& ec,
        const system::chain::point& point, uint64_t id,
        const system::json::value& value, bool found,
        const gate_t::ptr& gate) NOEXCEPT;

    void do_get_address_balance(uint8_t media, bool turbo,
        const system::hash_cptr& hash, const gate_t::ptr& gate) NOEXCEPT;
    void notify_address(const database::address_touches& touches) NOEXCEPT;
    void notify_touch(media_type media,
        const system::hash_digest& hash) NOEXCEPT;
    void complete_get_address_balance(const code& ec, uint8_t media,
        const uint64_t balance, const gate_t::ptr& gate) NOEXCEPT;

    void get_account_view(uint8_t media, const std::string& descriptor,
        uint32_t gap, bool turbo, account_view view) NOEXCEPT;
    void do_get_account(uint8_t media, const account_ptr& state,
        account_view view, const gate_t::ptr& gate) NOEXCEPT;
    void handle_account_states(const code& ec,
        const node::pool_states_cptr& states, uint8_t media,
        const account_ptr& state, account_view view,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_account_components(const code& ec,
        const node::pool_components_cptr& components, uint8_t media,
        const account_ptr& state, account_view view,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_account(const code& ec, uint8_t media,
        const account_ptr& state, account_view view,
        const gate_t::ptr& gate) NOEXCEPT;

    void hold_address(const system::hash_digest& key) NOEXCEPT;
    void release_address(const system::hash_digest& key) NOEXCEPT;
    void hold_touches() NOEXCEPT;
    database::address_touches release_touches() NOEXCEPT;
    void replay_touches(const std::string& name,
        const database::address_touches& touches,
        const watched_branch& branch) NOEXCEPT;
    bool subscribe_account(const account_state& state) NOEXCEPT;
    void unsubscribe_account(const std::string& name) NOEXCEPT;
    void update_accounts(const database::address_touches& touches) NOEXCEPT;
    void update_account(const std::string& name,
        const system::hashes& touched) NOEXCEPT;
    void do_update_account(const update_ptr& update) NOEXCEPT;
    void handle_update_states(const code& ec,
        const node::pool_states_cptr& states,
        const update_ptr& update) NOEXCEPT;
    void handle_update_components(const code& ec,
        const node::pool_components_cptr& components,
        const node::pool_states_cptr& states,
        const update_ptr& update) NOEXCEPT;
    void complete_update_account(const code& ec,
        const node::pool_states_cptr& states,
        const update_ptr& update) NOEXCEPT;
    void advance_accounts(const database::address_touches& touches) NOEXCEPT;
    void expand_account(const std::string& name, uint32_t next) NOEXCEPT;
    void do_expand_account(const std::string& name, uint64_t id,
        const branch_ptr& delta, uint32_t gap, bool turbo) NOEXCEPT;
    void complete_expand_account(const code& ec, const std::string& name,
        uint64_t id, const branch_ptr& delta,
        const hashes_ptr& found) NOEXCEPT;
    void do_silent_accounts() NOEXCEPT;
    void rescan_account(const std::string& name) NOEXCEPT;
    void do_rescan_account(const std::string& name, uint64_t id,
        const branch_ptr& delta, bool turbo) NOEXCEPT;
    void complete_rescan_account(const code& ec, const std::string& name,
        uint64_t id, const branch_ptr& delta,
        const hashes_ptr& found) NOEXCEPT;

    void get_template_view(uint32_t height, template_view view,
        uint8_t media) NOEXCEPT;
    void handle_template(const code& ec,
        const node::block_template::cptr& held, uint32_t height,
        template_view view, uint8_t media, const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_template(const code& ec,
        const node::block_template::cptr& held, uint32_t height,
        template_view view, uint8_t media, const gate_t::ptr& gate) NOEXCEPT;
    void handle_successor(const code& ec,
        const node::pool_template_cptr& successor,
        const node::block_template::cptr& held, uint32_t height,
        template_view view, uint8_t media, const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_successor(const code& ec,
        const node::pool_template_cptr& successor,
        const node::block_template::cptr& held, uint32_t height,
        template_view view, uint8_t media, const gate_t::ptr& gate) NOEXCEPT;
    void send_template_error(const code& ec) NOEXCEPT;
    void send_template_view(const system::chain::context& context,
        const database::tx_links& links, uint64_t fees, template_view view,
        uint8_t media) NOEXCEPT;
    void send_template_summary(size_t height,
        const database::tx_links& links, uint64_t fees) NOEXCEPT;
    void send_template_txs(const database::tx_links& links,
        uint8_t media) NOEXCEPT;
    void send_template_txs_details(const system::chain::context& context,
        const database::tx_links& links, uint64_t fees,
        uint8_t media) NOEXCEPT;

    using fees_ptr = std::shared_ptr<system::json::object>;
    void handle_fees(const code& ec, const node::fee_rates_cptr& rates,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_fees(const code& ec, const node::fee_rates_cptr& rates,
        const gate_t::ptr& gate) NOEXCEPT;
    void estimate_fees(size_t index, const fees_ptr& fees,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_estimate_fees(const code& ec, uint64_t rate, size_t index,
        const fees_ptr& fees, const gate_t::ptr& gate) NOEXCEPT;
    void complete_estimate_fees(const code& ec, uint64_t rate, size_t index,
        const fees_ptr& fees, const gate_t::ptr& gate) NOEXCEPT;
    void handle_projection(const code& ec, const node::pool_blocks_cptr& blocks,
        const fees_ptr& fees, const gate_t::ptr& gate) NOEXCEPT;
    void complete_projection(const code& ec,
        const node::pool_blocks_cptr& blocks, const fees_ptr& fees,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_fees_recommended(const code& ec,
        const node::pool_blocks_cptr& blocks, const gate_t::ptr& gate) NOEXCEPT;
    void complete_fees_recommended(const code& ec,
        const node::pool_blocks_cptr& blocks, const gate_t::ptr& gate) NOEXCEPT;

    void complete_get_tx_details(const code& ec,
        const node::pool_states_cptr& states, const database::tx_link& link,
        const std::shared_ptr<system::json::object>& details,
        const gate_t::ptr& gate) NOEXCEPT;

    void get_txs_unconfirmed(bool details, uint8_t media) NOEXCEPT;
    void handle_txs_unconfirmed(const code& ec,
        const node::tx_links_cptr& links, uint8_t media,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_txs_unconfirmed_times(const code& ec,
        const node::pool_times_cptr& times, uint8_t media,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_txs_unconfirmed(const code& ec,
        const node::tx_links_cptr& links,
        const node::pool_times_cptr& times, bool details, uint8_t media,
        const gate_t::ptr& gate) NOEXCEPT;

    void submit_tx(const system::chain::transaction::cptr& tx, bool test,
        uint8_t media) NOEXCEPT;
    void handle_submit_tx(const code& ec, size_t link,
        const system::chain::transaction::cptr& tx, uint8_t media,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_submit_tx(const code& ec,
        const system::chain::transaction::cptr& tx, uint8_t media,
        const gate_t::ptr& gate) NOEXCEPT;

    using unspent_ptr = std::shared_ptr<database::unspent_outputs>;
    using unspent_handler = std::function<void(const code&,
        const unspent_ptr&, uint64_t)>;

    void handle_open_claim(const code& ec, size_t claim, uint8_t media,
        const system::chain::script& payee, const gate_t::ptr& gate) NOEXCEPT;
    void handle_claim_unspent(const code& ec, const unspent_ptr& unspent,
        uint64_t deposits, size_t claim, uint8_t media,
        const system::chain::script& payee, const gate_t::ptr& gate) NOEXCEPT;
    void handle_fund_claim(const code& ec, const database::outpoints& spent,
        size_t claim, uint8_t media, const system::chain::script& payee,
        const gate_t::ptr& gate) NOEXCEPT;
    void pay_faucet(const database::outpoints& spent, size_t claim,
        uint8_t media, const system::chain::script& payee,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_submit_faucet(const code& ec, size_t link,
        const system::chain::transaction::cptr& tx, size_t claim,
        uint8_t media, const gate_t::ptr& gate) NOEXCEPT;
    void close_faucet(const code& ec,
        const system::chain::transaction::cptr& tx, size_t claim,
        uint8_t media, const gate_t::ptr& gate) NOEXCEPT;
    void complete_faucet(const code& ec,
        const system::chain::transaction::cptr& tx, uint8_t media,
        const gate_t::ptr& gate) NOEXCEPT;
    void get_faucet_unspent(const unspent_handler& handler) NOEXCEPT;
    void handle_faucet_states(const code& ec,
        const node::pool_states_cptr& states, const unspent_ptr& unspent,
        const std::shared_ptr<database::pending_outputs>& pending,
        const unspent_handler& handler) NOEXCEPT;
    uint64_t take_deposits(database::unspent_outputs& unspent) const NOEXCEPT;
    void handle_balance_unspent(const code& ec, const unspent_ptr& unspent,
        uint64_t deposits, uint8_t media, const gate_t::ptr& gate) NOEXCEPT;
    void handle_fetch_claimed(const code& ec, uint64_t paid,
        const server::faucet::balance& balance, uint8_t media,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_faucet_balance(const code& ec, uint64_t paid,
        const server::faucet::balance& balance, uint8_t media,
        const gate_t::ptr& gate) NOEXCEPT;
    void send_refused(const code& reason) NOEXCEPT;

    // Utilities.
    // ------------------------------------------------------------------------

    static media_type to_media(bool stop, uint8_t media) NOEXCEPT;
    static bool takes_body(const std::string& method) NOEXCEPT;
    static bool is_post(const std::string& method) NOEXCEPT;
    static void erase_witness_sizes(system::json::object& object) NOEXCEPT;
    static size_t to_root(std::vector<size_t>& roots, size_t index) NOEXCEPT;
    uint64_t to_subsidy(size_t height, bool bip42) const NOEXCEPT;
    code to_target(network::rpc::request_t& out,
        const std::string_view& path) const NOEXCEPT;

    void inject(system::json::value& out, std::optional<uint32_t> height,
        const database::header_link& link) const NOEXCEPT;
    std::vector<size_t> to_roots(const database::tx_links& txs) const NOEXCEPT;
    bool to_tx_details(tx_details& out, const database::tx_links& txs,
        std::vector<size_t>&& roots) const NOEXCEPT;
    void send_tx_details(const tx_details& details, uint8_t media,
        bool timed=false) NOEXCEPT;
    bool to_pruned_input(system::json::value& out,
        const database::ins_link& link) const NOEXCEPT;
    bool to_pruned_inputs(system::json::array& out,
        const database::tx_link& link) const NOEXCEPT;

    system::chain::header::cptr get_top(bool candidate,
        size_t& height) const NOEXCEPT;
    system::data_chunk to_top(bool candidate) const NOEXCEPT;
    system::json::value to_top_json(bool candidate) const NOEXCEPT;
    system::data_chunk to_tops() const NOEXCEPT;
    system::json::value to_tops_json() const NOEXCEPT;
    database::header_links to_strong_tops() const NOEXCEPT;
    system::data_chunk to_header_top(
        const database::header_link& link) const NOEXCEPT;
    system::json::value to_header_top_json(const database::header_link& link,
        const std::string_view& role) const NOEXCEPT;
    system::data_chunk to_headers_top() const NOEXCEPT;
    system::json::value to_headers_top_json() const NOEXCEPT;
    database::header_link to_header(const std::optional<uint32_t>& height,
        const std::optional<system::hash_cptr>& hash,
        bool candidate = false) NOEXCEPT;

    // This is thread safe.
    const options_t& options_;

    // These are thread safe, strand uses network threadpool.
    network::io::strand notification_strand_;
    const bool turbo_;

    // These are thread safe.
    std::atomic_bool stopping_{};

    // Unconditional (all).
    std::atomic<media_type> top_subscribe_{ media_type::unknown };
    std::atomic<media_type> block_subscribe_{ media_type::unknown };
    std::atomic<media_type> tx_subscribe_{ media_type::unknown };
    std::atomic<media_type> template_subscribe_{ media_type::unknown };

    std::atomic_bool output_subscribe_{};

    std::atomic<media_type> address_subscribe_{ media_type::unknown };
    std::atomic_bool silent_subscribe_{};
    std::atomic_bool silent_queued_{};

    // These are protected by strand.
    std::unordered_map<system::hash_digest, address_subscription>
        address_subscriptions_{};
    std::unordered_map<system::hash_digest, size_t> address_holders_{};
    std::unordered_map<system::chain::point, output_subscription>
        output_subscriptions_{};
    std::unordered_map<std::string, account_subscription> accounts_{};
    std::unordered_map<std::string, uint64_t> pending_accounts_{};
    uint64_t subscription_id_{};
    database::address_touches held_touches_{};
    size_t touch_holders_{};
    dispatcher dispatcher_{};
};

} // namespace server
} // namespace libbitcoin

#include <bitcoin/server/impl/protocols/protocol_native.ipp>

#endif
