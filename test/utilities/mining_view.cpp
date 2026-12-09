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
#include "../mocks/blocks.hpp"

using namespace system;
using view = server::mining_view;

// Seconds, at the start of a minute.
constexpr uint32_t start = 1'764'199'980;
constexpr uint64_t second = 1'000;
constexpr uint64_t minute = 60'000;
constexpr uint32_t difficulty_one = 0x1d00ffff;
constexpr double one_share_rate = 4'294'967'296.0 * 1'000.0 / 60'000.0;

// A ten block store, with rig tables written directly.
struct mining_view_setup_fixture
{
    DELETE_COPY_MOVE(mining_view_setup_fixture);

    mining_view_setup_fixture()
      : config_
        {
            chain::selection::mainnet,
            test::web_pages,
            test::web_pages
        },
        store_
        {
            [&]() NOEXCEPT -> const database::settings&
            {
                test::configure(config_);
                config_.database.path = TEST_DIRECTORY;
                return config_.database;
            }()
        },
        query_{ store_ }
    {
        test::clear(test::directory);
        const auto ec = store_.create([](auto, auto) {});
        BC_REQUIRE_MESSAGE(!ec, ec.message());
        BC_REQUIRE(test::setup_ten_block_store(query_));
    }

    ~mining_view_setup_fixture()
    {
        const auto ec = store_.close([](auto, auto) {});
        BC_WARN_MESSAGE(!ec, ec.message());
        test::clear(test::directory);
    }

    // A share of difficulty one of a job over the block of the height.
    database::table::share::record to_share(uint32_t time, size_t height,
        uint8_t outcome)
    {
        database::table::share::record row{};
        row.target = difficulty_one;
        row.time = time;
        row.outcome_ = outcome;
        row.header_fk = query_.to_confirmed(height).value;
        return row;
    }

    database::table::worker::record to_worker(const std::string& name)
    {
        database::table::worker::record row{};
        std::copy_n(name.begin(), name.size(), row.name.begin());
        return row;
    }

    // An active stratum v2 rig over noise, connected at the start, with its
    // worker and their first share.
    database::rig_link add_rig(const std::string& client="client",
        const std::string& name="worker", uint32_t time=start,
        size_t height=9, uint8_t outcome=0)
    {
        const network::config::address address{ "1.2.3.4:5" };
        database::table::rig::record row{};
        row.connected = start;
        row.service_ = database::table::rig::service::stratum_v2;
        row.transport_ = database::table::rig::transport::noise;
        row.address = address.ip();
        row.port = address.port();
        std::copy_n(client.begin(), client.size(), row.client.begin());

        database::worker_link worker{};
        database::share_link share{};
        database::rig_link link{};
        query_.rig.set_rig(link, worker, share, row, to_worker(name),
            to_share(time, height, outcome));
        return link;
    }

    // A worker of the rig with its first share.
    database::worker_link add_worker(const database::rig_link& rig,
        const std::string& name, uint32_t time=start, size_t height=9,
        uint8_t outcome=0)
    {
        database::worker_link worker{};
        database::share_link share{};
        query_.rig.set_worker(worker, share, rig, to_worker(name),
            to_share(time, height, outcome));
        return worker;
    }

    database::share_link add_share(const database::worker_link& worker,
        uint32_t time, size_t height=9, uint8_t outcome=0)
    {
        return query_.rig.set_share(worker, to_share(time, height, outcome));
    }

    // The newest worker of the rig.
    database::worker_link worker_of(const database::rig_link& rig)
    {
        return query_.rig.to_worker(rig);
    }

    // Shares of the worker, one each second from the time.
    void add_shares(const database::worker_link& worker, uint32_t time,
        uint32_t count)
    {
        for (uint32_t share{}; share < count; ++share)
            add_share(worker, time + share);
    }

    // The view of all rigs and shares, as of the seconds after the start.
    view read(uint32_t seconds=0, uint32_t since=0)
    {
        return view::read(query_, 0, since, (start + seconds) * second);
    }

    server::configuration config_;
    test::store_t store_;
    test::query_t query_;
};

BC_FIXTURE_TEST_SUITE(mining_view_tests, mining_view_setup_fixture)

BC_AUTO_TEST_CASE(mining_view__read__no_rigs__empty)
{
    const auto out = read();
    BC_REQUIRE(out.rigs.empty());
    BC_REQUIRE(out.blocks.empty());
}

