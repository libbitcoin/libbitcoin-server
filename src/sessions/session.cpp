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
#include <bitcoin/server/sessions/session.hpp>

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/server_node.hpp>

namespace libbitcoin {
namespace server {

network::config::address_counts session::address_counts() const NOEXCEPT
{
    return node_.address_counts();
}

void session::dump_addresses(
    network::address_handler&& handler) const NOEXCEPT
{
    node_.dump_addresses(std::move(handler));
}

void session::fetch_totals(
    network::net::totals::handler&& handler) const NOEXCEPT
{
    node_.fetch_totals(std::move(handler));
}

void session::demand_wire_tx(bool demand) const NOEXCEPT
{
    node_.demand_wire_tx(demand);
}

void session::demand_wire_block(bool demand) const NOEXCEPT
{
    node_.demand_wire_block(demand);
}

const node::chaser_metrics& session::metrics() const NOEXCEPT
{
    return node_.metrics();
}

void session::open_claim(const std::string& client,
    const system::hash_digest& payee,
    faucet::open_handler&& handler) const NOEXCEPT
{
    node_.open_claim(client, payee, std::move(handler));
}

void session::fund_claim(size_t claim,
    const std::shared_ptr<database::unspent_outputs>& unspent, size_t top,
    const system::chain::script& payee,
    faucet::fund_handler&& handler) const NOEXCEPT
{
    node_.fund_claim(claim, unspent, top, payee, std::move(handler));
}

void session::close_claim(size_t claim, bool paid) const NOEXCEPT
{
    node_.close_claim(claim, paid);
}

void session::fetch_claimed(faucet::paid_handler&& handler) const NOEXCEPT
{
    node_.fetch_claimed(std::move(handler));
}

void session::get_snapshot(
    node::chaser_metrics::snapshot_handler&& handler) const NOEXCEPT
{
    node_.get_snapshot(std::move(handler));
}

void session::get_snapshots(uint64_t number,
    node::chaser_metrics::snapshots_handler&& handler) const NOEXCEPT
{
    node_.get_snapshots(number, std::move(handler));
}

} // namespace server
} // namespace libbitcoin
