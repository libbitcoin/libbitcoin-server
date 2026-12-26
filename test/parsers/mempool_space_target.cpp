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

BC_AUTO_TEST_SUITE(mempool_space_target_tests)

using namespace system;
using namespace network::rpc;
using object_t = network::rpc::object_t;

constexpr auto json = to_value(network::http::media_type::application_json);

// General errors

BC_AUTO_TEST_CASE(parsers__mempool_space_target__empty_path__empty_path)
{
    request_t out{};
    BC_REQUIRE_EQUAL(mempool_space_target(out, "?foo=bar"), server::error::empty_path);
}

BC_AUTO_TEST_CASE(parsers__mempool_space_target__api_only__missing_target)
{
    request_t out{};
    BC_REQUIRE_EQUAL(mempool_space_target(out, "/api"), server::error::missing_target);
}

BC_AUTO_TEST_CASE(parsers__mempool_space_target__api_slash__missing_target)
{
    request_t out{};
    BC_REQUIRE_EQUAL(mempool_space_target(out, "/api/"), server::error::missing_target);
}

BC_AUTO_TEST_CASE(parsers__mempool_space_target__api_twice__invalid_target)
{
    request_t out{};
    BC_REQUIRE_EQUAL(mempool_space_target(out, "/api/api/blocks/tip/height"), server::error::invalid_target);
}

BC_AUTO_TEST_CASE(parsers__mempool_space_target__invalid_target__invalid_target)
{
    request_t out{};
    BC_REQUIRE_EQUAL(mempool_space_target(out, "/invalid"), server::error::invalid_target);
}

// esplora targets

BC_AUTO_TEST_CASE(parsers__mempool_space_target__tip_height__expected)
{
    request_t request{};
    BC_REQUIRE(!mempool_space_target(request, "/blocks/tip/height"));
    BC_REQUIRE_EQUAL(request.method, "tip_height");
}

BC_AUTO_TEST_CASE(parsers__mempool_space_target__api_tip_height__expected)
{
    request_t request{};
    BC_REQUIRE(!mempool_space_target(request, "/api/blocks/tip/height"));
    BC_REQUIRE_EQUAL(request.method, "tip_height");
}

BC_AUTO_TEST_CASE(parsers__mempool_space_target__api_tx_query__expected)
{
    const std::string path = "//api//tx//0000000000000000000000000000000000000000000000000000000000000042//?foo=bar";

    request_t request{};
    BC_REQUIRE(!mempool_space_target(request, path));
    BC_REQUIRE_EQUAL(request.method, "tx");

    const auto& object = std::get<object_t>(request.params.value());
    BC_REQUIRE_EQUAL(object.size(), 2u);
    BC_REQUIRE_EQUAL(std::get<uint8_t>(object.at("media").value()), json);
}

// v1

BC_AUTO_TEST_CASE(parsers__mempool_space_target__v1_no_component__missing_component)
{
    request_t out{};
    BC_REQUIRE_EQUAL(mempool_space_target(out, "/v1"), server::error::missing_component);
}

BC_AUTO_TEST_CASE(parsers__mempool_space_target__v1_invalid_component__invalid_component)
{
    request_t out{};
    BC_REQUIRE_EQUAL(mempool_space_target(out, "/v1/bogus/recommended"), server::error::invalid_component);
}

// v1/fees/recommended

BC_AUTO_TEST_CASE(parsers__mempool_space_target__fees_recommended__expected)
{
    request_t request{};
    BC_REQUIRE(!mempool_space_target(request, "/v1/fees/recommended"));
    BC_REQUIRE_EQUAL(request.method, "fees_recommended");

    const auto& object = std::get<object_t>(request.params.value());
    BC_REQUIRE_EQUAL(object.size(), 1u);
    BC_REQUIRE_EQUAL(std::get<uint8_t>(object.at("media").value()), json);
}

BC_AUTO_TEST_CASE(parsers__mempool_space_target__api_fees_recommended__expected)
{
    request_t request{};
    BC_REQUIRE(!mempool_space_target(request, "/api/v1/fees/recommended?foo=bar"));
    BC_REQUIRE_EQUAL(request.method, "fees_recommended");
}

BC_AUTO_TEST_CASE(parsers__mempool_space_target__v1_fees_no_subcomponent__missing_component)
{
    request_t out{};
    BC_REQUIRE_EQUAL(mempool_space_target(out, "/v1/fees"), server::error::missing_component);
}

BC_AUTO_TEST_CASE(parsers__mempool_space_target__v1_fees_invalid_subcomponent__invalid_subcomponent)
{
    request_t out{};
    BC_REQUIRE_EQUAL(mempool_space_target(out, "/v1/fees/precise"), server::error::invalid_subcomponent);
}

BC_AUTO_TEST_CASE(parsers__mempool_space_target__fees_recommended_extra_segment__extra_segment)
{
    request_t out{};
    BC_REQUIRE_EQUAL(mempool_space_target(out, "/v1/fees/recommended/extra"), server::error::extra_segment);
}

// v1/difficulty-adjustment

BC_AUTO_TEST_CASE(parsers__mempool_space_target__difficulty_adjustment__expected)
{
    request_t request{};
    BC_REQUIRE(!mempool_space_target(request, "/v1/difficulty-adjustment"));
    BC_REQUIRE_EQUAL(request.method, "difficulty_adjustment");

    const auto& object = std::get<object_t>(request.params.value());
    BC_REQUIRE_EQUAL(object.size(), 1u);
    BC_REQUIRE_EQUAL(std::get<uint8_t>(object.at("media").value()), json);
}

BC_AUTO_TEST_CASE(parsers__mempool_space_target__api_difficulty_adjustment__expected)
{
    request_t request{};
    BC_REQUIRE(!mempool_space_target(request, "/api/v1/difficulty-adjustment"));
    BC_REQUIRE_EQUAL(request.method, "difficulty_adjustment");
}

BC_AUTO_TEST_CASE(parsers__mempool_space_target__difficulty_adjustment_extra_segment__extra_segment)
{
    request_t out{};
    BC_REQUIRE_EQUAL(mempool_space_target(out, "/v1/difficulty-adjustment/extra"), server::error::extra_segment);
}

BC_AUTO_TEST_SUITE_END()
