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
#include <bitcoin/server/protocols/protocol_admin.hpp>

#include <atomic>
#include <chrono>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/parsers/parsers.hpp>
#include <bitcoin/server/serializers/serializers.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using namespace network;
using namespace network::http;
using namespace std::placeholders;
using kind = node::metric::type;

#define CLASS protocol_admin
#define SUBSCRIBE_ADMIN(method, ...) \
    subscribe<CLASS>(&CLASS::method, __VA_ARGS__)

// Limited by json number domain and sentinel bit.
static_assert(node::events::unknown < 53u);
static_assert(network::levels::verbose < 53u);

// The fields of a rig row and the names of its workers.
static system::json::object to_identity(const mining_view::rig& rig) NOEXCEPT
{
    system::json::array workers{};
    for (const auto& worker: rig.workers)
        workers.emplace_back(worker);

    return
    {
        { "id", std::to_string(rig.id) },
        { "service", rig.service },
        { "transport", rig.transport },
        { "address", rig.address },
        { "client", rig.client },
        { "workers", std::move(workers) },
        { "connected", rig.connected },
        { "rejected", rig.rejected }
    };
}

static system::json::object to_share(const mining_view::share& share) NOEXCEPT
{
    return
    {
        { "time", share.time },
        { "height", share.height },
        { "difficulty", share.difficulty },
        { "result", share.block ? "submitted" : "accepted" }
    };
}

// Start.
// ----------------------------------------------------------------------------

void protocol_admin::start() NOEXCEPT
{
    BC_ASSERT(stranded());

    if (started())
        return;

    // Subscription methods.
    SUBSCRIBE_ADMIN(handle_get_log_subscribe, _1, _2, _3, _4);
    SUBSCRIBE_ADMIN(handle_get_event_subscribe, _1, _2, _3, _4);
    SUBSCRIBE_ADMIN(handle_get_mining, _1, _2, _3);
    SUBSCRIBE_ADMIN(handle_get_mining_subscribe, _1, _2, _3, _4);
    SUBSCRIBE_ADMIN(handle_get_metrics, _1, _2, _3, _4);
    protocol_native::start();
}

void protocol_admin::stopping(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    log_interest_->set(zero);
    event_interest_->set(zero);
    admin_dispatcher_.stop(ec);
    protocol_native::stopping(ec);
}

bool protocol_admin::administrative() const NOEXCEPT
{
    return true;
}

// Dispatch.
// ----------------------------------------------------------------------------

bool protocol_admin::try_dispatch_object(const http::request& request) NOEXCEPT
{
    BC_ASSERT(stranded());

    BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
    const auto target = request.target();
    BC_POP_WARNING()

    rpc::request_t model{};
    if (const auto ec = admin_target(model, target))
    {
        // An unrecognized admin target may be a native interface request.
        if (ec == error::invalid_target)
            return protocol_native::try_dispatch_object(request);

        // A target without a version or requesting html is a page request.
        if (ec == error::missing_version || ec == error::empty_path ||
            is_page_request(request))
            return false;

        send_bad_target(ec, *reset_request());
        return true;
    }

    // No media defaults injected for an http request.
    if (!admin_query(model, request))
    {
        send_bad_request();
        return true;
    }

    const auto media = strip_media(model);
    if (media == media_type::unknown)
    {
        send_not_acceptable();
        return true;
    }

    // Falls through to html page dispatch.
    if (media == media_type::text_html)
        return false;

    if (!admit(model, media))
    {
        send_not_acceptable();
        return true;
    }

    // The credential may be restricted to a subset of interface methods.
    if (!permitted(model.method))
    {
        send_forbidden();
        return true;
    }

    if (admin_dispatcher_.notify(model))
        send_bad_request();

    return true;
}

