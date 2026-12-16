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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_BITCOIND_MINING_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_BITCOIND_MINING_HPP

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/interfaces.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind_dispatch.hpp>

namespace libbitcoin {

// The dispatch metaprogramming is isolated to the subgroup translation unit.
extern template class BCS_EXTERN network::rpc::dispatcher<
    server::interface::bitcoind_mining>;

namespace server {

// The dispatch metaprogramming is isolated to the subgroup translation unit.
extern template class BCS_EXTERN protocol_bitcoind_dispatch<
    interface::bitcoind_mining>;

class BCS_API protocol_bitcoind_mining
  : public protocol_bitcoind_dispatch<interface::bitcoind_mining>,
    protected network::tracker<protocol_bitcoind_mining>
{
public:
    typedef std::shared_ptr<protocol_bitcoind_mining> ptr;
    using rpc_interface = interface::bitcoind_mining;

    inline protocol_bitcoind_mining(const auto& session,
        const network::channel::ptr& channel,
        const options_t& options) NOEXCEPT
      : protocol_bitcoind_dispatch<rpc_interface>(session, channel, options),
        network::tracker<protocol_bitcoind_mining>(session->log),
        channel_(std::dynamic_pointer_cast<channel_bitcoind>(channel))
    {
    }

    void start() NOEXCEPT override;
    void stopping(const code& ec) NOEXCEPT override;

protected:
    using chain_state_cptr = system::chain::chain_state::cptr;

    /// The getnetworkhashps default window (blocks).
    static constexpr auto hash_ps_window = static_cast<size_t>(
        std::tuple_element_t<0, rpc_interface::get_network_hash_ps::
            args_native>::default_value());

    /// Network hashes per second over window blocks ending at target height.
    bool network_hash_ps(double& out, size_t target,
        size_t window) const NOEXCEPT;

    /// Complete a getblocktemplate result.
    virtual void finish_template(network::rpc::object_t& out) const NOEXCEPT;

    /// Handlers.
    void handle_get_network_hash_ps(const code& ec,
        rpc_interface::get_network_hash_ps, double nblocks,
        double height) NOEXCEPT;
    void handle_get_mining_info(const code& ec,
        rpc_interface::get_mining_info) NOEXCEPT;
    void handle_submit_block(const code& ec,
        rpc_interface::submit_block, const std::string& hexdata,
        const std::string& dummy) NOEXCEPT;
    void handle_submit_header(const code& ec,
        rpc_interface::submit_header, const std::string& hexdata) NOEXCEPT;
    void handle_get_block_template(const code& ec,
        rpc_interface::get_block_template,
        const network::rpc::object_t& template_request) NOEXCEPT;
    void handle_get_prioritised_transactions(const code& ec,
        rpc_interface::get_prioritised_transactions) NOEXCEPT;
    void handle_prioritise_transaction(const code& ec,
        rpc_interface::prioritise_transaction) NOEXCEPT;

private:
    using longpoll_race = network::race_any<const code&>;
    using header_cptr = system::chain::header::cptr;
    using block_cptr = system::chain::view::block::cptr;

    // Outcome of a submitted block.
    enum class submission
    {
        // Confirmable.
        accepted,

        // Archived before, and valid.
        duplicate,

        // Archived before, and not yet validated.
        duplicate_inconclusive,

        // Archived before (or its header), and not confirmable.
        duplicate_invalid,

        // Not of the candidate chain.
        inconclusive,

        // Parent is not confirmable.
        bad_parent,

        // Not valid, by the code.
        rejected,

        // Not determined, by fault.
        failed
    };

    struct longpoll
    {
        typedef std::shared_ptr<longpoll> ptr;

        uint64_t sequence;
        uint32_t declared{};
        gate_t::ptr gate{};
        network::proxy::object_key stop{};
        node::object_key events{};
        bool done{};
    };

    // Pool completions (bounced to the channel strand).
    void handle_mining_state(const code& ec, const chain_state_cptr& state,
        const gate_t::ptr& gate) NOEXCEPT;
    void handle_mining_info(const code& ec, const node::tx_links_cptr& links,
        const chain_state_cptr& state, const gate_t::ptr& gate) NOEXCEPT;
    virtual void do_mining_info(const code& ec, size_t pooled,
        const chain_state_cptr& state, const gate_t::ptr& gate) NOEXCEPT;

    // Block is archived by mining pool as channel share, gate held until
    // answered (bip22) as confirmable or not.
    void submit_block(const header_cptr& header, const block_cptr& block,
        const gate_t::ptr& gate) NOEXCEPT;
    void organize_block(const header_cptr& header, const block_cptr& block,
        network::result_handler&& handler) NOEXCEPT;
    void handle_organize_block(const code& ec,
        const system::hash_digest& hash, const gate_t::ptr& gate) NOEXCEPT;
    void do_organize_block(const code& ec, const system::hash_digest& hash,
        const gate_t::ptr& gate) NOEXCEPT;
    bool handle_chase(const code& ec, node::event_value value) NOEXCEPT;
    void do_submitted(const code& ec, node::event_value value) NOEXCEPT;
    void complete(const database::header_link& link, submission outcome,
        const code& ec) NOEXCEPT;
    void handle_submitted(const system::hash_digest& hash,
        submission outcome, const code& ec) NOEXCEPT;

    // Organize completions (bounced to the channel strand).
    void handle_organize_header(const code& ec, size_t height,
        const gate_t::ptr& gate) NOEXCEPT;
    void do_submit_header(const code& ec, const gate_t::ptr& gate) NOEXCEPT;

    // Template completions (bounced to the channel strand).
    void handle_template(const code& ec,
        const node::block_template::cptr& held, uint32_t declared,
        const gate_t::ptr& gate) NOEXCEPT;
    void do_template(const code& ec, const node::block_template::cptr& held,
        uint32_t declared, const gate_t::ptr& gate) NOEXCEPT;

    // Long polls.
    bool is_current(uint64_t& sequence,
        const network::rpc::value_t& longpollid) const NOEXCEPT;
    void arm_longpoll(uint64_t sequence, uint32_t declared,
        const gate_t::ptr& gate) NOEXCEPT;
    bool handle_longpoll_event(const code& ec, node::event_value value,
        const longpoll::ptr& poll, const longpoll_race::ptr& race) NOEXCEPT;
    void handle_longpoll_subscribed(const code& ec, node::object_key key,
        const longpoll::ptr& poll, const longpoll_race::ptr& race) NOEXCEPT;
    void do_longpoll_subscribed(const code& ec, node::object_key key,
        const longpoll::ptr& poll, const longpoll_race::ptr& race) NOEXCEPT;
    void handle_longpoll_stop(const code& ec,
        const longpoll_race::ptr& race) NOEXCEPT;
    void handle_longpoll_complete(const code& ec,
        const longpoll::ptr& poll) NOEXCEPT;
    void do_longpoll_complete(const code& ec,
        const longpoll::ptr& poll) NOEXCEPT;
    bool longpoll_done(const longpoll& poll) const NOEXCEPT;

    // This is mostly thread safe, and used in a thread safe manner.
    const channel_bitcoind::ptr channel_;
};

} // namespace server
} // namespace libbitcoin

#endif
