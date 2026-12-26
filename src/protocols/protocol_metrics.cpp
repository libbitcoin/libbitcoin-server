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
#include <bitcoin/server/protocols/protocol.hpp>

#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using namespace network;
using kind = node::metric::type;
using metric_families = node::metric_families;
using snapshot = node::chaser_metrics::snapshot;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

static void collect_services(metric_families& out,
    const snapshot& values, const settings& settings) NOEXCEPT
{
    const std::array services
    {
        std::tuple{ service::admin, "admin", settings.admin.connections },
        std::tuple{ service::native, "native", settings.native.connections },
        std::tuple
        {
            service::bitcoind, "bitcoind", settings.bitcoind.connections
        },
        std::tuple{ service::btcd, "btcd", settings.btcd.connections },
        std::tuple
        {
            service::electrum, "electrum", settings.electrum.connections
        },
        std::tuple{ service::sparrow, "sparrow", settings.sparrow.connections },
        std::tuple{ service::esplora, "esplora", settings.esplora.connections },
        std::tuple
        {
            service::mempool_space, "mempool_space",
            settings.mempool_space.connections
        },
        std::tuple
        {
            service::stratum_v1, "stratum_v1", settings.stratum_v1.connections
        },
        std::tuple
        {
            service::stratum_v2, "stratum_v2", settings.stratum_v2.connections
        },
        std::tuple
        {
            service::stratum_sl, "stratum_sl", settings.stratum_sl.connections
        },
        std::tuple{ service::zmq, "zmq", settings.zmq.connections },
        std::tuple
        {
            service::accounting, "accounting", settings.accounting.connections
        }
    };

    auto& counts = add_metric(out, "bs_connections", kind::gauge);
    for (const auto& [value, name, limit]: services)
        counts.add(values.services.at(to_value(value)),
            { { "service", name } });

    auto& limits = add_metric(out, "bs_connections_limit", kind::gauge);
    for (const auto& [value, name, limit]: services)
        limits.add(limit, { { "service", name } });
}

// Satoshis per virtual kilobyte, absent where not estimable.
static void collect_fees(metric_families& out,
    const snapshot& values) NOEXCEPT
{
    const auto& rates = values.rates;
    const auto& targets = node::chaser_metrics::targets;
    auto& family = add_metric(out, "bs_fee_estimate", kind::gauge);
    for (size_t index{}; index < rates.size(); ++index)
    {
        if (!rates.at(index).has_value())
            continue;

        family.add(rates.at(index).value(),
            { { "target", std::to_string(targets.at(index)) } });
    }
}

// Counters of closed channels plus the active channels of the last round.
static void collect_peers(metric_families& out,
    const snapshot& values, const network::settings& network) NOEXCEPT
{
    const auto& peers = values.active;
    const auto& closed = values.network.closed;
    const auto& names = messages::peer::registry::commands();

    auto& counts = add_metric(out, "bs_peers", kind::gauge);
    counts.add(peers.inbound, { { "direction", "inbound" } });
    counts.add(peers.outbound, { { "direction", "outbound" } });
    counts.add(peers.manual, { { "direction", "manual" } });

    add_metric(out, "bs_peers_encrypted", kind::gauge).add(peers.encrypted);

    auto& pings = add_metric(out, "bs_peer_ping_seconds", kind::gauge);
    pings.add(peers.minimum_ping, { { "stat", "minimum" } });
    pings.add(peers.average_ping, { { "stat", "average" } });
    pings.add(peers.maximum_ping, { { "stat", "maximum" } });

    add_metric(out, "bs_peers_inbound_limit", kind::gauge).add(
        network.inbound.connections);

    if (!is_zero(peers.oldest_created))
    {
        const auto now = network::unix_time();
        auto& ages = add_metric(out, "bs_peer_age_seconds", kind::gauge);
        ages.add(floored_subtract(now, peers.oldest_created),
            { { "stat", "oldest" } });
        ages.add(floored_subtract(now, peers.newest_created),
            { { "stat", "newest" } });
    }

    const auto sent = ceilinged_add(closed.sent, peers.bytes_sent);
    const auto received = ceilinged_add(closed.received,
        peers.bytes_received);

    add_metric(out, "bs_bytes_sent_total", kind::counter).add(sent);
    add_metric(out, "bs_bytes_received_total", kind::counter).add(received);

    auto& messages = add_metric(out, "bs_messages_total", kind::counter);
    for (size_t index{}; index < names.size(); ++index)
    {
        const auto sends = ceilinged_add(
            closed.messages_sent_by_message.at(index),
            peers.messages_sent_by_message.at(index));
        const auto receipts = ceilinged_add(
            closed.messages_received_by_message.at(index),
            peers.messages_received_by_message.at(index));

        const std::string name{ names.at(index) };
        messages.add(sends, { { "direction", "sent" }, { "message", name } });
        messages.add(receipts,
            { { "direction", "received" }, { "message", name } });
    }

    auto& bytes = add_metric(out, "bs_message_bytes_total", kind::counter);
    for (size_t index{}; index < names.size(); ++index)
    {
        const auto bytes_sent = ceilinged_add(
            closed.bytes_sent_by_message.at(index),
            peers.bytes_sent_by_message.at(index));
        const auto bytes_received = ceilinged_add(
            closed.bytes_received_by_message.at(index),
            peers.bytes_received_by_message.at(index));

        const std::string name{ names.at(index) };
        bytes.add(bytes_sent,
            { { "direction", "sent" }, { "message", name } });
        bytes.add(bytes_received,
            { { "direction", "received" }, { "message", name } });
    }

    // Address types by BIP155 network identifier, tor versions combined.
    static constexpr std::array<std::string_view, 7> networks
    {
        "", "ipv4", "ipv6", "onion", "onion", "i2p", "cjdns"
    };

    std::map<std::string_view, size_t> addresses{};
    const auto& counts_by_network = values.network.addresses;
    for (size_t index{ one }; index < counts_by_network.size(); ++index)
        addresses[networks.at(index)] += counts_by_network.at(index);

    auto& family = add_metric(out, "bs_addresses", kind::gauge);
    for (const auto& [name, count]: addresses)
        family.add(count, { { "network", std::string{ name } } });
}

