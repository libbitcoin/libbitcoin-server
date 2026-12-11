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

#define CLASS protocol_admin
#define SUBSCRIBE_ADMIN(method, ...) \
    subscribe<CLASS>(&CLASS::method, __VA_ARGS__)

// Limited by json number domain and sentinel bit.
static_assert(node::events::unknown < 53u);
static_assert(network::levels::verbose < 53u);

// The events of the mining pool.
constexpr uint64_t mining_events =
    bit_right<uint64_t>(node::events::rig_registered) |
    bit_right<uint64_t>(node::events::rig_deregistered) |
    bit_right<uint64_t>(node::events::share_accepted) |
    bit_right<uint64_t>(node::events::share_rejected) |
    bit_right<uint64_t>(node::events::block_found);

// The fields of a rig row and the names of its workers.
static system::json::object to_identity(const mining_view::rig& rig) NOEXCEPT
{
    system::json::array workers{};
    for (const auto& worker: rig.workers)
        workers.emplace_back(worker);

    return
    {
        { "id", std::to_string(rig.link) },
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

// The share of the link, with the hash of its block if it is of one.
static system::json::object to_credit(database::share_link::integer link,
    const mining_view::credit& credit) NOEXCEPT
{
    auto out = to_share(credit.share);
    out["share"] = link;
    out["rig"] = std::to_string(credit.rig);
    out["worker"] = credit.worker;
    if (credit.share.block)
        out["hash"] = encode_hash(credit.hash);

    return out;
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
    SUBSCRIBE_ADMIN(handle_get_mining_subscribe, _1, _2, _3);
    SUBSCRIBE_ADMIN(handle_get_metrics, _1, _2, _3);
    protocol_native::start();
}

void protocol_admin::stopping(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    log_interest_->set(zero);
    event_interest_->set(zero);
    mining_interest_->set(zero);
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

    // Metrics are text only, and all other methods are json only.
    const auto plain = (media == media_type::text_plain);
    if (plain != (model.method == "metrics"))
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

    if (strip_media(model) != media_type::application_json)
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

// The snapshot is followed by the rows of the pool's events.
void protocol_admin::handle_get_mining_subscribe(const code& ec,
    admin_interface::mining_subscribe, uint8_t /*version*/) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (!websocket())
    {
        send_not_acceptable();
        return;
    }

    // log outlives node, so cannot hold shared_ptr to the protocol.
    if (!mining_subscribed_)
    {
        auto handler = BIND_WEAK(handle_mining, _1, _2, _3, _4);
        mining_interest_->set(mining_events);
        log.subscribe_events(mining_interest_, std::move(handler));
        mining_subscribed_ = true;
    }

    send_json(mining_snapshot());
}

void protocol_admin::handle_get_metrics(const code& ec,
    admin_interface::metrics, uint8_t /*version*/) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (websocket())
    {
        send_not_acceptable();
        return;
    }

    if (!metrics().get_meters()->enabled())
    {
        send_not_found();
        return;
    }

    estimate_fees(zero, emplace_shared<measures>());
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

bool protocol_admin::handle_mining(const code& ec, uint8_t event_,
    const logger::event_value& value, const logger::time&) NOEXCEPT
{
    if (stopped(ec))
        return false;

    if (websocket())
    {
        POST(do_mining, event_, logger::to_integer(value));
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

// The value is the link of the event's row, written before the event.
void protocol_admin::do_mining(uint8_t event_, uint64_t value) NOEXCEPT
{
    BC_ASSERT(stranded() && websocket());
    using namespace database;

    if (stopped())
        return;

    const auto& query = archive();
    const auto rig = possible_narrow_cast<rig_link::integer>(value);
    const auto share = possible_narrow_cast<share_link::integer>(value);

    switch (event_)
    {
        case node::events::rig_registered:
        {
            notify_json("mining", { { "registered", to_identity(
                mining_view::read_rig(query, rig)) } });
            return;
        }
        case node::events::rig_deregistered:
        {
            notify_json("mining", { { "deregistered", std::to_string(rig) } });
            return;
        }
        case node::events::share_accepted:
        {
            notify_json("mining", { { "accepted", to_credit(share,
                mining_view::read_share(query, share)) } });
            return;
        }
        case node::events::share_rejected:
        {
            notify_json("mining", { { "rejected", system::json::object
            {
                { "rig", std::to_string(rig) },
                { "count", query.rig.get_rejected(rig) }
            } } });
            return;
        }
        case node::events::block_found:
        {
            notify_json("mining", { { "found", to_credit(share,
                mining_view::read_share(query, share)) } });
            return;
        }
        default:
            return;
    }
}

// Utils.
// ----------------------------------------------------------------------------
// static/private

// Rigs are not active across a restart, so the shares of those active are
// since the start.
mining_view protocol_admin::mining() const NOEXCEPT
{
    return mining_view::read(archive(), rig_frontier(),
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
        { "blocks", std::move(blocks) },
        { "next", view.next }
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

void protocol_admin::send_metrics(const measures& values) NOEXCEPT
{
    BC_ASSERT(stranded());

    auto out = metrics().get_meters()->render();
    render_peers(out, values.peers, values.totals);
    render_chain(out);
    render_fees(out, values.rates);
    render_store(out);
    render_services(out);
    render_mining(out, values.tally);
    render_identity(out);
    render_process(out);
    render_system(out);
    send_text(std::move(out));
}

void protocol_admin::render_services(std::string& out) const NOEXCEPT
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
        std::tuple{ service::zmq, "zmq", settings.zmq.connections }
    };

    out += "# TYPE bs_connections gauge\n";
    for (const auto& [value, name, limit]: services)
        out += std::format("bs_connections{{service=\"{}\"}} {}\n", name,
            connections(value));

    out += "# TYPE bs_connections_limit gauge\n";
    for (const auto& [value, name, limit]: services)
        out += std::format("bs_connections_limit{{service=\"{}\"}} {}\n",
            name, limit);
}

// Satoshis per virtual kilobyte, absent where not estimable.
void protocol_admin::render_fees(std::string& out,
    const estimates& rates) const NOEXCEPT
{
    out += "# TYPE bs_fee_estimate gauge\n";
    for (size_t index{}; index < rates.size(); ++index)
    {
        if (!rates.at(index).has_value())
            continue;

        out += std::format("bs_fee_estimate{{target=\"{}\"}} {}\n",
            targets.at(index), rates.at(index).value());
    }
}

// Counters of closed channels plus the active channels of the last round.
void protocol_admin::render_peers(std::string& out, const peers_t& peers,
    const totals_t& totals) const NOEXCEPT
{
    const auto& closed = totals.closed;
    const auto& names = messages::peer::registry::commands();

    out += "# TYPE bs_peers gauge\n";
    out += std::format("bs_peers{{direction=\"inbound\"}} {}\n",
        peers.inbound);
    out += std::format("bs_peers{{direction=\"outbound\"}} {}\n",
        peers.outbound);
    out += std::format("bs_peers{{direction=\"manual\"}} {}\n",
        peers.manual);

    out += "# TYPE bs_peers_encrypted gauge\n";
    out += std::format("bs_peers_encrypted {}\n", peers.encrypted);

    out += "# TYPE bs_peer_ping_seconds gauge\n";
    out += std::format("bs_peer_ping_seconds{{stat=\"minimum\"}} {}\n",
        peers.minimum_ping);
    out += std::format("bs_peer_ping_seconds{{stat=\"average\"}} {}\n",
        peers.average_ping);
    out += std::format("bs_peer_ping_seconds{{stat=\"maximum\"}} {}\n",
        peers.maximum_ping);

    out += "# TYPE bs_peers_inbound_limit gauge\n";
    out += std::format("bs_peers_inbound_limit {}\n",
        server_config().network.inbound.connections);

    if (!is_zero(peers.oldest_created))
    {
        const auto now = network::unix_time();
        out += "# TYPE bs_peer_age_seconds gauge\n";
        out += std::format("bs_peer_age_seconds{{stat=\"oldest\"}} {}\n",
            floored_subtract(now, peers.oldest_created));
        out += std::format("bs_peer_age_seconds{{stat=\"newest\"}} {}\n",
            floored_subtract(now, peers.newest_created));
    }

    const auto sent = ceilinged_add(closed.sent, peers.bytes_sent);
    const auto received = ceilinged_add(closed.received,
        peers.bytes_received);

    out += "# TYPE bs_bytes_sent_total counter\n";
    out += std::format("bs_bytes_sent_total {}\n", sent);
    out += "# TYPE bs_bytes_received_total counter\n";
    out += std::format("bs_bytes_received_total {}\n", received);

    out += "# TYPE bs_messages_total counter\n";
    for (size_t index{}; index < names.size(); ++index)
    {
        const auto sends = ceilinged_add(
            closed.messages_sent_by_message.at(index),
            peers.messages_sent_by_message.at(index));
        const auto receipts = ceilinged_add(
            closed.messages_received_by_message.at(index),
            peers.messages_received_by_message.at(index));

        out += std::format(
            "bs_messages_total{{direction=\"sent\",message=\"{}\"}} {}\n",
            names.at(index), sends);
        out += std::format(
            "bs_messages_total{{direction=\"received\",message=\"{}\"}} {}\n",
            names.at(index), receipts);
    }

    out += "# TYPE bs_message_bytes_total counter\n";
    for (size_t index{}; index < names.size(); ++index)
    {
        const auto bytes_sent = ceilinged_add(
            closed.bytes_sent_by_message.at(index),
            peers.bytes_sent_by_message.at(index));
        const auto bytes_received = ceilinged_add(
            closed.bytes_received_by_message.at(index),
            peers.bytes_received_by_message.at(index));

        out += std::format(
            "bs_message_bytes_total{{direction=\"sent\",message=\"{}\"}} {}\n",
            names.at(index), bytes_sent);
        out += std::format(
            "bs_message_bytes_total{{direction=\"received\",message=\"{}\"}} {}\n",
            names.at(index), bytes_received);
    }

    // Address types by BIP155 network identifier, tor versions combined.
    static constexpr std::array<std::string_view, 7> networks
    {
        "", "ipv4", "ipv6", "onion", "onion", "i2p", "cjdns"
    };

    std::map<std::string_view, size_t> addresses{};
    const auto& counts = totals.addresses;
    for (size_t index{ one }; index < counts.size(); ++index)
        addresses[networks.at(index)] += counts.at(index);

    out += "# TYPE bs_addresses gauge\n";
    for (const auto& [name, count]: addresses)
        out += std::format("bs_addresses{{network=\"{}\"}} {}\n", name, count);
}

void protocol_admin::render_chain(std::string& out) const NOEXCEPT
{
    const auto& query = archive();
    out += "# TYPE bs_candidate_height gauge\n";
    out += std::format("bs_candidate_height {}\n", query.get_top_candidate());
    out += "# TYPE bs_confirmed_height gauge\n";
    out += std::format("bs_confirmed_height {}\n", query.get_top_confirmed());
    out += "# TYPE bs_current gauge\n";
    out += std::format("bs_current {}\n", to_int(is_current_chain(true)));

    const auto top = query.to_confirmed(query.get_top_confirmed());
    if (const auto header = query.get_header(top))
    {
        out += "# TYPE bs_difficulty gauge\n";
        out += std::format("bs_difficulty {}\n", header->difficulty());
    }
}

void protocol_admin::render_store(std::string& out) const NOEXCEPT
{
    const auto& query = archive();
    out += "# TYPE bs_store_bytes gauge\n";
    out += std::format("bs_store_bytes{{part=\"head\"}} {}\n",
        query.store_head_size());
    out += std::format("bs_store_bytes{{part=\"body\"}} {}\n",
        query.store_body_size());
    out += "# TYPE bs_archive_bytes gauge\n";
    out += std::format("bs_archive_bytes{{part=\"head\"}} {}\n",
        query.archive_head_size());
    out += std::format("bs_archive_bytes{{part=\"body\"}} {}\n",
        query.archive_body_size());

    const auto indexes = ceilinged_add(query.spends_size(), query.wtxid_size());
    out += "# TYPE bs_pool_bytes gauge\n";
    out += std::format("bs_pool_bytes {}\n",
        ceilinged_add(query.pool_size(), indexes));

    uint64_t space{};
    if (database::file::space(space, database_settings().path))
    {
        out += "# TYPE bs_store_disk_free_bytes gauge\n";
        out += std::format("bs_store_disk_free_bytes {}\n", space);
    }

    uint64_t read{};
    uint64_t written{};
    if (database::storage_transfer(read, written, database_settings().path))
    {
        out += "# TYPE bs_store_disk_read_bytes_total counter\n";
        out += std::format("bs_store_disk_read_bytes_total {}\n", read);
        out += "# TYPE bs_store_disk_written_bytes_total counter\n";
        out += std::format("bs_store_disk_written_bytes_total {}\n",
            written);
    }

    out += "# TYPE bs_store_fault gauge\n";
    out += std::format("bs_store_fault {}\n", to_int(query.is_fault()));
    out += "# TYPE bs_store_full gauge\n";
    out += std::format("bs_store_full {}\n", to_int(query.is_full()));
    out += "# TYPE bs_store_space_required_bytes gauge\n";
    out += std::format("bs_store_space_required_bytes {}\n",
        query.get_space());
}

// Totals of the mining pool since start, work in expected hashes.
void protocol_admin::render_mining(std::string& out,
    const tally_t& tally) const NOEXCEPT
{
    out += "# TYPE bs_mining_rigs gauge\n";
    out += std::format("bs_mining_rigs {}\n", tally.rigs);
    out += "# TYPE bs_mining_shares_total counter\n";
    out += std::format("bs_mining_shares_total{{result=\"accepted\"}} {}\n",
        tally.accepted);
    out += std::format("bs_mining_shares_total{{result=\"rejected\"}} {}\n",
        tally.rejected);
    out += "# TYPE bs_mining_work_total counter\n";
    out += std::format("bs_mining_work_total {}\n",
        tally.work.convert_to<double>());
    out += "# TYPE bs_mining_blocks_total counter\n";
    out += std::format("bs_mining_blocks_total {}\n", tally.blocks);
}

void protocol_admin::render_identity(std::string& out) const NOEXCEPT
{
    out += "# TYPE bs_build_info gauge\n";
    out += std::format("bs_build_info{{version=\"{}\"}} 1\n",
        LIBBITCOIN_SERVER_VERSION);
}

// Standard process metrics, absent where the platform provides no source.
void protocol_admin::render_process(std::string& out) const NOEXCEPT
{
    const auto processor = database::process_processor();
    if (processor > 0.0)
    {
        out += "# TYPE process_cpu_seconds_total counter\n";
        out += std::format("process_cpu_seconds_total {}\n", processor);
    }

    const auto resident = database::process_resident();
    if (!is_zero(resident))
    {
        out += "# TYPE process_resident_memory_bytes gauge\n";
        out += std::format("process_resident_memory_bytes {}\n", resident);
    }

    const auto memory = database::process_virtual();
    if (!is_zero(memory))
    {
        out += "# TYPE process_virtual_memory_bytes gauge\n";
        out += std::format("process_virtual_memory_bytes {}\n", memory);
    }

    const auto handles = database::process_handles();
    if (!is_zero(handles))
    {
        out += "# TYPE process_open_fds gauge\n";
        out += std::format("process_open_fds {}\n", handles);
    }

    const auto limit = database::process_handle_limit();
    if (!is_zero(limit))
    {
        out += "# TYPE process_max_fds gauge\n";
        out += std::format("process_max_fds {}\n", limit);
    }

    out += "# TYPE process_start_time_seconds gauge\n";
    out += std::format("process_start_time_seconds {}\n", start_time());
}

// Host memory and processors, absent where the platform provides no source.
void protocol_admin::render_system(std::string& out) const NOEXCEPT
{
    out += "# TYPE bs_system_memory_bytes gauge\n";
    out += std::format("bs_system_memory_bytes{{state=\"physical\"}} {}\n",
        database::physical_memory());
    out += std::format("bs_system_memory_bytes{{state=\"available\"}} {}\n",
        database::system_available());
    out += std::format("bs_system_memory_bytes{{state=\"free\"}} {}\n",
        database::system_free());

    const auto pressure = database::system_pressure();
    if (!is_zero(pressure))
    {
        out += "# TYPE bs_system_memory_pressure gauge\n";
        out += std::format("bs_system_memory_pressure {}\n", pressure);
    }

    const auto compressed = database::system_compressed();
    if (!is_zero(compressed))
    {
        out += "# TYPE bs_system_compressed_bytes gauge\n";
        out += std::format("bs_system_compressed_bytes {}\n", compressed);
    }

    out += "# TYPE bs_system_cores gauge\n";
    out += std::format("bs_system_cores {}\n", database::cores());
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
