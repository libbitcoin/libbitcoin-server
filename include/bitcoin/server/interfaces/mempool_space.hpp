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
#ifndef LIBBITCOIN_SERVER_INTERFACES_MEMPOOL_SPACE_HPP
#define LIBBITCOIN_SERVER_INTERFACES_MEMPOOL_SPACE_HPP

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/types.hpp>

namespace libbitcoin {
namespace server {
namespace interface {

/// Methods served in addition to esplora, as defined by the mempool.space
/// api (mempool.space/docs/api/rest), under its /v1 path.
struct mempool_space_methods
{
    static constexpr std::tuple methods
    {
        method<"fees_recommended", uint8_t>{ "media" },
        method<"difficulty_adjustment", uint8_t>{ "media" }
    };

    template <typename... Args>
    using subscriber = network::subscriber<Args...>;

    template <size_t Index>
    using at = method_at<methods, Index>;

    using fees_recommended = at<0>;
    using difficulty_adjustment = at<1>;
};

/// Each target may be prefixed with /api, as mempool.space serves them.
/// Targets other than these are esplora targets.
/// ---------------------------------------------------------------------------

/// /v1/fees/recommended {1}
/// /v1/difficulty-adjustment {1}

} // namespace interface
} // namespace server
} // namespace libbitcoin

#endif
