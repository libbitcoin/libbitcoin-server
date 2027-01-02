/**
 * Copyright (c) 2011-2027 libbitcoin developers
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
#ifndef LIBBITCOIN_BS_LOCALIZE_HPP
#define LIBBITCOIN_BS_LOCALIZE_HPP

/// Localizable messages.

// Windows
#define BS_WINDOW_TITLE  L"Libbitcoin Server"
#define BS_WINDOW_TEXT   L"Flushing tables..."
#define BS_SERVICE_TITLE L"Libbitcoin Server"
#define BS_SERVICE_TEXT  L"Full node bitcoin server."

// Posix
#define BS_SERVICE_LABEL "org.libbitcoin.bs"
#define BS_SERVICE_DESCRIPTION "Full node bitcoin server."

#define BS_OPERATION_INTERRUPT \
    "Press CTRL-C to cancel operation."
#define BS_OPERATION_CANCELED \
    "CTRL-C detected, canceling operation..."

#define BS_PROMPT_SETOFF \
    "--------------------------------------------------------------------------"

// bitcoin.milestone
#define BS_MILESTONE_PROMPT1 \
    "If you have previously validated you may want to utilize a milestone."
#define BS_MILESTONE_PROMPT2 \
    "A milestone bypasses full validation of all previous blocks and itself."
#define BS_MILESTONE_PROMPT3 \
    "The default milestone in this build is the following block hash:height"
#define BS_BITCOIN_MILESTONE \
    "bitcoin.milestone = {}"
#define BS_MILESTONE_CHOICE1 \
    "Press <enter> to continue with this default as a block you have validated."
#define BS_MILESTONE_CHOICE2 \
    "Enter 'c' to stop so you can set a different milestone in configuration."
#define BS_MILESTONE_HALTED1 \
    "Set a previously-validated milestone in your configuration file."
#define BS_MILESTONE_HALTED2 \
    "Set to genesis-hash:0 if you have not validated previously."

#define BS_MIGRATE_PROMPT1 \
    "Database schema {} must be migrated to compiled schema {}."
#define BS_MIGRATE_PROMPT2 \
    "Existing snapshots will be deleted and interruption is not recoverable."
#define BS_MIGRATE_CHOICE1 \
    "Press <enter> to migrate the store now."
#define BS_MIGRATE_CHOICE2 \
    "Enter 'c' to stop without changing the store."
#define BS_MIGRATE_HALTED \
    "Database requires migration, start with --accept or run --transform."

// soft fork changes
#define BS_REFORK_ADDED \
    "Soft fork [{}] is configured but not stored, its rule applies to the store."
#define BS_REFORK_REMOVED \
    "Soft fork [{}] is stored but not configured, its rule no longer applies."
#define BS_REFORK_CHOICE1 \
    "Press <enter> to change the soft forks of the store now."
#define BS_REFORK_HALTED \
    "Soft fork changes require a console, or a start with --accept."
#define BS_REFORK_CANCELED \
    "Store is unchanged, configure its soft forks to start without changes."

// startup warnings
#define BS_WARNINGS_CHOICE1 \
    "Press <enter> to continue despite the above warnings."
#define BS_WARNINGS_CHOICE2 \
    "Enter 'c' to stop so you can address them."
#define BS_WARNINGS_HALTED \
    "Address the warnings, or start with --accept to bypass this prompt."

// --settings
#define BS_SETTINGS_MESSAGE \
    "These are the configuration settings that can be set."
#define BS_DETAIL_MESSAGE \
    "Runs a full node bitcoin server."

// --initchain
#define BS_INITIALIZING_CHAIN \
    "Initializing {} directory..."
#define BS_INITCHAIN_DIRECTORY_ERROR \
    "Failed creating directory {} with error '{}'."
#define BS_INITCHAIN_CREATING \
    "Please wait while creating the database..."
#define BS_INITCHAIN_CREATED \
    "Created the database in {} secs."
#define BS_INITCHAIN_COMPLETE \
    "Created and initialized the database."
#define BS_INITCHAIN_DATABASE_CREATE_FAILURE \
    "Database creation failed with error '{}'."
#define BS_INITCHAIN_DATABASE_INITIALIZE \
    "Storing genesis block."
#define BS_INITCHAIN_DATABASE_INITIALIZE_FAILURE \
    "Failure storing genesis block."

// --restore
#define BS_SNAPSHOT_INVALID \
    "Database snapshot disallowed due to corruption '{}'."
#define BS_RESTORING_CHAIN \
    "Please wait while restoring from most recent snapshot..."
#define BS_RESTORE_SCHEMA \
    "Database requires recovery from snapshot using schema version {}."
#define BS_RESTORE_MISSING_FLUSH_LOCK \
    "Database is not corrupted, flush lock file is absent."
#define BS_RESTORE_INVALID \
    "Database restore disallowed when corrupt '{}'."
#define BS_RESTORE_FAILURE \
    "Database restore failed with error '{}'."
#define BS_RESTORE_COMPLETE \
    "Restored the database in {} secs."

// --daemon
#define BS_DAEMON_UNSUPPORTED \
    "Service installation is not supported on this platform."
#define BS_DAEMON_INVALID_USER \
    "Service logon credential must not specify methods."
#define BS_DAEMON_UNKNOWN_USER \
    "The service logon account does not exist."
#define BS_DAEMON_INSTALLED \
    "Installed the service."
#define BS_DAEMON_UNINSTALLED \
    "Uninstalled the service."
#define BS_DAEMON_ELEVATION \
    "Service configuration requires elevation."
#define BS_DAEMON_EXISTS \
    "The service is already installed."
#define BS_DAEMON_ABSENT \
    "The service is not installed."
#define BS_DAEMON_INSTALL_FAILURE \
    "Service installation failed with error {}."
#define BS_DAEMON_UNINSTALL_FAILURE \
    "Service removal failed with error {}."

// --information
#define BS_INFORMATION_START \
    "Configuration...\n" \
    "   dirty         :{:d}\n" \
    "   interval      :{}"
#define BS_INFORMATION_SIZES \
    "Body sizes...\n" \
    "   header        :{}\n" \
    "   txs           :{}\n" \
    "   tx            :{}\n" \
    "   input         :{}\n" \
    "   output        :{}\n" \
    "   ins           :{}\n" \
    "   outs          :{}\n" \
    "   ecdsa0        :{}\n" \
    "   ecdsa1        :{}\n" \
    "   schnorr0      :{}\n" \
    "   schnorr1      :{}\n" \
    "   prevalid0     :{}\n" \
    "   prevalid1     :{}\n" \
    "   presilent0    :{}\n" \
    "   presilent1    :{}\n" \
    "   silent0       :{}\n" \
    "   silent1       :{}\n" \
    "   silent0_prefix:{}\n" \
    "   silent1_prefix:{}\n" \
    "   prevout       :{}\n" \
    "   duplicate     :{}\n" \
    "   strong        :{}\n" \
    "   scan          :{}\n" \
    "   scan_prefix   :{}\n" \
    "   pool          :{}\n" \
    "   wtxid         :{}\n" \
    "   spends        :{}\n" \
    "   rig           :{}\n" \
    "   worker        :{}\n" \
    "   share         :{}\n" \
    "   filter_bk     :{}\n" \
    "   filter_tx     :{}"
#define BS_INFORMATION_RECORDS \
    "Table records...\n" \
    "   header        :{}\n" \
    "   tx            :{}\n" \
    "   ins           :{}\n" \
    "   outs          :{}\n" \
    "   ecdsa0        :{}\n" \
    "   ecdsa1        :{}\n" \
    "   schnorr0      :{}\n" \
    "   schnorr1      :{}\n" \
    "   prevalid0     :{}\n" \
    "   prevalid1     :{}\n" \
    "   presilent0    :{}\n" \
    "   presilent1    :{}\n" \
    "   silent0       :{}\n" \
    "   silent1       :{}\n" \
    "   silent0_prefix:{}\n" \
    "   silent1_prefix:{}\n" \
    "   duplicate     :{}\n" \
    "   scan          :{}\n" \
    "   scan_prefix   :{}\n" \
    "   pool          :{}\n" \
    "   wtxid         :{}\n" \
    "   spends        :{}\n" \
    "   rig           :{}\n" \
    "   worker        :{}\n" \
    "   share         :{}\n" \
    "   filter_bk     :{}"
#define BS_INFORMATION_BUCKETS \
    "Head buckets...\n" \
    "   header        :{}\n" \
    "   txs           :{}\n" \
    "   tx            :{}\n" \
    "   ins           :{}\n" \
    "   outs          :{}\n" \
    "   candidate     :{}\n" \
    "   confirmed     :{}\n" \
    "   prevout       :{}\n" \
    "   duplicate     :{}\n" \
    "   strong        :{}\n" \
    "   scan          :{}\n" \
    "   state         :{}\n" \
    "   pool          :{}\n" \
    "   wtxid         :{}\n" \
    "   rig           :{}\n" \
    "   worker        :{}\n" \
    "   filter_bk     :{}\n" \
    "   filter_tx     :{}"
#define BS_INFORMATION_LOAD_FACTORS \
    "Load factors...\n" \
    "   header        :{}\n" \
    "   tx            :{}\n" \
    "   ins           :{}\n" \
    "   pool          :{}\n" \
    "   wtxid         :{}\n" \
    "   rig           :{}\n" \
    "   worker        :{}"
#define BS_INFORMATION_LOAD_FACTORS_OUTS \
    "Load factors...\n" \
    "   header        :{}\n" \
    "   tx            :{}\n" \
    "   ins           :{}\n" \
    "   outs          :{}\n" \
    "   pool          :{}\n" \
    "   wtxid         :{}\n" \
    "   rig           :{}\n" \
    "   worker        :{}"
#define BS_INFORMATION_PROGRESS_START \
    "Thinking..."
#define BS_INFORMATION_INCOMPLETE \
    "incomplete"
#define BS_INFORMATION_PROGRESS \
    "Chain progress...\n" \
    "   fork pt       :{}\n" \
    "   top conf      :{}:{}\n" \
    "   top cand      :{}:{}\n" \
    "   top assoc     :{}\n" \
    "   associated    :{}\n" \
    "   wire conf     :{}\n" \
    "   wire cand     :{}"

// --flags
#define BS_FLAGS_ERROR \
    "Error: {}"
#define BS_FLAGS_FORKED \
    "Forked from [{}] to [{}] at [{}:{}]"
#define BS_FLAGS_SCANNED \
    "Scanned {} headers for rule forks in {} ms."

// --buckets
#define BS_BUCKETS_HEADER \
    "table              buckets         records      load     fill   expect  " \
    " secs"
#define BS_BUCKETS_ROW \
    "{:<10} {:>15} {:>15} {:>9.6f} {:>8.6f} {:>8.6f} {:>6}"

// --collisions
#define BS_COLLISIONS_HASH \
    "hash"
#define BS_COLLISIONS_LINK \
    "link"
#define BS_COLLISIONS_FILTERED \
    "\n{} ({} keyed, filter m {} k {} k_max {})\n" \
    "           keys      load         fp      model       walk      model   " \
    "secs"
#define BS_COLLISIONS_FILTERED_ROW \
    "{:>15} {:>9.6f} {:>10.7f} {:>10.7f} {:>10.7f} {:>10.7f} {:>6}"
#define BS_COLLISIONS_UNFILTERED \
    "\n{} ({} keyed, unfiltered)\n" \
    "           keys      load   secs"
#define BS_COLLISIONS_UNFILTERED_ROW \
    "{:>15} {:>9.6f} {:>6}"
#define BS_COLLISIONS_LENGTHS \
    "         length         buckets          expect"
#define BS_COLLISIONS_LENGTHS_ROW \
    "{:>15} {:>15} {:>15}"
#define BS_COLLISIONS_NULLS \
    "{:>15} null keys excluded"
#define BS_COLLISIONS_DISTRIBUTION \
    "\nDistribution (measured, expected)...\n" \
    "table              buckets            keys      load     fill   expect  " \
    "  disp  expect    walk  expect  max"
#define BS_COLLISIONS_DISTRIBUTION_ROW \
    "{:<10} {:>15} {:>15} {:>9.6f} {:>8.6f} {:>8.6f} {:>7.4f} {:>7.4f} " \
    "{:>7.4f} {:>7.4f} {:>4}"
#define BS_COLLISIONS_MULTIMAP_ROW \
    "{:<10} {:>15} {:>15} {:>9.6f} {:>8.6f} {:>8.6f}"
#define BS_COLLISIONS_FILTER \
    "\nFilter (measured vs model over growth, fp at load by k)...\n" \
    "table        m   k opt         fp      model       walk      model      " \
    "fp(k)    fp(opt)"
#define BS_COLLISIONS_FILTER_ROW \
    "{:<10} {:>3} {:>3} {:>3} {:>10.7f} {:>10.7f} {:>10.7f} {:>10.7f} " \
    "{:>10.7f} {:>10.7f}"

// --read
#define BS_READ_ROW \
    ": {} in {} secs."

// --write
#define BS_WRITE_ROW \
    ": {} in {} span."

// run/general

#define BS_CREATE \
    "create::{}({})"
#define BS_OPEN \
    "open::{}({})"
#define BS_CLOSE \
    "close::{}({})"
#define BS_BACKUP \
    "snapshot::{}({})"
#define BS_RESTORE \
    "restore::{}({})"
#define BS_MIGRATE \
    "migrate::{}({})"
#define BS_RELOAD \
    "reload::{}({})"
#define BS_CONDITION \
    "condition::{}({})"

#define BS_NODE_INTERRUPT \
    "Press CTRL-C to stop the node."
#define BS_DATABASE_STARTED \
    "Database is started."
#define BS_POOL_COMPACTED \
    "Pool compacted to ({}) rows in ({}) ms."
#define BS_NETWORK_STARTING \
    "Please wait while network is starting..."
#define BS_NODE_START_FAIL \
    "Node failed to start with error '{}'."
#define BS_NODE_UNAVAILABLE \
    "Command not available until node started."
#define BS_NODE_INTERRUPTED \
    "Node was interrupted by signal ({})."

#define BS_NODE_BACKUP_STARTED \
    "Snapshot is started."
#define BS_NODE_BACKUP_FAIL \
    "Snapshot failed with error '{}'."
#define BS_NODE_BACKUP_COMPLETE \
    "Snapshot complete in {} secs."

#define BS_RELOAD_SPACE \
    "Free [{}] bytes of disk space to restart."
#define BS_RELOAD_INVALID \
    "Reload disallowed due to database corruption '{}'."
#define BS_NODE_RELOAD_STARTED \
    "Reload from disk full is started."
#define BS_NODE_RELOAD_COMPLETE \
    "Reload from disk full in {} secs."
#define BS_NODE_RELOAD_FAIL \
    "Reload failed with error '{}'."

#define BS_NODE_UNRECOVERABLE \
    "Node is not in recoverable condition."
#define BS_NODE_DISK_FULL \
    "Node cannot resume because its disk is full."
#define BS_NODE_OK \
    "Node is ok."

#define BS_NODE_REPORT_WORK \
    "Requested channel work report [{}]."

#define BS_NODE_STARTED \
    "Node is started."
#define BS_NODE_RUNNING \
    "Node is running."

#define BS_UNINITIALIZED_DATABASE \
    "The {} database directory does not exist."
#define BS_UNINITIALIZED_CHAIN \
    "The {} database is not initialized, delete and retry."
#define BS_DATABASE_FAULT_LOCK \
    "The application (or underlying operating system or hardware) " \
    "produced an unrecoverable error prior to shutdown. The cause is not " \
    "knowable to the application."
#define BS_DATABASE_START_FAIL \
    "Database failed to start with error '{}'."
#define BS_DATABASE_SCHEMA_FAIL \
    "Database schema failed to read with error '{}'."
#define BS_DATABASE_NOT_UPGRADEABLE \
    "Database schema {} cannot be migrated to compiled schema {}."
#define BS_DATABASE_ENVELOPE_OVERRIDE \
    "Database envelope [{}] overrides configuration."
#define BS_DATABASE_MIGRATING \
    "Database schema {} is migrating to compiled schema {}."
#define BS_DATABASE_MIGRATED \
    "Database schema {} migrated to compiled schema {} in {} secs."
#define BS_DATABASE_MIGRATE_FAIL \
    "Database schema {} failed to migrate with error '{}'."
#define BS_DATABASE_ADVANCED \
    "Database migration of {} at {} rows."
#define BS_DATABASE_REFORKING \
    "Database soft forks are changing to those configured."
#define BS_DATABASE_REFORKED \
    "Database soft forks changed in {} secs."
#define BS_DATABASE_REFORK_FAIL \
    "Database soft forks failed to change with error '{}'."
#define BS_DATABASE_CURRENT \
    "Database schema {} is current."
#define BS_NETWORK_OVERRIDE \
    "Network [{}] overrides configured network [{}]."
#define BS_DATABASE_STOPPING \
    "Please wait while database is stopping..."
#define BS_DATABASE_STOP_FAIL \
    "Database failed to stop with error '{}'."
#define BS_DATABASE_TIMED_STOP \
    "Database stopped successfully in {} secs."

#define BS_NETWORK_STOPPING \
    "Please wait while network is stopping..."
#define BS_NODE_STOP_CODE \
    "Node stopped with code {}."
#define BS_NODE_STOPPED \
    "Node stopped successfully."
#define BS_CHANNEL_LOG_PERIOD \
    "Log period: {}"
#define BS_CHANNEL_STOP_TARGET \
    "Stop target: {}"

#define BS_VERSION_HEADER \
    "Version Information..."

#define BS_HARDWARE_HEADER_ARM64 \
    "Hardware configuration (arm64)..."
#define BS_HARDWARE_HEADER_X64 \
    "Hardware configuration (x64)..."
#define BS_HARDWARE_COMPILED \
    "platform:{:d} compiled:{:d}."
#define BS_HARDWARE_ENABLED \
    "platform:{:d} enabled:{:d}."
#define BS_HARDWARE_INCOMPATIBLE \
    "platform:{:d} compiled:{:d} (unsupported)."
#define BS_HARDWARE_BUILD \
    "build....... {}"
#define BS_HARDWARE_PLATFORM \
    "platform.... {}"
#define BS_HARDWARE_REQUIRED \
    "This processor lacks instruction set extensions compiled into this build."
#define BS_HARDWARE_GPU_STARTING \
    "Please wait while gpu is starting (slow on first run)..."

// warnings
#define BS_HARDWARE_SHA_UNCOMPILED \
    "Available SHA hardware acceleration is not compiled into this build."
#define BS_HARDWARE_AVX2_UNCOMPILED \
    "Available AVX2 hardware acceleration is not compiled into this build."
#define BS_HARDWARE_GPU_UNCOMPILED \
    "Available cuda hardware acceleration is not compiled into this build."
#define BS_HARDWARE_UNSUPPORTED \
    "A cuda device is present but unsupported by the compiled acceleration."
#define BS_HARDWARE_UNCONFIGURED \
    "A cuda device is present but batching is not configured."
#define BS_MEMORY_BELOW_MINIMUM \
    "Memory is below the minimum recommended for initial block download."
#define BS_MEMORY_BELOW_VALIDATION \
    "Memory is below the minimum recommended for full validation."
#define BS_MEMORY_BELOW_RECOMMENDED \
    "Memory is below the amount recommended for initial block download."
#define BS_MEMORY_PHYSICAL \
    "Physical memory: {} GiB ({} GiB recommended)."
#define BS_SPACE_BELOW_REQUIRED \
    "Free disk space is below that required to complete initial block download."
#define BS_SPACE_AVAILABLE \
    "Free disk space: {} GiB ({} GiB required)."
#define BS_STORAGE_NOT_INTERNAL \
    "The database is not on an internal solid state drive."
#define BS_WALLET_FAUCET_KEY \
    "The node holds the key of the faucet {} (a hot wallet)."

#define BS_LOG_TABLE_HEADER \
    "Log system configuration..."
#define BS_LOG_TABLE \
    "compiled:{:d} enabled:{:d}."

#define BS_LOG_INITIALIZE_FAILURE \
    "Failed to initialize logging, check configured path."
#define BS_USING_CONFIG_FILE \
    "Using config file: {}"
#define BS_USING_DEFAULT_CONFIG \
    "Using default configuration settings."
#define BS_LOG_HEADER \
    "====================== startup ======================="
#define BS_NODE_FOOTER \
    "====================== shutdown ======================"
#define BS_NODE_TERMINATE \
    "Press <enter> to exit..."

#endif
