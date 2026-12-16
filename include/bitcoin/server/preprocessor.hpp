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
#ifndef LIBBITCOIN_SERVER_PREPROCESSOR_HPP
#define LIBBITCOIN_SERVER_PREPROCESSOR_HPP

#include <bitcoin/server/have.hpp>

#include <bitcoin/system.hpp>

/// Generic helper definitions above define BCS_API, BCS_EXTERN and
/// BCS_INTERNAL. BCS_API is for public API symbols, either DLL imports or DLL
/// exports (or nothing for static build). BCS_EXTERN is for public explicit
/// instantiation declarations. BCS_INTERNAL is for non-api symbols.
#if defined BCS_STATIC
    #define BCS_API
    #define BCS_EXTERN
    #define BCS_INTERNAL
#elif defined BCS_DLL
    #define BCS_API      BC_HELPER_DLL_EXPORT
    #define BCS_EXTERN   BC_HELPER_DLL_EXTERN
    #define BCS_INTERNAL BC_HELPER_DLL_LOCAL
#else
    #define BCS_API      BC_HELPER_DLL_IMPORT
    #define BCS_EXTERN   BC_HELPER_DLL_IMPORT
    #define BCS_INTERNAL BC_HELPER_DLL_LOCAL
#endif

#endif
