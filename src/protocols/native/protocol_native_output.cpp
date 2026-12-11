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
#include <bitcoin/server/protocols/protocol_native.hpp>

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/serializers/serializers.hpp>

namespace libbitcoin {
namespace server {

#define CLASS protocol_native

using namespace system;
using namespace std::placeholders;

constexpr auto relaxed = std::memory_order_relaxed;

BC_PUSH_WARNING(NO_INCOMPLETE_SWITCH)
BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

void protocol_native::handle_get_outputs(const code& ec, interface::outputs,
    uint8_t, uint8_t media, const hash_cptr& hash) NOEXCEPT
{
    if (stopped(ec))
        return;

    const auto& query = archive();
    const auto tx = query.to_tx(*hash);
    if (tx.is_terminal())
    {
        send_not_found();
        return;
    }

    const auto outputs = query.get_outputs(tx);
    if (!outputs || outputs->empty())
    {
        send_internal_server_error(database::error::integrity);
        return;
    }

    // Wire serialization size of outputs set.
    const auto size = std::accumulate(outputs->begin(), outputs->end(), zero,
        [](size_t total, const auto& output) NOEXCEPT
        { return total + output->serialized_size(); });

    switch (media)
    {
        case data:
            send_chunk(to_bin_ptr_array(*outputs, size));
            return;
        case text:
            send_text(to_hex_ptr_array(*outputs, size));
            return;
        case json:
            send_json(value_from(*outputs));
            return;
    }

    send_not_found();
}

void protocol_native::handle_get_output(const code& ec, interface::output,
    uint8_t, uint8_t media, const hash_cptr& hash,
    uint32_t index) NOEXCEPT
{
    if (stopped(ec))
        return;

    const auto& query = archive();
    if (const auto output = query.get_output(query.to_tx(*hash), index))
    {
        const auto size = output->serialized_size();
        switch (media)
        {
            case data:
                send_chunk(to_bin(*output, size));
                return;
            case text:
                send_text(to_hex(*output, size));
                return;
            case json:
                send_json(value_from(output));
                return;
        }
    }

    send_not_found();
}

void protocol_native::handle_get_output_script(const code& ec,
    interface::output_script, uint8_t, uint8_t media, const hash_cptr& hash,
    uint32_t index) NOEXCEPT
{
    if (stopped(ec))
        return;

    const auto& query = archive();
    if (const auto script = query.get_output_script(query.to_output(
        query.to_tx(*hash), index)))
    {
        const auto size = script->serialized_size(false);
        switch (media)
        {
            case data:
                send_chunk(to_bin(*script, size, false));
                return;
            case text:
                send_text(to_hex(*script, size, false));
                return;
            case json:
                send_json(value_from(script));
                return;
        }
    }

    send_not_found();
}

void protocol_native::handle_get_output_spender(const code& ec,
    interface::output_spender, uint8_t, uint8_t media, const hash_cptr& hash,
    uint32_t index) NOEXCEPT
{
    if (stopped(ec))
        return;

    const auto& query = archive();
    const chain::point spent{ *hash, index };
    const auto spender = query.get_spender(query.find_confirmed_spender(spent));
    if (spender.is_null())
    {
        send_not_found();
        return;
    }

    constexpr auto size = chain::point::serialized_size();
    switch (media)
    {
        case data:
            send_chunk(to_bin(spender, size));
            return;
        case text:
            send_text(to_hex(spender, size));
            return;
        case json:
            send_json(value_from(spender));
            return;
    }

    send_not_found();
}

void protocol_native::handle_get_output_spenders(const code& ec,
    interface::output_spenders, uint8_t, uint8_t media, const hash_cptr& hash,
    uint32_t index) NOEXCEPT
{
    if (stopped(ec))
        return;

    const auto ins = archive().get_spenders({ *hash, index });
    if (ins.empty())
    {
        send_not_found();
        return;
    }

    const auto size = ins.size() * database::inpoint::serialized_size();
    switch (media)
    {
        case data:
            send_chunk(to_bin_array(ins, size));
            return;
        case text:
            send_text(to_hex_array(ins, size));
            return;
        case json:
            send_json(value_from(ins));
            return;
    }

    send_not_found();
}

void protocol_native::handle_get_output_subscribe(const code& ec,
    interface::output_subscribe, uint8_t, uint8_t media,
    const system::hash_cptr& hash, uint32_t index, bool stop) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    const chain::point point{ *hash, index };
    if (stop)
    {
        output_subscriptions_.erase(point);
        output_subscribe_.store(!output_subscriptions_.empty(), relaxed);
        send_empty();
        return;
    }

    if (media != json)
    {
        send_not_acceptable();
        return;
    }

    if (!output_subscriptions_.contains(point) &&
        output_subscriptions_.size() >= options().maximum_subscriptions)
    {
        send_bad_request();
        return;
    }

