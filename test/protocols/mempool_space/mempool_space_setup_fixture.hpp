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
#ifndef LIBBITCOIN_SERVER_TEST_PROTOCOLS_MEMPOOL_SPACE_MEMPOOL_SPACE_SETUP_FIXTURE
#define LIBBITCOIN_SERVER_TEST_PROTOCOLS_MEMPOOL_SPACE_MEMPOOL_SPACE_SETUP_FIXTURE

#include "../../test.hpp"
#include "../esplora/esplora_setup_fixture.hpp"

// The esplora fixture, with its endpoint bound by the mempool.space service.
inline void bind_mempool_space(server::configuration& config) NOEXCEPT
{
    auto& esplora = config.server.esplora;
    auto& mempool_space = config.server.mempool_space;
    mempool_space.binds = esplora.binds;
    mempool_space.connections = esplora.connections;
    mempool_space.inactivity_minutes = esplora.inactivity_minutes;
    esplora.binds.clear();
}

struct mempool_space_ten_block_setup_fixture
  : esplora_setup_fixture
{
    inline mempool_space_ten_block_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, bind_mempool_space)
    {
    }
};

// Configured with relay disabled, so the pool is not maintained.
struct mempool_space_relay_disabled_setup_fixture
  : esplora_setup_fixture
{
    inline mempool_space_relay_disabled_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](server::configuration& config)
        {
            config.network.enable_relay = false;
            bind_mempool_space(config);
        })
    {
    }
};

// Configured with chasers started and no currency window, so the pool opens.
struct mempool_space_started_setup_fixture
  : esplora_setup_fixture
{
    inline mempool_space_started_setup_fixture()
      : esplora_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](server::configuration& config)
        {
            config.node.currency_window_minutes = 0;
            bind_mempool_space(config);
        }, true)
    {
    }
};

#endif
