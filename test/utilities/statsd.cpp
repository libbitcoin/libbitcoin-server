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

BC_AUTO_TEST_SUITE(statsd_tests)

using kind = node::metric::type;
using lines = server::statsd::lines;

// A family of one sample.
template <typename Value>
static node::metric_families family(const std::string& name, kind type,
    Value value, node::metric::labels tags={},
    const std::string& suffix={}) NOEXCEPT
{
    node::metric_families out{};
    node::add_metric(out, name, type).add(value, std::move(tags), suffix);
    return out;
}

// to_name

BC_AUTO_TEST_CASE(statsd__to_name__unlabeled__first_underscore_dotted)
{
    const auto families = family("bs_confirmed_height", kind::gauge, 9_u64);
    const auto& metric = families.front();
    BC_REQUIRE_EQUAL(server::statsd::to_name(metric, metric.samples.front()), "bs.confirmed_height");
}

BC_AUTO_TEST_CASE(statsd__to_name__labels__values_appended_in_order)
{
    const auto families = family("bs_messages_total", kind::counter, 1_u64, { { "direction", "sent" }, { "message", "inv" } });
    const auto& metric = families.front();
    BC_REQUIRE_EQUAL(server::statsd::to_name(metric, metric.samples.front()), "bs.messages_total.sent.inv");
}

BC_AUTO_TEST_CASE(statsd__to_name__suffix__appended_to_name)
{
    const auto families = family("bs_tx_dropped", kind::summary, 1_u64, {}, "_count");
    const auto& metric = families.front();
    BC_REQUIRE_EQUAL(server::statsd::to_name(metric, metric.samples.front()), "bs.tx_dropped_count");
}

BC_AUTO_TEST_CASE(statsd__to_name__reserved_and_empty_values__replaced)
{
    const auto families = family("bs_x", kind::gauge, 1_u64, { { "a", "b:c|d@e#f,g h" }, { "z", "" } });
    const auto& metric = families.front();
    BC_REQUIRE_EQUAL(server::statsd::to_name(metric, metric.samples.front()), "bs.x.b_c_d_e_f_g_h._");
}

BC_AUTO_TEST_CASE(statsd__to_name__process_family__first_underscore_dotted)
{
    const auto families = family("process_cpu_seconds_total", kind::counter, 1.5);
    const auto& metric = families.front();
    BC_REQUIRE_EQUAL(server::statsd::to_name(metric, metric.samples.front()), "process.cpu_seconds_total");
}

// to_lines (latest)

BC_AUTO_TEST_CASE(statsd__to_lines__gauge__gauge_line)
{
    BC_REQUIRE_EQUAL(server::statsd::to_lines(family("bs_confirmed_height", kind::gauge, 9_u64)), lines{ "bs.confirmed_height:9|g" });
}

BC_AUTO_TEST_CASE(statsd__to_lines__negative_gauge__zeroed_then_set)
{
    BC_REQUIRE_EQUAL(server::statsd::to_lines(family("bs_x", kind::gauge, -3_i64)), (lines{ "bs.x:0|g", "bs.x:-3|g" }));
}

BC_AUTO_TEST_CASE(statsd__to_lines__counter_without_prior__none)
{
    BC_REQUIRE(server::statsd::to_lines(family("bs_bytes_sent_total", kind::counter, 42_u64)).empty());
}

BC_AUTO_TEST_CASE(statsd__to_lines__prefix__prepended)
{
    BC_REQUIRE_EQUAL(server::statsd::to_lines(family("bs_confirmed_height", kind::gauge, 9_u64), "node1"), lines{ "node1.bs.confirmed_height:9|g" });
}

BC_AUTO_TEST_CASE(statsd__to_lines__reserved_prefix__replaced)
{
    BC_REQUIRE_EQUAL(server::statsd::to_lines(family("bs_confirmed_height", kind::gauge, 9_u64), "a:b"), lines{ "a_b.bs.confirmed_height:9|g" });
}

// to_lines (latest, prior)

