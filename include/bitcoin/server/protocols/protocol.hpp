/**
 * Copyright (c) 2011-2027 libbitcoin developers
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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_HPP

#include <bitcoin/server/configuration.hpp>
#include <bitcoin/server/define.hpp>

// Only session.hpp.
#include <bitcoin/server/sessions/session.hpp>

namespace libbitcoin {
namespace server {

/// Abstract base server protocol.
class BCS_API protocol
  : public node::protocol,
    protected network::tracker<protocol>
{
public:
    typedef std::shared_ptr<protocol> ptr;
    using gate_t = network::channel::gate_t;
    using pending_histories = std::vector<std::pair<database::histories,
        database::tx_links>>;

    /// Connections are dropped until the confirmed chain is current.
    static constexpr bool delayed{ true };

    /// The maximum number of txs in a submitted package (bitcoind).
    static constexpr size_t maximum_package{ 25 };

    inline protocol(const auto& session,
        const network::channel::ptr& channel) NOEXCEPT
      : node::protocol(session, channel),
        network::tracker<protocol>(session->log),
        config_(session->server_config()),
        session_(session),
        channel_(channel)
    {
    }

    /// Configuration settings for all server libraries.
    inline const configuration& server_config() const NOEXCEPT
    {
        return config_;
    }

    /// Server config settings.
    inline const settings& server_settings() const NOEXCEPT
    {
        return server_config().server;
    }

    /// The number of host pool addresses by address type.
    inline network::config::address_counts address_counts() const NOEXCEPT
    {
        return session_->address_counts();
    }

    /// Get a randomized subset of pooled addresses.
    inline void dump_addresses(
        network::address_handler&& handler) const NOEXCEPT
    {
        session_->dump_addresses(std::move(handler));
    }

    /// Get the closed channel byte totals with the active identifiers.
    inline void fetch_totals(
        network::net::totals::handler&& handler) const NOEXCEPT
    {
        session_->fetch_totals(std::move(handler));
    }

    /// Count a channel demand for wire tx|block broadcasts (or uncount).
    inline void demand_wire_tx(bool demand) const NOEXCEPT
    {
        session_->demand_wire_tx(demand);
    }

    inline void demand_wire_block(bool demand) const NOEXCEPT
    {
        session_->demand_wire_block(demand);
    }

    /// Suspend all existing and future network connections.
    inline void fault(const code& ec) const NOEXCEPT
    {
        session_->fault(ec);
    }

    /// Subscribe to channel stop, key for unsubscribe (requires strand).
    inline network::proxy::object_key subscribe_stop(
        network::result_handler&& handler) const NOEXCEPT
    {
        return channel_->subscribe_stop(std::move(handler));
    }

    /// Unsubscribe from channel stop (requires strand).
    inline bool unsubscribe_stop(
        network::proxy::object_key key) const NOEXCEPT
    {
        return channel_->unsubscribe_stop(key);
    }

    /// Subscribe to chaser events, key to completer (any number per protocol).
    inline void subscribe_events(node::event_notifier&& handler,
        node::event_completer&& complete) const NOEXCEPT
    {
        session_->subscribe_chase(std::move(handler), std::move(complete));
    }

    /// Unsubscribe from chaser events, handler invoked with service_stopped.
    inline void unsubscribe_events(node::object_key key) const NOEXCEPT
    {
        session_->unsubscribe_chase(key);
    }

    /// The node metrics collector.
    inline const node::chaser_metrics& metrics() const NOEXCEPT
    {
        return session_->metrics();
    }

    /// Pay faucet claim of client to payee.
    inline void claim_faucet(const std::string& client,
        const system::chain::script& payee,
        faucet::claim_handler&& handler) const NOEXCEPT
    {
        session_->claim_faucet(client, payee, std::move(handler));
    }

    /// Funds and limits of faucet client.
    inline void get_faucet_state(const std::string& client,
        faucet::state_handler&& handler) const NOEXCEPT
    {
        session_->get_faucet_state(client, std::move(handler));
    }

    /// The latest metrics snapshot, null if none.
    inline void get_snapshot(
        node::chaser_metrics::snapshot_handler&& handler) const NOEXCEPT
    {
        session_->get_snapshot(std::move(handler));
    }

    /// The latest metrics snapshot and the numbered one, null if not retained.
    inline void get_snapshots(uint64_t number,
        node::chaser_metrics::snapshots_handler&& handler) const NOEXCEPT
    {
        session_->get_snapshots(number, std::move(handler));
    }

    /// The metric families of the metrics snapshot.
    node::metric_families to_families(
        const node::chaser_metrics::snapshot& values) const NOEXCEPT;

    /// Create a timer on the channel strand.
    inline network::deadline::ptr make_timer() const NOEXCEPT
    {
        return std::make_shared<network::deadline>(channel_->log,
            channel_->strand());
    }

    /// Height at and below which blocks may be pruned, zero if none.
    size_t get_pruned_height() const NOEXCEPT;

    /// Pool states of links, of one moment, handled off strand (thread safe).
    void get_states(const node::tx_links_cptr& links, bool conflicts,
        node::pool_states_handler&& handler) NOEXCEPT;

    /// As above, handled on the channel strand (requires strand).
    void get_stranded_states(const node::tx_links_cptr& links, bool conflicts,
        node::pool_states_handler&& handler) NOEXCEPT;

    /// Pool components of receipts, handled off strand (thread safe).
    void get_components(const node::pool_receipts_cptr& receipts,
        node::pool_components_handler&& handler) NOEXCEPT;

    /// Receipts of the address appended, if presented by their value.
    code get_receipts(database::pool_receipts& out,
        const std::atomic_bool& cancel, const system::hash_digest& key,
        size_t limit, bool conflicts,
        database::pool_outcome outcome) const NOEXCEPT;

    /// Unconfirmed history of the address appended to pending, its links to
    /// links and its receipts, if presented by their value, to receipts.
    code get_pending(pending_histories& pending, database::tx_links& links,
        database::pool_receipts& receipts, const std::atomic_bool& cancel,
        const system::hash_digest& key, size_t limit, bool conflicts,
        database::pool_outcome outcome) const NOEXCEPT;

    /// Links of pending histories by states appended, each once, in order.
    bool get_pending_links(database::tx_links& out, pending_histories& pending,
        const database::pool_states& states) const NOEXCEPT;

    /// Pool states of links, by outcome of receipts if not conflicts.
    void get_presented_states(const node::tx_links_cptr& links,
        const node::pool_receipts_cptr& receipts, bool conflicts,
        database::pool_outcome outcome,
        node::pool_states_handler&& handler) NOEXCEPT;

    /// As above, handled off strand.
    void get_outcome_states(const node::tx_links_cptr& links,
        const node::pool_receipts_cptr& receipts, bool conflicts,
        database::pool_outcome outcome,
        node::pool_states_handler&& handler) NOEXCEPT;

    /// Pool states of links of the address, as above.
    void get_address_states(const node::tx_links_cptr& links,
        const std::atomic_bool& cancel, const system::hash_digest& key,
        size_t limit, bool conflicts, database::pool_outcome outcome,
        node::pool_states_handler&& handler) NOEXCEPT;

    /// Conflicts of states that present each rival to some address set.
    static constexpr bool presented(bool conflicts,
        database::pool_outcome outcome) NOEXCEPT
    {
        return conflicts || outcome != database::pool_outcome::expected;
    }

    /// The tx is confirmable by states.
    static inline bool is_confirmable(const database::pool_states& states,
        const database::tx_link& link) NOEXCEPT
    {
        const auto pooled = states.find(link.value);
        return pooled != states.cend() &&
            pooled->second.state == database::tx_state::confirmable;
    }

    /// Txs not confirmed of spenders of the output or point (appended).
    template <typename Target>
    inline void get_spender_txs(database::tx_links& out,
        const Target& target) const NOEXCEPT
    {
        const auto& query = archive();
        for (const auto& in: query.to_spenders(target))
        {
            const auto tx = query.to_input_tx(in);
            if (!tx.is_terminal() && !query.is_confirmed_tx(tx))
                out.push_back(tx.value);
        }
    }

    /// Spender of the output or point confirmable by states, else terminal.
    template <typename Target>
    inline database::ins_link find_confirmable_spender(const Target& target,
        const database::pool_states& states) const NOEXCEPT
    {
        const auto& query = archive();
        for (const auto& in: query.to_spenders(target))
        {
            const auto tx = query.to_input_tx(in);
            if (is_confirmable(states, tx) && !query.is_confirmed_tx(tx))
                return in;
        }

        return {};
    }

private:
    size_t get_active_height(const system::hash_digest& hash) const NOEXCEPT;
    void handle_get_states(const code& ec,
        const node::pool_states_cptr& states,
        const node::pool_states_handler& handler) NOEXCEPT;
    void handle_get_stranded_states(const code& ec,
        const node::pool_states_cptr& states,
        const node::pool_states_handler& handler) NOEXCEPT;
    void handle_get_components(const code& ec,
        const node::pool_components_cptr& components,
        const node::pool_components_handler& handler) NOEXCEPT;

    // These are thread safe.
    const configuration& config_;
    const session::ptr session_;

    // This is mostly thread safe, and used in a thread safe manner.
    const network::channel::ptr channel_;
};

} // namespace server
} // namespace libbitcoin

// For use with secondary (e.g. notification) strands.
#define POST_NOTIFY(method, ...) notify<CLASS>(&CLASS::method, __VA_ARGS__)

// Qualified, as http protocols alias post as the request type.
#undef POST
#undef PARALLEL
#define POST(method, ...) \
    network::protocol::post<CLASS>(&CLASS::method __VA_OPT__(,) __VA_ARGS__)
#define PARALLEL(method, ...) \
    network::protocol::parallel<CLASS>(&CLASS::method __VA_OPT__(,) __VA_ARGS__)

#endif
