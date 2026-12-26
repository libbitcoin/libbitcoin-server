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
#include <bitcoin/server/utilities/chain.hpp>

#include <map>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

using namespace system;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

uint32_t median_time(const node::query& query,
    const system::settings& settings,
    const database::header_link& link) NOEXCEPT
{
    database::context ctx{};
    if (query.get_context(ctx, query.to_confirmed_child(link)))
        return ctx.mtp;

    size_t height{};
    uint32_t time{};
    if (!query.get_height(height, link) ||
        !query.get_median_time(time, settings, link, height))
        return {};

    return time;
}

BC_POP_WARNING()

fee_histogram to_fee_histogram(database::fee_rates rates, size_t bin) NOEXCEPT
{
    const auto rate = [](const database::fee_rate& tx) NOEXCEPT
    {
        return is_zero(tx.bytes) ? 0.0 : to_floating(tx.fee) / tx.bytes;
    };

    std::ranges::sort(rates, [&](const auto& left, const auto& right) NOEXCEPT
    {
        return rate(left) > rate(right);
    });

    double last{};
    size_t size{};
    fee_histogram out{};
    for (const auto& tx: rates)
    {
        const auto current = rate(tx);
        if (size > bin && current != last)
        {
            out.emplace_back(last, size);
            size = zero;
        }

        last = current;
        size = ceilinged_add(size, tx.bytes);
    }

    if (is_nonzero(size))
        out.emplace_back(last, size);

    return out;
}

fee_summary to_fee_summary(database::fee_rates rates, size_t bin) NOEXCEPT
{
    fee_summary out{ .count = rates.size() };
    for (const auto& rate: rates)
    {
        out.vsize = ceilinged_add(out.vsize, rate.bytes);
        out.fee = ceilinged_add(out.fee, rate.fee);
    }

    out.histogram = to_fee_histogram(std::move(rates), bin);
    return out;
}

std::vector<fee_histogram> to_projection_histograms(
    const node::pool_blocks& blocks, size_t bin) NOEXCEPT
{
    using take_t = system::pool::algorithm::take_t;
    constexpr auto per_vbyte = 1'000.0;
    constexpr uint64_t factor = chain::light_weight_factor;

    std::vector<fee_histogram> out{};
    out.reserve(blocks.size());
    for (auto takes: blocks)
    {
        std::ranges::stable_sort(takes, std::ranges::greater{}, &take_t::rate);

        uint64_t last{};
        size_t size{};
        auto& histogram = out.emplace_back();
        for (const auto& take: takes)
        {
            if (size > bin && take.rate != last)
            {
                histogram.emplace_back(to_floating(last) / per_vbyte, size);
                size = zero;
            }

            last = take.rate;
            const auto bytes = ceilinged_divide(take.weight, factor);
            size = ceilinged_add(size, possible_narrow_cast<size_t>(bytes));
        }

        if (is_nonzero(size))
            histogram.emplace_back(to_floating(last) / per_vbyte, size);
    }

    return out;
}

using take_t = system::pool::algorithm::take_t;
using takes_t = system::pool::algorithm::takes_t;

static size_t to_virtual_size(const takes_t& takes) NOEXCEPT
{
    uint64_t weight{};
    for (const auto& take: takes)
        weight = ceilinged_add(weight, take.weight);

    const auto size = ceilinged_divide(weight, chain::light_weight_factor);
    return possible_narrow_cast<size_t>(size);
}

// The rate at which the chunks of the block reach half of its weight.
static uint64_t to_median_rate(takes_t takes) NOEXCEPT
{
    std::ranges::stable_sort(takes, std::ranges::less{}, &take_t::rate);

    uint64_t total{};
    for (const auto& take: takes)
        total = ceilinged_add(total, take.weight);

    uint64_t weight{};
    const auto half = ceilinged_divide(total, two);
    for (const auto& take: takes)
    {
        weight = ceilinged_add(weight, take.weight);
        if (weight >= half)
            return take.rate;
    }

    return {};
}

