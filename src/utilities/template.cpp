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
#include <bitcoin/server/utilities/template.hpp>

#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using namespace system::chain;

// Each floor keeps the job's time from violating the noted rule.
uint32_t minimum_timestamp(const context& ctx,
    const system::settings& settings) NOEXCEPT
{
    const auto interval = settings.retargeting_interval();
    const auto position = ctx.height % interval;

    // context::is_anachronistic_timestamp.
    auto minimum = add1(ctx.median_time_past);

    // Pool locktime finality, judged at the context timestamp (no header rule).
    if (!ctx.is_enabled(flags::bip113_rule))
        minimum = std::max(minimum, ctx.timestamp);

    // context::is_early_timestamp.
    const auto bip94 = ctx.is_enabled(flags::time_warp_patch);
    const auto bip54 = ctx.is_enabled(flags::bip54_timewarp_rule);
    if ((bip94 || bip54) && is_zero(position))
    {
        const auto limit = bip94 ? max_timewarp : max_timewarp_bip54;
        const auto earliest =
            floored_subtract<uint32_t>(ctx.previous_timestamp, limit);

        minimum = std::max(minimum, earliest);
    }

    // context::is_negative_timespan.
    if (ctx.is_enabled(flags::bip54_timespan_rule) &&
        (position == sub1(interval)))
        minimum = std::max(minimum, ctx.retarget_timestamp);

    return minimum;
}

// Minimum difficulty is allowed off the retarget height, of a block more than
// two spacings after its parent.
std::optional<uint32_t> easy_timestamp(const context& ctx,
    const system::settings& settings) NOEXCEPT
{
    const auto& forks = settings.forks;
    const auto interval = settings.retargeting_interval();
    if (!forks.retarget || forks.difficult || is_zero(ctx.height % interval))
        return {};

    const auto spacing = shift_left(settings.block_spacing_seconds);
    return ceilinged_add(ctx.previous_timestamp, add1(spacing));
}

uint32_t work_required(const context& ctx, uint32_t timestamp,
    const system::settings& settings) NOEXCEPT
{
    const auto easy = easy_timestamp(ctx, settings);
    return easy && (timestamp >= easy.value()) ?
        settings.proof_of_work_limit : ctx.work_required;
}

// The time is that of the template, until that of the easier work.
uint32_t job_timestamp(const node::block_template& held, uint32_t now,
    const system::settings& settings) NOEXCEPT
{
    const auto& ctx = held.context;
    const auto minimum = minimum_timestamp(ctx, settings);
    const auto timestamp = std::max(held.timestamp, minimum);
    const auto easy = easy_timestamp(ctx, settings);
    return easy && (now >= easy.value()) ?
        std::max(timestamp, easy.value()) : timestamp;
}

// A template has up to two jobs, the second of the easier work.
uint32_t job_identifier(const node::block_template& held, uint32_t timestamp,
    const system::settings& settings) NOEXCEPT
{
    const auto easy = easy_timestamp(held.context, settings);
    const auto second = easy && (timestamp >= easy.value());
    return possible_narrow_cast<uint32_t>(shift_left(held.sequence) +
        to_int(second));
}

uint64_t coinbase_value(const node::block_template& held,
    const system::settings& settings) NOEXCEPT
{
    const auto subsidy = block::subsidy(held.context.height,
        settings.subsidy_interval_blocks, settings.initial_subsidy(),
        settings.forks.bip42);

    return ceilinged_add(subsidy, held.fees);
}

} // namespace server
} // namespace libbitcoin
