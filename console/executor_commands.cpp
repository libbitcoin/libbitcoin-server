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
#include "localize.hpp"

namespace libbitcoin {
namespace server {

using system::options::printer;

const std::string executor::name_{ "bs" };

// Command line options.
// ----------------------------------------------------------------------------

// --[h]elp
bool executor::do_help()
{
    log_.stop();
    printer help(metadata_.load_options(), name_, BS_DETAIL_MESSAGE);
    help.initialize();
    help.commandline(output_);
    return true;
}

// --hard[w]are
bool executor::do_hardware()
{
    log_.stop();
    dump_hardware(false);

    system::string_list warnings{};
    warn_hardware(warnings, false);
    for (const auto& warning: warnings)
        logger(warning);

    return true;
}

// --[s]ettings
bool executor::do_settings()
{
    log_.stop();
    const auto& configured = metadata_.configured;
    const auto& server = configured.server;
    parser defaults
    {
        configured.node.network,
        server.native.pages,
        server.admin.pages
    };
    const char* arguments[]{ name_.c_str() };
    if (!defaults.parse(1, arguments, output_) ||
        defaults.configured.initialize())
        return false;

    printer print
    (
        metadata_.settings(),
        defaults.load_settings(),
        metadata_.variables(),
        name_,
        BS_SETTINGS_MESSAGE
    );
    print.initialize();
    print.settings(output_);
    return true;
}

// --[v]ersion
bool executor::do_version()
{
    log_.stop();
    dump_version(false);
    dump_schema();
    return true;
}

// --[m]ake
bool executor::do_make()
{
    log_.stop();
    if (!check_store_path(true) ||
        !create_store(true))
        return false;

    // Records and sizes reflect genesis block only.
    dump_body_sizes();
    dump_records();
    dump_buckets();

    if (!close_store(true))
        return false;

    logger(BS_INITCHAIN_COMPLETE);
    return true;
}

// --[b]ackup
bool executor::do_backup()
{
    log_.stop();
    return check_store_path()
        && open_store()
        && cold_backup_store(true)
        && close_store();
}

// --[r]estore
bool executor::do_restore()
{
    log_.stop();
    return check_store_path()
        && restore_store(true)
        && close_store();
}

// --[t]ransform
bool executor::do_transform()
{
    log_.stop();
    auto migrated = false;
    if (!check_store_path() ||
        migrate_store(migrated, true))
        return false;

    // A store with soft forks changed is backed up as it is opened.
    const auto reconfigurable = is_reconfigurable();
    if (!migrated && !reconfigurable)
        return true;

    return open_store(true)
        && (reconfigurable || cold_backup_store(true))
        && close_store();
}

// --[f]lags
bool executor::do_flags()
{
    log_.stop();
    if (!check_store_path() ||
        !open_store())
        return false;

    scan_flags();
    return close_store();
}

// --[i]nformation
bool executor::do_information()
{
    log_.stop();
    if (!check_store_path() ||
        !open_store())
        return false;

    dump_body_sizes();
    dump_records();
    dump_buckets();
    dump_load_factors();

    // This one can take a few seconds on cold iron.
    logger(BS_INFORMATION_PROGRESS_START);
    dump_progress();
    return close_store();
}

// --buc[k]ets
bool executor::do_buckets()
{
    log_.stop();
    if (!check_store_path() ||
        !open_store())
        return false;

    scan_buckets();
    return close_store();
}

// --co[l]lisions
bool executor::do_collisions()
{
    log_.stop();
    if (!check_store_path() ||
        !open_store())
        return false;

    scan_collisions();
    return close_store();
}

#if defined(HAVE_SELF_TESTS)
// --[g]et
bool executor::do_get(const system::hash_digest& hash)
{
    log_.stop();
    if (!check_store_path() ||
        !open_store())
        return false;

    read_test(hash);
    return close_store();
}

// --[p]ut
bool executor::do_put(const system::hash_digest& hash)
{
    log_.stop();
    if (!check_store_path() ||
        !open_store())
        return false;

    write_test(hash);
    return close_store();
}
#endif

// Command line dispatch.
// ----------------------------------------------------------------------------

bool executor::dispatch()
{
    const auto& config = metadata_.configured;

    if (config.help)
        return do_help();

    // Order below matches help output (alphabetical), so first option is
    // executed where multiple options are parsed.

    if (config.backup)
        return do_backup();

    if (config.restore)
        return do_restore();

    // Set implies install, unset implies uninstall (absent implies neither).
    if (config.daemon.has_value())
        return do_daemon();

    if (config.hardware)
        return do_hardware();

    if (config.flags)
        return do_flags();

    if (config.make)
        return do_make();

    if (config.buckets)
        return do_buckets();

    if (config.collisions)
        return do_collisions();

    if (config.information)
        return do_information();

    if (config.settings)
        return do_settings();

    if (config.transform)
        return do_transform();

    if (config.version)
        return do_version();

#if defined(HAVE_SELF_TESTS)
    if (config.get != system::null_hash)
        return do_get(config.get);

    if (config.put != system::null_hash)
        return do_put(config.put);
#endif

    return do_run();
}

} // namespace server
} // namespace libbitcoin
