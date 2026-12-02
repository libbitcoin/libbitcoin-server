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
    extranonces_(emplace_shared<extranonces>()),
    miners_(emplace_shared<miners>())
{
}

server_node::~server_node() NOEXCEPT
{
}

// Properties.
// ----------------------------------------------------------------------------

extranonces::prefix server_node::allocate_prefix(size_t size) NOEXCEPT
{
    return extranonces_->allocate(size);
}

const miners::ptr& server_node::mining() const NOEXCEPT
{
    return miners_;
}

void server_node::set_connections(uint8_t service, size_t count) NOEXCEPT
{
    connections_.at(service).store(count, relaxed);
}

size_t server_node::connections(server::service value) const NOEXCEPT
{
    return connections_.at(to_value(value)).load(relaxed);
}

const configuration& server_node::server_config() const NOEXCEPT
{
    return config_;
}

const settings& server_node::server_settings() const NOEXCEPT
{
    return config_.server;
}

// Sequences.
// ----------------------------------------------------------------------------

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

    const auto& stratum = config_.server.stratum_v1;
    const auto& wallet = config_.server.wallet;
    system::chain::script payout{};
    if (stratum.enabled() && !stratum.payout_address.empty() &&
        output_script(payout, stratum.payout_address, wallet.p2kh_prefix,
            wallet.p2sh_prefix, wallet.witness_prefix))
    {
        handler(network::error::invalid_configuration);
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

    attach_zmq_session()->start(move_copy(handler));
}

// Session attachments.
// ----------------------------------------------------------------------------

session_admin::ptr server_node::attach_admin_session() NOEXCEPT
{
    return net::attach<session_admin>(*this, config_,
        config_.server.admin, service::admin);
}

session_native::ptr server_node::attach_native_session() NOEXCEPT
{
    return net::attach<session_native>(*this, config_,
        config_.server.native, service::native);
}

session_bitcoind::ptr server_node::attach_bitcoind_session() NOEXCEPT
{
    return net::attach<session_bitcoind>(*this, config_,
        config_.server.bitcoind, service::bitcoind);
}

session_btcd::ptr server_node::attach_btcd_session() NOEXCEPT
{
    return net::attach<session_btcd>(*this, config_,
        config_.server.btcd, service::btcd);
}

session_electrum::ptr server_node::attach_electrum_session() NOEXCEPT
{
    return net::attach<session_electrum>(*this, config_,
        config_.server.electrum, service::electrum);
}

session_sparrow::ptr server_node::attach_sparrow_session() NOEXCEPT
{
    return net::attach<session_sparrow>(*this, config_,
        config_.server.sparrow, service::sparrow);
}

session_esplora::ptr server_node::attach_esplora_session() NOEXCEPT
{
    return net::attach<session_esplora>(*this, config_,
        config_.server.esplora, service::esplora);
}

session_stratum_v1::ptr server_node::attach_stratum_v1_session() NOEXCEPT
{
    return net::attach<session_stratum_v1>(*this, config_,
        config_.server.stratum_v1, service::stratum_v1);
}

session_stratum_v2::ptr server_node::attach_stratum_v2_session() NOEXCEPT
{
    return net::attach<session_stratum_v2>(*this, config_,
        config_.server.stratum_v2, service::stratum_v2);
}

session_stratum_sl::ptr server_node::attach_stratum_sl_session() NOEXCEPT
{
    return net::attach<session_stratum_sl>(*this, config_,
        config_.server.stratum_sl, service::stratum_sl);
}

session_zmq::ptr
server_node::attach_zmq_session() NOEXCEPT
{
    return net::attach<session_zmq>(*this, config_,
        config_.server.zmq, service::zmq);
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
