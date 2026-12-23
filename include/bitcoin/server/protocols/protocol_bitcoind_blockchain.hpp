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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_BITCOIND_BLOCKCHAIN_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_BITCOIND_BLOCKCHAIN_HPP

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/interfaces.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind_dispatch.hpp>

namespace libbitcoin {

// The dispatch metaprogramming is isolated to the subgroup translation unit.
extern template class BCS_EXTERN network::rpc::dispatcher<
    server::interface::bitcoind_blockchain>;

namespace server {

extern template class BCS_EXTERN protocol_bitcoind_dispatch<
    interface::bitcoind_blockchain>;

class BCS_API protocol_bitcoind_blockchain
  : public protocol_bitcoind_dispatch<interface::bitcoind_blockchain>,
    protected network::tracker<protocol_bitcoind_blockchain>
{
public:
    typedef std::shared_ptr<protocol_bitcoind_blockchain> ptr;
    using rpc_interface = interface::bitcoind_blockchain;

    inline protocol_bitcoind_blockchain(const auto& session,
        const network::channel::ptr& channel,
        const options_t& options) NOEXCEPT
      : protocol_bitcoind_dispatch<rpc_interface>(session, channel, options),
        network::tracker<protocol_bitcoind_blockchain>(session->log)
    {
    }

    void start() NOEXCEPT override;
    void stopping(const code& ec) NOEXCEPT override;

protected:
    /// Add the block context to a block or header model.
    virtual void inject_block(system::json::object& out,
        const database::header_link& link,
        const system::chain::header& header) const NOEXCEPT;

    /// Add context to a transaction model of a block with embedded txs.
    virtual void inject_block_tx(system::json::object& out,
        const system::chain::transaction& tx, bool populated,
        bool prevouts) const NOEXCEPT;

    /// Complete the model of a block with embedded txs.
    virtual void finish_block(system::json::object& out) const NOEXCEPT;

    /// An output spent by a pooled tx is spent when the mempool is included.
    virtual bool mempool_spends() const NOEXCEPT;

    /// The verbose getrawmempool result of the pool entries.
    virtual bool verbose_mempool(system::json::value& out,
        const database::pool_entries& entries) const NOEXCEPT;

    /// The getmempoolinfo result of the pool fee rates.
    virtual bool mempool_information(system::json::object& out,
        const database::fee_rates& rates, uint64_t minimum, uint64_t relay,
        uint64_t increment) const NOEXCEPT;

    /// Handlers.
    void handle_get_best_block_hash(const code& ec,
        rpc_interface::get_best_block_hash) NOEXCEPT;
    void handle_get_block(const code& ec,
        rpc_interface::get_block, const std::string&,
        double verbosity) NOEXCEPT;
    void handle_get_block_chain_info(const code& ec,
        rpc_interface::get_block_chain_info) NOEXCEPT;
    void handle_get_block_count(const code& ec,
        rpc_interface::get_block_count) NOEXCEPT;
    void handle_get_block_filter(const code& ec,
        rpc_interface::get_block_filter, const std::string&,
        const std::string&) NOEXCEPT;
    virtual void handle_get_block_hash(const code& ec,
        rpc_interface::get_block_hash, double) NOEXCEPT;
    void handle_get_block_header(const code& ec,
        rpc_interface::get_block_header, const std::string&, bool) NOEXCEPT;
    void handle_get_block_stats(const code& ec,
        rpc_interface::get_block_stats, const network::rpc::value_t&,
        const network::rpc::array_t&) NOEXCEPT;
    void handle_get_chain_tx_stats(const code& ec,
        rpc_interface::get_chain_tx_stats, double,
        const std::string&) NOEXCEPT;
    void handle_get_tx_out(const code& ec,
        rpc_interface::get_tx_out, const std::string&, double, bool) NOEXCEPT;
    void handle_get_tx_out_set_info(const code& ec,
        rpc_interface::get_tx_out_set_info, const std::string&,
        const network::rpc::value_t&, bool) NOEXCEPT;
    void handle_prune_block_chain(const code& ec,
        rpc_interface::prune_block_chain, double) NOEXCEPT;
    void handle_save_mempool(const code& ec,
        rpc_interface::save_mempool) NOEXCEPT;
    void handle_scan_tx_out_set(const code& ec,
        rpc_interface::scan_tx_out_set, const std::string&,
        const network::rpc::array_t&) NOEXCEPT;
    void handle_verify_chain(const code& ec,
        rpc_interface::verify_chain, double, double) NOEXCEPT;
    void handle_dump_tx_out_set(const code& ec,
        rpc_interface::dump_tx_out_set) NOEXCEPT;
    void handle_load_tx_out_set(const code& ec,
        rpc_interface::load_tx_out_set) NOEXCEPT;
    void handle_get_tx_out_proof(const code& ec,
        rpc_interface::get_tx_out_proof, const network::rpc::array_t& txids,
        const std::string& blockhash) NOEXCEPT;
    void handle_verify_tx_out_proof(const code& ec,
        rpc_interface::verify_tx_out_proof, const std::string& proof) NOEXCEPT;
    void handle_get_block_from_peer(const code& ec,
        rpc_interface::get_block_from_peer) NOEXCEPT;
    void handle_get_chain_states(const code& ec,
        rpc_interface::get_chain_states) NOEXCEPT;
    void handle_get_chain_tips(const code& ec,
        rpc_interface::get_chain_tips) NOEXCEPT;
    void handle_get_deployment_info(const code& ec,
        rpc_interface::get_deployment_info,
        const std::string& blockhash) NOEXCEPT;
    void handle_get_descriptor_activity(const code& ec,
        rpc_interface::get_descriptor_activity,
        const network::rpc::array_t& blockhashes,
        const network::rpc::array_t& scanobjects,
        bool include_mempool) NOEXCEPT;
    void handle_get_difficulty(const code& ec,
        rpc_interface::get_difficulty) NOEXCEPT;
    void handle_precious_block(const code& ec,
        rpc_interface::precious_block, const std::string& blockhash) NOEXCEPT;
    void handle_scan_blocks(const code& ec,
        rpc_interface::scan_blocks, const std::string& action,
        const network::rpc::array_t& scanobjects, double start_height,
        double stop_height, const std::string& filtertype,
        const network::rpc::object_t& options) NOEXCEPT;
    void handle_wait_for_block(const code& ec,
        rpc_interface::wait_for_block, const std::string& blockhash,
        double timeout) NOEXCEPT;
    void handle_wait_for_block_height(const code& ec,
        rpc_interface::wait_for_block_height, double height,
        double timeout) NOEXCEPT;
    void handle_wait_for_new_block(const code& ec,
        rpc_interface::wait_for_new_block, double timeout,
        const std::string& current_tip) NOEXCEPT;
    void handle_get_mempool_ancestors(const code& ec,
        rpc_interface::get_mempool_ancestors, const std::string& txid,
        bool verbose) NOEXCEPT;
    void handle_get_mempool_cluster(const code& ec,
        rpc_interface::get_mempool_cluster) NOEXCEPT;
    void handle_get_mempool_descendants(const code& ec,
        rpc_interface::get_mempool_descendants, const std::string& txid,
        bool verbose) NOEXCEPT;
    void handle_get_mempool_entry(const code& ec,
        rpc_interface::get_mempool_entry, const std::string& txid) NOEXCEPT;
    void handle_get_mempool_info(const code& ec,
        rpc_interface::get_mempool_info) NOEXCEPT;
    void handle_get_raw_mempool(const code& ec,
        rpc_interface::get_raw_mempool, bool verbose,
        bool mempool_sequence) NOEXCEPT;
    void handle_get_tx_spending_prevout(const code& ec,
        rpc_interface::get_tx_spending_prevout,
        const network::rpc::array_t& outputs,
        const std::optional<network::rpc::object_t>& options) NOEXCEPT;
    void handle_import_mempool(const code& ec,
        rpc_interface::import_mempool, const std::string& filepath,
        const std::optional<network::rpc::object_t>& options) NOEXCEPT;

private:
    enum class wait : uint8_t { new_block, block, height };
    using wait_race = network::race_any<const code&>;
    using chain_state_cptr = system::chain::chain_state::cptr;

    struct waiter
    {
        typedef std::shared_ptr<waiter> ptr;

        wait type;
        size_t height;
        system::hash_digest hash;
        gate_t::ptr gate{};
        network::deadline::ptr timer{};
        network::proxy::object_key stop{};
        node::object_key events{};
        bool done{};
    };

    void handle_prioritize(const code& ec, size_t height,
        const gate_t::ptr& gate) NOEXCEPT;
    void do_precious_block(const code& ec, const gate_t::ptr& gate) NOEXCEPT;

    enum class set_hash : uint8_t { none, muhash, serialized };

    void do_get_tx_out_set_info(set_hash type, size_t height,
        const gate_t::ptr& gate) NOEXCEPT;
    void do_scan_tx_out_set(
        const std::shared_ptr<network::rpc::array_t>& objects,
        const gate_t::ptr& gate) NOEXCEPT;

    void do_scan_blocks(const std::shared_ptr<system::hashes>& keys,
        size_t from, size_t to, const gate_t::ptr& gate) NOEXCEPT;
    void do_get_descriptor_activity(
        const std::shared_ptr<network::rpc::array_t>& blockhashes,
        const std::shared_ptr<network::rpc::array_t>& scanobjects,
        bool include_mempool, const gate_t::ptr& gate) NOEXCEPT;
    using pending_histories = std::vector<std::pair<database::histories,
        database::tx_links>>;
    void finish_get_descriptor_activity(const code& ec,
        const node::pool_states_cptr& states,
        const std::shared_ptr<pending_histories>& pending,
        const std::shared_ptr<network::rpc::array_t>& activity,
        const std::shared_ptr<std::unordered_set<std::string>>& watch,
        const gate_t::ptr& gate) NOEXCEPT;

    void handle_mempool_info(const code& ec, const node::fee_rates_cptr& rates,
        uint64_t minimum, uint64_t relay, uint64_t increment,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_mempool_info(const code& ec,
        const node::fee_rates_cptr& rates, uint64_t minimum, uint64_t relay,
        uint64_t increment, const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_tx_out(const code& ec,
        const node::pool_states_cptr& states,
        const database::output_link& output_link, bool include_mempool,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_get_tx_spending_prevout(const code& ec,
        const node::pool_states_cptr& states,
        const std::shared_ptr<const system::chain::points>& prevouts,
        bool mempool_only, bool return_tx, const gate_t::ptr& gate) NOEXCEPT;
    void get_mempool_relatives(const std::string& txid, bool verbose,
        bool ancestors) NOEXCEPT;
    void handle_deployment_info(const code& ec,
        const chain_state_cptr& state, const gate_t::ptr& gate) NOEXCEPT;
    void complete_deployment_info(const chain_state_cptr& state,
        const gate_t::ptr& gate) NOEXCEPT;
    void send_deployment_info(const chain_state_cptr& state) NOEXCEPT;
    void handle_raw_mempool(const code& ec, const node::tx_links_cptr& links,
        bool verbose, bool sequence, const gate_t::ptr& gate) NOEXCEPT;
    void complete_raw_mempool(const code& ec, const node::tx_links_cptr& links,
        bool sequence, const gate_t::ptr& gate) NOEXCEPT;
    void handle_raw_entries(const code& ec,
        const node::pool_entries_cptr& entries,
        const gate_t::ptr& gate) NOEXCEPT;
    void do_get_raw_mempool(const node::pool_entries_cptr& entries,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_relative_entries(const code& ec,
        const node::pool_entries_cptr& entries,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_relative_entries(const code& ec,
        const node::pool_entries_cptr& entries,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_mempool_entry(const code& ec,
        const node::pool_entries_cptr& entries,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_mempool_entry(const code& ec,
        const node::pool_entries_cptr& entries,
        const gate_t::ptr& gate) NOEXCEPT;

    void handle_save_mempool_times(const code& ec,
        const node::pool_times_cptr& times,
        const gate_t::ptr& gate) NOEXCEPT;
    void do_save_mempool(const code& ec,
        const node::pool_times_cptr& times,
        const gate_t::ptr& gate) NOEXCEPT;
    void do_import_mempool(const std::string& filepath,
        const gate_t::ptr& gate) NOEXCEPT;
    void next_import(const system::chain::transactions_cptr& txs,
        size_t index, const gate_t::ptr& gate) NOEXCEPT;
    void handle_import(const code& ec, size_t,
        const system::chain::transactions_cptr& txs, size_t index,
        const gate_t::ptr& gate) NOEXCEPT;

    // Waits.
    void arm_wait(waiter&& waiting, double timeout) NOEXCEPT;
    bool handle_wait_event(const code& ec, node::event_value value,
        const waiter::ptr& waiting, const wait_race::ptr& race) NOEXCEPT;
    void handle_wait_subscribed(const code& ec, node::object_key key,
        const waiter::ptr& waiting, const wait_race::ptr& race) NOEXCEPT;
    void do_wait_subscribed(const code& ec, node::object_key key,
        const waiter::ptr& waiting, const wait_race::ptr& race) NOEXCEPT;
    void handle_wait_finish(const code& ec,
        const wait_race::ptr& race) NOEXCEPT;
    void handle_wait_complete(const code& ec,
        const waiter::ptr& waiting) NOEXCEPT;
    void do_wait_complete(const code& ec,
        const waiter::ptr& waiting) NOEXCEPT;
    bool wait_done(const waiter& waiting) const NOEXCEPT;
    void send_top() NOEXCEPT;

    // Utilities.
    void fail(const code& ec, const gate_t::ptr& gate) NOEXCEPT;
    void complete_object(network::rpc::object_t& result,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_value(network::rpc::value_t& result,
        const gate_t::ptr& gate) NOEXCEPT;

    // This is thread safe.
    std::atomic_bool stopping_{};
};

} // namespace server
} // namespace libbitcoin

#endif
