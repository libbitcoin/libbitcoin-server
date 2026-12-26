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
#include "../../test.hpp"
#include "mempool_space_setup_fixture.hpp"

using namespace system;
namespace http = network::http;

BC_FIXTURE_TEST_SUITE(mempool_space_tests, mempool_space_ten_block_setup_fixture)

// esplora
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(mempool_space__tip_height__ten_blocks__expected)
{
    BC_REQUIRE_EQUAL(get_text("/blocks/tip/height"), "9");
}

BC_AUTO_TEST_CASE(mempool_space__tip_height__api_prefix__expected)
{
    BC_REQUIRE_EQUAL(get_text("/api/blocks/tip/height"), "9");
}

BC_AUTO_TEST_CASE(mempool_space__api_only__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/api"), http::status::not_found);
}

// v1/fees/recommended
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(mempool_space__fees_recommended__closed_pool__service_unavailable)
{
    BC_REQUIRE_EQUAL(get_status("/v1/fees/recommended"), http::status::service_unavailable);
}

BC_AUTO_TEST_CASE(mempool_space__fees_recommended__extra_segment__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/v1/fees/recommended/extra"), http::status::not_found);
}

// v1/difficulty-adjustment
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(mempool_space__difficulty_adjustment__ten_blocks__expected)
{
    const auto response = get_json("/v1/difficulty-adjustment");
    BC_REQUIRE(response.is_object());

    const auto& object = response.as_object();
    BC_REQUIRE_EQUAL(object.size(), 12u);
    BC_REQUIRE_EQUAL(object.at("progressPercent").as_double(), 9.0 * 100.0 / 2016.0);
    BC_REQUIRE_EQUAL(object.at("difficultyChange").as_double(), -75.0);
    BC_REQUIRE_EQUAL(object.at("remainingBlocks").as_int64(), 2007);
    BC_REQUIRE_EQUAL(object.at("previousRetarget").as_double(), 0.0);
    BC_REQUIRE_EQUAL(object.at("previousTime").as_int64(), 1231006505);
    BC_REQUIRE_EQUAL(object.at("nextRetargetHeight").as_int64(), 2016);
    BC_REQUIRE_EQUAL(object.at("timeOffset").as_int64(), 0);
}

BC_AUTO_TEST_CASE(mempool_space__difficulty_adjustment__api_prefix__expected)
{
    BC_REQUIRE_EQUAL(get_status("/api/v1/difficulty-adjustment"), http::status::ok);
}

BC_AUTO_TEST_CASE(mempool_space__difficulty_adjustment__retarget_disabled__not_implemented)
{
    config_.bitcoin.forks.retarget = false;
    BC_REQUIRE_EQUAL(get_status("/v1/difficulty-adjustment"), http::status::not_implemented);
}

BC_AUTO_TEST_CASE(mempool_space__difficulty_adjustment__extra_segment__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/v1/difficulty-adjustment/extra"), http::status::not_found);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(mempool_space_relay_disabled_tests, mempool_space_relay_disabled_setup_fixture)

BC_AUTO_TEST_CASE(mempool_space__fees_recommended__relay_disabled__not_implemented)
{
    BC_REQUIRE_EQUAL(get_status("/v1/fees/recommended"), http::status::not_implemented);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(mempool_space_started_tests, mempool_space_started_setup_fixture)

BC_AUTO_TEST_CASE(mempool_space__fees_recommended__empty_pool__minimum_ceilinged)
{
    config_.node.pool.minimum_fee_rate = 0.0000152587890625;

    const auto response = get_json("/v1/fees/recommended");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE_EQUAL(response.as_object().size(), 5u);
    BC_REQUIRE_EQUAL(response.at("fastestFee").as_int64(), 2);
    BC_REQUIRE_EQUAL(response.at("halfHourFee").as_int64(), 2);
    BC_REQUIRE_EQUAL(response.at("hourFee").as_int64(), 2);
    BC_REQUIRE_EQUAL(response.at("economyFee").as_int64(), 2);
    BC_REQUIRE_EQUAL(response.at("minimumFee").as_int64(), 2);
}

BC_AUTO_TEST_SUITE_END()
