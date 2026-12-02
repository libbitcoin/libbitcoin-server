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
    network::net::totals_handler&& handler) const NOEXCEPT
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

extranonces::prefix session::allocate_prefix(size_t size) const NOEXCEPT
{
    return node_.allocate_prefix(size);
}

const miners::ptr& session::mining() const NOEXCEPT
{
    return node_.mining();
}

const node::meters::ptr& session::metrics() const NOEXCEPT
{
    return node_.stats().metrics();
}

size_t session::connections(service value) const NOEXCEPT
{
    return node_.connections(value);
}

const node::chaser_stats& session::stats() const NOEXCEPT
{
    return node_.stats();
}

} // namespace server
} // namespace libbitcoin
