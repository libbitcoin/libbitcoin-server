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
#include <bitcoin/server/server_node.hpp>

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/sessions/sessions.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using namespace database;
using namespace network;
using namespace node;
using namespace std::placeholders;
constexpr auto relaxed = std::memory_order_relaxed;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

// net::strand() is safe to call from constructor (non-virtual).
server_node::server_node(query& query, const configuration& configuration,
    const logger& log) NOEXCEPT
  : full_node(query, configuration, log),
    config_(configuration),
    chaser_faucet_(*this, configuration.server.wallet)
{
}

server_node::~server_node() NOEXCEPT
{
}

// Properties.
// ----------------------------------------------------------------------------

void server_node::set_connections(uint8_t service, size_t count) NOEXCEPT
{
    connections_.at(service).store(count, relaxed);
}

std::vector<size_t> server_node::service_connections() const NOEXCEPT
{
    std::vector<size_t> out(connections_.size());
    for (size_t service{}; service < connections_.size(); ++service)
        out.at(service) = connections_.at(service).load(relaxed);

    return out;
}

const configuration& server_node::server_config() const NOEXCEPT
{
    return config_;
}

const settings& server_node::server_settings() const NOEXCEPT
{
    return config_.server;
}

// Faucet.
// ----------------------------------------------------------------------------

void server_node::claim_faucet(const std::string& client,
    const chain::script& payee, faucet::claim_handler&& handler) NOEXCEPT
{
    chaser_faucet_.claim(client, payee, std::move(handler));
}

void server_node::get_faucet_state(const std::string& client,
    faucet::state_handler&& handler) NOEXCEPT
{
    chaser_faucet_.get_state(client, std::move(handler));
}

// Sequences.
// ----------------------------------------------------------------------------

void server_node::do_start(const result_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (const auto ec = chaser_faucet_.start())
    {
        handler(ec);
        return;
    }

    full_node::do_start(handler);
}

// Base (net) invokes do_close().
void server_node::do_close() NOEXCEPT
{
    BC_ASSERT(stranded());
    chaser_faucet_.stopping(network::error::service_stopped);
    full_node::do_close();
}

void server_node::run(result_handler&& handler) NOEXCEPT
{
    // Base (net) invokes do_run().
    full_node::run(std::move(handler));
}

void server_node::do_run(const result_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    // Start services after node is running.
    full_node::do_run(std::bind(&server_node::start_admin, this, _1, handler));
}

void server_node::start_admin(const code& ec,
    const result_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        handler(ec);
        return;
    }

    attach_admin_session()->start(
        std::bind(&server_node::start_native, this, _1, handler));
}

void server_node::start_native(const code& ec,
    const result_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        handler(ec);
        return;
    }

    attach_native_session()->start(
        std::bind(&server_node::start_bitcoind, this, _1, handler));
}

void server_node::start_bitcoind(const code& ec,
    const result_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        handler(ec);
        return;
    }

    attach_bitcoind_session()->start(
        std::bind(&server_node::start_btcd, this, _1, handler));
}

void server_node::start_btcd(const code& ec,
    const result_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        handler(ec);
        return;
    }

    attach_btcd_session()->start(
        std::bind(&server_node::start_electrum, this, _1, handler));
}

void server_node::start_electrum(const code& ec,
    const result_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        handler(ec);
        return;
    }

    attach_electrum_session()->start(
        std::bind(&server_node::start_sparrow, this, _1, handler));
}

void server_node::start_sparrow(const code& ec,
    const result_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        handler(ec);
        return;
    }

    attach_sparrow_session()->start(
        std::bind(&server_node::start_esplora, this, _1, handler));
}

void server_node::start_esplora(const code& ec,
    const result_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        handler(ec);
        return;
    }

    attach_esplora_session()->start(
        std::bind(&server_node::start_stratum_v1, this, _1, handler));
}

void server_node::start_stratum_v1(const code& ec,
    const result_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        handler(ec);
        return;
    }

    attach_stratum_v1_session()->start(
        std::bind(&server_node::start_stratum_v2, this, _1, handler));
}

void server_node::start_stratum_v2(const code& ec,
    const result_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        handler(ec);
        return;
    }

    attach_stratum_v2_session()->start(
        std::bind(&server_node::start_stratum_sl, this, _1, handler));
}

void server_node::start_stratum_sl(const code& ec,
    const result_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        handler(ec);
        return;
    }

    attach_stratum_sl_session()->start(
        std::bind(&server_node::start_zmq, this, _1, handler));
}

void server_node::start_zmq(const code& ec,
    const result_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        handler(ec);
        return;
    }

    attach_zmq_session()->start(
        std::bind(&server_node::start_accounting, this, _1, handler));
}

void server_node::start_accounting(const code& ec,
    const result_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        handler(ec);
        return;
    }

    attach_accounting_session()->start(
        std::bind(&server_node::start_statsd, this, _1, handler));
}

void server_node::start_statsd(const code& ec,
    const result_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        handler(ec);
        return;
    }

    attach_statsd_session()->start(move_copy(handler));
}

// Session attachments.
// ----------------------------------------------------------------------------

session_accounting::ptr server_node::attach_accounting_session() NOEXCEPT
{
    return net::attach<session_accounting>(*this, config_,
        config_.server.accounting, service::accounting);
}

session_admin::ptr server_node::attach_admin_session() NOEXCEPT
{
    return net::attach_service<session_admin>(*this, config_,
        config_.server.admin, service::admin);
}

session_native::ptr server_node::attach_native_session() NOEXCEPT
{
    return net::attach_service<session_native>(*this, config_,
        config_.server.native, service::native);
}

session_bitcoind::ptr server_node::attach_bitcoind_session() NOEXCEPT
{
    return net::attach_service<session_bitcoind>(*this, config_,
        config_.server.bitcoind, service::bitcoind);
}

session_btcd::ptr server_node::attach_btcd_session() NOEXCEPT
{
    return net::attach_service<session_btcd>(*this, config_,
        config_.server.btcd, service::btcd);
}

session_electrum::ptr server_node::attach_electrum_session() NOEXCEPT
{
    return net::attach_service<session_electrum>(*this, config_,
        config_.server.electrum, service::electrum);
}

session_sparrow::ptr server_node::attach_sparrow_session() NOEXCEPT
{
    return net::attach_service<session_sparrow>(*this, config_,
        config_.server.sparrow, service::sparrow);
}

session_esplora::ptr server_node::attach_esplora_session() NOEXCEPT
{
    return net::attach_service<session_esplora>(*this, config_,
        config_.server.esplora, service::esplora);
}

session_stratum_v1::ptr server_node::attach_stratum_v1_session() NOEXCEPT
{
    return net::attach_service<session_stratum_v1>(*this, config_,
        config_.server.stratum_v1, service::stratum_v1);
}

session_stratum_v2::ptr server_node::attach_stratum_v2_session() NOEXCEPT
{
    return net::attach_service<session_stratum_v2>(*this, config_,
        config_.server.stratum_v2, service::stratum_v2);
}

session_stratum_sl::ptr server_node::attach_stratum_sl_session() NOEXCEPT
{
    return net::attach_service<session_stratum_sl>(*this, config_,
        config_.server.stratum_sl, service::stratum_sl);
}

session_zmq::ptr
server_node::attach_zmq_session() NOEXCEPT
{
    return net::attach_service<session_zmq>(*this, config_,
        config_.server.zmq, service::zmq);
}

session_statsd::ptr server_node::attach_statsd_session() NOEXCEPT
{
    return net::attach<session_statsd>(*this, config_, config_.server.statsd);
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
