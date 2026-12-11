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
#include <bitcoin/server/utilities/mining_view.hpp>

#include <chrono>
#include <unordered_map>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/utilities/stratum_v1.hpp>

namespace libbitcoin {
namespace server {

using namespace system;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
BC_PUSH_WARNING(NO_ARRAY_INDEXING)

constexpr uint64_t second = 1'000;
constexpr uint64_t minute = 60'000;

// The hashes expected of a share of difficulty one.
constexpr double hashes_per_difficulty = 4'294'967'296.0;

// Closed minutes of work of a rig, the last ending at the current minute.
using works = std::array<double, mining_view::history_minutes>;

// The index of the rig of a worker.
using owners_t = std::unordered_map<database::worker_id, size_t>;

static uint64_t to_minute(uint64_t time) NOEXCEPT
{
    return time - (time % minute);
}

// The rig of the row, without its workers.
static mining_view::rig to_rig(const node::query& query,
    const database::rig_link& link) NOEXCEPT
{
    using namespace database;
    table::rig::record row{};
    query.rig.get_rig(row, link);

    mining_view::rig out{};
    out.id = query.rig.get_rig_id(link);
    out.service = node::mining_event::to_service(row.service_);
    out.transport = node::mining_event::to_transport(row.transport_);
    out.address = network::config::authority{ network::config::from_address(
        row.address), row.port }.to_string();
    out.client = node::mining_event::to_text(row.client);
    out.connected = row.connected * second;
    out.rejected = query.rig.get_rejected(link);
    return out;
}

// The index of the rig of each worker of the rigs, whose names are set.
static owners_t to_owners(const node::query& query,
    std::vector<mining_view::rig>& rigs) NOEXCEPT
{
    using namespace database;
    std::unordered_map<rig_id, size_t> indexes{};
    for (size_t index{}; index < rigs.size(); ++index)
        indexes.emplace(rigs[index].id, index);

    owners_t out{};
    auto link = possible_narrow_cast<worker_link::integer>(
        query.worker_records());

    while (!is_zero(link--))
    {
        table::worker::record row{};
        query.rig.get_worker(row, worker_link{ link });
        const auto rig = indexes.find(row.rid);
        if (rig == indexes.end())
            continue;

        out.emplace(query.rig.get_worker_id(worker_link{ link }),
            rig->second);

        auto name = node::mining_event::to_text(row.name);
        if (!name.empty())
            rigs[rig->second].workers.push_back(std::move(name));
    }

    return out;
}

// A share is of the block after that its job builds on, a block of its own.
static mining_view::share to_share(const node::query& query,
    const database::table::share::record& row) NOEXCEPT
{
    using namespace database;
    size_t height{};
    const auto found = to_bool(bit_and<uint8_t>(row.outcome_,
        table::share::outcome::block));
    query.get_height(height, header_link{ row.header_fk });

    return
    {
        row.time * second,
        found ? height : add1(height),
        to_share_difficulty(chain::compact::expand(row.target)),
        found
    };
}

// Each closed minute since the rig connected, as the rate (hashes per second)
// of its work, and the rig rate as their mean.
static void set_history(mining_view::rig& rig, const works& work,
    uint64_t current) NOEXCEPT
{
    const auto first = std::max(to_minute(rig.connected),
        floored_subtract(current, mining_view::history_minutes * minute));

    double total{};
    for (auto time = first; time < current; time += minute)
    {
        const auto index = mining_view::history_minutes -
            possible_narrow_cast<size_t>((current - time) / minute);
        const auto rate = work[index] * 1'000.0 / to_floating(minute);
        rig.history.push_back({ time, rate });
        total += rate;
    }

    rig.hashrate = rig.history.empty() ? 0.0 :
        total / to_floating(rig.history.size());
}

uint64_t mining_view::now() NOEXCEPT
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(
        system_clock::now().time_since_epoch()).count();
}

// Shares are read newest first, down to the first received before the time.
// The read is not atomic with the events of the pool, so a consumer of both
// may count a share twice or not at all. This is accepted of a display.
mining_view mining_view::read(const node::query& query, uint64_t since,
    uint64_t time) NOEXCEPT
{
    using namespace database;

    mining_view out{};
    const auto held = query.rig.hold();
    for (const auto rig: query.rig.to_active_rigs())
        out.rigs.push_back(to_rig(query, rig_link{ rig }));

    const auto owners = to_owners(query, out.rigs);
    std::vector<works> work(out.rigs.size());

    auto link = possible_narrow_cast<share_link::integer>(
        query.share_records());
    const auto current = to_minute(time);
    const auto oldest = floored_subtract(current, history_minutes * minute);

    while (!is_zero(link--))
    {
        table::share::record row{};
        query.rig.get_share(row, share_link{ link });
        if (row.time < since)
            break;

        const auto share = to_share(query, row);
        const auto found = share.block;
        const auto received = share.time;
        const auto difficulty = share.difficulty;
        const auto owner = owners.find(row.wid);

        if (found && out.blocks.size() < maximum_blocks)
        {
            table::worker::record worker{};
            query.rig.get_worker(worker, query.rig.to_worker(row.wid));
            out.blocks.push_back({ query.get_header_key(
                header_link{ row.header_fk }), share.height, received,
                worker.rid });
        }

        if (owner == owners.end())
            continue;

        auto& rig = out.rigs[owner->second];
        if (!rig.last_share.has_value())
            rig.last_share = received;

        if (rig.shares.size() < maximum_shares)
            rig.shares.push_back(share);

        if (found)
            ++rig.blocks;

        if (is_zero(rig.accepted++))
            rig.difficulty = difficulty;

        const auto closed = to_minute(received);
        if (closed >= oldest && closed < current)
            work[owner->second][history_minutes - possible_narrow_cast<size_t>(
                (current - closed) / minute)] += difficulty *
                    hashes_per_difficulty;
    }

    for (size_t index{}; index < out.rigs.size(); ++index)
        set_history(out.rigs[index], work[index], current);

    return out;
}

BC_POP_WARNING()
BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
