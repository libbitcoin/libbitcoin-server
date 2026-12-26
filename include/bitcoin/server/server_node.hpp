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
#ifndef LIBBITCOIN_SERVER_FULL_NODE_HPP
#define LIBBITCOIN_SERVER_FULL_NODE_HPP

#include <bitcoin/server/configuration.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/sessions/sessions.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

/// Thread safe.
class BCS_API server_node
  : public node::full_node
{
public:
    using store = node::store;
    using query = node::query;
    using result_handler = network::result_handler;
    typedef std::shared_ptr<server_node> ptr;

    /// Constructors.
    /// -----------------------------------------------------------------------

    server_node(query& query, const configuration& configuration,
        const network::logger& log) NOEXCEPT;

    ~server_node() NOEXCEPT;

    /// Sequences.
    /// -----------------------------------------------------------------------

    /// Run the node (inbound/outbound services).
    void run(result_handler&& handler) NOEXCEPT override;

    /// Properties.
    /// -----------------------------------------------------------------------

    /// Configuration for all libraries.
    virtual const server::configuration& server_config() const NOEXCEPT;
    ////const node::configuration& node_config() const NOEXCEPT override;

    /// Configuration settings for all libraries.
    ////const system::settings& system_settings() const NOEXCEPT override;
    ////const database::settings& database_settings() const NOEXCEPT override;
    ////const network::settings& network_settings() const NOEXCEPT override;
    ////const node::settings& node_settings() const NOEXCEPT override;
    virtual const server::settings& server_settings() const NOEXCEPT;

    /// The number of connected channels of the service (thread safe).
    void set_connections(uint8_t service, size_t count) NOEXCEPT override;
    std::vector<size_t> service_connections() const NOEXCEPT override;

    /// Faucet.
    /// -----------------------------------------------------------------------

    /// Open a claim of the client paying the payee (thread safe).
    virtual void open_claim(const std::string& client,
        const system::hash_digest& payee,
        faucet::open_handler&& handler) NOEXCEPT;

    /// Hold the unspent outputs that fund the open claim (thread safe).
    virtual void fund_claim(size_t claim,
        const std::shared_ptr<database::unspent_outputs>& unspent, size_t top,
        const system::chain::script& payee,
        faucet::fund_handler&& handler) NOEXCEPT;

    /// Close the open claim, paid or not (thread safe).
    virtual void close_claim(size_t claim, bool paid) NOEXCEPT;

    /// The satoshis of the claims of the day, paid or open (thread safe).
    virtual void fetch_claimed(faucet::paid_handler&& handler) NOEXCEPT;

protected:
    /// Session attachments.
    /// -----------------------------------------------------------------------

    /// Attach server sessions (base net doesn't specialize or start these).
    virtual session_accounting::ptr attach_accounting_session() NOEXCEPT;
    virtual session_admin::ptr attach_admin_session() NOEXCEPT;
    virtual session_native::ptr attach_native_session() NOEXCEPT;
    virtual session_bitcoind::ptr attach_bitcoind_session() NOEXCEPT;
    virtual session_btcd::ptr attach_btcd_session() NOEXCEPT;
    virtual session_electrum::ptr attach_electrum_session() NOEXCEPT;
    virtual session_sparrow::ptr attach_sparrow_session() NOEXCEPT;
    virtual session_esplora::ptr attach_esplora_session() NOEXCEPT;
    virtual session_mempool_space::ptr attach_mempool_space_session() NOEXCEPT;
    virtual session_stratum_v1::ptr attach_stratum_v1_session() NOEXCEPT;
    virtual session_stratum_v2::ptr attach_stratum_v2_session() NOEXCEPT;
    virtual session_stratum_sl::ptr attach_stratum_sl_session() NOEXCEPT;
    virtual session_zmq::ptr
        attach_zmq_session() NOEXCEPT;
    virtual session_statsd::ptr attach_statsd_session() NOEXCEPT;

    /// Virtual handlers.
    /// -----------------------------------------------------------------------
    void do_run(const result_handler& handler) NOEXCEPT override;

private:
    using service_counts = std::array<std::atomic<size_t>,
        add1(to_value(service::accounting))>;

    void start_admin(const code& ec, const result_handler& handler) NOEXCEPT;
    void start_native(const code& ec, const result_handler& handler) NOEXCEPT;
    void start_bitcoind(const code& ec, const result_handler& handler) NOEXCEPT;
    void start_btcd(const code& ec, const result_handler& handler) NOEXCEPT;
    void start_electrum(const code& ec, const result_handler& handler) NOEXCEPT;
    void start_sparrow(const code& ec, const result_handler& handler) NOEXCEPT;
    void start_esplora(const code& ec, const result_handler& handler) NOEXCEPT;
    void start_mempool_space(const code& ec,
        const result_handler& handler) NOEXCEPT;
    void start_stratum_v1(const code& ec, const result_handler& handler) NOEXCEPT;
    void start_stratum_v2(const code& ec, const result_handler& handler) NOEXCEPT;
    void start_stratum_sl(const code& ec, const result_handler& handler) NOEXCEPT;
    void start_zmq(const code& ec, const result_handler& handler) NOEXCEPT;
    void start_statsd(const code& ec, const result_handler& handler) NOEXCEPT;
    void start_accounting(const code& ec, const result_handler& handler) NOEXCEPT;

    void do_open_claim(const std::string& client,
        const system::hash_digest& payee,
        const faucet::open_handler& handler) NOEXCEPT;
    void do_fund_claim(size_t claim,
        const std::shared_ptr<database::unspent_outputs>& unspent, size_t top,
        const system::chain::script& payee,
        const faucet::fund_handler& handler) NOEXCEPT;
    void do_close_claim(size_t claim, bool paid) NOEXCEPT;
    void do_fetch_claimed(const faucet::paid_handler& handler) NOEXCEPT;

    // These are thread safe.
    const configuration& config_;
    service_counts connections_{};

    // This is protected by strand.
    faucet faucet_;
};

} // namespace server
} // namespace libbitcoin

#endif