// A block of up to half size takes the minimum, and a last block of up to 95%
// size is discounted by its fill above half. The rate is otherwise the mean of
// the median and the rate of the previous block, if any.
static uint64_t to_block_rate(const takes_t& block, bool last,
    uint64_t previous, uint64_t minimum, uint64_t increment) NOEXCEPT
{
    constexpr auto half = to_half(chain::max_block_size);
    constexpr auto partial = chain::max_block_size - chain::max_block_size / 20;

    const auto size = to_virtual_size(block);
    const auto median = to_median_rate(block);
    if (size <= half || median < minimum)
        return minimum;

    // Twice the rate, so that the mean stays integral.
    const auto twice = is_zero(previous) ? ceilinged_multiply(median, 2_u64) :
        ceilinged_add(median, previous);

    if (last && size <= partial)
    {
        const auto fill = to_floating(size - half) / half;
        const auto rate = to_floating(twice) / two * fill;
        const auto steps = to_rounded_integer<uint64_t>(rate / increment);
        return greater(steps * increment, minimum);
    }

    const auto steps = ceilinged_divide(twice, two * increment);
    return greater(steps * increment, minimum);
}

recommended_fees to_recommended_fees(const node::pool_blocks& blocks,
    uint64_t minimum, uint64_t increment) NOEXCEPT
{
    BC_ASSERT(is_nonzero(increment));
    const auto steps = ceilinged_divide(minimum, increment);
    const auto least = greater(steps * increment, increment);

    const auto rate = [&](size_t index, uint64_t previous) NOEXCEPT
    {
        if (index >= blocks.size())
            return least;

        const auto& block = blocks.at(index);
        const auto last = add1(index) == blocks.size();
        return to_block_rate(block, last, previous, least, increment);
    };

    const auto first = rate(zero, {});
    const auto second = rate(one, first);
    const auto third = rate(two, second);
    const auto economy = greater(least, lesser(two * least, third));
    const auto hour = greater(third, economy);
    const auto half_hour = greater(second, hour);
    return
    {
        .fastest = greater(first, half_hour),
        .half_hour = half_hour,
        .hour = hour,
        .economy = economy,
        .minimum = least
    };
}

constexpr auto percent = 100.0;

// The sliding window is a quarter period of blocks ending at the top, so its
// first block is this many blocks below the top.
static size_t to_window(const system::settings& settings) NOEXCEPT
{
    constexpr size_t quarters = 4;
    return sub1(settings.retargeting_interval() / quarters);
}

// A difficulty change (percent) within the retargeting factor.
static double to_change(double ratio,
    const system::settings& settings) NOEXCEPT
{
    const auto factor = to_floating(settings.retargeting_factor);
    const auto minimum = (1.0 / factor - 1.0) * percent;
    const auto maximum = (factor - 1.0) * percent;
    return std::clamp((ratio - 1.0) * percent, minimum, maximum);
}

code get_retarget_state(retarget_state& out, const node::query& query,
    const system::settings& settings, size_t height) NOEXCEPT
{
    const auto interval = settings.retargeting_interval();
    const auto window = to_window(settings);
    const auto start = height - (height % interval);
    const auto top = query.to_confirmed(height);
    const auto first = query.to_confirmed(start);
    if (top.is_terminal() || first.is_terminal())
        return database::error::not_found;

    out = { .height = height };
    if (!query.get_timestamp(out.top, top) ||
        !query.get_timestamp(out.start, first))
        return database::error::integrity;

    if (height >= window)
    {
        const auto sliding = query.to_confirmed(height - window);
        if (sliding.is_terminal())
            return database::error::not_found;

        if (!query.get_timestamp(out.window, sliding))
            return database::error::integrity;
    }

    if (start < interval)
        return database::error::success;

    const auto last = query.to_confirmed(start - interval);
    if (last.is_terminal())
        return database::error::not_found;

    const auto current = query.get_header(first);
    const auto prior = query.get_header(last);
    if (!current || !prior)
        return database::error::integrity;

    const auto ratio = current->difficulty() / prior->difficulty();
    out.previous = to_change(ratio, settings);
    return database::error::success;
}