void protocol_admin::dispatch_websocket(const http::request& request) NOEXCEPT
{
    BC_ASSERT(stranded());

    // ws frames carry no headers, so ws authorization is enforced here, not by
    // channel (established by basic auth on upgrade request).
    if (!authorized())
    {
        send_unauthorized(request);
        return;
    }

    // Admin websocket interface supports only string requests.
    if (!request.body().contains<http::string_value>())
    {
        send_not_acceptable(request);
        return;
    }

    // Target with query string is passed via websocket string body.
    const auto target = request.body().get<http::string_value>();

    rpc::request_t model{};
    if (const auto ec = admin_target(model, target))
    {
        // An unrecognized admin target may be a native interface request.
        if (ec == error::invalid_target)
            protocol_native::dispatch_websocket(request);
        else
            send_bad_target(ec, request);

        return;
    }

    // Default to json by simulating a json accept header (format overrides).
    if (!admin_query(model, target, { media_type::application_json }))
    {
        send_bad_request(request);
        return;
    }

    if (!admit(model, strip_media(model)))
    {
        send_not_acceptable(request);
        return;
    }

    // The credential may be restricted to a subset of interface methods.
    if (!permitted(model.method))
    {
        send_forbidden(request);
        return;
    }

    if (admin_dispatcher_.notify(model))
        send_bad_request(request);
}

// Interface handlers.
// ----------------------------------------------------------------------------

void protocol_admin::handle_get_log_subscribe(const code& ec,
    admin_interface::log_subscribe, uint8_t /*version*/,
    uint64_t filter) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    // log outlives node, so cannot hold shared_ptr to the protocol.
    const auto previous = log_interest_->set(filter);
    if (!is_zero(filter) && !log_subscribed_)
    {
        auto handler = BIND_WEAK(handle_log, _1, _2, _3, _4);
        log.subscribe_messages(log_interest_, std::move(handler));
        log_subscribed_ = true;
    }

    send_json({ { "previous", previous } });
}

void protocol_admin::handle_get_event_subscribe(const code& ec,
    admin_interface::event_subscribe, uint8_t /*version*/,
    uint64_t filter) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    // log outlives node, so cannot hold shared_ptr to the protocol.
    const auto previous = event_interest_->set(filter);
    if (!is_zero(filter) && !event_subscribed_)
    {
        auto handler = BIND_WEAK(handle_event, _1, _2, _3, _4);
        log.subscribe_events(event_interest_, std::move(handler));
        event_subscribed_ = true;
    }

    send_json({ { "previous", previous } });
}

void protocol_admin::handle_get_mining(const code& ec,
    admin_interface::mining, uint8_t /*version*/) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    send_json(mining_snapshot());
}

// The snapshot is followed by the feed of the channel.
void protocol_admin::handle_get_mining_subscribe(const code& ec,
    admin_interface::mining_subscribe, uint8_t /*version*/,
    bool stop) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (!websocket())
    {
        send_not_acceptable();
        return;
    }

    channel_->set_feed(!stop);
    if (stop)
    {
        send_empty();
        return;
    }

    send_json(mining_snapshot());
}

void protocol_admin::handle_get_metrics(const code& ec,
    admin_interface::metrics, uint8_t /*version*/, uint8_t media) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (!metrics().get_meters()->enabled())
    {
        send_not_found();
        return;
    }

    const auto out = emplace_shared<measures>();
    out->media = media;
    estimate_fees(zero, out);
}

// Event handlers.
// ----------------------------------------------------------------------------