BC_AUTO_TEST_CASE(mining_view__read__active_rig__row_fields)
{
    const auto link = add_rig("client", "first");
    add_worker(link, "second");
    query_.rig.set_rejected(link);
    query_.rig.set_rejected(link);
    const auto out = read();
    BC_REQUIRE_EQUAL(out.rigs.size(), 1u);
    BC_REQUIRE_EQUAL(out.rigs.front().link, link.value);
    BC_REQUIRE_EQUAL(out.rigs.front().service, "stratum_v2");
    BC_REQUIRE_EQUAL(out.rigs.front().transport, "noise");
    BC_REQUIRE_EQUAL(out.rigs.front().address, "1.2.3.4:5");
    BC_REQUIRE_EQUAL(out.rigs.front().client, "client");
    BC_REQUIRE_EQUAL(out.rigs.front().workers, string_list({ "second", "first" }));
    BC_REQUIRE_EQUAL(out.rigs.front().connected, start * second);
    BC_REQUIRE_EQUAL(out.rigs.front().rejected, 2u);
}

BC_AUTO_TEST_CASE(mining_view__read__invalid_utf8_client__replaced)
{
    add_rig("a\xff" "b");
    BC_REQUIRE_EQUAL(read().rigs.front().client, "a\xef\xbf\xbd" "b");
}

BC_AUTO_TEST_CASE(mining_view__read__inactive_rig__excluded)
{
    const auto first = add_rig();
    const auto second = add_rig();
    query_.rig.set_inactive(first);
    const auto out = read();
    BC_REQUIRE_EQUAL(out.rigs.size(), 1u);
    BC_REQUIRE_EQUAL(out.rigs.front().link, second.value);
}

BC_AUTO_TEST_CASE(mining_view__read__below_frontier__excluded)
{
    add_rig();
    const auto second = add_rig();
    const auto out = view::read(query_, second, 0, start * second);
    BC_REQUIRE_EQUAL(out.rigs.size(), 1u);
    BC_REQUIRE_EQUAL(out.rigs.front().link, second.value);
}

BC_AUTO_TEST_CASE(mining_view__read__shares__accepted_listed_newest_first)
{
    const auto link = add_rig("client", "worker", start + 1u, 8);
    add_share(worker_of(link), start + 2u, 9);
    const auto out = read(3);
    BC_REQUIRE_EQUAL(out.rigs.front().accepted, 2u);
    BC_REQUIRE_EQUAL(out.rigs.front().blocks, 0u);
    BC_REQUIRE_EQUAL(out.rigs.front().difficulty, 1.0);
    BC_REQUIRE_EQUAL(out.rigs.front().last_share.value(), (start + 2u) * second);
    BC_REQUIRE_EQUAL(out.rigs.front().shares.size(), 2u);
    BC_REQUIRE_EQUAL(out.rigs.front().shares.front().time, (start + 2u) * second);
    BC_REQUIRE_EQUAL(out.rigs.front().shares.front().height, 10u);
    BC_REQUIRE_EQUAL(out.rigs.front().shares.front().difficulty, 1.0);
    BC_REQUIRE(!out.rigs.front().shares.front().block);
    BC_REQUIRE_EQUAL(out.rigs.front().shares.back().height, 9u);
    BC_REQUIRE(out.blocks.empty());
}

BC_AUTO_TEST_CASE(mining_view__read__two_workers__shares_of_both)
{
    const auto link = add_rig("client", "first", start + 1u);
    add_worker(link, "second", start + 2u);
    BC_REQUIRE_EQUAL(read(3).rigs.front().accepted, 2u);
}

BC_AUTO_TEST_CASE(mining_view__read__over_maximum_shares__newest_listed_all_counted)
{
    const auto link = add_rig("client", "worker", start);
    add_shares(worker_of(link), start + 1u, 24);
    const auto out = read(30);
    BC_REQUIRE_EQUAL(out.rigs.front().accepted, 25u);
    BC_REQUIRE_EQUAL(out.rigs.front().shares.size(), view::maximum_shares);
    BC_REQUIRE_EQUAL(out.rigs.front().shares.front().time, (start + 24u) * second);
}

BC_AUTO_TEST_CASE(mining_view__read__before_since__excluded)
{
    const auto link = add_rig("client", "worker", start + 1u);
    add_share(worker_of(link), start + 5u);
    BC_REQUIRE_EQUAL(read(10, start + 5u).rigs.front().accepted, 1u);
}

BC_AUTO_TEST_CASE(mining_view__read__block_row__block_of_rig_and_accepted)
{
    const auto link = add_rig("client", "worker", start + 1u, 8);
    add_share(worker_of(link), start + 2u, 9, database::table::share::block);
    const auto out = read(3);
    BC_REQUIRE_EQUAL(out.rigs.front().accepted, 2u);
    BC_REQUIRE_EQUAL(out.rigs.front().blocks, 1u);
    BC_REQUIRE_EQUAL(out.rigs.front().shares.size(), 2u);
    BC_REQUIRE(out.rigs.front().shares.front().block);
    BC_REQUIRE_EQUAL(out.rigs.front().shares.front().height, 9u);
    BC_REQUIRE_EQUAL(out.blocks.size(), 1u);
    BC_REQUIRE_EQUAL(out.blocks.front().hash, test::block9_hash);
    BC_REQUIRE_EQUAL(out.blocks.front().height, 9u);
    BC_REQUIRE_EQUAL(out.blocks.front().time, (start + 2u) * second);
    BC_REQUIRE_EQUAL(out.blocks.front().rig, link.value);
}