static void collect_chain(metric_families& out,
    const snapshot& values) NOEXCEPT
{
    const auto& chain = values.chain;
    add_metric(out, "bs_candidate_height", kind::gauge).add(chain.candidate);
    add_metric(out, "bs_confirmed_height", kind::gauge).add(chain.confirmed);
    add_metric(out, "bs_current", kind::gauge).add(to_int(chain.current));

    if (chain.difficulty.has_value())
        add_metric(out, "bs_difficulty", kind::gauge).add(
            chain.difficulty.value());
}

static void collect_store(metric_families& out,
    const snapshot& values) NOEXCEPT
{
    const auto& state = values.store;
    auto& store = add_metric(out, "bs_store_bytes", kind::gauge);
    store.add(state.store_head, { { "part", "head" } });
    store.add(state.store_body, { { "part", "body" } });

    auto& archived = add_metric(out, "bs_archive_bytes", kind::gauge);
    archived.add(state.archive_head, { { "part", "head" } });
    archived.add(state.archive_body, { { "part", "body" } });

    add_metric(out, "bs_pool_bytes", kind::gauge).add(state.pool);

    if (state.disk_free.has_value())
        add_metric(out, "bs_store_disk_free_bytes", kind::gauge).add(
            state.disk_free.value());

    if (state.disk_read.has_value())
    {
        add_metric(out, "bs_store_disk_read_bytes_total",
            kind::counter).add(state.disk_read.value());
        add_metric(out, "bs_store_disk_written_bytes_total",
            kind::counter).add(state.disk_written.value());
    }

    add_metric(out, "bs_store_fault", kind::gauge).add(to_int(state.fault));
    add_metric(out, "bs_store_full", kind::gauge).add(to_int(state.full));
    add_metric(out, "bs_store_space_required_bytes", kind::gauge).add(
        state.space_required);
}

// Totals of the mining pool since start, work in expected hashes.
static void collect_mining(metric_families& out,
    const snapshot& values) NOEXCEPT
{
    const auto& tally = values.tally;
    add_metric(out, "bs_mining_rigs", kind::gauge).add(tally.rigs);

    auto& shares = add_metric(out, "bs_mining_shares_total", kind::counter);
    shares.add(tally.accepted, { { "result", "accepted" } });
    shares.add(tally.rejected, { { "result", "rejected" } });

    add_metric(out, "bs_mining_work_total", kind::counter).add(
        tally.work.convert_to<double>());
    add_metric(out, "bs_mining_blocks_total", kind::counter).add(
        tally.blocks);
}

static void collect_identity(metric_families& out) NOEXCEPT
{
    add_metric(out, "bs_build_info", kind::gauge).add(1,
        { { "version", LIBBITCOIN_SERVER_VERSION } });
}

// Standard process metrics, absent where the platform provides no source.
static void collect_process(metric_families& out,
    const snapshot& values, time_t start) NOEXCEPT
{
    const auto& process = values.process;
    if (process.processor > 0.0)
        add_metric(out, "process_cpu_seconds_total", kind::counter).add(
            process.processor);

    if (!is_zero(process.resident))
        add_metric(out, "process_resident_memory_bytes", kind::gauge).add(
            process.resident);

    if (!is_zero(process.memory))
        add_metric(out, "process_virtual_memory_bytes", kind::gauge).add(
            process.memory);

    if (!is_zero(process.handles))
        add_metric(out, "process_open_fds", kind::gauge).add(
            process.handles);

    if (!is_zero(process.handle_limit))
        add_metric(out, "process_max_fds", kind::gauge).add(
            process.handle_limit);

    add_metric(out, "process_start_time_seconds", kind::gauge).add(
        start);
}

// Host memory and processors, absent where the platform provides no source.
static void collect_system(metric_families& out,
    const snapshot& values) NOEXCEPT
{
    const auto& host = values.host;
    auto& memory = add_metric(out, "bs_system_memory_bytes", kind::gauge);
    memory.add(host.physical, { { "state", "physical" } });
    memory.add(host.available, { { "state", "available" } });
    memory.add(host.free, { { "state", "free" } });

    if (!is_zero(host.pressure))
        add_metric(out, "bs_system_memory_pressure", kind::gauge).add(
            host.pressure);

    if (!is_zero(host.compressed))
        add_metric(out, "bs_system_compressed_bytes", kind::gauge).add(
            host.compressed);

    add_metric(out, "bs_system_cores", kind::gauge).add(host.cores);
}

metric_families protocol::to_families(const snapshot& values) const NOEXCEPT
{
    const auto& config = server_config();
    auto out = values.events;
    collect_peers(out, values, config.network);
    collect_chain(out, values);
    collect_fees(out, values);
    collect_store(out, values);
    collect_services(out, values, config.server);
    collect_mining(out, values);
    collect_identity(out);
    collect_process(out, values, start_time());
    collect_system(out, values);
    return out;
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