bool protocol_admin::handle_log(const code& ec, uint8_t level, time_t zulu,
    const std::string& message) NOEXCEPT
{
    if (stopped(ec))
        return false;

    if (websocket())
    {
        POST(do_log, level, zulu * 1'000_u64, message);
    }

    return true;
}

bool protocol_admin::handle_event(const code& ec, uint8_t event_,
    const logger::event_value& value, const logger::time& point) NOEXCEPT
{
    if (stopped(ec))
        return false;

    if (websocket())
    {
        POST(do_event, event_, to_zulu(point), logger::to_integer(value));
    }

    return true;
}

// Notification event handlers.
// ----------------------------------------------------------------------------
// Posted to the protocol strand.

void protocol_admin::do_log(uint8_t level, uint64_t zulu,
    const std::string& message) NOEXCEPT
{
    BC_ASSERT(stranded() && websocket());

    if (stopped())
        return;

    notify_json("log",
    {
        { "level", level },
        { "time", zulu },
        { "message", message }
    });
}

void protocol_admin::do_event(uint8_t event_, uint64_t zulu,
    uint64_t value_) NOEXCEPT
{
    BC_ASSERT(stranded() && websocket());

    if (stopped())
        return;

    notify_json("event",
    {
        { "event", event_ },
        { "value", value_ },
        { "time", zulu }
    });
}

// Utils.
// ----------------------------------------------------------------------------
// static/private

// Rigs are not active across a restart, so the shares of those active are
// since the start.
mining_view protocol_admin::mining() const NOEXCEPT
{
    return mining_view::read(archive(),
        possible_narrow_and_sign_cast<uint64_t>(start_time()),
        mining_view::now());
}

system::json::value protocol_admin::mining_snapshot() const NOEXCEPT
{
    const auto view = mining();
    system::json::array rigs{};
    for (const auto& rig: view.rigs)
    {
        system::json::array shares{};
        for (const auto& share: rig.shares)
            shares.push_back(to_share(share));

        system::json::array history{};
        for (const auto& sample: rig.history)
            history.push_back(system::json::array{ sample.time, sample.rate });

        system::json::value last{};
        if (rig.last_share.has_value())
            last = rig.last_share.value();

        auto item = to_identity(rig);
        item["difficulty"] = rig.difficulty;
        item["hashrate"] = rig.hashrate;
        item["accepted"] = rig.accepted;
        item["blocks"] = rig.blocks;
        item["last_share"] = std::move(last);
        item["shares"] = std::move(shares);
        item["history"] = std::move(history);
        rigs.push_back(std::move(item));
    }

    system::json::array blocks{};
    for (const auto& block: view.blocks)
        blocks.push_back(system::json::object
        {
            { "hash", encode_hash(block.hash) },
            { "height", block.height },
            { "time", block.time },
            { "rig", std::to_string(block.rig) }
        });

    return system::json::object
    {
        { "rigs", std::move(rigs) },
        { "blocks", std::move(blocks) }
    };
}

// Each estimate is obtained in turn, then the peer measures and pool totals,
// and the metrics sent after the last.
void protocol_admin::estimate_fees(size_t index,
    const measures_ptr& out) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (index == targets.size())
    {
        get_measures(BIND(handle_measures, _1, _2, _3, out));
        return;
    }

    estimate(targets.at(index), node::estimate_mode::basic,
        BIND(handle_estimate, _1, _2, index, out));
}

void protocol_admin::handle_estimate(const code& ec, uint64_t rate,
    size_t index, const measures_ptr& out) NOEXCEPT
{
    POST(do_estimate, ec, rate, index, out);
}

void protocol_admin::do_estimate(const code& ec, uint64_t rate, size_t index,
    const measures_ptr& out) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (!ec)
        out->rates.at(index) = rate;

    estimate_fees(add1(index), out);
}

void protocol_admin::handle_measures(const code& ec, const peers_t& peers,
    const totals_t& totals, const measures_ptr& out) NOEXCEPT
{
    POST(do_measures, ec, peers, totals, out);
}

void protocol_admin::do_measures(const code& ec, const peers_t& peers,
    const totals_t& totals, const measures_ptr& out) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec)
    {
        stop(ec);
        return;
    }

    out->peers = peers;
    out->totals = totals;
    get_tally(BIND(handle_tally, _1, _2, out));
}

void protocol_admin::handle_tally(const code& ec, const tally_t& tally,
    const measures_ptr& out) NOEXCEPT
{
    POST(do_tally, ec, tally, out);
}

void protocol_admin::do_tally(const code& ec, const tally_t& tally,
    const measures_ptr& out) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec)
    {
        stop(ec);
        return;
    }

    out->tally = tally;
    send_metrics(*out);
}

// Metrics are json or text, and all other methods are json only. The media of
// metrics is passed to its handler.
bool protocol_admin::admit(rpc::request_t& model, media_type media) NOEXCEPT
{
    const auto metrics = (model.method == "metrics");
    if (media != media_type::application_json &&
        !(metrics && media == media_type::text_plain))
        return false;

    if (metrics)
        std::get<rpc::object_t>(model.params.value())["media"] =
            to_value(media);

    return true;
}

// Each family as its name, type and samples, each sample named by the family
// name and its suffix.
system::json::value protocol_admin::to_json(const metric_families& families) NOEXCEPT
{
    system::json::array out{};
    for (const auto& family: families)
    {
        system::json::array samples{};
        for (const auto& sample: family.samples)
        {
            system::json::object labels{};
            for (const auto& [key, value]: sample.tags)
                labels[key] = value;

            samples.push_back(system::json::object
            {
                { "name", family.name + sample.suffix },
                { "labels", std::move(labels) },
                { "value", std::visit([](auto number) NOEXCEPT
                    { return system::json::value{ number }; }, sample.value) }
            });
        }

        out.push_back(system::json::object
        {
            { "name", family.name },
            { "type", node::to_string(family.kind) },
            { "samples", std::move(samples) }
        });
    }

    return out;
}

