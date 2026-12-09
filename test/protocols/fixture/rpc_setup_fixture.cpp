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
#include "rpc_setup_fixture.hpp"

#include <future>

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

rpc_setup_fixture::rpc_setup_fixture(const initializer& setup,
    const configurator& configure, bool address_index, bool start)
  : config_
    {
        system::chain::selection::mainnet,
        test::web_pages,
        test::web_pages
    },
    store_
    {
        [&]() NOEXCEPT -> const database::settings&
        {
            test::configure(config_);
            config_.database.path = TEST_DIRECTORY;
            config_.database.interval_depth = 2;
            if (!address_index)
                config_.database.outs.buckets = 0;

            config_.node.delay_inbound = false;
            config_.node.pool.minimum_fee_rate = 0.0;
            config_.network.enable_relay = true;

            // The pool opens only under bip113.
            using deployment = system::chain::chain_state::deployment;
            config_.bitcoin.bip9_bit0_deployment.start =
                deployment::always_active;

            config_.network.inbound.connections = 0;
            config_.network.outbound.connections = 0;

            // Last, so service settings and any test override win, and before
            // construction, as store snapshots these settings.
            if (configure)
                configure(config_);

            return config_.database;
        }()
    },
    query_{ store_ }, log_{},
    server_{ query_, config_, log_ }
{
    try
    {
        test::clear(test::directory);
        auto ec = store_.create([](auto, auto) {});
        BC_REQUIRE_MESSAGE(!ec, ec.message());

        // Settings files are read and derived values packed, as by the executor.
        ec = config_.initialize();
        BC_REQUIRE_MESSAGE(!ec, ec.message());
        test::ephemeral(config_);

        BC_REQUIRE(setup(query_));

        // The node (chasers and address pool), bypassed by default.
        if (start)
        {
            std::promise<code> started{};
            server_.start([&](const code& ec) NOEXCEPT
            {
                started.set_value(ec);
            });

            ec = started.get_future().get();
            BC_REQUIRE_MESSAGE(!ec, ec.message());

            // The transaction chaser's posted startup pass precedes this
            // request on its strand, so the store is quiet once it completes.
            std::promise<void> settled{};
            server_.get_confirmable_txs(true, [&](const code&,
                const node::tx_links_cptr&) NOEXCEPT
            {
                settled.set_value();
            });

            settled.get_future().get();
        }

        std::promise<code> running{};
        server_.run([&](const code& ec) NOEXCEPT
        {
            running.set_value(ec);
        });

        ec = running.get_future().get();
        BC_REQUIRE_MESSAGE(!ec, ec.message());
    }
    catch (...)
    {
        teardown();
        throw;
    }
}

rpc_setup_fixture::~rpc_setup_fixture()
{
    teardown();
}

void rpc_setup_fixture::teardown()
{
    server_.close();
    const auto ec = store_.close([](auto, auto){});
    BC_WARN_MESSAGE(!ec, ec.message());
    test::clear(test::directory);
}

network::io::endpoint rpc_setup_fixture::binding()
{
    return server_.binding();
}

void rpc_setup_fixture::notify(node::event_value value)
{
    server_.notify(system::error::success, value);
}

// The shares of the rigs, accepted, rejected and blocks.
static size_t shares_of(
    const std::vector<server::mining_view::rig>& rigs) NOEXCEPT
{
    uint64_t out{};
    for (const auto& rig: rigs)
        out += rig.accepted + rig.rejected + rig.blocks;

    return system::possible_narrow_cast<size_t>(out);
}

// A share credited from a channel after its response is awaited briefly.
std::vector<server::mining_view::rig> rpc_setup_fixture::mining_rigs(
    size_t shares)
{
    using namespace std::chrono;
    using view = server::mining_view;
    const auto expires = steady_clock::now() + seconds(5);

    pool_tally();
    auto rigs = view::read(query_, server_.rig_frontier(), {}, view::now()).rigs;
    while (shares_of(rigs) < shares && steady_clock::now() < expires)
    {
        std::this_thread::sleep_for(milliseconds(10));
        rigs = view::read(query_, server_.rig_frontier(), {}, view::now()).rigs;
    }

    return rigs;
}

// The pool answers in turn, so its totals follow the calls made before.
node::mining_pool::tally rpc_setup_fixture::pool_tally()
{
    using tally = node::mining_pool::tally;
    std::promise<tally> settled{};
    server_.get_tally([&](const code&, const tally& value) NOEXCEPT
    {
        settled.set_value(value);
    });

    return settled.get_future().get();
}

code rpc_setup_fixture::submit(const system::chain::transaction& tx)
{
    using namespace system;
    std::promise<code> submitted{};
    const auto txs = to_shared(chain::transaction_cptrs{ to_shared(tx) });
    server_.submit(txs, false, [&](const code& ec, size_t) NOEXCEPT
    {
        submitted.set_value(ec);
    });

    return submitted.get_future().get();
}

BC_POP_WARNING()
