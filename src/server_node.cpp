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
    faucet_(configuration.server.wallet.faucet_amount,
        configuration.server.wallet.faucet_fee_rate,
        configuration.server.wallet.faucet_cooldown_minutes,
        configuration.server.wallet.faucet_daily_limit)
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

void server_node::open_claim(const std::string& client,
    const hash_digest& payee, faucet::open_handler&& handler) NOEXCEPT
{
    if (closed())
    {
        handler(network::error::service_stopped, {});
        return;
    }

    io::post(strand(),
        std::bind(&server_node::do_open_claim, this, client, payee,
            std::move(handler)));
}

void server_node::do_open_claim(const std::string& client,
    const hash_digest& payee,
    const faucet::open_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    size_t claim{};
    const auto ec = faucet_.open(claim, client, payee, faucet::clock::now());
    handler(ec, claim);
}

void server_node::fund_claim(size_t claim,
    const std::shared_ptr<unspent_outputs>& unspent, size_t top,
    const chain::script& payee, faucet::fund_handler&& handler) NOEXCEPT
{
    if (closed())
    {
        handler(network::error::service_stopped, {});
        return;
    }

    io::post(strand(),
        std::bind(&server_node::do_fund_claim, this, claim, unspent, top,
            payee, std::move(handler)));
}

void server_node::do_fund_claim(size_t claim,
    const std::shared_ptr<unspent_outputs>& unspent, size_t top,
    const chain::script& payee,
    const faucet::fund_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    outpoints spent{};
    const auto ec = faucet_.fund(spent, claim, *unspent, top, payee);
    handler(ec, spent);
}

void server_node::close_claim(size_t claim, bool paid) NOEXCEPT
{
    io::post(strand(),
        std::bind(&server_node::do_close_claim, this, claim, paid));
}

void server_node::do_close_claim(size_t claim, bool paid) NOEXCEPT
{
    BC_ASSERT(stranded());
    faucet_.close(claim, paid);
}

void server_node::fetch_claimed(faucet::paid_handler&& handler) NOEXCEPT
{
    if (closed())
    {
        handler(network::error::service_stopped, {});
        return;
    }

    io::post(strand(),
        std::bind(&server_node::do_fetch_claimed, this, std::move(handler)));
}

void server_node::do_fetch_claimed(
    const faucet::paid_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());
    handler(error::success, faucet_.paid(faucet::clock::now()));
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
        std::bind(&server_node::start_mempool_space, this, _1, handler));
}

void server_node::start_mempool_space(const code& ec,
    const result_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        handler(ec);
        return;
    }

    attach_mempool_space_session()->start(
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

session_mempool_space::ptr server_node::attach_mempool_space_session() NOEXCEPT
{
    return net::attach<session_mempool_space>(*this, config_,
        config_.server.mempool_space, service::mempool_space);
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

session_statsd::ptr server_node::attach_statsd_session() NOEXCEPT
{
    return net::attach<session_statsd>(*this, config_, config_.server.statsd);
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