BC_AUTO_TEST_CASE(mining_view__read__block_of_inactive_rig__listed)
{
    const auto link = add_rig("client", "worker", start + 1u, 9, database::table::share::block);
    query_.rig.set_inactive(link);
    const auto out = read(3);
    BC_REQUIRE(out.rigs.empty());
    BC_REQUIRE_EQUAL(out.blocks.size(), 1u);
    BC_REQUIRE_EQUAL(out.blocks.front().rig, link.value);
}

BC_AUTO_TEST_CASE(mining_view__read__shares__next_is_share_count)
{
    const auto link = add_rig("client", "worker", start);
    add_shares(worker_of(link), start + 1u, 2);
    BC_REQUIRE_EQUAL(read(5).next, 3u);
}

BC_AUTO_TEST_CASE(mining_view__read_rig__row__fields_workers_and_rejected)
{
    const auto link = add_rig("client", "first");
    add_worker(link, "second");
    query_.rig.set_rejected(link);
    const auto out = view::read_rig(query_, link);
    BC_REQUIRE_EQUAL(out.link, link.value);
    BC_REQUIRE_EQUAL(out.service, "stratum_v2");
    BC_REQUIRE_EQUAL(out.transport, "noise");
    BC_REQUIRE_EQUAL(out.address, "1.2.3.4:5");
    BC_REQUIRE_EQUAL(out.client, "client");
    BC_REQUIRE_EQUAL(out.workers, string_list({ "second", "first" }));
    BC_REQUIRE_EQUAL(out.connected, start * second);
    BC_REQUIRE_EQUAL(out.rejected, 1u);
}

BC_AUTO_TEST_CASE(mining_view__read_share__share__rig_worker_and_next_height)
{
    const auto link = add_rig();
    add_rig();
    const auto share = query_.rig.to_share(add_worker(link, "name", start + 1u, 8));
    const auto out = view::read_share(query_, share);
    BC_REQUIRE_EQUAL(out.rig, link.value);
    BC_REQUIRE_EQUAL(out.worker, "name");
    BC_REQUIRE_EQUAL(out.hash, null_hash);
    BC_REQUIRE_EQUAL(out.share.time, (start + 1u) * second);
    BC_REQUIRE_EQUAL(out.share.height, 9u);
    BC_REQUIRE_EQUAL(out.share.difficulty, 1.0);
    BC_REQUIRE(!out.share.block);
}

BC_AUTO_TEST_CASE(mining_view__read_share__block_row__hash_and_own_height)
{
    const auto share = query_.rig.to_share(worker_of(add_rig("client", "worker", start + 2u, 9, database::table::share::block)));
    const auto out = view::read_share(query_, share);
    BC_REQUIRE_EQUAL(out.hash, test::block9_hash);
    BC_REQUIRE_EQUAL(out.share.height, 9u);
    BC_REQUIRE(out.share.block);
}

BC_AUTO_TEST_CASE(mining_view__read__minute_open__no_history)
{
    add_rig("client", "worker", start + 1u);
    const auto out = read(59);
    BC_REQUIRE(out.rigs.front().history.empty());
    BC_REQUIRE_EQUAL(out.rigs.front().hashrate, 0.0);
}

BC_AUTO_TEST_CASE(mining_view__read__minute_closed__rate_of_work)
{
    add_rig("client", "worker", start + 1u);
    const auto out = read(60);
    BC_REQUIRE_EQUAL(out.rigs.front().history.size(), 1u);
    BC_REQUIRE_EQUAL(out.rigs.front().history.front().time, start * second);
    BC_REQUIRE_CLOSE(out.rigs.front().history.front().rate, one_share_rate, 0.001);
    BC_REQUIRE_CLOSE(out.rigs.front().hashrate, one_share_rate, 0.001);
}

BC_AUTO_TEST_CASE(mining_view__read__idle_minutes__mean_rate)
{
    add_rig("client", "worker", start + 1u);
    const auto out = read(240);
    BC_REQUIRE_EQUAL(out.rigs.front().history.size(), 4u);
    BC_REQUIRE_EQUAL(out.rigs.front().history.back().rate, 0.0);
    BC_REQUIRE_CLOSE(out.rigs.front().hashrate, one_share_rate / 4.0, 0.001);
}

BC_AUTO_TEST_CASE(mining_view__read__beyond_history__oldest_dropped)
{
    add_rig("client", "worker", start + 1u);
    const auto out = read(31 * 60);
    BC_REQUIRE_EQUAL(out.rigs.front().history.size(), view::history_minutes);
    BC_REQUIRE_EQUAL(out.rigs.front().history.front().time, start * second + minute);
    BC_REQUIRE_EQUAL(out.rigs.front().hashrate, 0.0);
}

BC_AUTO_TEST_SUITE_END()