void protocol_admin::send_metrics(const measures& values) NOEXCEPT
{
    BC_ASSERT(stranded());

    metric_families out{};
    metrics().get_meters()->collect(out);
    collect_peers(out, values.peers, values.totals);
    collect_chain(out);
    collect_fees(out, values.rates);
    collect_store(out);
    collect_services(out);
    collect_mining(out, values.tally);
    collect_identity(out);
    collect_process(out);
    collect_system(out);

    if (values.media == to_value(media_type::application_json))
        send_json(to_json(out));
    else
        send_text(node::to_prometheus(out));
}

void protocol_admin::collect_services(metric_families& out) const NOEXCEPT
{
    const auto& settings = server_settings();
    const std::array services
    {
        std::tuple{ service::admin, "admin", settings.admin.connections },
        std::tuple{ service::native, "native", settings.native.connections },
        std::tuple{ service::bitcoind, "bitcoind",
            settings.bitcoind.connections },
        std::tuple{ service::btcd, "btcd", settings.btcd.connections },
        std::tuple{ service::electrum, "electrum",
            settings.electrum.connections },
        std::tuple{ service::sparrow, "sparrow", settings.sparrow.connections },
        std::tuple{ service::esplora, "esplora", settings.esplora.connections },
        std::tuple{ service::stratum_v1, "stratum_v1",
            settings.stratum_v1.connections },
        std::tuple{ service::stratum_v2, "stratum_v2",
            settings.stratum_v2.connections },
        std::tuple{ service::stratum_sl, "stratum_sl",
            settings.stratum_sl.connections },
        std::tuple{ service::zmq, "zmq", settings.zmq.connections },
        std::tuple{ service::accounting, "accounting",
            settings.accounting.connections }
    };

    auto& counts = add_metric(out, "bs_connections", kind::gauge);
    for (const auto& [value, name, limit]: services)
        counts.add(connections(value), { { "service", name } });

    auto& limits = add_metric(out, "bs_connections_limit", kind::gauge);
    for (const auto& [value, name, limit]: services)
        limits.add(limit, { { "service", name } });
}

// Satoshis per virtual kilobyte, absent where not estimable.
void protocol_admin::collect_fees(metric_families& out,
    const estimates& rates) const NOEXCEPT
{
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
void protocol_admin::collect_peers(metric_families& out, const peers_t& peers,
    const totals_t& totals) const NOEXCEPT
{
    const auto& closed = totals.closed;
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
        server_config().network.inbound.connections);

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
    const auto& counts_by_network = totals.addresses;
    for (size_t index{ one }; index < counts_by_network.size(); ++index)
        addresses[networks.at(index)] += counts_by_network.at(index);

    auto& family = add_metric(out, "bs_addresses", kind::gauge);
    for (const auto& [name, count]: addresses)
        family.add(count, { { "network", std::string{ name } } });
}

void protocol_admin::collect_chain(metric_families& out) const NOEXCEPT
{
    const auto& query = archive();
    add_metric(out, "bs_candidate_height", kind::gauge).add(
        query.get_top_candidate());
    add_metric(out, "bs_confirmed_height", kind::gauge).add(
        query.get_top_confirmed());
    add_metric(out, "bs_current", kind::gauge).add(
        to_int(is_current_chain(true)));

    const auto top = query.to_confirmed(query.get_top_confirmed());
    if (const auto header = query.get_header(top))
        add_metric(out, "bs_difficulty", kind::gauge).add(
            header->difficulty());
}