retarget_estimate to_retarget_estimate(const retarget_state& state,
    const system::settings& settings, uint64_t now) NOEXCEPT
{
    const auto interval = settings.retargeting_interval();
    const auto window = to_window(settings);
    const auto spacing = to_floating(settings.block_spacing_seconds);
    const auto mined = state.height % interval;
    const uint64_t start = state.start;
    const auto elapsed = to_floating(floored_subtract(now, start));

    retarget_estimate out
    {
        .height = state.height,
        .next = state.height + (interval - mined),
        .remaining = interval - mined,
        .progress = to_floating(mined) * percent / interval,
        .previous = state.previous,
        .expected = elapsed / spacing,
        .average = is_zero(mined) ? spacing : elapsed / mined
    };

    // Early in the period the window spans the end of the prior period, its
    // time scaled by the prior change to the difficulty of this period.
    if (is_nonzero(state.window) && mined < window)
    {
        const auto prior = to_floating(state.start) - state.window;
        const auto span = elapsed + prior * (1.0 + state.previous / percent);
        out.adjusted = span / window;
        out.change = to_change(spacing / (span / add1(window)), settings);
    }
    else
    {
        // The last block of the period closes it at its own timestamp.
        const auto end = mined == sub1(interval) ? state.top : now;
        const auto span = to_floating(end) - state.start;
        out.adjusted = out.average;
        out.change = to_change(spacing / (span / add1(mined)), settings);
    }

    // Blocks are spaced at most twice the spacing where minimum difficulty
    // blocks are allowed (testnet is not difficult), so the top may be
    // followed by one soon.
    if (!settings.forks.difficult)
    {
        const auto easy = 2.0 * spacing;
        const auto since = to_floating(now) - state.top;
        out.average = std::min(out.average, easy);
        if (since + out.average > easy)
            out.offset = -std::min(since, easy);
    }

    return out;
}

fee_histogram to_compact_fee_histogram(const database::fee_rates& rates,
    size_t bin) NOEXCEPT
{
    constexpr auto growth = 1.1;
    constexpr uint64_t tenths = 10;

    std::map<uint64_t, size_t, std::greater<>> sizes{};
    for (const auto& tx: rates)
    {
        const auto fee = ceilinged_multiply(tx.fee, tenths);
        const auto rate = is_zero(tx.bytes) ? 0_u64 : fee / tx.bytes;
        auto& size = sizes[rate];
        size = ceilinged_add(size, tx.bytes);
    }

    const auto to_rate = [](uint64_t rate) NOEXCEPT
    {
        return to_floating(rate) / tenths;
    };

    size_t size{};
    uint64_t last{};
    fee_histogram out{};
    auto limit = to_floating(bin);
    for (const auto& [rate, bytes]: sizes)
    {
        if (is_nonzero(size) && to_floating(bytes) > 2.0 * limit)
        {
            out.emplace_back(to_rate(last), size);
            limit *= growth;
            size = zero;
        }

        size = ceilinged_add(size, bytes);
        if (to_floating(size) > limit)
        {
            out.emplace_back(to_rate(rate), size);
            limit *= growth;
            size = zero;
        }

        last = rate;
    }

    return out;
}

// mempool.dat
// ----------------------------------------------------------------------------

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

constexpr uint64_t mempool_unobfuscated = 1;
constexpr uint64_t mempool_obfuscated = 2;
constexpr size_t mempool_key_size = 8;
constexpr size_t mempool_key_offset = sizeof(uint64_t) + one;
constexpr size_t mempool_body_offset = mempool_key_offset + mempool_key_size;

bool serialize_mempool(data_chunk& out, const node::query& query,
    const database::pool_times& times) NOEXCEPT
{
    out.clear();
    write::bytes::data sink{ out };
    sink.write_8_bytes_little_endian(mempool_unobfuscated);
    sink.write_8_bytes_little_endian(times.size());
    for (const auto& pooled: times)
    {
        const auto tx = query.get_transaction(pooled.tx, true);
        if (!tx)
            return false;

        tx->to_data(sink, true);
        sink.write_8_bytes_little_endian(pooled.time);
        sink.write_8_bytes_little_endian(zero);
    }

    sink.write_variable(zero);
    sink.write_variable(zero);
    sink.flush();
    return true;
}

// Version 2 obfuscates each byte that follows its key, by file position.
bool parse_mempool(chain::transaction_cptrs& out, data_chunk& data) NOEXCEPT
{
    read::bytes::copy source{ data };
    const auto version = source.read_8_bytes_little_endian();
    if (version == mempool_obfuscated)
    {
        if (source.read_size() != mempool_key_size ||
            data.size() < mempool_body_offset)
            return false;

        source.skip_bytes(mempool_key_size);
        for (auto index = mempool_body_offset; index < data.size(); ++index)
            data.at(index) ^= data.at(mempool_key_offset +
                (index % mempool_key_size));
    }
    else if (version != mempool_unobfuscated)
    {
        return false;
    }

    const auto count = source.read_8_bytes_little_endian();
    for (uint64_t tx{}; tx < count && source; ++tx)
    {
        out.push_back(to_shared<chain::transaction>(source, true));
        source.skip_bytes(sizeof(uint64_t) + sizeof(int64_t));
    }

    return !!source;
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
