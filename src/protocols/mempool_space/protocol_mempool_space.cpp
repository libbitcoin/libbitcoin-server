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
#include <bitcoin/server/protocols/protocol_mempool_space.hpp>

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/parsers/parsers.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

#define CLASS protocol_mempool_space
#define SUBSCRIBE_MEMPOOL_SPACE(method, ...) \
    mempool_space_subscribe<CLASS>(&CLASS::method, __VA_ARGS__)

using namespace system;
using namespace system::json;
using namespace network::rpc;
using namespace std::placeholders;

// Shared pointers required in handler parameters so closures control lifetime.
BC_PUSH_WARNING(NO_VALUE_OR_CONST_REF_SHARED_PTR)
BC_PUSH_WARNING(SMART_PTR_NOT_NEEDED)
BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

// Start.
// ----------------------------------------------------------------------------

void protocol_mempool_space::start() NOEXCEPT
{
    BC_ASSERT(stranded());
    if (started())
        return;

    SUBSCRIBE_MEMPOOL_SPACE(handle_get_fees_recommended, _1, _2, _3);
    SUBSCRIBE_MEMPOOL_SPACE(handle_get_difficulty_adjustment, _1, _2, _3);
    protocol_esplora::start();
}

void protocol_mempool_space::stopping(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    mempool_space_dispatcher_.stop(ec);
    protocol_esplora::stopping(ec);
}

// Dispatch.
// ----------------------------------------------------------------------------

code protocol_mempool_space::parse_target(request_t& out,
    const std::string_view& target) const NOEXCEPT
{
    return mempool_space_target(out, target);
}

// Method esplora interface does not define is mempool.space interface.
code protocol_mempool_space::notify_request(const request_t& model) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (!mempool_space_dispatcher::contains(model.method))
        return protocol_esplora::notify_request(model);

    return mempool_space_dispatcher_.notify(model);
}

// Handlers.
// ----------------------------------------------------------------------------

void protocol_mempool_space::handle_get_fees_recommended(const code& ec,
    mempool_space_interface::fees_recommended, uint8_t media) NOEXCEPT
{
    if (stopped(ec))
        return;

    if (media != json)
    {
        send_not_acceptable();
        return;
    }

    get_projection(recommended_blocks,
        BIND(handle_fees_recommended, _1, _2, gate()));
}

// Times in milliseconds, averages floored, as mempool.space.
void protocol_mempool_space::handle_get_difficulty_adjustment(const code& ec,
    mempool_space_interface::difficulty_adjustment, uint8_t media) NOEXCEPT
{
    if (stopped(ec))
        return;

    if (media != json)
    {
        send_not_acceptable();
        return;
    }

    const auto& settings = system_settings();
    if (!settings.forks.retarget)
    {
        send_not_implemented();
        return;
    }

    // The chain may reorganize below the top while reading.
    retarget_state state{};
    const auto& query = archive();
    const auto top = query.get_top_confirmed();
    const auto result = get_retarget_state(state, query, settings, top);
    if (result == database::error::not_found)
    {
        send_service_unavailable();
        return;
    }

    if (result)
    {
        send_internal_server_error(result);
        return;
    }

    constexpr auto milliseconds = 1'000.0;
    const auto now = network::unix_time();
    const auto retarget = to_retarget_estimate(state, settings, now);
    const auto average = std::floor(retarget.average * milliseconds);
    const auto adjusted = std::floor(retarget.adjusted * milliseconds);
    const auto remaining = to_floating(retarget.remaining) * adjusted;

    send_json(object
    {
        { "progressPercent", retarget.progress },
        { "difficultyChange", retarget.change },
        { "estimatedRetargetDate", to_floored_integer<uint64_t>(remaining +
            to_floating(now) * milliseconds) },
        { "remainingBlocks", retarget.remaining },
        { "remainingTime", to_floored_integer<uint64_t>(remaining) },
        { "previousRetarget", retarget.previous },
        { "previousTime", state.start },
        { "nextRetargetHeight", retarget.next },
        { "timeAvg", to_floored_integer<uint64_t>(average) },
        { "adjustedTimeAvg", to_floored_integer<uint64_t>(adjusted) },
        { "timeOffset", to_floored_integer<int64_t>(retarget.offset *
            milliseconds) },
        { "expectedBlocks", retarget.expected }
    });
}

// Completion handlers.
// ----------------------------------------------------------------------------

void protocol_mempool_space::handle_fees_recommended(const code& ec,
    const node::pool_blocks_cptr& blocks, const gate_t::ptr& gate) NOEXCEPT
{
    POST(complete_fees_recommended, ec, blocks, gate);
}

// Rates are whole sat per virtual byte (mempool.space).
void protocol_mempool_space::complete_fees_recommended(const code& ec,
    const node::pool_blocks_cptr& blocks, const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    // Projection is not implemented with relay disabled, and is otherwise
    // unavailable until the pool opens.
    if (ec == node::error::estimate_disabled)
    {
        send_not_implemented();
        return;
    }

    if (ec == node::error::estimate_premature)
    {
        send_service_unavailable();
        return;
    }

    if (ec)
    {
        send_internal_server_error(ec);
        return;
    }

    constexpr uint64_t per_vbyte = 1'000;
    const auto minimum = node_settings().pool.minimum_fee_rate_();
    const auto fees = to_recommended_fees(*blocks, minimum, per_vbyte);

    send_json(object
    {
        { "fastestFee", fees.fastest / per_vbyte },
        { "halfHourFee", fees.half_hour / per_vbyte },
        { "hourFee", fees.hour / per_vbyte },
        { "economyFee", fees.economy / per_vbyte },
        { "minimumFee", fees.minimum / per_vbyte }
    });
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