    auto& state = output_subscriptions_[point];
    state.id = ++subscription_id_;
    state.scanning = true;
    state.queued = false;
    output_subscribe_.store(true, relaxed);
    PARALLEL(do_scan_output, point, state.id, gate());
}

// Each subscribed output is rescanned on a chain or pool change, and its
// resource notified if changed.
void protocol_native::update_outputs() NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    for (const auto& subscription: output_subscriptions_)
        update_output(subscription.first);
}

// Scans of an output are sequential.
void protocol_native::update_output(const chain::point& point) NOEXCEPT
{
    BC_ASSERT(stranded());

    auto& state = output_subscriptions_.at(point);
    if (state.scanning)
    {
        state.queued = true;
        return;
    }

    state.scanning = true;
    PARALLEL(do_scan_output, point, state.id, gate_t::ptr{});
}

// A pooled tx touches an output it creates or spends.
void protocol_native::do_output_tx(node::transaction_t link) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& query = archive();
    chain::points points{};
    for (const auto& input: query.to_points(link))
        points.push_back(query.get_point(input));

    POST(notify_output_tx, query.get_tx_key(link), std::move(points));
}

void protocol_native::notify_output_tx(const hash_digest& hash,
    const chain::points& points) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    for (const auto& subscription: output_subscriptions_)
    {
        const auto& point = subscription.first;
        if (point.hash() == hash || std::find(points.cbegin(), points.cend(),
            point) != points.cend())
            update_output(point);
    }
}

void protocol_native::do_scan_output(const chain::point& point, uint64_t id,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& query = archive();
    const auto tx = query.to_tx(point.hash());
    if (tx.is_terminal() || query.to_output(point).is_terminal())
    {
        POST(complete_scan_output, error::success, point, id,
            output_json(point, database::tx_state::unknown), false, gate);
        return;
    }

    const auto height = [&query](const database::tx_link& link) NOEXCEPT
        -> std::optional<size_t>
    {
        size_t out{};
        if (query.get_tx_height(out, link))
            return out;

        return {};
    };

    database::tx_links pooled{};
    const auto output = to_shared<output_snapshot>();
    output->tx = tx.value;
    output->height = height(tx);
    if (!output->height.has_value())
        pooled.push_back(tx);

    for (const auto& input: query.to_spenders(point))
    {
        const auto spender = query.to_input_tx(input);
        const auto confirmed = height(spender);
        output->spenders.emplace_back(query.get_spender(input), spender.value,
            confirmed);

        if (!confirmed.has_value())
            pooled.push_back(spender);
    }

    get_states(to_shared(std::move(pooled)), true,
        BIND(finish_scan_output, _1, _2, point, id, output, gate));
}

// Only confirmed and confirmable txs are presented.
void protocol_native::finish_scan_output(const code& ec,
    const node::pool_states_cptr& states, const chain::point& point,
    uint64_t id, const std::shared_ptr<output_snapshot>& output,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    if (ec)
    {
        POST(complete_scan_output, ec, point, id, system::json::value{}, false,
            gate);
        return;
    }

    const auto presented = [&states](const std::optional<size_t>& height,
        database::tx_link::integer tx) NOEXCEPT
    {
        return height.has_value() || is_confirmable(*states, tx);
    };

    if (!presented(output->height, output->tx))
    {
        const auto found = states->find(output->tx);
        const auto state = found == states->cend() ?
            database::tx_state::unknown : found->second.state;

        POST(complete_scan_output, error::success, point, id,
            output_json(point, state), false, gate);
        return;
    }

    std::erase_if(output->spenders,
        [&](const output_snapshot::spender& spender) NOEXCEPT
        {
            return !presented(spender.height, spender.tx);
        });

    POST(complete_scan_output, error::success, point, id,
        output_json(point, *output), true, gate);
}

// A scan with a gate is a subscription response, otherwise an update notified
// if changed. An output no longer presented ends its subscription.
void protocol_native::complete_scan_output(const code& ec,
    const chain::point& point, uint64_t id, const system::json::value& value,
    bool found, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    const auto subscription = output_subscriptions_.find(point);
    const auto subscribed = subscription != output_subscriptions_.end() &&
        subscription->second.id == id;
    const auto end = [&]() NOEXCEPT
    {
        output_subscriptions_.erase(subscription);
        output_subscribe_.store(!output_subscriptions_.empty(), relaxed);
    };

    if (gate)
    {
        if (ec || !found)
        {
            if (subscribed)
                end();

            if (ec)
                send_internal_server_error(ec);
            else
                send_not_found();

            return;
        }

        if (subscribed)
        {
            auto& state = subscription->second;
            state.value = value;
            state.scanning = false;
            if (state.queued)
            {
                state.queued = false;
                update_output(point);
            }
        }

        send_json(system::json::value{ value });
        return;
    }

    if (!subscribed)
        return;

    auto& state = subscription->second;
    state.scanning = false;
    if (ec)
    {
        stop(ec);
        return;
    }

    if (value != state.value)
    {
        state.value = value;
        notify_json("output", system::json::value{ value });
    }

    if (!found)
    {
        end();
        return;
    }

    if (state.queued)
    {
        state.queued = false;
        update_output(point);
    }
}

BC_POP_WARNING()
BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