void protocol_admin::collect_store(metric_families& out) const NOEXCEPT
{
    const auto& query = archive();
    auto& store = add_metric(out, "bs_store_bytes", kind::gauge);
    store.add(query.store_head_size(), { { "part", "head" } });
    store.add(query.store_body_size(), { { "part", "body" } });

    auto& archived = add_metric(out, "bs_archive_bytes", kind::gauge);
    archived.add(query.archive_head_size(), { { "part", "head" } });
    archived.add(query.archive_body_size(), { { "part", "body" } });

    const auto indexes = ceilinged_add(query.spends_size(), query.wtxid_size());
    add_metric(out, "bs_pool_bytes", kind::gauge).add(
        ceilinged_add(query.pool_size(), indexes));

    uint64_t space{};
    if (database::file::space(space, database_settings().path))
        add_metric(out, "bs_store_disk_free_bytes", kind::gauge).add(space);

    uint64_t read{};
    uint64_t written{};
    if (database::storage_transfer(read, written, database_settings().path))
    {
        add_metric(out, "bs_store_disk_read_bytes_total",
            kind::counter).add(read);
        add_metric(out, "bs_store_disk_written_bytes_total",
            kind::counter).add(written);
    }

    add_metric(out, "bs_store_fault", kind::gauge).add(
        to_int(query.is_fault()));
    add_metric(out, "bs_store_full", kind::gauge).add(
        to_int(query.is_full()));
    add_metric(out, "bs_store_space_required_bytes", kind::gauge).add(
        query.get_space());
}

// Totals of the mining pool since start, work in expected hashes.
void protocol_admin::collect_mining(metric_families& out,
    const tally_t& tally) const NOEXCEPT
{
    add_metric(out, "bs_mining_rigs", kind::gauge).add(tally.rigs);

    auto& shares = add_metric(out, "bs_mining_shares_total", kind::counter);
    shares.add(tally.accepted, { { "result", "accepted" } });
    shares.add(tally.rejected, { { "result", "rejected" } });

    add_metric(out, "bs_mining_work_total", kind::counter).add(
        tally.work.convert_to<double>());
    add_metric(out, "bs_mining_blocks_total", kind::counter).add(
        tally.blocks);
}

void protocol_admin::collect_identity(metric_families& out) const NOEXCEPT
{
    add_metric(out, "bs_build_info", kind::gauge).add(1,
        { { "version", LIBBITCOIN_SERVER_VERSION } });
}

// Standard process metrics, absent where the platform provides no source.
void protocol_admin::collect_process(metric_families& out) const NOEXCEPT
{
    const auto processor = database::process_processor();
    if (processor > 0.0)
        add_metric(out, "process_cpu_seconds_total", kind::counter).add(
            processor);

    const auto resident = database::process_resident();
    if (!is_zero(resident))
        add_metric(out, "process_resident_memory_bytes", kind::gauge).add(
            resident);

    const auto memory = database::process_virtual();
    if (!is_zero(memory))
        add_metric(out, "process_virtual_memory_bytes", kind::gauge).add(
            memory);

    const auto handles = database::process_handles();
    if (!is_zero(handles))
        add_metric(out, "process_open_fds", kind::gauge).add(handles);

    const auto limit = database::process_handle_limit();
    if (!is_zero(limit))
        add_metric(out, "process_max_fds", kind::gauge).add(limit);

    add_metric(out, "process_start_time_seconds", kind::gauge).add(
        start_time());
}

// Host memory and processors, absent where the platform provides no source.
void protocol_admin::collect_system(metric_families& out) const NOEXCEPT
{
    auto& memory = add_metric(out, "bs_system_memory_bytes", kind::gauge);
    memory.add(database::physical_memory(), { { "state", "physical" } });
    memory.add(database::system_available(), { { "state", "available" } });
    memory.add(database::system_free(), { { "state", "free" } });

    const auto pressure = database::system_pressure();
    if (!is_zero(pressure))
        add_metric(out, "bs_system_memory_pressure", kind::gauge).add(
            pressure);

    const auto compressed = database::system_compressed();
    if (!is_zero(compressed))
        add_metric(out, "bs_system_compressed_bytes", kind::gauge).add(
            compressed);

    add_metric(out, "bs_system_cores", kind::gauge).add(database::cores());
}

// zulu time in milliseconds since epoch (native js time format).
uint64_t protocol_admin::to_zulu(const logger::time& point) NOEXCEPT
{
    using namespace std::chrono;
    const auto now = logger::now();
    const auto delta = duration_cast<system_clock::duration>(now - point);
    const auto time = (system_clock::now() - delta).time_since_epoch();
    return duration_cast<milliseconds>(time).count();
}

} // namespace server
} // namespace libbitcoin
