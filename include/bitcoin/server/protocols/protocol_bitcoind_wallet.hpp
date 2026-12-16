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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_BITCOIND_WALLET_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_BITCOIND_WALLET_HPP

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/interfaces.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind_dispatch.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {

// The dispatch metaprogramming is isolated to the subgroup translation unit.
extern template class BCS_EXTERN network::rpc::dispatcher<
    server::interface::bitcoind_wallet>;

namespace server {

extern template class BCS_EXTERN protocol_bitcoind_dispatch<
    interface::bitcoind_wallet>;

class BCS_API protocol_bitcoind_wallet
  : public protocol_bitcoind_dispatch<interface::bitcoind_wallet>,
    protected network::tracker<protocol_bitcoind_wallet>
{
public:
    typedef std::shared_ptr<protocol_bitcoind_wallet> ptr;
    using rpc_interface = interface::bitcoind_wallet;

    inline protocol_bitcoind_wallet(const auto& session,
        const network::channel::ptr& channel,
        const options_t& options) NOEXCEPT
      : protocol_bitcoind_dispatch<rpc_interface>(session, channel, options),
        network::tracker<protocol_bitcoind_wallet>(session->log),
        turbo_(session->database_settings().turbo)
    {
    }

    void start() NOEXCEPT override;
    void stopping(const code& ec) NOEXCEPT override;

protected:
    /// Handlers.
    void handle_enumerate_signers(const code& ec,
        rpc_interface::enumerate_signers) NOEXCEPT;
    void handle_abandon_transaction(const code& ec,
        rpc_interface::abandon_transaction) NOEXCEPT;
    void handle_abort_rescan(const code& ec,
        rpc_interface::abort_rescan) NOEXCEPT;
    void handle_add_hd_key(const code& ec,
        rpc_interface::add_hd_key) NOEXCEPT;
    void handle_backup_wallet(const code& ec,
        rpc_interface::backup_wallet) NOEXCEPT;
    void handle_bump_fee(const code& ec,
        rpc_interface::bump_fee) NOEXCEPT;
    void handle_create_wallet(const code& ec,
        rpc_interface::create_wallet, const std::string& wallet_name, bool disable_private_keys, bool blank,
        const std::optional<std::string>& passphrase, bool avoid_reuse,
        bool descriptors, const std::optional<bool>& load_on_startup,
        bool external_signer) NOEXCEPT;
    void handle_create_wallet_descriptor(const code& ec,
        rpc_interface::create_wallet_descriptor) NOEXCEPT;
    void handle_derive_hd_key(const code& ec,
        rpc_interface::derive_hd_key) NOEXCEPT;
    void handle_encrypt_wallet(const code& ec,
        rpc_interface::encrypt_wallet) NOEXCEPT;
    void handle_export_watchonly_wallet(const code& ec,
        rpc_interface::export_watchonly_wallet) NOEXCEPT;
    void handle_get_addresses_by_label(const code& ec,
        rpc_interface::get_addresses_by_label, const std::string& label) NOEXCEPT;
    void handle_get_address_info(const code& ec,
        rpc_interface::get_address_info, const std::string& address) NOEXCEPT;
    void handle_get_balance(const code& ec,
        rpc_interface::get_balance, const std::optional<std::string>& dummy, double minconf,
        bool include_watchonly, bool avoid_reuse) NOEXCEPT;
    void handle_get_balances(const code& ec,
        rpc_interface::get_balances) NOEXCEPT;
    void handle_get_hd_keys(const code& ec,
        rpc_interface::get_hd_keys) NOEXCEPT;
    void handle_get_new_address(const code& ec,
        rpc_interface::get_new_address, const std::string& label,
        const std::optional<std::string>& address_type) NOEXCEPT;
    void handle_get_raw_change_address(const code& ec,
        rpc_interface::get_raw_change_address, const std::optional<std::string>& address_type) NOEXCEPT;
    void handle_get_received_by_address(const code& ec,
        rpc_interface::get_received_by_address, const std::string& address,
        double minconf, bool include_immature_coinbase) NOEXCEPT;
    void handle_get_received_by_label(const code& ec,
        rpc_interface::get_received_by_label, const std::string& label,
        double minconf, bool include_immature_coinbase) NOEXCEPT;
    void handle_get_transaction(const code& ec,
        rpc_interface::get_transaction, const std::string& txid,
        bool include_watchonly, bool verbose) NOEXCEPT;
    void handle_get_wallet_info(const code& ec,
        rpc_interface::get_wallet_info) NOEXCEPT;
    void handle_import_descriptors(const code& ec,
        rpc_interface::import_descriptors, const network::rpc::array_t& requests) NOEXCEPT;
    void handle_import_pruned_funds(const code& ec,
        rpc_interface::import_pruned_funds) NOEXCEPT;
    void handle_keypool_refill(const code& ec,
        rpc_interface::keypool_refill) NOEXCEPT;
    void handle_list_address_groupings(const code& ec,
        rpc_interface::list_address_groupings) NOEXCEPT;
    void handle_list_descriptors(const code& ec,
        rpc_interface::list_descriptors, bool private_) NOEXCEPT;
    void handle_list_labels(const code& ec,
        rpc_interface::list_labels,
        const std::optional<std::string>& purpose) NOEXCEPT;
    void handle_list_lock_unspent(const code& ec,
        rpc_interface::list_lock_unspent) NOEXCEPT;
    void handle_list_received_by_address(const code& ec,
        rpc_interface::list_received_by_address, double minconf,
        bool include_empty, bool include_watchonly,
        const std::optional<std::string>& address_filter,
        bool include_immature_coinbase) NOEXCEPT;
    void handle_list_received_by_label(const code& ec,
        rpc_interface::list_received_by_label, double minconf,
        bool include_empty, bool include_watchonly,
        bool include_immature_coinbase) NOEXCEPT;
    void handle_list_since_block(const code& ec,
        rpc_interface::list_since_block,
        const std::optional<std::string>& blockhash,
        double target_confirmations, bool include_watchonly,
        bool include_removed, bool include_change,
        const std::optional<std::string>& label) NOEXCEPT;
    void handle_list_transactions(const code& ec,
        rpc_interface::list_transactions,
        const std::optional<std::string>& label, double count, double skip,
        bool include_watchonly) NOEXCEPT;
    void handle_list_unspent(const code& ec,
        rpc_interface::list_unspent, double minconf, double maxconf,
        const network::rpc::array_t& addresses, bool include_unsafe,
        const std::optional<network::rpc::object_t>& query_options) NOEXCEPT;
    void handle_list_wallet_dir(const code& ec,
        rpc_interface::list_wallet_dir) NOEXCEPT;
    void handle_list_wallets(const code& ec,
        rpc_interface::list_wallets) NOEXCEPT;
    void handle_load_wallet(const code& ec,
        rpc_interface::load_wallet, const std::string& filename,
        const std::optional<bool>& load_on_startup) NOEXCEPT;
    void handle_lock_unspent(const code& ec,
        rpc_interface::lock_unspent) NOEXCEPT;
    void handle_migrate_wallet(const code& ec,
        rpc_interface::migrate_wallet) NOEXCEPT;
    void handle_psbt_bump_fee(const code& ec,
        rpc_interface::psbt_bump_fee) NOEXCEPT;
    void handle_remove_pruned_funds(const code& ec,
        rpc_interface::remove_pruned_funds) NOEXCEPT;
    void handle_rescan_block_chain(const code& ec,
        rpc_interface::rescan_block_chain, double start_height,
        const std::optional<double>& stop_height) NOEXCEPT;
    void handle_restore_wallet(const code& ec,
        rpc_interface::restore_wallet) NOEXCEPT;
    void handle_wallet_send(const code& ec,
        rpc_interface::send) NOEXCEPT;
    void handle_send_all(const code& ec,
        rpc_interface::send_all) NOEXCEPT;
    void handle_send_many(const code& ec,
        rpc_interface::send_many) NOEXCEPT;
    void handle_send_to_address(const code& ec,
        rpc_interface::send_to_address) NOEXCEPT;
    void handle_set_label(const code& ec,
        rpc_interface::set_label, const std::string& address,
        const std::string& label) NOEXCEPT;
    void handle_set_wallet_flag(const code& ec,
        rpc_interface::set_wallet_flag) NOEXCEPT;
    void handle_sign_message(const code& ec,
        rpc_interface::sign_message) NOEXCEPT;
    void handle_sign_raw_transaction_with_wallet(const code& ec,
        rpc_interface::sign_raw_transaction_with_wallet) NOEXCEPT;
    void handle_simulate_raw_transaction(const code& ec,
        rpc_interface::simulate_raw_transaction) NOEXCEPT;
    void handle_unload_wallet(const code& ec,
        rpc_interface::unload_wallet, const std::optional<std::string>& wallet_name,
        const std::optional<bool>& load_on_startup) NOEXCEPT;
    void handle_wallet_create_funded_psbt(const code& ec,
        rpc_interface::wallet_create_funded_psbt) NOEXCEPT;
    void handle_wallet_display_address(const code& ec,
        rpc_interface::wallet_display_address) NOEXCEPT;
    void handle_wallet_lock(const code& ec,
        rpc_interface::wallet_lock) NOEXCEPT;
    void handle_wallet_passphrase(const code& ec,
        rpc_interface::wallet_passphrase) NOEXCEPT;
    void handle_wallet_passphrase_change(const code& ec,
        rpc_interface::wallet_passphrase_change) NOEXCEPT;
    void handle_wallet_process_psbt(const code& ec,
        rpc_interface::wallet_process_psbt) NOEXCEPT;

private:
    // An imported public descriptor and its next issued index.
    struct watch_descriptor
    {
        system::wallet::descriptor descriptor{};
        bool active{};
        bool internal{};
        uint32_t begin{};
        uint32_t end{};
        uint32_t next{};
        uint64_t timestamp{};
        std::string label{};
    };

    // The label of an address and whether the wallet receives to it.
    struct watch_label
    {
        std::string address{};
        std::string label{};
        bool receive{};
    };

    // Labels by address index key.
    using watch_labels = std::map<system::hash_digest, watch_label>;

    struct watch_wallet
    {
        bool blank{};
        std::vector<watch_descriptor> descriptors{};
        watch_labels labels{};
    };

    // What a scan reads beyond the branches.
    enum class scan_depth : uint8_t
    {
        keys,
        count,
        coins,
        history
    };

    // The unspent outputs of a used key, the branch of the key and the
    // pending outputs among them.
    struct wallet_unspent
    {
        size_t branch{};
        system::hash_digest key{};
        database::unspent_outputs outputs{};
        database::pending_outputs pending{};
    };

    // An unspent output of a scanned wallet.
    struct wallet_coin
    {
        const database::unspent_output* output{};
        const wallet_unspent* owner{};
        size_t confirmations{};
        bool immature{};
    };

    using wallet_coins = std::vector<wallet_coin>;

    // A tx of a scanned wallet by its position in the scanned txs, its depth
    // negative if a confirmed tx conflicts it, its prevouts, the txs outside
    // the wallet spending them and the hashes of the wallet and pooled txs
    // among those spenders.
    struct wallet_tx
    {
        size_t index{};
        int64_t depth{};
        bool confirmable{};
        bool trusted{};
        bool counted{};
        uint32_t time{};
        uint64_t debit{};
        uint64_t value{};
        database::output_links prevouts{};
        database::tx_links rivals{};
        system::hashes conflicts{};
        system::hashes pooled{};
    };

    using wallet_txs = std::vector<wallet_tx>;

    // The internal flag of each descriptor of a wallet and its labels.
    struct wallet_view
    {
        std::vector<bool> internals{};
        watch_labels labels{};
    };

    // Receipts to an address of a wallet: their value, least depth and txs.
    struct wallet_tally
    {
        uint64_t amount{};
        int64_t depth{ max_int64 };
        system::hashes txids{};
    };

    // Tallies by address index key.
    using wallet_tallies = std::map<system::hash_digest, wallet_tally>;

    using failure = std::pair<error::bitcoind::error_t, std::string>;

    // A scan of a wallet's descriptors, branches in descriptor order.
    struct wallet_scan
    {
        using handler = std::function<void(const code&, const wallet_scan&)>;
        using finisher = std::function<code(wallet_scan&)>;

        std::string name{};
        scan_depth depth{};
        size_t height{};
        system::hash_digest hash{};
        watched_account account{};
        size_t txcount{};
        std::vector<wallet_unspent> unspent{};
        bool outcomes{};
        std::vector<watched_tx> txs{};
        wallet_txs history{};
        finisher finish{};
        std::optional<failure> failed{};
        system::json::value result{};
        handler complete{};
    };

    using wallet_scan_ptr = std::shared_ptr<wallet_scan>;

    static size_t to_count(double value) NOEXCEPT;
    static int64_t to_depth(size_t top, size_t height) NOEXCEPT;
    static system::json::value to_amount(int64_t satoshis) NOEXCEPT;
    static wallet_coins to_coins(const wallet_scan& scan) NOEXCEPT;
    static std::string to_address_type(
        const system::wallet::descriptor& descriptor) NOEXCEPT;
    std::optional<failure> to_descriptor(watch_descriptor& out,
        const network::rpc::value_t& request) const NOEXCEPT;

    bool endpoint_wallet(std::string& name) const NOEXCEPT;
    code select_wallet(std::string& name) const NOEXCEPT;
    void scan_wallet(const std::string& name, scan_depth depth,
        wallet_scan::handler&& handler) NOEXCEPT;
    void do_scan_wallet(const wallet_scan_ptr& scan,
        const gate_t::ptr& gate) NOEXCEPT;
    code scan_count(const wallet_scan_ptr& scan, const gate_t::ptr& gate,
        const watched_walks& walks) NOEXCEPT;
    code scan_coins(const wallet_scan_ptr& scan, const gate_t::ptr& gate,
        const watched_walks& walks) NOEXCEPT;
    void handle_count_states(const code& ec,
        const node::pool_states_cptr& states, const wallet_scan_ptr& scan,
        const gate_t::ptr& gate, size_t confirmed) NOEXCEPT;
    void handle_coin_states(const code& ec,
        const node::pool_states_cptr& states, const wallet_scan_ptr& scan,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_wallet_scan(const code& ec, const wallet_scan_ptr& scan,
        const gate_t::ptr& gate) NOEXCEPT;
    void issue_address(const std::string& label,
        const std::optional<std::string>& address_type,
        bool internal) NOEXCEPT;
    void send_wallet_error(const code& ec) NOEXCEPT;

    void complete_get_wallet_info(const code& ec, const wallet_scan& scan,
        bool blank) NOEXCEPT;
    void complete_get_balances(const code& ec,
        const wallet_scan& scan) NOEXCEPT;
    void complete_get_balance(const code& ec, const wallet_scan& scan,
        size_t minimum) NOEXCEPT;
    void complete_list_unspent(const code& ec, const wallet_scan& scan,
        size_t minimum, size_t maximum, bool include_unsafe,
        const std::unordered_set<system::hash_digest>& filter,
        const wallet_view& view) NOEXCEPT;
    void complete_issue_address(const code& ec, const wallet_scan& scan,
        const std::string& name, size_t position, const std::string& label,
        bool internal) NOEXCEPT;
    void complete_get_address_info(const code& ec, const wallet_scan& scan,
        const std::string& address, const system::chain::script& script,
        const wallet_view& view) NOEXCEPT;
    void complete_set_label(const code& ec, const wallet_scan& scan,
        const std::string& name, const system::hash_digest& key,
        const std::string& encoded, const std::string& label) NOEXCEPT;
    void complete_list_labels(const code& ec, const wallet_scan& scan,
        const std::optional<std::string>& purpose,
        const wallet_view& view) NOEXCEPT;
    void complete_get_addresses_by_label(const code& ec,
        const wallet_scan& scan, const std::string& label,
        const wallet_view& view) NOEXCEPT;

    static wallet_tallies to_tallies(const wallet_scan& scan, size_t minimum,
        bool immature) NOEXCEPT;
    static std::optional<std::string> to_label(const wallet_scan& scan,
        const wallet_view& view, const system::hash_digest& key) NOEXCEPT;
    static bool is_change(const wallet_scan& scan, const wallet_view& view,
        const system::hash_digest& key) NOEXCEPT;
    static bool is_immature(const watched_tx& tx, int64_t depth) NOEXCEPT;
    static std::vector<const wallet_tx*> to_ordered(
        const wallet_scan& scan) NOEXCEPT;

    wallet_view to_view(const std::string& name) const NOEXCEPT;
    watch_labels to_book(const wallet_scan& scan,
        const wallet_view& view) const NOEXCEPT;
    void read_history(const std::string& name, bool outcomes,
        wallet_scan::finisher&& finish) NOEXCEPT;
    code scan_history(const wallet_scan_ptr& scan, const gate_t::ptr& gate,
        const watched_walks& walks) NOEXCEPT;
    void handle_history_states(const code& ec,
        const node::pool_states_cptr& states, const wallet_scan_ptr& scan,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_history_components(const code& ec,
        const node::pool_components_cptr& components,
        const wallet_scan_ptr& scan, const gate_t::ptr& gate) NOEXCEPT;
    void finish_history(const code& ec, const wallet_scan_ptr& scan,
        const gate_t::ptr& gate) NOEXCEPT;
    void send_scan_result(const code& ec, const wallet_scan& scan) NOEXCEPT;
    bool list_entries(system::json::array& out, const wallet_scan& scan,
        const wallet_view& view, const wallet_tx& item, int64_t minimum,
        bool verbose, const std::optional<std::string>& label,
        bool change) const NOEXCEPT;
    void inject_wallet_tx(system::json::object& out, const wallet_scan& scan,
        const wallet_tx& item,
        const system::chain::transaction& tx) const NOEXCEPT;
    void list_received(bool by_label, size_t minimum, bool include_empty,
        const std::optional<system::hash_digest>& filter,
        bool immature) NOEXCEPT;

    code finish_get_transaction(wallet_scan& scan,
        const system::hash_digest& hash, bool verbose,
        const wallet_view& view) const NOEXCEPT;
    code finish_list_transactions(wallet_scan& scan,
        const std::optional<std::string>& filter, size_t taken,
        size_t skipped, const wallet_view& view) const NOEXCEPT;
    code finish_list_since_block(wallet_scan& scan,
        const std::optional<system::hash_digest>& since, size_t target,
        bool include_removed, bool include_change,
        const std::optional<std::string>& label,
        const wallet_view& view) const NOEXCEPT;
    code finish_get_received_by_address(wallet_scan& scan,
        const system::hash_digest& key, size_t minimum,
        bool include_immature_coinbase) const NOEXCEPT;
    code finish_get_received_by_label(wallet_scan& scan,
        const std::string& label, size_t minimum,
        bool include_immature_coinbase,
        const wallet_view& view) const NOEXCEPT;
    code finish_list_received(wallet_scan& scan, bool by_label,
        size_t minimum, bool include_empty,
        const std::optional<system::hash_digest>& filter, bool immature,
        const wallet_view& view) const NOEXCEPT;

    // These are thread safe.
    const bool turbo_;
    std::atomic_bool canceled_{};

    // These are protected by strand.
    std::map<std::string, watch_wallet> wallets_{};
};

} // namespace server
} // namespace libbitcoin

#endif
