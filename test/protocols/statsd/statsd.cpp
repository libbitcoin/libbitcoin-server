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
#include "../admin/admin_setup_fixture.hpp"

// A loopback udp receiver, bound before the server is configured.
struct statsd_receiver
{
    statsd_receiver()
    {
        network::code ec{};
        socket.open(network::io::udp::v4(), ec);
        BC_REQUIRE_MESSAGE(!ec, ec.message());
        const system::ip::address loopback{ system::ip::ipv4{ { 127, 0, 0, 1 } } };
        socket.bind({ loopback, 0 }, ec);
        BC_REQUIRE_MESSAGE(!ec, ec.message());
    }

    uint16_t port()
    {
        return socket.local_endpoint().port();
    }

    // Datagrams received until one contains the text, at most limit.
    std::vector<std::string> receive_until(std::string_view text,
        size_t limit=100)
    {
        std::vector<std::string> out{};
        while (out.size() < limit)
        {
            network::code ec{};
            std::string datagram(max_uint16, '\0');
            const auto size = socket.read_some(network::io::buffer(datagram),
                ec);
            BC_REQUIRE_MESSAGE(!ec, ec.message());
            datagram.resize(size);
            out.push_back(datagram);
            if (datagram.find(text) != std::string::npos)
                break;
        }

        return out;
    }

    network::io::context io{};
    network::io::socket socket{ io };
};

// Metrics collected each second and pushed to the receiver each second.
struct statsd_setup_fixture
  : statsd_receiver, admin_setup_fixture
{
    statsd_setup_fixture()
      : statsd_receiver(),
        admin_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [this](server::configuration& config)
        {
            config.node.metrics.enabled = true;
            config.node.metrics.diagnostics_seconds = 1;
            config.node.currency_window_minutes = 0;
            config.server.statsd.interval_seconds = 1;
            config.server.statsd.clients.emplace_back("127.0.0.1", port());
        }, true)
    {
    }
};

BC_FIXTURE_TEST_SUITE(statsd_protocol_tests, statsd_setup_fixture)

BC_AUTO_TEST_CASE(statsd__push__loopback_client__gauges_received)
{
    const auto datagrams = receive_until("bs.confirmed_height:9|g");
    BC_REQUIRE(datagrams.back().find("bs.confirmed_height:9|g") != std::string::npos);
    BC_REQUIRE_LE(datagrams.front().size(), server::statsd::maximum_datagram);
}

BC_AUTO_TEST_SUITE_END()