BC_AUTO_TEST_CASE(statsd__to_lines__counter_increased__increment)
{
    const auto latest = family("bs_bytes_sent_total", kind::counter, 42_u64);
    const auto prior = family("bs_bytes_sent_total", kind::counter, 40_u64);
    BC_REQUIRE_EQUAL(server::statsd::to_lines(latest, prior), lines{ "bs.bytes_sent_total:2|c" });
}

BC_AUTO_TEST_CASE(statsd__to_lines__counter_unchanged__none)
{
    const auto latest = family("bs_bytes_sent_total", kind::counter, 42_u64);
    BC_REQUIRE(server::statsd::to_lines(latest, latest).empty());
}

BC_AUTO_TEST_CASE(statsd__to_lines__counter_not_in_prior__none)
{
    const auto latest = family("bs_bytes_sent_total", kind::counter, 42_u64);
    const auto prior = family("bs_bytes_received_total", kind::counter, 40_u64);
    BC_REQUIRE(server::statsd::to_lines(latest, prior).empty());
}

BC_AUTO_TEST_CASE(statsd__to_lines__floating_counter_increased__increment)
{
    const auto latest = family("process_cpu_seconds_total", kind::counter, 2.5);
    const auto prior = family("process_cpu_seconds_total", kind::counter, 2.0);
    BC_REQUIRE_EQUAL(server::statsd::to_lines(latest, prior), lines{ "process.cpu_seconds_total:0.5|c" });
}

BC_AUTO_TEST_CASE(statsd__to_lines__summary_count_increased__increment)
{
    const auto latest = family("bs_tx_dropped", kind::summary, 5_u64, {}, "_count");
    const auto prior = family("bs_tx_dropped", kind::summary, 3_u64, {}, "_count");
    BC_REQUIRE_EQUAL(server::statsd::to_lines(latest, prior), lines{ "bs.tx_dropped_count:2|c" });
}

BC_AUTO_TEST_CASE(statsd__to_lines__histogram_bucket__none)
{
    const auto latest = family("bs_x", kind::histogram, 5_u64, { { "le", "1" } }, "_bucket");
    const auto prior = family("bs_x", kind::histogram, 3_u64, { { "le", "1" } }, "_bucket");
    BC_REQUIRE(server::statsd::to_lines(latest, prior).empty());
}

BC_AUTO_TEST_CASE(statsd__to_lines__prefix_with_prior__prepended)
{
    const auto latest = family("bs_bytes_sent_total", kind::counter, 42_u64);
    const auto prior = family("bs_bytes_sent_total", kind::counter, 40_u64);
    BC_REQUIRE_EQUAL(server::statsd::to_lines(latest, prior, "node1"), lines{ "node1.bs.bytes_sent_total:2|c" });
}

BC_AUTO_TEST_CASE(statsd__to_lines__gauge_with_prior__gauge_line)
{
    const auto latest = family("bs_confirmed_height", kind::gauge, 9_u64);
    const auto prior = family("bs_confirmed_height", kind::gauge, 8_u64);
    BC_REQUIRE_EQUAL(server::statsd::to_lines(latest, prior), lines{ "bs.confirmed_height:9|g" });
}

// to_datagrams

BC_AUTO_TEST_CASE(statsd__to_datagrams__empty__empty)
{
    BC_REQUIRE(server::statsd::to_datagrams({}).empty());
}

BC_AUTO_TEST_CASE(statsd__to_datagrams__within_maximum__joined)
{
    BC_REQUIRE_EQUAL(server::statsd::to_datagrams({ "a:1|g", "b:2|g" }, 11), lines{ "a:1|g\nb:2|g" });
}

BC_AUTO_TEST_CASE(statsd__to_datagrams__beyond_maximum__split)
{
    BC_REQUIRE_EQUAL(server::statsd::to_datagrams({ "a:1|g", "b:2|g" }, 10), (lines{ "a:1|g", "b:2|g" }));
}

BC_AUTO_TEST_CASE(statsd__to_datagrams__line_beyond_maximum__alone)
{
    BC_REQUIRE_EQUAL(server::statsd::to_datagrams({ "a:1|g", "long:12345|g", "b:2|g" }, 6), (lines{ "a:1|g", "long:12345|g", "b:2|g" }));
}

BC_AUTO_TEST_SUITE_END()
