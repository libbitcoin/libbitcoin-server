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

constexpr auto relaxed = std::memory_order_relaxed;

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
    SUBSCRIBE_ADMIN(handle_get_metrics_subscribe, _1, _2, _3, _4);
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

    get_snapshot(BIND(handle_snapshot, _1, _2, media, gate()));
}

// The snapshot is followed by each as it is taken.
void protocol_admin::handle_get_metrics_subscribe(const code& ec,
    admin_interface::metrics_subscribe, uint8_t /*version*/,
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

    if (!metrics().get_meters()->enabled())
    {
        send_not_found();
        return;
    }

    metrics_subscribe_.store(!stop, relaxed);
    if (stop)
    {
        send_empty();
        return;
    }

    get_snapshot(BIND(handle_snapshot, _1, _2,
        to_value(media_type::application_json), gate()));
}

// Event handlers.
// ----------------------------------------------------------------------------

bool protocol_admin::handle_chase(const code& ec,
    node::event_value value) NOEXCEPT
{
    if (node::to_chase(value) == node::chase::metrics &&
        metrics_subscribe_.load(relaxed) && !stopped())
    {
        POST(do_metrics);
    }

    return protocol_native::handle_chase(ec, value);
}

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

void protocol_admin::do_metrics() NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped() || !metrics_subscribe_.load(relaxed))
        return;

    get_snapshot(BIND(handle_metrics, _1, _2));
}

void protocol_admin::handle_metrics(const code& ec,
    const snapshot_cptr& snapshot) NOEXCEPT
{
    POST(do_notify_metrics, ec, snapshot);
}

void protocol_admin::do_notify_metrics(const code& ec,
    const snapshot_cptr& snapshot) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped() || !metrics_subscribe_.load(relaxed))
        return;

    if (ec)
    {
        stop(ec);
        return;
    }

    if (snapshot)
        notify_json("metrics", to_json(to_families(*snapshot)));
}

void protocol_admin::handle_snapshot(const code& ec,
    const snapshot_cptr& snapshot, uint8_t media,
    const gate_t::ptr& gate) NOEXCEPT
{
    POST(do_snapshot, ec, snapshot, media, gate);
}

// There is no snapshot until the first collection completes.
void protocol_admin::do_snapshot(const code& ec,
    const snapshot_cptr& snapshot, uint8_t media, const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec)
    {
        stop(ec);
        return;
    }

    if (!snapshot)
    {
        send_not_found();
        return;
    }

    send_metrics(*snapshot, media);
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

            const auto number = std::visit([](auto value) NOEXCEPT
            {
                return system::json::value{ value };
            }, sample.value);

            samples.push_back(system::json::object
            {
                { "name", family.name + sample.suffix },
                { "labels", std::move(labels) },
                { "value", number }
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

void protocol_admin::send_metrics(const snapshot_t& values,
    uint8_t media) NOEXCEPT
{
    BC_ASSERT(stranded());

    const auto out = to_families(values);

    if (media == to_value(media_type::application_json))
        send_json(to_json(out));
    else
        send_text(node::to_prometheus(out));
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
