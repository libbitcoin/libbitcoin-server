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
#include "executor.hpp"

#include <unordered_map>
#include <bitcoin/server.hpp>

namespace libbitcoin {
namespace server {

using namespace node;

// Names are dot-padded to a common width, for column alignment.
const std::unordered_map<uint8_t, std::string> executor::fired_ = []() NOEXCEPT
{
    constexpr size_t width = 20;
    std::unordered_map<uint8_t, std::string> out{};
    for (uint8_t event{}; event <= events::unknown; ++event)
    {
        std::string name{ node::to_string(static_cast<events>(event)) };
        if (name.size() < width)
            name.append(width - name.size(), '.');

        out.emplace(event, std::move(name));
    }

    return out;
}();

// Events.
// ----------------------------------------------------------------------------
// Eventing uses underlying std::ostream, which may throw upon unexpected
// failures, such as a disconnected device. Writes are not wrapped in a try
// block (performance), but this can be applied centrally below if desired.

executor::event_sink executor::create_event_sink() const
{
    const auto& config = metadata_.configured.log;
    if (!config.events)
        return {};

    // Standard file name, within the [node].path directory.
    return event_sink{ std::in_place, config.events_file() };
}

void executor::subscribe_events(std::ostream& sink)
{
    using namespace network;
    using namespace std::chrono;

    event_interest_ = system::emplace_shared<logger::interest>(log_,
        max_uint64, logger::topic::events);

    log_.subscribe_events
    (
        event_interest_,
        [&sink, start = logger::now()](const code& ec, uint8_t event_,
            const logger::event_value& value, const logger::time& point)
        {
            if (ec)
                return false;

            const auto time = duration_cast<seconds>(point - start).count();
            sink << fired_.at(event_) << " " << logger::to_integer(value)
                << " " << time << std::endl;
            return true;
        }
    );
}

} // namespace server
} // namespace libbitcoin
