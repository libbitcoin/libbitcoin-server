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
#include "../test.hpp"

BC_AUTO_TEST_SUITE(meters_tests)

using namespace node;
using meters = server::meters;

static bool contains(const std::string& text, const std::string& lines) NOEXCEPT
{
    return text.find(lines) != std::string::npos;
}

BC_AUTO_TEST_CASE(meters__enabled__default__false)
{
    const meters instance{};
    BC_REQUIRE(!instance.enabled());
}

BC_AUTO_TEST_CASE(meters__enabled__enable__true)
{
    meters instance{};
    instance.enable();
    BC_REQUIRE(instance.enabled());
}

BC_AUTO_TEST_CASE(meters__render__default__zero_counter)
{
    const meters instance{};
    BC_REQUIRE(contains(instance.render(), "# TYPE bs_block_validated_total counter\nbs_block_validated_total 0\n"));
}

BC_AUTO_TEST_CASE(meters__render__default__no_unknown)
{
    const meters instance{};
    BC_REQUIRE(!contains(instance.render(), "unknown"));
}

BC_AUTO_TEST_CASE(meters__render__height_events__counted)
{
    meters instance{};
    instance.accumulate(events::block_validated, 42);
    instance.accumulate(events::block_validated, 43);
    BC_REQUIRE(contains(instance.render(), "bs_block_validated_total 2\n"));
}

BC_AUTO_TEST_CASE(meters__render__count_events__summary)
{
    meters instance{};
    instance.accumulate(events::tx_refused, 3);
    instance.accumulate(events::tx_refused, 4);
    BC_REQUIRE(contains(instance.render(), "# TYPE bs_tx_refused summary\nbs_tx_refused_sum 7\nbs_tx_refused_count 2\n"));
}

BC_AUTO_TEST_CASE(meters__render__gauge_events__last_value)
{
    meters instance{};
    instance.accumulate(events::pool_rows, 5);
    instance.accumulate(events::pool_rows, 9);
    BC_REQUIRE(contains(instance.render(), "# TYPE bs_pool_rows gauge\nbs_pool_rows 9\n"));
}

BC_AUTO_TEST_CASE(meters__render__microseconds__seconds_histogram)
{
    meters instance{};
    instance.accumulate(events::validate_usecs, 50);
    const auto text = instance.render();
    BC_REQUIRE(contains(text, "# TYPE bs_validate_seconds histogram\nbs_validate_seconds_bucket{le=\"1e-05\"} 0\nbs_validate_seconds_bucket{le=\"0.0001\"} 1\n"));
    BC_REQUIRE(contains(text, "bs_validate_seconds_bucket{le=\"100\"} 1\nbs_validate_seconds_bucket{le=\"+Inf\"} 1\nbs_validate_seconds_sum 5e-05\nbs_validate_seconds_count 1\n"));
}

BC_AUTO_TEST_CASE(meters__render__milliseconds__seconds_histogram)
{
    meters instance{};
    instance.accumulate(events::trim_msecs, 1'500);
    const auto text = instance.render();
    BC_REQUIRE(contains(text, "bs_trim_seconds_bucket{le=\"1\"} 0\nbs_trim_seconds_bucket{le=\"10\"} 1\n"));
    BC_REQUIRE(contains(text, "bs_trim_seconds_sum 1.5\nbs_trim_seconds_count 1\n"));
}

BC_AUTO_TEST_CASE(meters__render__seconds_above_limits__infinite_bucket)
{
    meters instance{};
    instance.accumulate(events::snapshot_secs, 200);
    BC_REQUIRE(contains(instance.render(), "bs_snapshot_seconds_bucket{le=\"100\"} 0\nbs_snapshot_seconds_bucket{le=\"+Inf\"} 1\nbs_snapshot_seconds_sum 200\nbs_snapshot_seconds_count 1\n"));
}

BC_AUTO_TEST_CASE(meters__render__fee_rate__rate_histogram)
{
    meters instance{};
    instance.accumulate(events::tx_archived, 1'500);
    instance.accumulate(events::tx_archived, 1'000);
    const auto text = instance.render();
    BC_REQUIRE(contains(text, "# TYPE bs_tx_archived_fee_rate histogram\n"));
    BC_REQUIRE(contains(text, "bs_tx_archived_fee_rate_bucket{le=\"500\"} 0\nbs_tx_archived_fee_rate_bucket{le=\"1000\"} 1\nbs_tx_archived_fee_rate_bucket{le=\"2000\"} 2\n"));
    BC_REQUIRE(contains(text, "bs_tx_archived_fee_rate_sum 2500\nbs_tx_archived_fee_rate_count 2\n"));
}

BC_AUTO_TEST_CASE(meters__render__closure_reasons__counted_by_reason)
{
    meters instance{};
    instance.accumulate(events::channel_closed, network::reasons::stalled);
    instance.accumulate(events::channel_closed, network::reasons::stalled);
    instance.accumulate(events::channel_closed, network::reasons::timeout);
    const auto text = instance.render();
    BC_REQUIRE(contains(text, "# TYPE bs_channel_closed_total counter\nbs_channel_closed_total{reason=\"peer_disconnect\"} 0\n"));
    BC_REQUIRE(contains(text, "bs_channel_closed_total{reason=\"timeout\"} 1\n"));
    BC_REQUIRE(contains(text, "bs_channel_closed_total{reason=\"stalled\"} 2\n"));
    BC_REQUIRE(contains(text, "bs_channel_closed_total{reason=\"other\"} 0\n"));
}

BC_AUTO_TEST_CASE(meters__render__channel_directions__counted_by_direction)
{
    using target = network::diagnostics::target;
    meters instance{};
    instance.accumulate(events::channel_opened, static_cast<uint64_t>(target::outbound));
    instance.accumulate(events::channel_opened, static_cast<uint64_t>(target::outbound));
    instance.accumulate(events::channel_opened, static_cast<uint64_t>(target::manual));
    const auto text = instance.render();
    BC_REQUIRE(contains(text, "# TYPE bs_channel_opened_total counter\nbs_channel_opened_total{direction=\"inbound\"} 0\n"));
    BC_REQUIRE(contains(text, "bs_channel_opened_total{direction=\"outbound\"} 2\n"));
    BC_REQUIRE(contains(text, "bs_channel_opened_total{direction=\"manual\"} 1\n"));
}

BC_AUTO_TEST_SUITE_END()
