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
#ifndef LIBBITCOIN_SERVER_UTILITIES_CHAIN_HPP
#define LIBBITCOIN_SERVER_UTILITIES_CHAIN_HPP

#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

/// The mediantime of the block (its window includes the block).
BCS_API uint32_t median_time(const node::query& query,
    const system::settings& settings,
    const database::header_link& link) NOEXCEPT;

/// Fee rate (satoshis per vbyte) and total vsize of each histogram bin.
using fee_histogram = std::vector<std::pair<double, size_t>>;

/// Histogram of descending fee rates, each bin exceeding the bin vsize
/// before a lower rate begins a new bin.
BCS_API fee_histogram to_fee_histogram(database::fee_rates rates,
    size_t bin) NOEXCEPT;

/// Count, total vsize, total fee and fee histogram of a set of fee rates.
struct fee_summary
{
    size_t count{};
    size_t vsize{};
    uint64_t fee{};
    fee_histogram histogram{};
};

/// Totals of the rates and their histogram (see to_fee_histogram).
BCS_API fee_summary to_fee_summary(database::fee_rates rates,
    size_t bin) NOEXCEPT;

/// Histogram of the chunks taken by each projected block, as to_fee_histogram.
BCS_API std::vector<fee_histogram> to_projection_histograms(
    const node::pool_blocks& blocks, size_t bin) NOEXCEPT;

/// Recommended fee rates (satoshis per virtual kilobyte), by priority.
struct recommended_fees
{
    uint64_t fastest{};
    uint64_t half_hour{};
    uint64_t hour{};
    uint64_t economy{};
    uint64_t minimum{};
};

/// The projected blocks read by to_recommended_fees.
constexpr size_t recommended_blocks = 4;

/// Rates for the first three projected blocks from their median rates, in
/// multiples of increment, not below minimum and not rising as priority falls
/// (mempool.space).
BCS_API recommended_fees to_recommended_fees(const node::pool_blocks& blocks,
    uint64_t minimum, uint64_t increment) NOEXCEPT;

/// The confirmed chain as read by to_retarget_estimate.
struct retarget_state
{
    /// Height of the confirmed top.
    size_t height{};

    /// Timestamps of the first block of the period, of the first block of
    /// the sliding window (zero if below it), and of the top.
    uint32_t start{};
    uint32_t window{};
    uint32_t top{};

    /// Difficulty change at the first block of the period (percent).
    double previous{};
};

/// The confirmed chain state at the height for a retarget estimate, not_found
/// if a header of the period is not confirmed (the height is above the top).
BCS_API code get_retarget_state(retarget_state& out, const node::query& query,
    const system::settings& settings, size_t height) NOEXCEPT;

/// Estimate of the next retarget, times in seconds.
struct retarget_estimate
{
    size_t height{};
    size_t next{};
    size_t remaining{};
    double progress{};
    double change{};
    double previous{};
    double expected{};
    double average{};
    double adjusted{};
    double offset{};
};

/// Progress and difficulty change of the retarget period at the time now,
/// over a sliding window of a quarter period early in the period, the
/// average not above the minimum difficulty spacing (mempool.space).
BCS_API retarget_estimate to_retarget_estimate(const retarget_state& state,
    const system::settings& settings, uint64_t now) NOEXCEPT;

/// Fee histogram with bins growing by a tenth, partial omitted (electrumx).
BCS_API fee_histogram to_compact_fee_histogram(
    const database::fee_rates& rates, size_t bin) NOEXCEPT;

/// The txs with times as a bitcoind mempool.dat (version 1).
BCS_API bool serialize_mempool(system::data_chunk& out,
    const node::query& query, const database::pool_times& times) NOEXCEPT;

/// The txs of a bitcoind mempool.dat, deobfuscated in place (version 2).
BCS_API bool parse_mempool(system::chain::transaction_cptrs& out,
    system::data_chunk& data) NOEXCEPT;

} // namespace server
} // namespace libbitcoin

#endif
