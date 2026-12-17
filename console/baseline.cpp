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
#include <bitcoin/system/define.hpp>

// msc does not support per function instruction set selection, so this file is
// compiled without /arch. Internal linkage precludes the linker from replacing
// detection with that of an object compiled with it.
#if defined(HAVE_MSC)
    #undef BASELINE
    #define BASELINE static
#endif

#include <bitcoin/system/intrinsics/tags.hpp>
#include "localize.hpp"

#if defined(HAVE_MSC)
    #undef BASELINE
    #define BASELINE
#endif

// This must be the first console source linked (see BC_USE_HARDWARE_CHECK).
// Other includes may emit code that is not limited to the base instruction set.
BC_USE_HARDWARE_CHECK(BS_HARDWARE_REQUIRED, "bs")
