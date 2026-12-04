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

static uint64_t to_minute(uint64_t time) NOEXCEPT
{
    return time - (time % minute);
}

// Each maximal invalid subpart (rfc3629) is replaced by U+FFFD.
static std::string to_valid_utf8(const std::string& text) NOEXCEPT
{
    constexpr std::string_view replacement{ "\xef\xbf\xbd" };
    std::string out{};
    out.reserve(text.size());
    size_t index{};
    while (index < text.size())
    {
        const auto lead = to_unsigned(text[index]);
        size_t needed{};
        uint8_t lower{ 0x80 };
        uint8_t upper{ 0xbf };
        if (lead <= 0x7f)
        {
            out.push_back(text[index++]);
            continue;
        }

        if (lead >= 0xc2 && lead <= 0xdf)
        {
            needed = 1;
        }
        else if (lead >= 0xe0 && lead <= 0xef)
        {
            needed = 2;
            if (lead == 0xe0) lower = 0xa0;
            if (lead == 0xed) upper = 0x9f;
        }
        else if (lead >= 0xf0 && lead <= 0xf4)
        {
            needed = 3;
            if (lead == 0xf0) lower = 0x90;
            if (lead == 0xf4) upper = 0x8f;
        }
        else
        {
            out.append(replacement);
            ++index;
            continue;
        }

        auto end = add1(index);
        for (; !is_zero(needed) && end < text.size(); ++end, --needed)
        {
            const auto byte = to_unsigned(text[end]);
            if (byte < lower || byte > upper)
                break;

            lower = 0x80;
            upper = 0xbf;
        }

        if (is_zero(needed))
            out.append(text, index, end - index);
        else
            out.append(replacement);

        index = end;
    }

    return out;
}

// The text of a zero padded field of a row.
template <size_t Size>
static std::string to_text(const data_array<Size>& field) NOEXCEPT
{
    const auto end = std::find(field.begin(), field.end(), uint8_t{});
    return to_valid_utf8(std::string{ field.begin(), end });
}

static std::string to_service(database::table::rig::service value) NOEXCEPT
{
    using service = database::table::rig::service;
    switch (value)
    {
        case service::stratum_v1: return "stratum_v1";
        case service::stratum_v2: return "stratum_v2";
        case service::stratum_sl: return "stratum_sl";
        case service::bitcoind: return "bitcoind";
    }

    return {};
}

static std::string to_transport(
    database::table::rig::transport value) NOEXCEPT
{
    using transport = database::table::rig::transport;
    switch (value)
    {
        case transport::tcp: return "tcp";
        case transport::tls: return "tls";
        case transport::ws: return "ws";
        case transport::wss: return "wss";
        case transport::noise: return "noise";
        case transport::http: return "http";
        case transport::https: return "https";
    }

    return {};
}

static mining_view::rig to_rig(const node::query& query,
    const database::rig_link& link) NOEXCEPT
{
    database::table::rig::record row{};
    query.rig.get_rig(row, link);

    mining_view::rig out{};
    out.link = link.value;
    out.service = to_service(row.service_);
    out.transport = to_transport(row.transport_);
    out.address = network::config::authority{ network::config::from_address(
        row.address), row.port }.to_string();
    out.client = to_text(row.client);
    out.connected = row.connected * second;
    out.rejected = query.rig.get_rejected(link);
    return out;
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
mining_view mining_view::read(const node::query& query,
    const database::rig_link& frontier, uint64_t since,
    uint64_t time) NOEXCEPT
{
    using namespace database;
    using outcome = table::share::outcome;

    mining_view out{};
    std::vector<works> work{};
    std::unordered_map<worker_link::integer, size_t> owners{};
    for (const auto rig: query.rig.to_active_rigs(frontier))
    {
        auto item = to_rig(query, rig_link{ rig });
        for (const auto worker: query.rig.to_workers(rig_link{ rig }))
        {
            table::worker::record row{};
            query.rig.get_worker(row, worker_link{ worker });
            owners.emplace(worker, out.rigs.size());
            if (auto name = to_text(row.name); !name.empty())
                item.workers.push_back(std::move(name));
        }

        out.rigs.push_back(std::move(item));
        work.emplace_back();
    }

    const auto current = to_minute(time);
    const auto oldest = floored_subtract(current, history_minutes * minute);
    auto link = possible_narrow_cast<share_link::integer>(
        query.share_records());

    while (!is_zero(link--))
    {
        table::share::record row{};
        query.rig.get_share(row, share_link{ link });
        if (row.time < since)
            break;

        size_t height{};
        const auto found = to_bool(bit_and<uint8_t>(row.outcome_,
            outcome::block));
        const auto received = row.time * second;
        const auto owner = owners.find(row.worker_fk);
        query.get_height(height, header_link{ row.header_fk });

        if (found && out.blocks.size() < maximum_blocks)
        {
            table::worker::record worker{};
            query.rig.get_worker(worker, worker_link{ row.worker_fk });
            out.blocks.push_back({ query.get_header_key(
                header_link{ row.header_fk }), height, received,
                worker.rig_fk });
        }

        if (owner == owners.end())
            continue;

        // A share is of the block after that its job builds on.
        auto& rig = out.rigs[owner->second];
        const auto difficulty = to_share_difficulty(
            chain::compact::expand(row.target));

        if (!rig.last_share.has_value())
            rig.last_share = received;

        if (rig.shares.size() < maximum_shares)
            rig.shares.push_back({ received, found ? height : add1(height),
                difficulty, found });

        if (found)
        {
            ++rig.blocks;
            continue;
        }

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
