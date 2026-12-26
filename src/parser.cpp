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
#include <bitcoin/server/parser.hpp>

#include <filesystem>
#include <bitcoin/server/configuration.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/server_node.hpp>
#include <bitcoin/server/settings.hpp>

////std::filesystem::path config_default_path() NOEXCEPT
////{
////    return { "libbitcoin/bn.cfg" };
////}

namespace libbitcoin {
namespace server {

using namespace bc::system;
using namespace bc::system::config;
namespace table = bc::database::table;
using namespace bc::system::options;

// Initialize configuration using defaults of the given context.
parser::parser(system::chain::selection context,
    const server::settings::embedded_pages& native,
    const server::settings::embedded_pages& admin) NOEXCEPT
  : configured(context, native, admin)
{
}

// Hashmap buckets derive from expected and installed memory; a configured
// count governs, and zero disables an optional table.
void parser::derive_buckets() NOEXCEPT
{
    constexpr uint32_t contested = 75;
    constexpr uint32_t target = 25;
    constexpr uint32_t address_contested = 500;
    constexpr uint32_t address_target = 50;
    auto& database = configured.database;

    if (!is_configured("table.header.buckets"))
        database.header.buckets = table::header::derive_buckets(
            database.header.expected, contested, target);

    if (!is_configured("table.tx.buckets"))
        database.tx.buckets = table::transaction::derive_buckets(
            database.tx.expected, contested, target);

    if (!is_configured("table.strong.buckets"))
        database.strong.buckets = possible_narrow_cast<uint32_t>(
            database.tx.expected);

    if (!is_configured("table.ins.buckets"))
        database.ins.buckets = table::ins::derive_buckets(
            database.ins.expected, contested, target);

    if (!is_configured("table.outs.buckets"))
        database.outs.buckets = table::outs::derive_buckets(
            database.outs.expected, address_contested, address_target);

    if (!is_configured("table.pool.buckets"))
        database.pool.buckets = table::pool::derive_buckets(
            database.pool.expected, contested, target);

    if (!is_configured("table.wtxid.buckets"))
        database.wtxid.buckets = table::wtxid::derive_buckets(
            database.wtxid.expected, contested, target);

    if (!is_configured("table.duplicate.buckets"))
        database.duplicate.buckets = table::duplicate::derive_buckets(
            database.duplicate.expected, contested, target);
}

// Stratum reserves the weight and sigops of its larger coinbase, an
// unconfigured or invalid payout address reserving for the largest address
// output. A configured reservation governs (e.g. for an external miner).
void parser::derive_coinbase() NOEXCEPT
{
    const auto& v1 = configured.server.stratum_v1;
    const auto& v2 = configured.server.stratum_v2;
    const auto& sl = configured.server.stratum_sl;
    if (!v1.enabled() && !v2.enabled() && !sl.enabled())
        return;

    size_t weight{};
    size_t sigops{};
    const auto& prefix = configured.bitcoin.prefix;
    const auto reserve = [&](const settings::mining_server& stratum) NOEXCEPT
    {
        if (!stratum.enabled())
            return;

        // A p2kh output carries the only legacy sigop of an address.
        auto payout = max_address_script;
        auto operations = chain::heavy_sigops_factor;
        if (!stratum.payout_address_.empty())
        {
            chain::script out{};
            const auto ec = output_script(out, stratum.payout_address_,
                prefix.p2kh, prefix.p2sh, prefix.p2w);

            if (!ec)
            {
                payout = out.serialized_size(false);
                operations = chain::output{ zero, out }.signature_operations(true);
            }
        }

        const auto script = coinbase_script_size(stratum.coinbase_tag.size(),
            stratum.coinbase_extranonce_size());

        weight = std::max(weight, coinbase_weight(script, payout));
        sigops = std::max(sigops, operations);
    };

    reserve(v1);
    reserve(v2);

    // An open coinbase reserves for the miner's graffiti and largest outputs.
    if (sl.enabled() && sl.open())
    {
        constexpr auto output = sizeof(uint64_t) + one;
        const auto outputs = std::max<size_t>(sl.miner_outputs, one);
        const auto payout = outputs * (output + max_address_script) - output;
        const auto script = coinbase_head_size +
            sl.coinbase_extranonce_size() + sl.coinbase_tag.size() +
            sl.graffiti_budget;

        weight = std::max(weight, coinbase_weight(script, payout));
        sigops = std::max(sigops, outputs * chain::heavy_sigops_factor);
    }
    else
    {
        reserve(sl);
    }

    // A signet solution is carried by the coinbase commitment.
    const auto signers = configured.server.signet.keys_.size();
    if (configured.bitcoin.forks.signet && !is_zero(signers))
        weight += signet_solution_size(signers) *
            (chain::base_size_contribution + chain::total_size_contribution);

    auto& mine = configured.node.mine;
    if (!is_configured("mine.coinbase_weight"))
        mine.coinbase_weight = possible_narrow_cast<uint32_t>(weight);

    if (!is_configured("mine.coinbase_sigops"))
        mine.coinbase_sigops = possible_narrow_cast<uint32_t>(sigops);
}

// The milestone, minimum work and seeds of the public signet are of its chain,
// and the chain of another signet may be far behind the current time.
void parser::derive_signet() NOEXCEPT
{
    auto& bitcoin = configured.bitcoin;
    const system::settings public_signet{ chain::selection::signet };
    if (!bitcoin.forks.signet ||
        (bitcoin.signet_challenge == public_signet.signet_challenge))
        return;

    if (!is_configured(settings::milestone))
        bitcoin.milestone = { bitcoin.genesis_block.hash(), zero };

    if (!is_configured("bitcoin.minimum_work"))
        bitcoin.minimum_work = {};

    if (!is_configured("outbound.seed"))
        configured.network.outbound.seeds.clear();

    if (!is_configured("node.currency_window_minutes"))
        configured.node.currency_window_minutes = 0;
}

// Specified network governs, otherwise configuration,
// otherwise network of a configured genesis block.
void parser::select_network() NOEXCEPT
{
    const chain::selection selected = configured.net;
    const auto specified = selected != chain::selection::none;

    chain::selection network = configured.bitcoin.network;
    if (specified)
    {
        network = selected;
    }
    else if (!is_configured("bitcoin.network") &&
        is_configured("bitcoin.genesis_block"))
    {
        configured.bitcoin.initialize();
        if (configured.bitcoin.genesis_network != chain::selection::none)
            network = configured.bitcoin.genesis_network;
    }

    if (network != configured.node.network)
        reset_network(network);

    if (specified)
        configured.bitcoin.network = network;
}

// The network-named directory, under the configured root.
void parser::select_root() NOEXCEPT
{
    const auto network = config::selection::to_word(configured.node.network);
    root_ = configured.server.path / std::string{ network };
}

// Paths are relative to the network directory.
void parser::select_paths() NOEXCEPT
{
    const auto relative = [this](config::path& path) NOEXCEPT
    {
        if (!path.empty())
            path = root_ / path;
    };

    const auto rooted = [this](config::path& path) NOEXCEPT
    {
        path = path.empty() ? root_ : root_ / path;
    };

    const auto secured = [&](network::settings::tls_server& service) NOEXCEPT
    {
        relative(service.cert_auth);
        relative(service.cert_path);
        relative(service.key_path);
    };

    if (!is_configured("folders.store"))
        configured.database.path = "store";

    rooted(configured.database.path);
    rooted(configured.network.path);
    rooted(configured.log.console_path);
    rooted(configured.log.events_path);
    relative(configured.network.inbound.key_path);
    relative(configured.server.admin.path);
    relative(configured.server.native.path);
    secured(configured.server.admin);
    secured(configured.server.native);
    secured(configured.server.bitcoind);
    secured(configured.server.btcd);
    secured(configured.server.electrum);
    secured(configured.server.sparrow);
    secured(configured.server.esplora);
    secured(configured.server.mempool_space);
    secured(configured.server.stratum_v1);
    secured(configured.server.stratum_v2);
    secured(configured.server.stratum_sl);
    secured(configured.server.accounting);

#if defined (HAVE_WINDOWS)
    relative(configured.log.symbols_path);
#endif
}

// Configured values that envelope migration adds to earlier schema.
static void set_migrated(database::envelope& stored,
    const configuration& configured) NOEXCEPT
{
    stored.require_witness = configured.node.require_witness;
    stored.bip9_version_bit3 = configured.bitcoin.bip9_version_bit3;
    stored.bip9_version_bit4 = configured.bitcoin.bip9_version_bit4;
    stored.bip9_bit4_deployment = configured.bitcoin.bip9_bit4_deployment;
    stored.forks.bip360 = configured.bitcoin.forks.bip360;
    stored.forks.bip_csmux = configured.bitcoin.forks.bip_csmux;
    stored.forks.bip_panic = configured.bitcoin.forks.bip_panic;
    stored.forks.bip_p521 = configured.bitcoin.forks.bip_p521;
}

// Network of existing store governs at its path, for commands that use store.
void parser::read_envelope() NOEXCEPT
{
    if (configured.make || configured.help || configured.hardware ||
        configured.daemon.has_value())
        return;

    server_node::store store{ configured.database };
    set_migrated(stored, configured);
    stored_code = store.read_envelope(stored);

    // A flush locked store is restored to its snapshot, so that governs.
    const auto snapshot = (stored_code == database::error::flush_lock) &&
        (stored.schema == database::envelope::compiled);
    if (stored_code && !snapshot)
        return;

    if (stored.network != configured.node.network)
    {
        const chain::selection selected = configured.net;
        const auto specified = selected != chain::selection::none;

        reset_network(stored.network);
        derive_buckets();
        derive_coinbase();
        derive_signet();

        // A specified network is retained as configured, for override reporting.
        if (specified)
            configured.bitcoin.network = selected;

        // Migrated values are those of store network.
        set_migrated(stored, configured);
        stored_code = store.read_envelope(stored);
    }

    const auto& node = configured.node;
    current =
    {
        configured.bitcoin,
        configured.database,
        node.limited_blocks,
        node.provide_filters,
        node.require_witness,
        node.silent_start_height
    };

    overrides = stored.apply(
        configured.bitcoin,
        configured.database,
        configured.node.limited_blocks,
        configured.node.require_witness,
        configured.node.silent_start_height);

    applied = true;
}

// Network defaults are reset, and then configured settings are reapplied.
// Paths are retained, as they are network independent once resolved.
void parser::reset_network(chain::selection context) NOEXCEPT
{
    const auto store = configured.database.path;
    const auto peers = configured.network.path;
    const auto key = configured.network.inbound.key_path;

    configured.bitcoin = system::settings{ context };
    configured.database = database::settings{ context };
    configured.network = network::settings{ context };
    configured.node = node::settings{ context };
    configured.server.network = context;

    BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
    for (const auto& option: settings().options())
    {
        const auto& name = option->long_name();
        if (is_configured(name))
            option->semantic()->notify(variables().at(name).value());
    }
    BC_POP_WARNING()

    configured.database.path = store;
    configured.network.path = peers;
    configured.network.inbound.key_path = key;
}

// Composes a variable name with its command line shortcut.
static std::string alias(const std::string& variable, char shortcut)
{
    return variable + ',' + shortcut;
}

options_metadata parser::load_options() THROWS
{
    options_metadata description("options");
    description.add_options()
    (
        alias(config_variable, 'c').c_str(),
        value<config::path>(&configured.file),
        "Specify path to a configuration settings file."
    )
    (
        alias(net_variable, 'n').c_str(),
        value<config::selection>(&configured.net),
        ("Specify the network (" + config::selection::names() + "), "
            "defaults to the configured network.").c_str()
    )
    // Prompts.
    (
        alias(accept_variable, 'a').c_str(),
        value<bool>(&configured.accept)->
            default_value(false)->zero_tokens(),
        "Accept startup prompts without interaction."
    )
    // Information.
    (
        alias(help_variable, 'h').c_str(),
        value<bool>(&configured.help)->
            default_value(false)->zero_tokens(),
        "Display command line options."
    )
    (
        alias(hardware_variable, 'w').c_str(),
        value<bool>(&configured.hardware)->
            default_value(false)->zero_tokens(),
        "Display hardware compatibility."
    )
    (
        alias(settings_variable, 's').c_str(),
        value<bool>(&configured.settings)->
            default_value(false)->zero_tokens(),
        "Display all configuration settings."
    )
    (
        alias(version_variable, 'v').c_str(),
        value<bool>(&configured.version)->
            default_value(false)->zero_tokens(),
        "Display version information."
    )
    // Actions.
    (
        alias(make_variable, 'm').c_str(),
        value<bool>(&configured.make)->
            default_value(false)->zero_tokens(),
        "Make new store in configured directory."
    )
    (
        alias(backup_variable, 'b').c_str(),
        value<bool>(&configured.backup)->
            default_value(false)->zero_tokens(),
        "Backup to a snapshot (can also do live)."
    )
    (
        alias(restore_variable, 'r').c_str(),
        value<bool>(&configured.restore)->
            default_value(false)->zero_tokens(),
        "Restore from most recent snapshot."
    )
    (
        alias(transform_variable, 't').c_str(),
        value<bool>(&configured.transform)->
            default_value(false)->zero_tokens(),
        "Migrate the store to the compiled schema."
    )
    // Service.
    (
        alias(daemon_variable, 'd').c_str(),
        value<bool>()->implicit_value(true)->
            notifier([&](bool value) { configured.daemon = value; }),
        "Install ('true') or uninstall ('false') as a daemon."
    )
    (
        alias(user_variable, 'u').c_str(),
        value<network::config::credential>()->
            notifier([&](const network::config::credential& value)
                { configured.user = value; }),
        "Daemon logon credential, defaults to system account."
    )
    // Chain scans.
    (
        alias(flags_variable, 'f').c_str(),
        value<bool>(&configured.flags)->
            default_value(false)->zero_tokens(),
        "Scan and display all flag transitions."
    )
    (
        alias(buckets_variable, 'k').c_str(),
        value<bool>(&configured.buckets)->
            default_value(false)->zero_tokens(),
        "Scan and display hashmap bucket fill."
    )
    (
        alias(collisions_variable, 'l').c_str(),
        value<bool>(&configured.collisions)->
            default_value(false)->zero_tokens(),
        "Scan and show hashmap collision stats (may SIGKILL)."
    )
    (
        alias(information_variable, 'i').c_str(),
        value<bool>(&configured.information)->
            default_value(false)->zero_tokens(),
        "Scan and display store information."
    );

#if defined(HAVE_SELF_TESTS)
    description.add_options()
    // Ad-hoc Testing.
    (
        alias(get_variable, 'g').c_str(),
        value<config::hash256>(&configured.get)->
            default_value(system::null_hash),
        "Run built-in read test and display."
    )
    (
        alias(put_variable, 'p').c_str(),
        value<config::hash256>(&configured.put)->
            default_value(system::null_hash),
        "Run built-in write test and display."
    );
#endif

    return description;
}

arguments_metadata parser::load_arguments() THROWS
{
    // There are no positional arguments, the config path requires --config.
    return arguments_metadata{};
}

options_metadata parser::load_environment() THROWS
{
    options_metadata description("environment");
    description.add_options()
    (
        // For some reason po requires this to be a lower case name. Case must
        // match other declarations for it to compose. Composes with cmdline
        // options and inits to default path.
        config_variable,
        value<config::path>(&configured.file)->composing()
            /*->default_value(config_default_path())*/,
        "The path to the configuration settings file."
    );

    return description;
}

options_metadata parser::load_settings() THROWS
{
    options_metadata description("settings");
    description.add_options()

    /* [folders] */
    (
        "folders.root",
        setting<config::path>(&configured.server.path),
        "The base of the network-named directory, defaults to the working directory."
    )
    (
        "folders.peers",
        setting<config::path>(&configured.network.path),
        "The peer address cache directory, relative to the network directory, defaults to it."
    )
    (
        "folders.events",
        setting<config::path>(&configured.log.events_path),
        "The events log directory, relative to the network directory, defaults to it."
    )
    (
        "folders.console",
        setting<config::path>(&configured.log.console_path),
        "The console log files directory, relative to the network directory, defaults to it."
    )
    (
        "folders.store",
        setting<config::path>(&configured.database.path),
        "The store directory, relative to the network directory, defaults to 'store'."
    )
    (
        "folders.admin",
        setting<config::path>(&configured.server.admin.path),
        "The admin web site directory, relative to the network directory, defaults to embedded pages."
    )
    (
        "folders.native",
        setting<config::path>(&configured.server.native.path),
        "The native web site directory, relative to the network directory, defaults to embedded pages."
    )
#if defined (HAVE_WINDOWS)
    (
        "folders.symbols",
        setting<config::path>(&configured.log.symbols_path),
        "The windows symbols (.pdb) directory, relative to the network directory, defaults to {}."
    )
#endif

    /* [forks] */
    (
        "forks.difficult",
        setting<bool>(&configured.bitcoin.forks.difficult),
        "Require difficult blocks, defaults to {}."
    )
    (
        "forks.retarget",
        setting<bool>(&configured.bitcoin.forks.retarget),
        "Retarget difficulty, defaults to {}."
    )
    (
        "forks.bip16",
        setting<bool>(&configured.bitcoin.forks.bip16),
        "Add pay-to-script-hash processing, defaults to {} (soft fork)."
    )
    (
        "forks.bip30",
        setting<bool>(&configured.bitcoin.forks.bip30),
        "Disallow collision of unspent transaction hashes, defaults to {} (soft fork)."
    )
    (
        "forks.bip34",
        setting<bool>(&configured.bitcoin.forks.bip34),
        "Require coinbase input includes block height, defaults to {} (soft fork)."
    )
    (
        "forks.bip42",
        setting<bool>(&configured.bitcoin.forks.bip42),
        "Finite monetary supply, defaults to {} (soft fork)."
    )
    (
        "forks.bip66",
        setting<bool>(&configured.bitcoin.forks.bip66),
        "Require strict signature encoding, defaults to {} (soft fork)."
    )
    (
        "forks.bip65",
        setting<bool>(&configured.bitcoin.forks.bip65),
        "Add check-locktime-verify op code, defaults to {} (soft fork)."
    )
    (
        "forks.bip90",
        setting<bool>(&configured.bitcoin.forks.bip90),
        "Freeze bip34, bip65, and bip66 activation at the bip90 heights, defaults to {} (hard fork)."
    )
    (
        "forks.bip68",
        setting<bool>(&configured.bitcoin.forks.bip68),
        "Add relative locktime enforcement, defaults to {} (soft fork)."
    )
    (
        "forks.bip112",
        setting<bool>(&configured.bitcoin.forks.bip112),
        "Add check-sequence-verify op code, defaults to {} (soft fork)."
    )
    (
        "forks.bip113",
        setting<bool>(&configured.bitcoin.forks.bip113),
        "Use median time past for locktime, defaults to {} (soft fork)."
    )
    (
        "forks.bip141",
        setting<bool>(&configured.bitcoin.forks.bip141),
        "Segregated witness consensus layer, defaults to {} (soft fork)."
    )
    (
        "forks.bip143",
        setting<bool>(&configured.bitcoin.forks.bip143),
        "Witness version 0 (segwit), defaults to {} (soft fork)."
    )
    (
        "forks.bip147",
        setting<bool>(&configured.bitcoin.forks.bip147),
        "Prevent dummy value malleability, defaults to {} (soft fork)."
    )
    (
        "forks.bip341",
        setting<bool>(&configured.bitcoin.forks.bip341),
        "Witness version 1 (taproot), defaults to {} (soft fork)."
    )
    (
        "forks.bip342",
        setting<bool>(&configured.bitcoin.forks.bip342),
        "Validation of taproot script, defaults to {} (soft fork)."
    )
    (
        "forks.bip54_timewarp",
        setting<bool>(&configured.bitcoin.forks.bip54_timewarp),
        "Limit timestamp regression on retarget blocks, defaults to {} (soft fork)."
    )
    (
        "forks.bip54_timespan",
        setting<bool>(&configured.bitcoin.forks.bip54_timespan),
        "Require non-negative retarget timespans, defaults to {} (soft fork)."
    )
    (
        "forks.bip54_sigops",
        setting<bool>(&configured.bitcoin.forks.bip54_sigops),
        "Limit legacy signature operations per transaction, defaults to {} (soft fork)."
    )
    (
        "forks.bip54_txsize",
        setting<bool>(&configured.bitcoin.forks.bip54_txsize),
        "Disallow 64 byte witness-stripped transactions, defaults to {} (soft fork)."
    )
    (
        "forks.bip54_coinbase",
        setting<bool>(&configured.bitcoin.forks.bip54_coinbase),
        "Require coinbase locktime of parent height and non-final sequence, defaults to {} (soft fork)."
    )
    (
        "forks.bip360",
        setting<bool>(&configured.bitcoin.forks.bip360),
        "Witness version 2 (pay to merkle root), defaults to {} (soft fork)."
    )
    (
        "forks.bip_csmux",
        setting<bool>(&configured.bitcoin.forks.bip_csmux),
        "Leaf version 0xc2, 6,000 byte elements and public keys typed by size, defaults to {} (soft fork)."
    )
    (
        "forks.bip_panic",
        setting<bool>(&configured.bitcoin.forks.bip_panic),
        "SHRINCS public keys in leaf version 0xc2, defaults to {} (soft fork)."
    )
    (
        "forks.bip_p521",
        setting<bool>(&configured.bitcoin.forks.bip_p521),
        "P-521 schnorr public keys in leaf version 0xc2, defaults to {} (soft fork)."
    )
    (
        "forks.time_warp_patch",
        setting<bool>(&configured.bitcoin.forks.time_warp_patch),
        "Assume time_warp_patch activation if enabled, defaults to {} (testnet4)."
    )
    (
        "forks.block_storm_patch",
        setting<bool>(&configured.bitcoin.forks.block_storm_patch),
        "Assume block_storm_patch activation if enabled, defaults to {} (testnet4)."
    )
    (
        "forks.signet",
        setting<bool>(&configured.bitcoin.forks.signet),
        "Require signet block solutions, defaults to {} (signet)."
    )
    (
        "forks.ltc_time_warp_patch",
        setting<bool>(&configured.bitcoin.forks.ltc_time_warp_patch),
        "Fix time warp bug, defaults to {} (litecoin)."
    )
    (
        "forks.ltc_retarget_overflow_patch",
        setting<bool>(&configured.bitcoin.forks.ltc_retarget_overflow_patch),
        "Fix target overflow for very low difficulty, defaults to {} (litecoin)."
    )
    (
        "forks.ltc_scrypt_proof_of_work",
        setting<bool>(&configured.bitcoin.forks.ltc_scrypt_proof_of_work),
        "Use scrypt hashing for proof of work, defaults to {} (litecoin)."
    )

    /* [bitcoin] */
    (
        "bitcoin.network",
        setting<config::selection>(&configured.bitcoin.network),
        ("The network of the defaults (" + config::selection::names() +
            "), defaults to {}.").c_str()
    )
    (
        "bitcoin.initial_block_subsidy_bitcoin",
        setting<uint64_t>(&configured.bitcoin.initial_subsidy_bitcoin),
        "The initial block subsidy, defaults to {}."
    )
    (
        "bitcoin.subsidy_interval",
        setting<uint32_t>(&configured.bitcoin.subsidy_interval_blocks),
        "The subsidy halving period, defaults to {}."
    )
    (
        "bitcoin.timestamp_limit_seconds",
        setting<uint32_t>(&configured.bitcoin.timestamp_limit_seconds),
        "The future timestamp allowance, defaults to {}."
    )
    (
        "bitcoin.retargeting_factor",
        setting<uint32_t>(&configured.bitcoin.retargeting_factor),
        "The difficulty retargeting factor, defaults to {}."
    )
    (
        "bitcoin.retargeting_interval_seconds",
        setting<uint32_t>(&configured.bitcoin.retargeting_interval_seconds),
        "The difficulty retargeting period, defaults to {}."
    )
    (
        "bitcoin.block_spacing_seconds",
        setting<uint32_t>(&configured.bitcoin.block_spacing_seconds),
        "The target block period, defaults to {}."
    )
    (
        "bitcoin.proof_of_work_limit",
        setting<uint32_t>(&configured.bitcoin.proof_of_work_limit),
        "The proof of work limit, defaults to {}."
    )
    (
        "bitcoin.genesis_block",
        setting<config::block>(&configured.bitcoin.genesis_block),
        "The hexadecimal encoding of the genesis block, defaults to mainnet, "
        "the genesis of a known network sets the network if not specified."
    )
    (
        "bitcoin.signet_challenge",
        setting<config::script>(&configured.bitcoin.signet_challenge),
        "The signet block challenge script, defaults to none (signet)."
    )
    (
        "bitcoin.checkpoint",
        setting<chain::checkpoints>(&configured.bitcoin.checkpoints),
        "The blockchain checkpoints, defaults to the consensus set."
    )
    // [version properties excluded here]
    (
        "bitcoin.bip16_activation_time",
        setting<uint32_t>(&configured.bitcoin.bip16_activation_time),
        "The activation time for bip16 in unix time, defaults to {}."
    )
    (
        "bitcoin.bip34_activation_threshold",
        setting<size_t>(&configured.bitcoin.bip34_activation_threshold),
        "The number of new version blocks required for bip34 style soft fork activation, defaults to {}."
    )
    (
        "bitcoin.bip34_enforcement_threshold",
        setting<size_t>(&configured.bitcoin.bip34_enforcement_threshold),
        "The number of new version blocks required for bip34 style soft fork enforcement, defaults to {}."
    )
    (
        "bitcoin.bip34_activation_sample",
        setting<size_t>(&configured.bitcoin.bip34_activation_sample),
        "The number of blocks considered for bip34 style soft fork activation, defaults to {}."
    )
    (
        "bitcoin.bip34_freeze",
        setting<size_t>(&configured.bitcoin.bip90_bip34_height),
        "The block height to freeze the bip34 softfork for bip90, defaults to {}."
    )
    (
        "bitcoin.bip65_freeze",
        setting<size_t>(&configured.bitcoin.bip90_bip65_height),
        "The block height to freeze the bip65 softfork for bip90, defaults to {}."
    )
    (
        "bitcoin.bip66_freeze",
        setting<size_t>(&configured.bitcoin.bip90_bip66_height),
        "The block height to freeze the bip66 softfork for bip90, defaults to {}."
    )
    (
        "bitcoin.bip9_activation_period",
        setting<size_t>(&configured.bitcoin.bip9_activation_period),
        "The number of blocks in a bip9 signaling period, defaults to {}."
    )
    (
        "bitcoin.bip9_bit0_start",
        setting<uint32_t>(&configured.bitcoin.bip9_bit0_deployment.start),
        "The median time past to start bip9 bit0 signaling, 4294967295 for always active, defaults to {}."
    )
    (
        "bitcoin.bip9_bit0_timeout",
        setting<uint32_t>(&configured.bitcoin.bip9_bit0_deployment.timeout),
        "The median time past to time out bip9 bit0 signaling, defaults to {}."
    )
    (
        "bitcoin.bip9_bit0_threshold",
        setting<size_t>(&configured.bitcoin.bip9_bit0_deployment.threshold),
        "The signaling blocks per period to lock in bip9 bit0, zero to disable, defaults to {}."
    )
    (
        "bitcoin.bip9_bit0_activation_height",
        setting<size_t>(&configured.bitcoin.bip9_bit0_deployment.activation_height),
        "The minimum bip9 bit0 activation height, defaults to {}."
    )
    (
        "bitcoin.bip9_bit0_speedy_trial",
        setting<bool>(&configured.bitcoin.bip9_bit0_deployment.speedy),
        "Check the bip9 bit0 threshold before timeout (speedy trial), defaults to {}."
    )
    (
        "bitcoin.bip9_bit1_start",
        setting<uint32_t>(&configured.bitcoin.bip9_bit1_deployment.start),
        "The median time past to start bip9 bit1 signaling, 4294967295 for always active, defaults to {}."
    )
    (
        "bitcoin.bip9_bit1_timeout",
        setting<uint32_t>(&configured.bitcoin.bip9_bit1_deployment.timeout),
        "The median time past to time out bip9 bit1 signaling, defaults to {}."
    )
    (
        "bitcoin.bip9_bit1_threshold",
        setting<size_t>(&configured.bitcoin.bip9_bit1_deployment.threshold),
        "The signaling blocks per period to lock in bip9 bit1, zero to disable, defaults to {}."
    )
    (
        "bitcoin.bip9_bit1_activation_height",
        setting<size_t>(&configured.bitcoin.bip9_bit1_deployment.activation_height),
        "The minimum bip9 bit1 activation height, defaults to {}."
    )
    (
        "bitcoin.bip9_bit1_speedy_trial",
        setting<bool>(&configured.bitcoin.bip9_bit1_deployment.speedy),
        "Check the bip9 bit1 threshold before timeout (speedy trial), defaults to {}."
    )
    (
        "bitcoin.bip9_bit2_start",
        setting<uint32_t>(&configured.bitcoin.bip9_bit2_deployment.start),
        "The median time past to start bip9 bit2 signaling, 4294967295 for always active, defaults to {}."
    )
    (
        "bitcoin.bip9_bit2_timeout",
        setting<uint32_t>(&configured.bitcoin.bip9_bit2_deployment.timeout),
        "The median time past to time out bip9 bit2 signaling, defaults to {}."
    )
    (
        "bitcoin.bip9_bit2_threshold",
        setting<size_t>(&configured.bitcoin.bip9_bit2_deployment.threshold),
        "The signaling blocks per period to lock in bip9 bit2, zero to disable, defaults to {}."
    )
    (
        "bitcoin.bip9_bit2_activation_height",
        setting<size_t>(&configured.bitcoin.bip9_bit2_deployment.activation_height),
        "The minimum bip9 bit2 activation height, defaults to {}."
    )
    (
        "bitcoin.bip9_bit2_speedy_trial",
        setting<bool>(&configured.bitcoin.bip9_bit2_deployment.speedy),
        "Check the bip9 bit2 threshold before timeout (speedy trial), defaults to {}."
    )
    (
        "bitcoin.bip9_bit3_start",
        setting<uint32_t>(&configured.bitcoin.bip9_bit3_deployment.start),
        "The median time past to start bip9 bit3 signaling, 4294967295 for always active, defaults to {}."
    )
    (
        "bitcoin.bip9_bit3_timeout",
        setting<uint32_t>(&configured.bitcoin.bip9_bit3_deployment.timeout),
        "The median time past to time out bip9 bit3 signaling, defaults to {}."
    )
    (
        "bitcoin.bip9_bit3_threshold",
        setting<size_t>(&configured.bitcoin.bip9_bit3_deployment.threshold),
        "The signaling blocks per period to lock in bip9 bit3, zero to disable, defaults to {}."
    )
    (
        "bitcoin.bip9_bit3_activation_height",
        setting<size_t>(&configured.bitcoin.bip9_bit3_deployment.activation_height),
        "The minimum bip9 bit3 activation height, defaults to {}."
    )
    (
        "bitcoin.bip9_bit3_speedy_trial",
        setting<bool>(&configured.bitcoin.bip9_bit3_deployment.speedy),
        "Check the bip9 bit3 threshold before timeout (speedy trial), defaults to {}."
    )
    (
        "bitcoin.bip9_bit4_start",
        setting<uint32_t>(&configured.bitcoin.bip9_bit4_deployment.start),
        "The median time past to start bip9 bit4 signaling, 4294967295 for always active, defaults to {}."
    )
    (
        "bitcoin.bip9_bit4_timeout",
        setting<uint32_t>(&configured.bitcoin.bip9_bit4_deployment.timeout),
        "The median time past to time out bip9 bit4 signaling, defaults to {}."
    )
    (
        "bitcoin.bip9_bit4_threshold",
        setting<size_t>(&configured.bitcoin.bip9_bit4_deployment.threshold),
        "The signaling blocks per period to lock in bip9 bit4, zero to disable, defaults to {}."
    )
    (
        "bitcoin.bip9_bit4_activation_height",
        setting<size_t>(&configured.bitcoin.bip9_bit4_deployment.activation_height),
        "The minimum bip9 bit4 activation height, defaults to {}."
    )
    (
        "bitcoin.bip9_bit4_speedy_trial",
        setting<bool>(&configured.bitcoin.bip9_bit4_deployment.speedy),
        "Check the bip9 bit4 threshold before timeout (speedy trial), defaults to {}."
    )
    (
        settings::milestone,
        setting<chain::checkpoint>(&configured.bitcoin.milestone),
        "A block presumed to be valid but not required to be present, defaults to {}."
    )
    (
        "bitcoin.minimum_work",
        setting<config::hash256>(&configured.bitcoin.minimum_work),
        "The minimum work for any branch to be considered valid, defaults to {}."
    )

    /* [network] */
    (
        "network.threads",
        setting<uint32_t>(&configured.network.threads),
        "The minimum number of threads in the network threadpool, defaults to {} (hardware threads, at most 32)."
    )
    (
        "network.retry_timeout_seconds",
        setting<uint32_t>(&configured.network.retry_timeout_seconds),
        "The time delay for failed connection retry, defaults to {}."
    )
    (
        "network.connect_timeout_seconds",
        setting<uint32_t>(&configured.network.connect_timeout_seconds),
        "The time limit for connection establishment, defaults to {}."
    )
    (
        "network.rate_limit",
        setting<uint32_t>(&configured.network.rate_limit),
        "The per channel send rate limit in bytes per second, defaults to {} (unlimited)."
    )
    (
        "network.blacklist",
        setting<network::config::authorities>(&configured.network.blacklists),
        "IP address to disallow, allows all others, multiple allowed."
    )
    (
        "network.whitelist",
        setting<network::config::authorities>(&configured.network.whitelists),
        "IP address to allow, prohibits all others, multiple allowed."
    )

    /* [peer] */
    (
        "peer.address_upper",
        setting<uint16_t>(&configured.network.address_upper),
        "The upper bound for address selection divisor, defaults to {}."
    )
    (
        "peer.address_lower",
        setting<uint16_t>(&configured.network.address_lower),
        "The lower bound for address selection divisor, defaults to {}."
    )
    (
        "peer.protocol_maximum",
        setting<uint32_t>(&configured.network.protocol_maximum),
        "The maximum network protocol version, defaults to {}."
    )
    (
        "peer.protocol_minimum",
        setting<uint32_t>(&configured.network.protocol_minimum),
        "The minimum network protocol version, defaults to {}."
    )
    (
        "peer.invalid_services",
        setting<uint64_t>(&configured.network.invalid_services),
        "The advertised services that cause a peer to be dropped, defaults to {}."
    )
    (
        "peer.enable_address",
        setting<bool>(&configured.network.enable_address),
        "Enable address gossip, defaults to {}."
    )
    (
        "peer.enable_address_v2",
        setting<bool>(&configured.network.enable_address_v2),
        "Enable privacy network (Tor and I2P) address gossip, defaults to {}."
    )
    (
        "peer.enable_witness_tx",
        setting<bool>(&configured.network.enable_witness_tx),
        "Enable witness transaction identifier relay, defaults to {}."
    )
    (
        "peer.enable_compact",
        setting<bool>(&configured.network.enable_compact),
        "Enable compact block messages, defaults to {}."
    )
    (
        "peer.enable_alert",
        setting<bool>(&configured.network.enable_alert),
        "Enable alert messages, defaults to {}."
    )
    (
        "peer.enable_reject",
        setting<bool>(&configured.network.enable_reject),
        "Enable reject messages, defaults to {}."
    )
    (
        "peer.enable_not_found",
        setting<bool>(&configured.network.enable_not_found),
        "Enable not found messages, defaults to {}."
    )
    (
        "peer.enable_memory_pool",
        setting<bool>(&configured.network.enable_memory_pool),
        "Enable memory pool messages, defaults to {}."
    )
    (
        "peer.enable_relay",
        setting<bool>(&configured.network.enable_relay),
        "Enable transaction relay, defaults to {}."
    )
    (
        "peer.validate_checksum",
        setting<bool>(&configured.network.validate_checksum),
        "Validate the checksum of network messages, defaults to {}."
    )
    (
        "peer.gossip_ipv4",
        setting<bool>(&configured.network.gossip_ipv4),
        "Gossip internet protocol version 4 (IPv4) addresses, defaults to {}."
    )
    (
        "peer.gossip_ipv6",
        setting<bool>(&configured.network.gossip_ipv6),
        "Gossip internet protocol version 6 (IPv6) addresses, defaults to {}."
    )
    (
        "peer.gossip_tor",
        setting<bool>(&configured.network.gossip_tor),
        "Gossip tor (onion) addresses, defaults to {}."
    )
    (
        "peer.gossip_i2p",
        setting<bool>(&configured.network.gossip_i2p),
        "Gossip i2p addresses, defaults to {}."
    )
    (
        "peer.identifier",
        setting<uint32_t>(&configured.network.identifier),
        "The magic number for message headers, defaults to {}."
    )
    (
        "peer.handshake_timeout_seconds",
        setting<uint32_t>(&configured.network.handshake_timeout_seconds),
        "The time limit to complete the connection handshake, defaults to {} (0 disables)."
    )
    (
        "peer.channel_heartbeat_minutes",
        setting<uint32_t>(&configured.network.channel_heartbeat_minutes),
        "The time between ping messages, defaults to {} (0 disables)."
    )
    (
        "peer.maximum_skew_minutes",
        setting<uint32_t>(&configured.network.maximum_skew_minutes),
        "The maximum allowable channel clock skew, defaults to {}."
    )
    (
        "peer.maximum_requests",
        setting<uint32_t>(&configured.network.maximum_requests),
        "Maximum unanswered tx requests of a peer before it is dropped, defaults to {}."
    )
    (
        "peer.request_timeout_seconds",
        setting<uint32_t>(&configured.network.request_timeout_seconds),
        "Seconds a peer has to answer its oldest tx request, defaults to {} (0 disables)."
    )
    (
        "peer.user_agent",
        setting<std::string>(&configured.network.user_agent),
        "The node user agent string, defaults to {}."
    )

    /* [outbound] */
    (
        "outbound.bind",
        setting<network::config::authorities>(&configured.network.outbound.binds),
        "IP address to bind outbound connections, multiple allowed, defaults to {}."
    )
    (
        "outbound.connections",
        setting<uint16_t>(&configured.network.outbound.connections),
        "The target number of outgoing network connections, defaults to {}."
    )
    (
        "outbound.current_connections",
        setting<uint16_t>(&configured.node.current_connections),
        "The target number of outgoing connections when current, defaults to {} (0 disables)."
    )
    (
        "outbound.relay_slots",
        setting<uint16_t>(&configured.node.outbound_relay_slots),
        "The relay slots reserved for outbound peers, defaults to {}."
    )
    (
        "outbound.rate_limit",
        setting<uint32_t>(&configured.network.outbound.rate_limit),
        "The send rate limit in bytes per second, defaults to {} (network controls)."
    )
    (
        "outbound.connect_timeout_seconds",
        setting<uint32_t>(&configured.network.outbound.connect_timeout_seconds),
        "The time limit for connection establishment, defaults to {} (network controls)."
    )
    (
        "outbound.inactivity_minutes",
        setting<uint32_t>(&configured.network.outbound.inactivity_minutes),
        "The inactivity time limit for any connection, defaults to {} (0 disables)."
    )
    (
        "outbound.expiration_minutes",
        setting<uint32_t>(&configured.network.outbound.expiration_minutes),
        "The age limit for any connection, defaults to {} (0 disables)."
    )
    (
        "outbound.minimum_buffer",
        setting<uint32_t>(&configured.network.outbound.minimum_buffer),
        "The minimum retained read buffer size, defaults to {}."
    )
    (
        "outbound.maximum_backlog",
        setting<uint32_t>(&configured.network.outbound.maximum_backlog),
        "The maximum write backlog of a channel, defaults to {}."
    )
    (
        "outbound.maximum_request",
        setting<uint32_t>(&configured.network.outbound.maximum_request),
        "The maximum allowed request size, defaults to {}."
    )
    (
        "outbound.seed",
        setting<network::config::endpoints>(&configured.network.outbound.seeds),
        "A seed node for initializing the host pool, multiple allowed."
    )
    (
        "outbound.connect_batch_size",
        setting<uint16_t>(&configured.network.outbound.connect_batch_size),
        "The number of concurrent attempts to establish one connection, defaults to {}."
    )
    (
        "outbound.host_pool_capacity",
        setting<uint32_t>(&configured.network.outbound.host_pool_capacity),
        "The maximum number of peer hosts in the pool, defaults to {}."
    )
    (
        "outbound.seeding_timeout_seconds",
        setting<uint32_t>(&configured.network.outbound.seeding_timeout_seconds),
        "The time limit for obtaining seed connections and addresses, defaults to {}."
    )
    (
        "outbound.username",
        setting<std::string>(&configured.network.outbound.username),
        "The socks5 proxy username (optional)."
    )
    (
        "outbound.password",
        secret<std::string>(&configured.network.outbound.password),
        "The socks5 proxy password (optional)."
    )
    (
        "outbound.socks",
        setting<config::endpoint>(&configured.network.outbound.socks),
        "The socks5 proxy endpoint (port required)."
    )

    /* [inbound] */
    ////(
    ////    "inbound.secure",
    ////    setting<bool>(&configured.network.inbound.secure),
    ////    "Require transport layer security, defaults to {} (not implemented)."
    ////)
    (
        "inbound.bind",
        setting<network::config::authorities>(&configured.network.inbound.binds),
        "IP address to bind for listening, multiple allowed, defaults to {} (all IPv4)."
    )
    (
        "inbound.address_connections",
        setting<uint16_t>(&configured.network.inbound.address_connections),
        "The maximum number of connections per address, defaults to {} (unlimited)."
    )
    (
        "inbound.connections",
        setting<uint16_t>(&configured.network.inbound.connections),
        "The target number of incoming network connections, defaults to {}."
    )
    (
        "inbound.rate_limit",
        setting<uint32_t>(&configured.network.inbound.rate_limit),
        "The send rate limit in bytes per second, defaults to {} (network controls)."
    )
    (
        "inbound.connect_timeout_seconds",
        setting<uint32_t>(&configured.network.inbound.connect_timeout_seconds),
        "The time limit for connection establishment, defaults to {} (network controls)."
    )
    (
        "inbound.inactivity_minutes",
        setting<uint32_t>(&configured.network.inbound.inactivity_minutes),
        "The inactivity time limit for any connection, defaults to {} (0 disables)."
    )
    (
        "inbound.expiration_minutes",
        setting<uint32_t>(&configured.network.inbound.expiration_minutes),
        "The age limit for any connection, defaults to {} (0 disables)."
    )
    (
        "inbound.minimum_buffer",
        setting<uint32_t>(&configured.network.inbound.minimum_buffer),
        "The minimum retained read buffer size, defaults to {}."
    )
    (
        "inbound.maximum_backlog",
        setting<uint32_t>(&configured.network.inbound.maximum_backlog),
        "The maximum write backlog of a channel, defaults to {}."
    )
    (
        "inbound.maximum_request",
        setting<uint32_t>(&configured.network.inbound.maximum_request),
        "The maximum allowed request size, defaults to {}."
    )
    (
        "inbound.enable_loopback",
        setting<bool>(&configured.network.inbound.enable_loopback),
        "Allow connections from the node to itself, defaults to {}."
    )
    (
        "inbound.self",
        setting<network::config::addresses>(&configured.network.inbound.selfs),
        "Address to advertise, multiple allowed."
    )
    (
        "inbound.username",
        setting<std::string>(&configured.network.inbound.username),
        "The sam bridge username (optional)."
    )
    (
        "inbound.password",
        secret<std::string>(&configured.network.inbound.password),
        "The sam bridge password (optional)."
    )
    (
        "inbound.sam",
        setting<config::endpoint>(&configured.network.inbound.bridge),
        "The i2p sam bridge endpoint (port required)."
    )
    (
        "inbound.key_path",
        setting<config::path>(&configured.network.inbound.key_path),
        "The i2p destination private key file path, created if not existing."
    )

    /* [manual] */
    ////(
    ////    "manual.secure",
    ////    setting<bool>(&configured.network.manual.secure),
    ////    "Require transport layer security, defaults to {} (not implemented)."
    ////)
    (
        "manual.bind",
        setting<network::config::authorities>(&configured.network.manual.binds),
        "IP address to bind manual connections, multiple allowed, defaults to {}."
    )
    ////(
    ////    "manual.connections",
    ////    setting<uint16_t>(&configured.network.manual.connections),
    ////    "The target number of outgoing manual connections (not implemented)."
    ////)
    (
        "manual.relay_slots",
        setting<uint16_t>(&configured.node.manual_relay_slots),
        "The relay slots reserved for manual peers, defaults to {}."
    )
    (
        "manual.rate_limit",
        setting<uint32_t>(&configured.network.manual.rate_limit),
        "The send rate limit in bytes per second, defaults to {} (network controls)."
    )
    (
        "manual.connect_timeout_seconds",
        setting<uint32_t>(&configured.network.manual.connect_timeout_seconds),
        "The time limit for connection establishment, defaults to {} (network controls)."
    )
    (
        "manual.inactivity_minutes",
        setting<uint32_t>(&configured.network.manual.inactivity_minutes),
        "The inactivity time limit for any connection, defaults to {} (0 disables, will attempt reconnect)."
    )
    (
        "manual.expiration_minutes",
        setting<uint32_t>(&configured.network.manual.expiration_minutes),
        "The age limit for any connection, defaults to {} (0 disables, will attempt reconnect)."
    )
    (
        "manual.minimum_buffer",
        setting<uint32_t>(&configured.network.manual.minimum_buffer),
        "The minimum retained read buffer size, defaults to {}."
    )
    (
        "manual.maximum_backlog",
        setting<uint32_t>(&configured.network.manual.maximum_backlog),
        "The maximum write backlog of a channel, defaults to {}."
    )
    (
        "manual.maximum_request",
        setting<uint32_t>(&configured.network.manual.maximum_request),
        "The maximum allowed request size, defaults to {}."
    )
    (
        "manual.peer",
        setting<network::config::endpoints>(&configured.network.manual.peers),
        "A persistent peer node, multiple allowed."
    )
    (
        "manual.request_mempool",
        setting<bool>(&configured.network.manual.request_mempool),
        "Request the memory pool of manual peers once relaying, defaults to {}."
    )
    (
        "manual.username",
        setting<std::string>(&configured.network.manual.username),
        "The socks5 proxy username (optional)."
    )
    (
        "manual.password",
        secret<std::string>(&configured.network.manual.password),
        "The socks5 proxy password (optional)."
    )
    (
        "manual.socks",
        setting<config::endpoint>(&configured.network.manual.socks),
        "The socks5 proxy endpoint (port required)."
    )

    /* [prefix] */
    (
        "prefix.p2kh",
        setting<uint8_t>(&configured.bitcoin.prefix.p2kh),
        "The pay-to-public-key-hash address prefix, defaults to {}."
    )
    (
        "prefix.p2sh",
        setting<uint8_t>(&configured.bitcoin.prefix.p2sh),
        "The pay-to-script-hash address prefix, defaults to {}."
    )
    (
        "prefix.wif",
        setting<uint8_t>(&configured.bitcoin.prefix.wif),
        "The wallet import format prefix, defaults to {}."
    )
    (
        "prefix.witness",
        setting<std::string>(&configured.bitcoin.prefix.p2w),
        "The witness address prefix, defaults to {}."
    )
    (
        "prefix.silent",
        setting<std::string>(&configured.bitcoin.prefix.sp),
        "The silent payment address prefix, defaults to {}."
    )
    (
        "prefix.silent_scan",
        setting<std::string>(&configured.bitcoin.prefix.sp_scan),
        "The silent payment scan key prefix, defaults to {}."
    )
    (
        "prefix.silent_spend",
        setting<std::string>(&configured.bitcoin.prefix.sp_spend),
        "The silent payment spend key prefix, defaults to {}."
    )
    (
        "prefix.hd_private",
        setting<uint32_t>(&configured.bitcoin.prefix.hd.prv),
        "The extended private key prefix, defaults to {}."
    )
    (
        "prefix.hd_public",
        setting<uint32_t>(&configured.bitcoin.prefix.hd.pub),
        "The extended public key prefix, defaults to {}."
    )

    /* [wallet] */
    (
        "wallet.donate_address",
        setting<std::string>(&configured.server.wallet.donate_address_),
        "The donation payment address of the node."
    )
    (
        "wallet.donate_name",
        setting<std::string>(&configured.server.wallet.donate_name),
        "The donation name of the node."
    )
    (
        "wallet.donate_message",
        setting<std::string>(&configured.server.wallet.donate_message),
        "The donation message of the node."
    )
    (
        "wallet.account",
        setting<std::vector<std::string>>(&configured.server.wallet.accounts_),
        "An account descriptor of the admin wallet, multiple allowed."
    )
    (
        "wallet.faucet_private_key",
        secret<std::string>(&configured.server.wallet.faucet_private_key_),
        "The key (wif) of the faucet, paying claims from the unspent outputs of its witness key hash address (a hot wallet), optional."
    )
    (
        "wallet.faucet_amount",
        setting<uint64_t>(&configured.server.wallet.faucet_amount),
        "The satoshis paid by a faucet claim, defaults to {}."
    )
    (
        "wallet.faucet_fee_rate",
        setting<double>(&configured.server.wallet.faucet_fee_rate),
        "The fee rate of a faucet payment in satoshis per virtual byte, defaults to {}."
    )
    (
        "wallet.faucet_cooldown_minutes",
        setting<uint32_t>(&configured.server.wallet.faucet_cooldown_minutes),
        "The minutes between faucet claims of a client or address, defaults to {} (0 disables)."
    )
    (
        "wallet.faucet_daily_limit",
        setting<uint64_t>(&configured.server.wallet.faucet_daily_limit),
        "The satoshis paid by the faucet within a day at most, defaults to {} (0 is unlimited)."
    )

    /* [signet] */
    (
        "signet.key",
        setting<std::vector<std::string>>(&configured.server.signet.keys_),
        "A key (wif) of the signet challenge, signing stratum blocks, multiple allowed."
    )

    /* [accounting] */
    (
        "accounting.bind",
        setting<network::config::authorities>(&configured.server.accounting.binds),
        "IP address to bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "accounting.safe",
        setting<network::config::authorities>(&configured.server.accounting.safes),
        "IP address to secure bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "accounting.cert_auth",
        setting<config::path>(&configured.server.accounting.cert_auth),
        "The trusted client certificate directory (*.PEM), enables client authentication."
    )
    (
        "accounting.cert_path",
        setting<config::path>(&configured.server.accounting.cert_path),
        "The path to the server certificate file (.PEM), defaults to {}."
    )
    (
        "accounting.key_path",
        setting<config::path>(&configured.server.accounting.key_path),
        "The path to the server private key file (.PEM), defaults to {}."
    )
    (
        "accounting.key_pass",
        secret<std::string>(&configured.server.accounting.key_pass),
        "The password to decrypt the server private key file (.PEM), optional."
    )
    (
        "accounting.address_connections",
        setting<uint16_t>(&configured.server.accounting.address_connections),
        "The maximum number of connections per address, defaults to {} (unlimited)."
    )
    (
        "accounting.connections",
        setting<uint16_t>(&configured.server.accounting.connections),
        "The required maximum number of connections, defaults to {}."
    )
    (
        "accounting.maximum_backlog",
        setting<uint32_t>(&configured.server.accounting.maximum_backlog),
        "The maximum write backlog of a channel, defaults to {}."
    )
    (
        "accounting.host",
        setting<network::config::endpoints>(&configured.server.accounting.hosts),
        "The host name (http verification), multiple allowed, defaults to {} (disabled)."
    )
    (
        "accounting.origin",
        setting<network::config::endpoints>(&configured.server.accounting.origins),
        "The allowed origin (see CORS), multiple allowed, defaults to {} (disabled)."
    )

    /* [admin] */
    (
        "admin.bind",
        setting<network::config::authorities>(&configured.server.admin.binds),
        "IP address to bind, multiple allowed, defaults to {} (loopback)."
    )
    (
        "admin.safe",
        setting<network::config::authorities>(&configured.server.admin.safes),
        "IP address to secure bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "admin.cert_auth",
        setting<config::path>(&configured.server.admin.cert_auth),
        "The trusted client certificate directory (*.PEM), enables client authentication."
    )
    (
        "admin.cert_path",
        setting<config::path>(&configured.server.admin.cert_path),
        "The path to the server certificate file (.PEM), defaults to {}."
    )
    (
        "admin.key_path",
        setting<config::path>(&configured.server.admin.key_path),
        "The path to the server private key file (.PEM), defaults to {}."
    )
    (
        "admin.key_pass",
        secret<std::string>(&configured.server.admin.key_pass),
        "The password to decrypt the server private key file (.PEM), optional."
    )
    (
        "admin.advertise",
        setting<system::config::urls>(&configured.server.admin.advertise),
        "The public [http|https://]host[:port] url, ws on its port, multiple allowed, defaults to {} (none)."
    )
    (
        "admin.credential",
        secret<network::config::credentials>(&configured.server.admin.credentials),
        "The 'username:password[:method,...]' authorization (not secure), multiple allowed."
    )
    (
        "admin.authorize_timeout_seconds",
        setting<uint32_t>(&configured.server.admin.authorize_timeout_seconds),
        "The seconds to authorize a connection if required, defaults to {} (0 is unlimited)."
    )
    (
        "admin.address_connections",
        setting<uint16_t>(&configured.server.admin.address_connections),
        "The maximum number of connections per address, defaults to {} (unlimited)."
    )
    (
        "admin.connections",
        setting<uint16_t>(&configured.server.admin.connections),
        "The required maximum number of connections, defaults to {}."
    )
    (
        "admin.rate_limit",
        setting<uint32_t>(&configured.server.admin.rate_limit),
        "The send rate limit in bytes per second, defaults to {} (network controls)."
    )
    (
        "admin.connect_timeout_seconds",
        setting<uint32_t>(&configured.server.admin.connect_timeout_seconds),
        "The time limit for connection establishment, defaults to {} (network controls)."
    )
    (
        "admin.inactivity_minutes",
        setting<uint32_t>(&configured.server.admin.inactivity_minutes),
        "The idle timeout (http keep-alive), defaults to {}."
    )
    (
        "admin.expiration_minutes",
        setting<uint32_t>(&configured.server.admin.expiration_minutes),
        "The maximum connection duration, defaults to {}."
    )
    (
        "admin.minimum_buffer",
        setting<uint32_t>(&configured.server.admin.minimum_buffer),
        "The minimum retained read buffer size, defaults to {}."
    )
    (
        "admin.maximum_backlog",
        setting<uint32_t>(&configured.server.admin.maximum_backlog),
        "The maximum write backlog of a channel, defaults to {}."
    )
    (
        "admin.maximum_buffer",
        setting<uint32_t>(&configured.server.admin.maximum_buffer),
        "The maximum json response buffer size, defaults to {}."
    )
    (
        "admin.maximum_request",
        setting<uint32_t>(&configured.server.admin.maximum_request),
        "The maximum allowed request size, defaults to {}."
    )
    (
        "admin.server",
        setting<std::string>(&configured.server.admin.server),
        "The server name (http header), defaults to {}."
    )
    (
        "admin.host",
        setting<network::config::endpoints>(&configured.server.admin.hosts),
        "The host name (http verification), multiple allowed, defaults to {} (disabled)."
    )
    (
        "admin.origin",
        setting<network::config::endpoints>(&configured.server.admin.origins),
        "The allowed origin (see CORS), multiple allowed, defaults to {} (disabled)."
    )
    (
        "admin.allow_opaque_origin",
        setting<bool>(&configured.server.admin.allow_opaque_origin),
        "Allow requests from opaque origin (see CORS), defaults to {}."
    )
    (
        "admin.compression",
        setting<bool>(&configured.server.admin.compression),
        "Compress response bodies as accepted by the request (gzip, deflate), defaults to {}."
    )
    (
        "admin.default",
        setting<std::string>(&configured.server.admin.default_),
        "The path of the default source page, defaults to {}."
    )
    (
        "admin.maximum_history",
        setting<uint32_t>(&configured.server.admin.maximum_history),
        "The maximum number of address history entries, defaults to {} (0 disables)."
    )
    (
        "admin.maximum_subscriptions",
        setting<uint32_t>(&configured.server.admin.maximum_subscriptions),
        "The maximum address subscriptions per connection, defaults to {}."
    )

    /* [native] */
    (
        "native.bind",
        setting<network::config::authorities>(&configured.server.native.binds),
        "IP address to bind, multiple allowed, defaults to {} (loopback)."
    )
    (
        "native.safe",
        setting<network::config::authorities>(&configured.server.native.safes),
        "IP address to secure bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "native.cert_auth",
        setting<config::path>(&configured.server.native.cert_auth),
        "The trusted client certificate directory (*.PEM), enables client authentication."
    )
    (
        "native.cert_path",
        setting<config::path>(&configured.server.native.cert_path),
        "The path to the server certificate file (.PEM), defaults to {}."
    )
    (
        "native.key_path",
        setting<config::path>(&configured.server.native.key_path),
        "The path to the server private key file (.PEM), defaults to {}."
    )
    (
        "native.key_pass",
        secret<std::string>(&configured.server.native.key_pass),
        "The password to decrypt the server private key file (.PEM), optional."
    )
    (
        "native.advertise",
        setting<system::config::urls>(&configured.server.native.advertise),
        "The public [http|https://]host[:port] url, ws on its port, multiple allowed, defaults to {}."
    )
    (
        "native.credential",
        secret<network::config::credentials>(&configured.server.native.credentials),
        "The 'username:password[:method,...]' authorization (not secure), multiple allowed."
    )
    (
        "native.authorize_timeout_seconds",
        setting<uint32_t>(&configured.server.native.authorize_timeout_seconds),
        "The seconds to authorize a connection if required, defaults to {} (0 is unlimited)."
    )
    (
        "native.address_connections",
        setting<uint16_t>(&configured.server.native.address_connections),
        "The maximum number of connections per address, defaults to {} (unlimited)."
    )
    (
        "native.connections",
        setting<uint16_t>(&configured.server.native.connections),
        "The required maximum number of connections, defaults to {}."
    )
    (
        "native.rate_limit",
        setting<uint32_t>(&configured.server.native.rate_limit),
        "The send rate limit in bytes per second, defaults to {} (network controls)."
    )
    (
        "native.connect_timeout_seconds",
        setting<uint32_t>(&configured.server.native.connect_timeout_seconds),
        "The time limit for connection establishment, defaults to {} (network controls)."
    )
    (
        "native.inactivity_minutes",
        setting<uint32_t>(&configured.server.native.inactivity_minutes),
        "The idle timeout (http keep-alive), defaults to {}."
    )
    (
        "native.expiration_minutes",
        setting<uint32_t>(&configured.server.native.expiration_minutes),
        "The maximum connection duration, defaults to {}."
    )
    (
        "native.minimum_buffer",
        setting<uint32_t>(&configured.server.native.minimum_buffer),
        "The minimum retained read buffer size, defaults to {}."
    )
    (
        "native.maximum_backlog",
        setting<uint32_t>(&configured.server.native.maximum_backlog),
        "The maximum write backlog of a channel, defaults to {}."
    )
    (
        "native.maximum_buffer",
        setting<uint32_t>(&configured.server.native.maximum_buffer),
        "The maximum json response buffer size, defaults to {}."
    )
    (
        "native.maximum_request",
        setting<uint32_t>(&configured.server.native.maximum_request),
        "The maximum allowed request size, defaults to {}."
    )
    (
        "native.server",
        setting<std::string>(&configured.server.native.server),
        "The server name (http header), defaults to {}."
    )
    (
        "native.host",
        setting<network::config::endpoints>(&configured.server.native.hosts),
        "The host name (http verification), multiple allowed, defaults to {} (disabled)."
    )
    (
        "native.origin",
        setting<network::config::endpoints>(&configured.server.native.origins),
        "The allowed origin (see CORS), multiple allowed, defaults to {} (disabled)."
    )
    (
        "native.allow_opaque_origin",
        setting<bool>(&configured.server.native.allow_opaque_origin),
        "Allow requests from opaque origin (see CORS), defaults to {}."
    )
    (
        "native.compression",
        setting<bool>(&configured.server.native.compression),
        "Compress response bodies as accepted by the request (gzip, deflate), defaults to {}."
    )
    (
        "native.default",
        setting<std::string>(&configured.server.native.default_),
        "The path of the default source page, defaults to {}."
    )
    (
        "native.websocket",
        setting<bool>(&configured.server.native.websocket),
        "Enable websocket interface, defaults to {}."
    )
    (
        "native.maximum_history",
        setting<uint32_t>(&configured.server.native.maximum_history),
        "The maximum number of address history entries, defaults to {} (0 disables)."
    )
    (
        "native.maximum_subscriptions",
        setting<uint32_t>(&configured.server.native.maximum_subscriptions),
        "The maximum address subscriptions per connection, defaults to {}."
    )
    (
        "native.maximum_gap",
        setting<uint32_t>(&configured.server.native.maximum_gap),
        "The maximum account gap limit, defaults to {}."
    )

    /* [bitcoind] */
    (
        "bitcoind.bind",
        setting<network::config::authorities>(&configured.server.bitcoind.binds),
        "IP address to bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "bitcoind.safe",
        setting<network::config::authorities>(&configured.server.bitcoind.safes),
        "IP address to secure bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "bitcoind.cert_auth",
        setting<config::path>(&configured.server.bitcoind.cert_auth),
        "The trusted client certificate directory (*.PEM), enables client authentication."
    )
    (
        "bitcoind.cert_path",
        setting<config::path>(&configured.server.bitcoind.cert_path),
        "The path to the server certificate file (.PEM), defaults to {}."
    )
    (
        "bitcoind.key_path",
        setting<config::path>(&configured.server.bitcoind.key_path),
        "The path to the server private key file (.PEM), defaults to {}."
    )
    (
        "bitcoind.key_pass",
        secret<std::string>(&configured.server.bitcoind.key_pass),
        "The password to decrypt the server private key file (.PEM), optional."
    )
    (
        "bitcoind.advertise",
        setting<system::config::urls>(&configured.server.bitcoind.advertise),
        "The public [http|https://]host[:port] url, ws on its port, multiple allowed, defaults to {} (none)."
    )
    (
        "bitcoind.credential",
        secret<network::config::credentials>(&configured.server.bitcoind.credentials),
        "The 'username:password[:method,...]' authorization (not secure), multiple allowed."
    )
    (
        "bitcoind.authorize_timeout_seconds",
        setting<uint32_t>(&configured.server.bitcoind.authorize_timeout_seconds),
        "The seconds to authorize a connection if required, defaults to {} (0 is unlimited)."
    )
    (
        "bitcoind.address_connections",
        setting<uint16_t>(&configured.server.bitcoind.address_connections),
        "The maximum number of connections per address, defaults to {} (unlimited)."
    )
    (
        "bitcoind.connections",
        setting<uint16_t>(&configured.server.bitcoind.connections),
        "The required maximum number of connections, defaults to {}."
    )
    (
        "bitcoind.rate_limit",
        setting<uint32_t>(&configured.server.bitcoind.rate_limit),
        "The send rate limit in bytes per second, defaults to {} (network controls)."
    )
    (
        "bitcoind.connect_timeout_seconds",
        setting<uint32_t>(&configured.server.bitcoind.connect_timeout_seconds),
        "The time limit for connection establishment, defaults to {} (network controls)."
    )
    (
        "bitcoind.inactivity_minutes",
        setting<uint32_t>(&configured.server.bitcoind.inactivity_minutes),
        "The idle timeout (http keep-alive), defaults to {}."
    )
    (
        "bitcoind.expiration_minutes",
        setting<uint32_t>(&configured.server.bitcoind.expiration_minutes),
        "The maximum connection duration, defaults to {}."
    )
    (
        "bitcoind.minimum_buffer",
        setting<uint32_t>(&configured.server.bitcoind.minimum_buffer),
        "The minimum retained read buffer size, defaults to {}."
    )
    (
        "bitcoind.maximum_backlog",
        setting<uint32_t>(&configured.server.bitcoind.maximum_backlog),
        "The maximum write backlog of a channel, defaults to {}."
    )
    (
        "bitcoind.maximum_buffer",
        setting<uint32_t>(&configured.server.bitcoind.maximum_buffer),
        "The maximum json response buffer size, defaults to {}."
    )
    (
        "bitcoind.maximum_request",
        setting<uint32_t>(&configured.server.bitcoind.maximum_request),
        "The maximum allowed request size, defaults to {}."
    )
    (
        "bitcoind.server",
        setting<std::string>(&configured.server.bitcoind.server),
        "The server name (http header), defaults to {}."
    )
    (
        "bitcoind.protocol_minimum",
        setting<uint32_t>(&configured.server.bitcoind.protocol_minimum),
        "The minimum interface version (bitcoind version encoding), defaults to {}."
    )
    (
        "bitcoind.protocol_maximum",
        setting<uint32_t>(&configured.server.bitcoind.protocol_maximum),
        "The maximum interface version (bitcoind version encoding), defaults to {}."
    )
    (
        "bitcoind.host",
        setting<network::config::endpoints>(&configured.server.bitcoind.hosts),
        "The host name (http verification), multiple allowed, defaults to {} (disabled)."
    )
    (
        "bitcoind.origin",
        setting<network::config::endpoints>(&configured.server.bitcoind.origins),
        "The allowed origin (see CORS), multiple allowed, defaults to {} (disabled)."
    )
    (
        "bitcoind.allow_opaque_origin",
        setting<bool>(&configured.server.bitcoind.allow_opaque_origin),
        "Allow requests from opaque origin (see CORS), defaults to {}."
    )
    (
        "bitcoind.compression",
        setting<bool>(&configured.server.bitcoind.compression),
        "Compress response bodies as accepted by the request (gzip, deflate), defaults to {}."
    )
    (
        "bitcoind.enable_utxo",
        setting<bool>(&configured.server.bitcoind.enable_utxo),
        "Enable utxo set queries, disabling connection timeouts, defaults to {}."
    )
    (
        "bitcoind.maximum_history",
        setting<uint32_t>(&configured.server.bitcoind.maximum_history),
        "The maximum number of address history entries, defaults to {} (0 disables)."
    )
    (
        "bitcoind.conflicts",
        setting<bool>(&configured.server.bitcoind.conflicts),
        "Present conflicting unconfirmed transactions together, defaults to {}."
    )
    (
        "bitcoind.balance",
        setting<server::balance_outcome>(&configured.server.bitcoind.balance),
        ("The conflict outcome of balances, and of address results without conflicts (" +
            server::balance_outcome::names() + "), defaults to {}.").c_str()
    )

    /* [zmq] */
    (
        "zmq.bind",
        setting<network::config::authorities>(&configured.server.zmq.binds),
        "IP address to bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "zmq.safe",
        setting<network::config::authorities>(&configured.server.zmq.safes),
        "IP address to secure (CurveZMQ) bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "zmq.cert",
        setting<std::vector<config::base85>>(&configured.server.zmq.certs),
        "The Z85 encoded public key of an authorized client, multiple allowed, defaults to {} (all)."
    )
    (
        "zmq.address_connections",
        setting<uint16_t>(&configured.server.zmq.address_connections),
        "The maximum number of connections per address, defaults to {} (unlimited)."
    )
    (
        "zmq.connections",
        setting<uint16_t>(&configured.server.zmq.connections),
        "The required maximum number of connections, defaults to {}."
    )
    (
        "zmq.rate_limit",
        setting<uint32_t>(&configured.server.zmq.rate_limit),
        "The send rate limit in bytes per second, defaults to {} (network controls)."
    )
    (
        "zmq.connect_timeout_seconds",
        setting<uint32_t>(&configured.server.zmq.connect_timeout_seconds),
        "The time limit for connection establishment, defaults to {} (network controls)."
    )
    (
        "zmq.minimum_buffer",
        setting<uint32_t>(&configured.server.zmq.minimum_buffer),
        "The minimum retained read buffer size, defaults to {}."
    )
    (
        "zmq.maximum_backlog",
        setting<uint32_t>(&configured.server.zmq.maximum_backlog),
        "The maximum write backlog of a channel, defaults to {}."
    )
    (
        "zmq.maximum_request",
        setting<uint32_t>(&configured.server.zmq.maximum_request),
        "The maximum allowed request size, defaults to {}."
    )
    (
        "zmq.maximum_subscriptions",
        setting<uint32_t>(&configured.server.zmq.maximum_subscriptions),
        "The maximum topic subscriptions per connection, defaults to {}."
    )
    (
        "zmq.key",
        secret<config::base85>(&configured.server.zmq.key),
        "The Z85 encoded CurveZMQ server secret key, defaults to none (unencrypted)."
    )

    /* [statsd] */
    (
        "statsd.client",
        setting<network::config::endpoints>(&configured.server.statsd.clients),
        "A statsd client endpoint to send metrics, multiple allowed, defaults to {} (disabled)."
    )
    (
        "statsd.bind",
        setting<network::config::authorities>(&configured.server.statsd.binds),
        "IP address to bind for sending, multiple allowed, defaults to {} (any)."
    )
    (
        "statsd.interval_seconds",
        setting<uint16_t>(&configured.server.statsd.interval_seconds),
        "Seconds between sends, at least metrics.diagnostics_seconds, defaults to {}."
    )
    (
        "statsd.prefix",
        setting<std::string>(&configured.server.statsd.prefix),
        "Segment prepended to each metric name, defaults to empty (none)."
    )
    (
        "statsd.maximum_backlog",
        setting<uint32_t>(&configured.server.statsd.maximum_backlog),
        "The maximum bytes queued for sending, defaults to {}."
    )

    /* [btcd] */
    (
        "btcd.bind",
        setting<network::config::authorities>(&configured.server.btcd.binds),
        "IP address to bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "btcd.safe",
        setting<network::config::authorities>(&configured.server.btcd.safes),
        "IP address to secure bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "btcd.cert_auth",
        setting<config::path>(&configured.server.btcd.cert_auth),
        "The trusted client certificate directory (*.PEM), enables client authentication."
    )
    (
        "btcd.cert_path",
        setting<config::path>(&configured.server.btcd.cert_path),
        "The path to the server certificate file (.PEM), defaults to {}."
    )
    (
        "btcd.key_path",
        setting<config::path>(&configured.server.btcd.key_path),
        "The path to the server private key file (.PEM), defaults to {}."
    )
    (
        "btcd.key_pass",
        secret<std::string>(&configured.server.btcd.key_pass),
        "The password to decrypt the server private key file (.PEM), optional."
    )
    (
        "btcd.advertise",
        setting<system::config::urls>(&configured.server.btcd.advertise),
        "The public [http|https://]host[:port] url, ws on its port, multiple allowed, defaults to {} (none)."
    )
    (
        "btcd.credential",
        secret<network::config::credentials>(&configured.server.btcd.credentials),
        "The 'username:password[:method,...]' authorization (not secure), multiple allowed."
    )
    (
        "btcd.authorize_timeout_seconds",
        setting<uint32_t>(&configured.server.btcd.authorize_timeout_seconds),
        "The seconds to authorize a connection if required, defaults to {} (0 is unlimited)."
    )
    (
        "btcd.address_connections",
        setting<uint16_t>(&configured.server.btcd.address_connections),
        "The maximum number of connections per address, defaults to {} (unlimited)."
    )
    (
        "btcd.connections",
        setting<uint16_t>(&configured.server.btcd.connections),
        "The required maximum number of connections, defaults to {}."
    )
    (
        "btcd.rate_limit",
        setting<uint32_t>(&configured.server.btcd.rate_limit),
        "The send rate limit in bytes per second, defaults to {} (network controls)."
    )
    (
        "btcd.connect_timeout_seconds",
        setting<uint32_t>(&configured.server.btcd.connect_timeout_seconds),
        "The time limit for connection establishment, defaults to {} (network controls)."
    )
    (
        "btcd.inactivity_minutes",
        setting<uint32_t>(&configured.server.btcd.inactivity_minutes),
        "The idle timeout (http/ws keep-alive), defaults to {}."
    )
    (
        "btcd.expiration_minutes",
        setting<uint32_t>(&configured.server.btcd.expiration_minutes),
        "The maximum connection duration, defaults to {}."
    )
    (
        "btcd.minimum_buffer",
        setting<uint32_t>(&configured.server.btcd.minimum_buffer),
        "The minimum retained read buffer size, defaults to {}."
    )
    (
        "btcd.maximum_backlog",
        setting<uint32_t>(&configured.server.btcd.maximum_backlog),
        "The maximum write backlog of a channel, defaults to {}."
    )
    (
        "btcd.maximum_buffer",
        setting<uint32_t>(&configured.server.btcd.maximum_buffer),
        "The maximum json response buffer size, defaults to {}."
    )
    (
        "btcd.maximum_request",
        setting<uint32_t>(&configured.server.btcd.maximum_request),
        "The maximum allowed request size, defaults to {}."
    )
    (
        "btcd.server",
        setting<std::string>(&configured.server.btcd.server),
        "The server name (http header), defaults to {}."
    )
    (
        "btcd.maximum_filters",
        setting<uint32_t>(&configured.server.btcd.maximum_filters),
        "The maximum number of loadtxfilter watches, defaults to {}."
    )
    (
        "btcd.maximum_history",
        setting<uint32_t>(&configured.server.btcd.maximum_history),
        "The maximum number of address history entries, defaults to {} (0 disables)."
    )
    (
        "btcd.conflicts",
        setting<bool>(&configured.server.btcd.conflicts),
        "Present conflicting unconfirmed transactions together, defaults to {}."
    )
    (
        "btcd.balance",
        setting<server::balance_outcome>(&configured.server.btcd.balance),
        ("The conflict outcome of balances, and of address results without conflicts (" +
            server::balance_outcome::names() + "), defaults to {}.").c_str()
    )
    (
        "btcd.host",
        setting<network::config::endpoints>(&configured.server.btcd.hosts),
        "The host name (http verification), multiple allowed, defaults to {} (disabled)."
    )
    (
        "btcd.origin",
        setting<network::config::endpoints>(&configured.server.btcd.origins),
        "The allowed origin (see CORS), multiple allowed, defaults to {} (disabled)."
    )
    (
        "btcd.allow_opaque_origin",
        setting<bool>(&configured.server.btcd.allow_opaque_origin),
        "Allow requests from opaque origin (see CORS), defaults to {}."
    )
    (
        "btcd.compression",
        setting<bool>(&configured.server.btcd.compression),
        "Compress response bodies as accepted by the request (gzip, deflate), defaults to {}."
    )
    (
        "btcd.enable_utxo",
        setting<bool>(&configured.server.btcd.enable_utxo),
        "Enable utxo set queries, disabling connection timeouts, defaults to {}."
    )

    /* [electrum] */
    (
        "electrum.bind",
        setting<network::config::authorities>(&configured.server.electrum.binds),
        "IP address to bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "electrum.safe",
        setting<network::config::authorities>(&configured.server.electrum.safes),
        "IP address to secure bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "electrum.cert_auth",
        setting<config::path>(&configured.server.electrum.cert_auth),
        "The trusted client certificate directory (*.PEM), enables client authentication."
    )
    (
        "electrum.cert_path",
        setting<config::path>(&configured.server.electrum.cert_path),
        "The path to the server certificate file (.PEM), defaults to {}."
    )
    (
        "electrum.key_path",
        setting<config::path>(&configured.server.electrum.key_path),
        "The path to the server private key file (.PEM), defaults to {}."
    )
    (
        "electrum.key_pass",
        secret<std::string>(&configured.server.electrum.key_pass),
        "The password to decrypt the server private key file (.PEM), optional."
    )
    (
        "electrum.advertise",
        setting<system::config::urls>(&configured.server.electrum.advertise),
        "The public [http|https://]host[:port] url, ws on its port, multiple allowed, defaults to {} (none)."
    )
    (
        "electrum.credential",
        secret<network::config::credentials>(&configured.server.electrum.credentials),
        "The 'username:password[:method,...]' authorization (not secure), multiple allowed."
    )
    (
        "electrum.host",
        setting<network::config::endpoints>(&configured.server.electrum.hosts),
        "The host name (http verification), multiple allowed, defaults to {} (disabled)."
    )
    (
        "electrum.origin",
        setting<network::config::endpoints>(&configured.server.electrum.origins),
        "The allowed origin (see CORS), multiple allowed, defaults to {} (disabled)."
    )
    (
        "electrum.allow_opaque_origin",
        setting<bool>(&configured.server.electrum.allow_opaque_origin),
        "Allow requests from opaque origin (see CORS), defaults to {}."
    )
    (
        "electrum.compression",
        setting<bool>(&configured.server.electrum.compression),
        "Compress http response bodies as accepted by the request (gzip, deflate), defaults to {}."
    )
    (
        "electrum.authorize_timeout_seconds",
        setting<uint32_t>(&configured.server.electrum.authorize_timeout_seconds),
        "The seconds to authorize a connection if required, defaults to {} (0 is unlimited)."
    )
    (
        "electrum.address_connections",
        setting<uint16_t>(&configured.server.electrum.address_connections),
        "The maximum number of connections per address, defaults to {} (unlimited)."
    )
    (
        "electrum.connections",
        setting<uint16_t>(&configured.server.electrum.connections),
        "The required maximum number of connections, defaults to {}."
    )
    (
        "electrum.rate_limit",
        setting<uint32_t>(&configured.server.electrum.rate_limit),
        "The send rate limit in bytes per second, defaults to {} (network controls)."
    )
    (
        "electrum.connect_timeout_seconds",
        setting<uint32_t>(&configured.server.electrum.connect_timeout_seconds),
        "The time limit for connection establishment, defaults to {} (network controls)."
    )
    (
        "electrum.inactivity_minutes",
        setting<uint32_t>(&configured.server.electrum.inactivity_minutes),
        "The idle timeout (http keep-alive), defaults to {}."
    )
    (
        "electrum.expiration_minutes",
        setting<uint32_t>(&configured.server.electrum.expiration_minutes),
        "The maximum connection duration, defaults to {}."
    )
    (
        "electrum.minimum_buffer",
        setting<uint32_t>(&configured.server.electrum.minimum_buffer),
        "The minimum retained read buffer size, defaults to {}."
    )
    (
        "electrum.maximum_backlog",
        setting<uint32_t>(&configured.server.electrum.maximum_backlog),
        "The maximum write backlog of a channel, defaults to {}."
    )
    (
        "electrum.maximum_buffer",
        setting<uint32_t>(&configured.server.electrum.maximum_buffer),
        "The maximum json response buffer size, defaults to {}."
    )
    (
        "electrum.maximum_request",
        setting<uint32_t>(&configured.server.electrum.maximum_request),
        "The maximum allowed request size, defaults to {}."
    )
    (
        "electrum.maximum_headers",
        setting<uint32_t>(&configured.server.electrum.maximum_headers),
        "The maximum allowed headers returned per request, defaults to {}."
    )
    (
        "electrum.maximum_history",
        setting<uint32_t>(&configured.server.electrum.maximum_history),
        "The maximum number of address history entries upon one subscription, defaults to {} (0 disables)."
    )
    (
        "electrum.conflicts",
        setting<bool>(&configured.server.electrum.conflicts),
        "Present conflicting unconfirmed transactions together, defaults to {}."
    )
    (
        "electrum.balance",
        setting<server::balance_outcome>(&configured.server.electrum.balance),
        ("The conflict outcome of balances, and of address results without conflicts (" +
            server::balance_outcome::names() + "), defaults to {}.").c_str()
    )
    (
        "electrum.maximum_subscriptions",
        setting<uint32_t>(&configured.server.electrum.maximum_subscriptions),
        "The maximum allowed address subscriptions per channel, defaults to {}."
    )
    (
        "electrum.handshake_timeout_seconds",
        setting<uint32_t>(&configured.server.electrum.handshake_timeout_seconds),
        "The seconds to send a required server.version, defaults to {} (0 is unlimited)."
    )
    (
        "electrum.ping_interval_seconds",
        setting<uint32_t>(&configured.server.electrum.ping_interval_seconds),
        "The seconds between unrequested pings, defaults to {} (disabled)."
    )
    (
        "electrum.ping_size",
        setting<uint32_t>(&configured.server.electrum.ping_size),
        "The hex characters of unrequested ping data, defaults to {}."
    )
    (
        "electrum.protocol_minimum",
        setting<version>(&configured.server.electrum.protocol_minimum),
        "Minimum protocol version, defaults to {}."
    )
    (
        "electrum.protocol_maximum",
        setting<version>(&configured.server.electrum.protocol_maximum),
        "Maximum protocol version, defaults to {}."
    )
    (
        "electrum.server_name",
        setting<std::string>(&configured.server.electrum.server_name),
        "String returned by server.version, defaults to {}."
    )
    (
        "electrum.banner_message",
        setting<std::string>(&configured.server.electrum.banner_message),
        "String returned by server.banner, defaults to {}."
    )
    (
        "electrum.self_bind",
        setting<network::config::endpoints>(&configured.server.electrum.self_binds),
        "Advertised host:port at which this server can be reached (defaults to {})."
    )
    (
        "electrum.self_safe",
        setting<network::config::endpoints>(&configured.server.electrum.self_safes),
        "Advertised secure host:port at which this server can be reached (defaults to {})."
    )
    (
        "electrum.more_bind",
        setting<network::config::endpoints>(&configured.server.electrum.more_binds),
        "Advertised host:port at which another server can be reached (defaults to {})."
    )
    (
        "electrum.more_safe",
        setting<network::config::endpoints>(&configured.server.electrum.more_safes),
        "Advertised secure host:port at which another server can be reached (defaults to {})."
    )

    /* [sparrow] */
    (
        "sparrow.bind",
        setting<network::config::authorities>(&configured.server.sparrow.binds),
        "IP address to bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "sparrow.safe",
        setting<network::config::authorities>(&configured.server.sparrow.safes),
        "IP address to secure bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "sparrow.cert_auth",
        setting<config::path>(&configured.server.sparrow.cert_auth),
        "The trusted client certificate directory (*.PEM), enables client authentication."
    )
    (
        "sparrow.cert_path",
        setting<config::path>(&configured.server.sparrow.cert_path),
        "The path to the server certificate file (.PEM), defaults to {}."
    )
    (
        "sparrow.key_path",
        setting<config::path>(&configured.server.sparrow.key_path),
        "The path to the server private key file (.PEM), defaults to {}."
    )
    (
        "sparrow.key_pass",
        secret<std::string>(&configured.server.sparrow.key_pass),
        "The password to decrypt the server private key file (.PEM), optional."
    )
    (
        "sparrow.advertise",
        setting<system::config::urls>(&configured.server.sparrow.advertise),
        "The public [http|https://]host[:port] url, ws on its port, multiple allowed, defaults to {} (none)."
    )
    (
        "sparrow.credential",
        secret<network::config::credentials>(&configured.server.sparrow.credentials),
        "The 'username:password[:method,...]' authorization (not secure), multiple allowed."
    )
    (
        "sparrow.host",
        setting<network::config::endpoints>(&configured.server.sparrow.hosts),
        "The host name (http verification), multiple allowed, defaults to {} (disabled)."
    )
    (
        "sparrow.origin",
        setting<network::config::endpoints>(&configured.server.sparrow.origins),
        "The allowed origin (see CORS), multiple allowed, defaults to {} (disabled)."
    )
    (
        "sparrow.allow_opaque_origin",
        setting<bool>(&configured.server.sparrow.allow_opaque_origin),
        "Allow requests from opaque origin (see CORS), defaults to {}."
    )
    (
        "sparrow.compression",
        setting<bool>(&configured.server.sparrow.compression),
        "Compress http response bodies as accepted by the request (gzip, deflate), defaults to {}."
    )
    (
        "sparrow.authorize_timeout_seconds",
        setting<uint32_t>(&configured.server.sparrow.authorize_timeout_seconds),
        "The seconds to authorize a connection if required, defaults to {} (0 is unlimited)."
    )
    (
        "sparrow.address_connections",
        setting<uint16_t>(&configured.server.sparrow.address_connections),
        "The maximum number of connections per address, defaults to {} (unlimited)."
    )
    (
        "sparrow.connections",
        setting<uint16_t>(&configured.server.sparrow.connections),
        "The required maximum number of connections, defaults to {}."
    )
    (
        "sparrow.rate_limit",
        setting<uint32_t>(&configured.server.sparrow.rate_limit),
        "The send rate limit in bytes per second, defaults to {} (network controls)."
    )
    (
        "sparrow.connect_timeout_seconds",
        setting<uint32_t>(&configured.server.sparrow.connect_timeout_seconds),
        "The time limit for connection establishment, defaults to {} (network controls)."
    )
    (
        "sparrow.inactivity_minutes",
        setting<uint32_t>(&configured.server.sparrow.inactivity_minutes),
        "The idle timeout (http keep-alive), defaults to {}."
    )
    (
        "sparrow.expiration_minutes",
        setting<uint32_t>(&configured.server.sparrow.expiration_minutes),
        "The maximum connection duration, defaults to {}."
    )
    (
        "sparrow.minimum_buffer",
        setting<uint32_t>(&configured.server.sparrow.minimum_buffer),
        "The minimum retained read buffer size, defaults to {}."
    )
    (
        "sparrow.maximum_backlog",
        setting<uint32_t>(&configured.server.sparrow.maximum_backlog),
        "The maximum write backlog of a channel, defaults to {}."
    )
    (
        "sparrow.maximum_buffer",
        setting<uint32_t>(&configured.server.sparrow.maximum_buffer),
        "The maximum json response buffer size, defaults to {}."
    )
    (
        "sparrow.maximum_request",
        setting<uint32_t>(&configured.server.sparrow.maximum_request),
        "The maximum allowed request size, defaults to {}."
    )
    (
        "sparrow.maximum_headers",
        setting<uint32_t>(&configured.server.sparrow.maximum_headers),
        "The maximum allowed headers returned per request, defaults to {}."
    )
    (
        "sparrow.maximum_history",
        setting<uint32_t>(&configured.server.sparrow.maximum_history),
        "The maximum number of address history entries upon one subscription, defaults to {} (0 disables)."
    )
    (
        "sparrow.conflicts",
        setting<bool>(&configured.server.sparrow.conflicts),
        "Present conflicting unconfirmed transactions together, defaults to {}."
    )
    (
        "sparrow.balance",
        setting<server::balance_outcome>(&configured.server.sparrow.balance),
        ("The conflict outcome of balances, and of address results without conflicts (" +
            server::balance_outcome::names() + "), defaults to {}.").c_str()
    )
    (
        "sparrow.maximum_subscriptions",
        setting<uint32_t>(&configured.server.sparrow.maximum_subscriptions),
        "The maximum allowed address subscriptions per channel, defaults to {}."
    )
    (
        "sparrow.maximum_labels",
        setting<uint32_t>(&configured.server.sparrow.maximum_labels),
        "The maximum labels per silent payment subscription, defaults to {}."
    )
    (
        "sparrow.handshake_timeout_seconds",
        setting<uint32_t>(&configured.server.sparrow.handshake_timeout_seconds),
        "The seconds to send a required server.version, defaults to {} (0 is unlimited)."
    )
    (
        "sparrow.ping_interval_seconds",
        setting<uint32_t>(&configured.server.sparrow.ping_interval_seconds),
        "The seconds between unrequested pings, defaults to {} (disabled)."
    )
    (
        "sparrow.ping_size",
        setting<uint32_t>(&configured.server.sparrow.ping_size),
        "The hex characters of unrequested ping data, defaults to {}."
    )
    (
        "sparrow.protocol_minimum",
        setting<version>(&configured.server.sparrow.protocol_minimum),
        "Minimum protocol version, defaults to {}."
    )
    (
        "sparrow.protocol_maximum",
        setting<version>(&configured.server.sparrow.protocol_maximum),
        "Maximum protocol version, defaults to {}."
    )
    (
        "sparrow.server_name",
        setting<std::string>(&configured.server.sparrow.server_name),
        "String returned by server.version, defaults to {}."
    )
    (
        "sparrow.banner_message",
        setting<std::string>(&configured.server.sparrow.banner_message),
        "String returned by server.banner, defaults to {}."
    )
    (
        "sparrow.self_bind",
        setting<network::config::endpoints>(&configured.server.sparrow.self_binds),
        "Advertised host:port at which this server can be reached (defaults to {})."
    )
    (
        "sparrow.self_safe",
        setting<network::config::endpoints>(&configured.server.sparrow.self_safes),
        "Advertised secure host:port at which this server can be reached (defaults to {})."
    )
    (
        "sparrow.more_bind",
        setting<network::config::endpoints>(&configured.server.sparrow.more_binds),
        "Advertised host:port at which another server can be reached (defaults to {})."
    )
    (
        "sparrow.more_safe",
        setting<network::config::endpoints>(&configured.server.sparrow.more_safes),
        "Advertised secure host:port at which another server can be reached (defaults to {})."
    )
    /* [esplora] */
    (
        "esplora.bind",
        setting<network::config::authorities>(&configured.server.esplora.binds),
        "IP address to bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "esplora.safe",
        setting<network::config::authorities>(&configured.server.esplora.safes),
        "IP address to secure bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "esplora.cert_auth",
        setting<config::path>(&configured.server.esplora.cert_auth),
        "The trusted client certificate directory (*.PEM), enables client authentication."
    )
    (
        "esplora.cert_path",
        setting<config::path>(&configured.server.esplora.cert_path),
        "The path to the server certificate file (.PEM), defaults to {}."
    )
    (
        "esplora.key_path",
        setting<config::path>(&configured.server.esplora.key_path),
        "The path to the server private key file (.PEM), defaults to {}."
    )
    (
        "esplora.key_pass",
        secret<std::string>(&configured.server.esplora.key_pass),
        "The password to decrypt the server private key file (.PEM), optional."
    )
    (
        "esplora.advertise",
        setting<system::config::urls>(&configured.server.esplora.advertise),
        "The public [http|https://]host[:port] url, ws on its port, multiple allowed, defaults to {} (none)."
    )
    (
        "esplora.credential",
        secret<network::config::credentials>(&configured.server.esplora.credentials),
        "The 'username:password[:method,...]' authorization (not secure), multiple allowed."
    )
    (
        "esplora.authorize_timeout_seconds",
        setting<uint32_t>(&configured.server.esplora.authorize_timeout_seconds),
        "The seconds to authorize a connection if required, defaults to {} (0 is unlimited)."
    )
    (
        "esplora.address_connections",
        setting<uint16_t>(&configured.server.esplora.address_connections),
        "The maximum number of connections per address, defaults to {} (unlimited)."
    )
    (
        "esplora.connections",
        setting<uint16_t>(&configured.server.esplora.connections),
        "The required maximum number of connections, defaults to {}."
    )
    (
        "esplora.rate_limit",
        setting<uint32_t>(&configured.server.esplora.rate_limit),
        "The send rate limit in bytes per second, defaults to {} (network controls)."
    )
    (
        "esplora.connect_timeout_seconds",
        setting<uint32_t>(&configured.server.esplora.connect_timeout_seconds),
        "The time limit for connection establishment, defaults to {} (network controls)."
    )
    (
        "esplora.inactivity_minutes",
        setting<uint32_t>(&configured.server.esplora.inactivity_minutes),
        "The idle timeout (http keep-alive), defaults to {}."
    )
    (
        "esplora.expiration_minutes",
        setting<uint32_t>(&configured.server.esplora.expiration_minutes),
        "The maximum connection duration, defaults to {}."
    )
    (
        "esplora.minimum_buffer",
        setting<uint32_t>(&configured.server.esplora.minimum_buffer),
        "The minimum retained read buffer size, defaults to {}."
    )
    (
        "esplora.maximum_backlog",
        setting<uint32_t>(&configured.server.esplora.maximum_backlog),
        "The maximum write backlog of a channel, defaults to {}."
    )
    (
        "esplora.maximum_buffer",
        setting<uint32_t>(&configured.server.esplora.maximum_buffer),
        "The maximum json response buffer size, defaults to {}."
    )
    (
        "esplora.maximum_request",
        setting<uint32_t>(&configured.server.esplora.maximum_request),
        "The maximum allowed request size, defaults to {}."
    )
    (
        "esplora.server",
        setting<std::string>(&configured.server.esplora.server),
        "The server name (http header), defaults to {}."
    )
    (
        "esplora.protocol_version",
        setting<uint32_t>(&configured.server.esplora.protocol_version),
        "The interface version (10000 major, 100 minor, patch), defaults to {}."
    )
    (
        "esplora.maximum_history",
        setting<uint32_t>(&configured.server.esplora.maximum_history),
        "The maximum number of address history entries, defaults to {} (0 disables)."
    )
    (
        "esplora.conflicts",
        setting<bool>(&configured.server.esplora.conflicts),
        "Present conflicting unconfirmed transactions together, defaults to {}."
    )
    (
        "esplora.balance",
        setting<server::balance_outcome>(&configured.server.esplora.balance),
        ("The conflict outcome of balances, and of address results without conflicts (" +
            server::balance_outcome::names() + "), defaults to {}.").c_str()
    )
    (
        "esplora.host",
        setting<network::config::endpoints>(&configured.server.esplora.hosts),
        "The host name (http verification), multiple allowed, defaults to {} (disabled)."
    )
    (
        "esplora.origin",
        setting<network::config::endpoints>(&configured.server.esplora.origins),
        "The allowed origin (see CORS), multiple allowed, defaults to {} (disabled)."
    )
    (
        "esplora.allow_opaque_origin",
        setting<bool>(&configured.server.esplora.allow_opaque_origin),
        "Allow requests from opaque origin (see CORS), defaults to {}."
    )
    (
        "esplora.compression",
        setting<bool>(&configured.server.esplora.compression),
        "Compress response bodies as accepted by the request (gzip, deflate), defaults to {}."
    )
    /* [mempool_space] */
    (
        "mempool_space.bind",
        setting<network::config::authorities>(&configured.server.mempool_space.binds),
        "IP address to bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "mempool_space.safe",
        setting<network::config::authorities>(&configured.server.mempool_space.safes),
        "IP address to secure bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "mempool_space.cert_auth",
        setting<config::path>(&configured.server.mempool_space.cert_auth),
        "The trusted client certificate directory (*.PEM), enables client authentication."
    )
    (
        "mempool_space.cert_path",
        setting<config::path>(&configured.server.mempool_space.cert_path),
        "The path to the server certificate file (.PEM), defaults to {}."
    )
    (
        "mempool_space.key_path",
        setting<config::path>(&configured.server.mempool_space.key_path),
        "The path to the server private key file (.PEM), defaults to {}."
    )
    (
        "mempool_space.key_pass",
        secret<std::string>(&configured.server.mempool_space.key_pass),
        "The password to decrypt the server private key file (.PEM), optional."
    )
    (
        "mempool_space.advertise",
        setting<system::config::urls>(&configured.server.mempool_space.advertise),
        "The public [http|https://]host[:port] url, ws on its port, multiple allowed, defaults to {} (none)."
    )
    (
        "mempool_space.credential",
        secret<network::config::credentials>(&configured.server.mempool_space.credentials),
        "The 'username:password[:method,...]' authorization (not secure), multiple allowed."
    )
    (
        "mempool_space.authorize_timeout_seconds",
        setting<uint32_t>(&configured.server.mempool_space.authorize_timeout_seconds),
        "The seconds to authorize a connection if required, defaults to {} (0 is unlimited)."
    )
    (
        "mempool_space.address_connections",
        setting<uint16_t>(&configured.server.mempool_space.address_connections),
        "The maximum number of connections per address, defaults to {} (unlimited)."
    )
    (
        "mempool_space.connections",
        setting<uint16_t>(&configured.server.mempool_space.connections),
        "The required maximum number of connections, defaults to {}."
    )
    (
        "mempool_space.rate_limit",
        setting<uint32_t>(&configured.server.mempool_space.rate_limit),
        "The send rate limit in bytes per second, defaults to {} (network controls)."
    )
    (
        "mempool_space.connect_timeout_seconds",
        setting<uint32_t>(&configured.server.mempool_space.connect_timeout_seconds),
        "The time limit for connection establishment, defaults to {} (network controls)."
    )
    (
        "mempool_space.inactivity_minutes",
        setting<uint32_t>(&configured.server.mempool_space.inactivity_minutes),
        "The idle timeout (http keep-alive), defaults to {}."
    )
    (
        "mempool_space.expiration_minutes",
        setting<uint32_t>(&configured.server.mempool_space.expiration_minutes),
        "The maximum connection duration, defaults to {}."
    )
    (
        "mempool_space.minimum_buffer",
        setting<uint32_t>(&configured.server.mempool_space.minimum_buffer),
        "The minimum retained read buffer size, defaults to {}."
    )
    (
        "mempool_space.maximum_backlog",
        setting<uint32_t>(&configured.server.mempool_space.maximum_backlog),
        "The maximum write backlog of a channel, defaults to {}."
    )
    (
        "mempool_space.maximum_buffer",
        setting<uint32_t>(&configured.server.mempool_space.maximum_buffer),
        "The maximum json response buffer size, defaults to {}."
    )
    (
        "mempool_space.maximum_request",
        setting<uint32_t>(&configured.server.mempool_space.maximum_request),
        "The maximum allowed request size, defaults to {}."
    )
    (
        "mempool_space.server",
        setting<std::string>(&configured.server.mempool_space.server),
        "The server name (http header), defaults to {}."
    )
    (
        "mempool_space.protocol_version",
        setting<uint32_t>(&configured.server.mempool_space.protocol_version),
        "The interface version (10000 major, 100 minor, patch), defaults to {}."
    )
    (
        "mempool_space.maximum_history",
        setting<uint32_t>(&configured.server.mempool_space.maximum_history),
        "The maximum number of address history entries, defaults to {} (0 disables)."
    )
    (
        "mempool_space.conflicts",
        setting<bool>(&configured.server.mempool_space.conflicts),
        "Present conflicting unconfirmed transactions together, defaults to {}."
    )
    (
        "mempool_space.balance",
        setting<server::balance_outcome>(&configured.server.mempool_space.balance),
        ("The conflict outcome of balances, and of address results without conflicts (" +
            server::balance_outcome::names() + "), defaults to {}.").c_str()
    )
    (
        "mempool_space.host",
        setting<network::config::endpoints>(&configured.server.mempool_space.hosts),
        "The host name (http verification), multiple allowed, defaults to {} (disabled)."
    )
    (
        "mempool_space.origin",
        setting<network::config::endpoints>(&configured.server.mempool_space.origins),
        "The allowed origin (see CORS), multiple allowed, defaults to {} (disabled)."
    )
    (
        "mempool_space.allow_opaque_origin",
        setting<bool>(&configured.server.mempool_space.allow_opaque_origin),
        "Allow requests from opaque origin (see CORS), defaults to {}."
    )
    (
        "mempool_space.compression",
        setting<bool>(&configured.server.mempool_space.compression),
        "Compress response bodies as accepted by the request (gzip, deflate), defaults to {}."
    )
    /* [stratum_v1] */
    (
        "stratum_v1.bind",
        setting<network::config::authorities>(&configured.server.stratum_v1.binds),
        "IP address to bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "stratum_v1.safe",
        setting<network::config::authorities>(&configured.server.stratum_v1.safes),
        "IP address to secure bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "stratum_v1.cert_auth",
        setting<config::path>(&configured.server.stratum_v1.cert_auth),
        "The trusted client certificate directory (*.PEM), enables client authentication."
    )
    (
        "stratum_v1.cert_path",
        setting<config::path>(&configured.server.stratum_v1.cert_path),
        "The path to the server certificate file (.PEM), defaults to {}."
    )
    (
        "stratum_v1.key_path",
        setting<config::path>(&configured.server.stratum_v1.key_path),
        "The path to the server private key file (.PEM), defaults to {}."
    )
    (
        "stratum_v1.key_pass",
        secret<std::string>(&configured.server.stratum_v1.key_pass),
        "The password to decrypt the server private key file (.PEM), optional."
    )
    (
        "stratum_v1.advertise",
        setting<system::config::urls>(&configured.server.stratum_v1.advertise),
        "The public [http|https://]host[:port] url, ws on its port, multiple allowed, defaults to {} (none)."
    )
    (
        "stratum_v1.credential",
        secret<network::config::credentials>(&configured.server.stratum_v1.credentials),
        "The 'username:password' authorization (not secure), multiple allowed."
    )
    (
        "stratum_v1.host",
        setting<network::config::endpoints>(&configured.server.stratum_v1.hosts),
        "The host name (http verification), multiple allowed, defaults to {} (disabled)."
    )
    (
        "stratum_v1.origin",
        setting<network::config::endpoints>(&configured.server.stratum_v1.origins),
        "The allowed origin (see CORS), multiple allowed, defaults to {} (disabled)."
    )
    (
        "stratum_v1.allow_opaque_origin",
        setting<bool>(&configured.server.stratum_v1.allow_opaque_origin),
        "Allow requests from opaque origin (see CORS), defaults to {}."
    )
    (
        "stratum_v1.compression",
        setting<bool>(&configured.server.stratum_v1.compression),
        "Compress http response bodies as accepted by the request (gzip, deflate), defaults to {}."
    )
    (
        "stratum_v1.address_connections",
        setting<uint16_t>(&configured.server.stratum_v1.address_connections),
        "The maximum number of connections per address, defaults to {} (unlimited)."
    )
    (
        "stratum_v1.connections",
        setting<uint16_t>(&configured.server.stratum_v1.connections),
        "The required maximum number of connections, defaults to {}."
    )
    (
        "stratum_v1.rate_limit",
        setting<uint32_t>(&configured.server.stratum_v1.rate_limit),
        "The send rate limit in bytes per second, defaults to {} (network controls)."
    )
    (
        "stratum_v1.connect_timeout_seconds",
        setting<uint32_t>(&configured.server.stratum_v1.connect_timeout_seconds),
        "The time limit for connection establishment, defaults to {} (network controls)."
    )
    (
        "stratum_v1.inactivity_minutes",
        setting<uint32_t>(&configured.server.stratum_v1.inactivity_minutes),
        "The idle timeout (http keep-alive), defaults to {}."
    )
    (
        "stratum_v1.expiration_minutes",
        setting<uint32_t>(&configured.server.stratum_v1.expiration_minutes),
        "The maximum connection duration, defaults to {}."
    )
    (
        "stratum_v1.minimum_buffer",
        setting<uint32_t>(&configured.server.stratum_v1.minimum_buffer),
        "The minimum retained read buffer size, defaults to {}."
    )
    (
        "stratum_v1.maximum_backlog",
        setting<uint32_t>(&configured.server.stratum_v1.maximum_backlog),
        "The maximum write backlog of a channel, defaults to {}."
    )
    (
        "stratum_v1.maximum_buffer",
        setting<uint32_t>(&configured.server.stratum_v1.maximum_buffer),
        "The maximum json response buffer size, defaults to {}."
    )
    (
        "stratum_v1.maximum_request",
        setting<uint32_t>(&configured.server.stratum_v1.maximum_request),
        "The maximum allowed request size, defaults to {}."
    )
    (
        "stratum_v1.payout_address",
        setting<std::string>(&configured.server.stratum_v1.payout_address_),
        "The address paid by the coinbase, defaults to {} (the worker name)."
    )
    (
        "stratum_v1.coinbase_tag",
        setting<std::string>(&configured.server.stratum_v1.coinbase_tag),
        "The text carried by the coinbase input script, defaults to {}."
    )
    (
        "stratum_v1.extranonce1_size",
        setting<uint8_t>(&configured.server.stratum_v1.extranonce1_size),
        "The bytes of coinbase extranonce assigned to each channel, defaults to {}."
    )
    (
        "stratum_v1.extranonce2_size",
        setting<uint8_t>(&configured.server.stratum_v1.extranonce2_size),
        "The bytes of coinbase extranonce rolled by the miner, defaults to {}."
    )
    (
        "stratum_v1.minimum_difficulty",
        setting<double>(&configured.server.stratum_v1.minimum_difficulty),
        "The share difficulty floor of a channel, defaults to {}."
    )
    (
        "stratum_v1.start_difficulty",
        setting<double>(&configured.server.stratum_v1.start_difficulty),
        "The share difficulty of a new channel, defaults to {} (automatic)."
    )
    (
        "stratum_v1.share_interval_seconds",
        setting<uint32_t>(&configured.server.stratum_v1.share_interval_seconds),
        "The target seconds between shares of a channel, defaults to {} (0 fixes difficulty)."
    )
    (
        "stratum_v1.authorize_timeout_seconds",
        setting<uint32_t>(&configured.server.stratum_v1.authorize_timeout_seconds),
        "The seconds to subscribe and authorize a channel, defaults to {} (0 is unlimited)."
    )

    /* [stratum_v2] */
    (
        "stratum_v2.bind",
        setting<network::config::authorities>(&configured.server.stratum_v2.binds),
        "IP address to bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "stratum_v2.safe",
        setting<network::config::authorities>(&configured.server.stratum_v2.safes),
        "IP address to secure bind (tls and/or Noise, detected), multiple allowed, defaults to {} (disabled)."
    )
    (
        "stratum_v2.cert_auth",
        setting<config::path>(&configured.server.stratum_v2.cert_auth),
        "The trusted client certificate directory (*.PEM), enables client authentication."
    )
    (
        "stratum_v2.cert_path",
        setting<config::path>(&configured.server.stratum_v2.cert_path),
        "The path to the server certificate file (.PEM), defaults to {}."
    )
    (
        "stratum_v2.key_path",
        setting<config::path>(&configured.server.stratum_v2.key_path),
        "The path to the server private key file (.PEM), defaults to {}."
    )
    (
        "stratum_v2.key_pass",
        secret<std::string>(&configured.server.stratum_v2.key_pass),
        "The password to decrypt the server private key file (.PEM), optional."
    )
    (
        "stratum_v2.advertise",
        setting<system::config::urls>(&configured.server.stratum_v2.advertise),
        "The public [http|https://]host[:port] url, ws on its port, multiple allowed, defaults to {} (none)."
    )
    (
        "stratum_v2.credential",
        secret<network::config::credentials>(&configured.server.stratum_v2.credentials),
        "The 'username:password' authorization (not secure), multiple allowed."
    )
    (
        "stratum_v2.host",
        setting<network::config::endpoints>(&configured.server.stratum_v2.hosts),
        "The host name (http verification), multiple allowed, defaults to {} (disabled)."
    )
    (
        "stratum_v2.origin",
        setting<network::config::endpoints>(&configured.server.stratum_v2.origins),
        "The allowed origin (see CORS), multiple allowed, defaults to {} (disabled)."
    )
    (
        "stratum_v2.allow_opaque_origin",
        setting<bool>(&configured.server.stratum_v2.allow_opaque_origin),
        "Allow requests from opaque origin (see CORS), defaults to {}."
    )
    (
        "stratum_v2.compression",
        setting<bool>(&configured.server.stratum_v2.compression),
        "Compress http response bodies as accepted by the request (gzip, deflate), defaults to {}."
    )
    (
        "stratum_v2.address_connections",
        setting<uint16_t>(&configured.server.stratum_v2.address_connections),
        "The maximum number of connections per address, defaults to {} (unlimited)."
    )
    (
        "stratum_v2.connections",
        setting<uint16_t>(&configured.server.stratum_v2.connections),
        "The required maximum number of connections, defaults to {}."
    )
    (
        "stratum_v2.rate_limit",
        setting<uint32_t>(&configured.server.stratum_v2.rate_limit),
        "The send rate limit in bytes per second, defaults to {} (network controls)."
    )
    (
        "stratum_v2.connect_timeout_seconds",
        setting<uint32_t>(&configured.server.stratum_v2.connect_timeout_seconds),
        "The time limit for connection establishment, defaults to {} (network controls)."
    )
    (
        "stratum_v2.inactivity_minutes",
        setting<uint32_t>(&configured.server.stratum_v2.inactivity_minutes),
        "The idle timeout (http keep-alive), defaults to {}."
    )
    (
        "stratum_v2.expiration_minutes",
        setting<uint32_t>(&configured.server.stratum_v2.expiration_minutes),
        "The maximum connection duration, defaults to {}."
    )
    (
        "stratum_v2.minimum_buffer",
        setting<uint32_t>(&configured.server.stratum_v2.minimum_buffer),
        "The minimum retained read buffer size, defaults to {}."
    )
    (
        "stratum_v2.maximum_backlog",
        setting<uint32_t>(&configured.server.stratum_v2.maximum_backlog),
        "The maximum write backlog of a channel, defaults to {}."
    )
    (
        "stratum_v2.maximum_buffer",
        setting<uint32_t>(&configured.server.stratum_v2.maximum_buffer),
        "The maximum json response buffer size, defaults to {}."
    )
    (
        "stratum_v2.maximum_request",
        setting<uint32_t>(&configured.server.stratum_v2.maximum_request),
        "The maximum allowed request size, defaults to {}."
    )
    (
        "stratum_v2.payout_address",
        setting<std::string>(&configured.server.stratum_v2.payout_address_),
        "The address paid by the coinbase, defaults to {} (the user identity)."
    )
    (
        "stratum_v2.coinbase_tag",
        setting<std::string>(&configured.server.stratum_v2.coinbase_tag),
        "The text carried by the coinbase input script, defaults to {}."
    )
    (
        "stratum_v2.extranonce_prefix_size",
        setting<uint8_t>(&configured.server.stratum_v2.extranonce_prefix_size),
        "The bytes of coinbase extranonce assigned to each channel, defaults to {}."
    )
    (
        "stratum_v2.extranonce_size",
        setting<uint8_t>(&configured.server.stratum_v2.extranonce_size),
        "The bytes of coinbase extranonce rolled by an extended channel miner, defaults to {}."
    )
    (
        "stratum_v2.maximum_channels",
        setting<uint32_t>(&configured.server.stratum_v2.maximum_channels),
        "The mining channels open on a connection, defaults to {}."
    )
    (
        "stratum_v2.noise_secret",
        secret<config::base58check>(&configured.server.stratum_v2.noise_secret),
        "The base58check Noise static secret key, defaults to none (no Noise)."
    )
    (
        "stratum_v2.noise_authority",
        secret<config::base58check>(&configured.server.stratum_v2.noise_authority),
        "The base58check Noise authority secret key that issues certificates, defaults to none."
    )
    (
        "stratum_v2.noise_authority_key",
        setting<config::base58check>(&configured.server.stratum_v2.noise_authority_key),
        "The base58check Noise authority public key that verifies the certificate, defaults to none."
    )
    (
        "stratum_v2.noise_certificate",
        setting<config::base58check>(&configured.server.stratum_v2.noise_certificate),
        "The base58check Noise certificate pre-issued by the authority, defaults to none."
    )
    (
        "stratum_v2.noise_validity_days",
        setting<uint16_t>(&configured.server.stratum_v2.noise_validity_days),
        "The days either side of issue that an issued certificate is valid, defaults to {}."
    )
    (
        "stratum_v2.minimum_difficulty",
        setting<double>(&configured.server.stratum_v2.minimum_difficulty),
        "The share difficulty floor of a channel, defaults to {}."
    )
    (
        "stratum_v2.start_difficulty",
        setting<double>(&configured.server.stratum_v2.start_difficulty),
        "The share difficulty of a new channel, defaults to {} (automatic)."
    )
    (
        "stratum_v2.share_interval_seconds",
        setting<uint32_t>(&configured.server.stratum_v2.share_interval_seconds),
        "The target seconds between shares of a channel, defaults to {} (0 fixes difficulty)."
    )
    (
        "stratum_v2.authorize_timeout_seconds",
        setting<uint32_t>(&configured.server.stratum_v2.authorize_timeout_seconds),
        "The seconds to set up a connection and to open a channel, defaults to {} (0 is unlimited)."
    )
    /* [stratum_sl] */
    (
        "stratum_sl.bind",
        setting<network::config::authorities>(&configured.server.stratum_sl.binds),
        "IP address to bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "stratum_sl.safe",
        setting<network::config::authorities>(&configured.server.stratum_sl.safes),
        "IP address to secure bind, multiple allowed, defaults to {} (disabled)."
    )
    (
        "stratum_sl.cert_auth",
        setting<config::path>(&configured.server.stratum_sl.cert_auth),
        "The trusted client certificate directory (*.PEM), enables client authentication."
    )
    (
        "stratum_sl.cert_path",
        setting<config::path>(&configured.server.stratum_sl.cert_path),
        "The path to the server certificate file (.PEM), defaults to {}."
    )
    (
        "stratum_sl.key_path",
        setting<config::path>(&configured.server.stratum_sl.key_path),
        "The path to the server private key file (.PEM), defaults to {}."
    )
    (
        "stratum_sl.key_pass",
        secret<std::string>(&configured.server.stratum_sl.key_pass),
        "The password to decrypt the server private key file (.PEM), optional."
    )
    (
        "stratum_sl.advertise",
        setting<system::config::urls>(&configured.server.stratum_sl.advertise),
        "The public [http|https://]host[:port] url, ws on its port, multiple allowed, defaults to {} (none)."
    )
    (
        "stratum_sl.credential",
        secret<network::config::credentials>(&configured.server.stratum_sl.credentials),
        "The 'username:password' authorization (not secure), multiple allowed."
    )
    (
        "stratum_sl.host",
        setting<network::config::endpoints>(&configured.server.stratum_sl.hosts),
        "The host name (http verification), multiple allowed, defaults to {} (disabled)."
    )
    (
        "stratum_sl.origin",
        setting<network::config::endpoints>(&configured.server.stratum_sl.origins),
        "The allowed origin (see CORS), multiple allowed, defaults to {} (disabled)."
    )
    (
        "stratum_sl.allow_opaque_origin",
        setting<bool>(&configured.server.stratum_sl.allow_opaque_origin),
        "Allow requests from opaque origin (see CORS), defaults to {}."
    )
    (
        "stratum_sl.compression",
        setting<bool>(&configured.server.stratum_sl.compression),
        "Compress http response bodies as accepted by the request (gzip, deflate), defaults to {}."
    )
    (
        "stratum_sl.address_connections",
        setting<uint16_t>(&configured.server.stratum_sl.address_connections),
        "The maximum number of connections per address, defaults to {} (unlimited)."
    )
    (
        "stratum_sl.connections",
        setting<uint16_t>(&configured.server.stratum_sl.connections),
        "The required maximum number of connections, defaults to {}."
    )
    (
        "stratum_sl.rate_limit",
        setting<uint32_t>(&configured.server.stratum_sl.rate_limit),
        "The send rate limit in bytes per second, defaults to {} (network controls)."
    )
    (
        "stratum_sl.connect_timeout_seconds",
        setting<uint32_t>(&configured.server.stratum_sl.connect_timeout_seconds),
        "The time limit for connection establishment, defaults to {} (network controls)."
    )
    (
        "stratum_sl.inactivity_minutes",
        setting<uint32_t>(&configured.server.stratum_sl.inactivity_minutes),
        "The idle timeout (http keep-alive), defaults to {}."
    )
    (
        "stratum_sl.expiration_minutes",
        setting<uint32_t>(&configured.server.stratum_sl.expiration_minutes),
        "The maximum connection duration, defaults to {}."
    )
    (
        "stratum_sl.minimum_buffer",
        setting<uint32_t>(&configured.server.stratum_sl.minimum_buffer),
        "The minimum retained read buffer size, defaults to {}."
    )
    (
        "stratum_sl.maximum_backlog",
        setting<uint32_t>(&configured.server.stratum_sl.maximum_backlog),
        "The maximum write backlog of a channel, defaults to {}."
    )
    (
        "stratum_sl.maximum_buffer",
        setting<uint32_t>(&configured.server.stratum_sl.maximum_buffer),
        "The maximum json response buffer size, defaults to {}."
    )
    (
        "stratum_sl.maximum_request",
        setting<uint32_t>(&configured.server.stratum_sl.maximum_request),
        "The maximum allowed request size, defaults to {}."
    )
    (
        "stratum_sl.payout_address",
        setting<std::string>(&configured.server.stratum_sl.payout_address_),
        "The address paid by the coinbase, required without miner outputs."
    )
    (
        "stratum_sl.coinbase_tag",
        setting<std::string>(&configured.server.stratum_sl.coinbase_tag),
        "The text carried by the coinbase input script, defaults to {}."
    )
    (
        "stratum_sl.extranonce_prefix_size",
        setting<uint8_t>(&configured.server.stratum_sl.extranonce_prefix_size),
        "The bytes of coinbase extranonce assigned to each session, defaults to {}."
    )
    (
        "stratum_sl.extranonce_size",
        setting<uint8_t>(&configured.server.stratum_sl.extranonce_size),
        "The bytes of coinbase extranonce rolled by the miner, defaults to {}."
    )
    (
        "stratum_sl.graffiti_budget",
        setting<uint8_t>(&configured.server.stratum_sl.graffiti_budget),
        "The bytes of graffiti the miner may add to the coinbase, defaults to {} (none)."
    )
    (
        "stratum_sl.miner_outputs",
        setting<uint8_t>(&configured.server.stratum_sl.miner_outputs),
        "The outputs the miner may add to the coinbase, allocating the reward, defaults to {} (server payout)."
    )
    (
        "stratum_sl.minimum_difficulty",
        setting<double>(&configured.server.stratum_sl.minimum_difficulty),
        "The share difficulty floor of a channel, defaults to {}."
    )
    (
        "stratum_sl.start_difficulty",
        setting<double>(&configured.server.stratum_sl.start_difficulty),
        "The share difficulty of a new channel, defaults to {} (automatic)."
    )
    (
        "stratum_sl.share_interval_seconds",
        setting<uint32_t>(&configured.server.stratum_sl.share_interval_seconds),
        "The target seconds between shares of a channel, defaults to {} (0 fixes difficulty)."
    )
    (
        "stratum_sl.authorize_timeout_seconds",
        setting<uint32_t>(&configured.server.stratum_sl.authorize_timeout_seconds),
        "The seconds to register a connection, defaults to {} (0 is unlimited)."
    )
    /* [node] */
    (
        "node.threads",
        setting<uint32_t>(&configured.node.threads),
        "The number of threads in the validation threadpool, defaults to {} (hardware threads)."
    )
    (
        "node.thread_priority",
        setting<bool>(&configured.node.thread_priority),
        "Set validation threads to high processing priority, defaults to {}."
    )
    (
        "node.delay_inbound",
        setting<bool>(&configured.node.delay_inbound),
        "Block inbound peer/client (excluding admin) until current, defaults to {}."
    )
    (
        "node.provide_blocks",
        setting<bool>(&configured.node.provide_blocks),
        "Serve blocks to network connections, defaults to {}."
    )
    (
        "node.limited_blocks",
        setting<bool>(&configured.node.limited_blocks),
        "Limit block service to recent blocks, defaults to {}."
    )
    (
        "node.require_blocks",
        setting<bool>(&configured.node.require_blocks),
        "Require block service of outbound connections, defaults to {}."
    )
    (
        "node.provide_witness",
        setting<bool>(&configured.node.provide_witness),
        "Serve witness data to network connections, defaults to {}."
    )
    (
        "node.require_witness",
        setting<bool>(&configured.node.require_witness),
        "Require witness service of outbound connections, defaults to {}."
    )
    (
        "node.provide_filters",
        setting<bool>(&configured.node.provide_filters),
        "Serve client filters to network connections, defaults to {}."
    )
    (
        "node.provide_privacy",
        setting<bool>(&configured.node.provide_privacy),
        "Provide opportunistic connection encryption, defaults to {}."
    )
    (
        "node.use_gpu",
        setting<bool>(&configured.node.use_gpu),
        "Use the GPU where available, defaults to {}."
    )
    ////(
    ////    "node.cpu_batch_verify",
    ////    setting<bool>(&configured.node.cpu_batch_verify),
    ////    "Batch signature verification on the CPU when the GPU is not used, defaults to {}."
    ////)
    ////(
    ////    "node.cpu_batch_silent",
    ////    setting<bool>(&configured.node.cpu_batch_silent),
    ////    "Batch silent payment indexing on the CPU when the GPU is not used, defaults to {}."
    ////)
    (
        "node.batch_verify",
        setting<uint64_t>(&configured.node.batch_verify),
        "Count of signatures to verify in each batch, defaults to {} (0 disables)."
    )
    (
        "node.batch_silent",
        setting<uint64_t>(&configured.node.batch_silent),
        "Count of silent payment transactions to index in each batch, defaults to {} (0 disables)."
    )
    (
        "node.allowed_deviation",
        setting<float>(&configured.node.allowed_deviation),
        "Allowable underperformance standard deviation, defaults to {} (0 disables)."
    )
    (
        "node.maximum_height",
        setting<uint32_t>(&configured.node.maximum_height),
        "Maximum block height to populate, defaults to {} (unlimited)."
    )
    (
        "node.silent_start_height",
        setting<uint32_t>(&configured.node.silent_start_height),
        "Minimum height of silent payment indexation, defaults to {}."
    )
    (
        "node.maximum_concurrency",
        setting<uint32_t>(&configured.node.maximum_concurrency),
        "Maximum number of blocks to download concurrently, defaults to {} (0 disables)."
    )
    (
        "node.sample_period_seconds",
        setting<uint16_t>(&configured.node.sample_period_seconds),
        "Sampling period for drop of stalled channels, defaults to {} (0 disables)."
    )
    (
        "node.compact_timeout_seconds",
        setting<uint16_t>(&configured.node.compact_timeout_seconds),
        "Time to await a compact block fill before downloading the block, defaults to {} (0 disables)."
    )
    (
        "node.compact_missing_percent",
        setting<uint8_t>(&configured.node.compact_missing_percent),
        "Maximum percent of a compact block not pooled to fill it, defaults to {}."
    )
    (
        "node.currency_window_minutes",
        setting<uint32_t>(&configured.node.currency_window_minutes),
        "Time from present that blocks are considered current, defaults to {} (0 disables)."
    )
    (
        "node.fee_filter_minutes",
        setting<uint16_t>(&configured.node.fee_filter_minutes),
        "Minimum time between peer fee filter decreases, defaults to {} (0 disallows)."
    )
    ////(
    ////    "node.snapshot_bytes",
    ////    setting<uint64_t>(&configured.node.snapshot_bytes),
    ////    "Downloaded bytes that triggers snapshot, defaults to {} (0 disables)."
    ////)
    ////(
    ////    "node.snapshot_valid",
    ////    setting<uint32_t>(&configured.node.snapshot_valid),
    ////    "Completed validations that trigger snapshot, defaults to {} (0 disables)."
    ////)
    ////(
    ////    "node.snapshot_confirm",
    ////    setting<uint32_t>(&configured.node.snapshot_confirm),
    ////    "Completed confirmations that trigger snapshot, defaults to {} (0 disables)."
    ////)

    /* [pool] */
    (
        "pool.minimum_fee_rate",
        setting<double>(&configured.node.pool.minimum_fee_rate),
        "Minimum fee rate for non-conflicting tx acceptance, defaults to {}."
    )
    (
        "pool.cutoff_rate",
        setting<double>(&configured.database.cutoff_rate),
        "Fee rate on space when resolving template conflicts, defaults to {}."
    )
    (
        "pool.maximum_outcomes",
        setting<uint32_t>(&configured.database.maximum_outcomes),
        "Maximum conflict outcomes evaluated to accept a transaction, defaults to {}."
    )
    (
        "pool.bytes_per_sigop",
        setting<uint32_t>(&configured.database.bytes_per_sigop),
        "Virtual bytes charged per signature operation, defaults to {}."
    )
    (
        "pool.compactor_ratio",
        setting<uint16_t>(&configured.database.compactor_ratio),
        "Percentage of pool rows a compaction would drop that triggers it, defaults to {}."
    )
    (
        "pool.estimate_cache_seconds",
        setting<uint16_t>(&configured.node.pool.estimate_cache_seconds),
        "Seconds that fee estimates share a projection of the pool, defaults to {} (0 disables)."
    )
    (
        "pool.estimate_room",
        setting<uint32_t>(&configured.node.pool.estimate_room),
        "Virtual bytes of block room below a fee estimate's rate, defaults to {}."
    )
    (
        "pool.thread_priority",
        setting<bool>(&configured.node.pool.thread_priority),
        "Set the transaction pool thread to high processing priority, defaults to {}."
    )

    /* [mine] */
    (
        "mine.coinbase_weight",
        setting<uint32_t>(&configured.node.mine.coinbase_weight),
        "Declared weight of the miner's coinbase transaction, defaults to {}."
    )
    (
        "mine.coinbase_sigops",
        setting<uint32_t>(&configured.node.mine.coinbase_sigops),
        "Declared sigops of the miner's coinbase transaction, defaults to {}."
    )
    (
        "mine.maximum_chunk_depth",
        setting<uint32_t>(&configured.database.maximum_chunk_depth),
        "Maximum ancestor depth of a block template chunk, defaults to {}."
    )
    (
        "mine.template_interval_seconds",
        setting<uint16_t>(&configured.node.mine.template_interval_seconds),
        "Seconds between replacements of a demanded block template, defaults to {} (0 disables)."
    )
    (
        "mine.template_fee_increase",
        setting<uint64_t>(&configured.node.mine.template_fee_increase),
        "Satoshis of fee increase a block template must exceed to be replaced, defaults to {}."
    )
    (
        "mine.maximum_shares",
        setting<uint32_t>(&configured.node.mine.maximum_shares),
        "The accepted shares of active rigs retained, defaults to {}."
    )
    (
        "mine.compactor_blocks",
        setting<uint16_t>(&configured.node.mine.compactor_blocks),
        "The blocks between compactions of the rig tables, defaults to {} (0 disables)."
    )

    /* [metrics] */
    (
        "metrics.enable",
        setting<bool>(&configured.node.metrics.enabled),
        "Collect node metrics, served by admin at /v1/metrics, defaults to {}."
    )
    (
        "metrics.diagnostics_seconds",
        setting<uint16_t>(&configured.node.metrics.diagnostics_seconds),
        "Seconds between peer channel diagnostics collections, defaults to {}."
    )
    (
        "metrics.totals_seconds",
        setting<uint16_t>(&configured.node.metrics.totals_seconds),
        "Seconds between network totals collections, defaults to {}."
    )
    (
        "metrics.retention_seconds",
        setting<uint16_t>(&configured.node.metrics.retention_seconds),
        "Seconds metrics snapshots are retained, defaults to {}."
    )

    /* [database] */
    (
        "database.turbo",
        setting<bool>(&configured.database.turbo),
        "Allow individual non-validation queries to use all CPUs, defaults to {}."
    )
    (
        "database.memory_reserve",
        setting<uint64_t>(&configured.database.memory_reserve),
        "Bytes of unused memory restored by cache release when current, defaults to {} (0 disables)."
    )
    (
        "database.memory_ceiling",
        setting<uint64_t>(&configured.database.memory_ceiling),
        "Bytes of process memory above which cache is released when current, defaults to {} (0 disables)."
    )
    (
        "database.gpu_scan_minimum",
        setting<uint32_t>(&configured.database.gpu_scan_minimum),
        "Minimum transactions for a silent payment scan to use the GPU, defaults to {}."
    )
    (
        "database.mark_unconfirmable",
        setting<bool>(&configured.database.mark_unconfirmable),
        "Save unconfirmable block state (prevents revalidation), defaults to {}."
    )
    (
        "database.interval_depth",
        setting<uint8_t>(&configured.database.interval_depth),
        "The interval depth for merkle proof optimization, defaults to {}."
    )

    /* [table.*] */

    /* table.header */
    (
        "table.header.buckets",
        setting<uint32_t>(&configured.database.header.buckets),
        "The number of buckets in the header table head, defaults to {}."
    )
    (
        "table.header.expected",
        setting<uint64_t>(&configured.database.header.expected),
        "The expected element count of the header table, defaults to {}."
    )
    (
        "table.header.size",
        setting<uint64_t>(&configured.database.header.size),
        "The minimum allocation of the header table body, defaults to {}."
    )
    (
        "table.header.rate",
        setting<uint16_t>(&configured.database.header.rate),
        "The percentage expansion of the header table body, defaults to {}."
    )

    /* table.input */
    (
        "table.input.size",
        setting<uint64_t>(&configured.database.input.size),
        "The minimum allocation of the input table body, defaults to {}."
    )
    (
        "table.input.rate",
        setting<uint16_t>(&configured.database.input.rate),
        "The percentage expansion of the input table body, defaults to {}."
    )

    /* table.output */
    (
        "table.output.size",
        setting<uint64_t>(&configured.database.output.size),
        "The minimum allocation of the output table body, defaults to {}."
    )
    (
        "table.output.rate",
        setting<uint16_t>(&configured.database.output.rate),
        "The percentage expansion of the output table body, defaults to {}."
    )

    /* table.ins */
    (
        "table.ins.buckets",
        setting<uint32_t>(&configured.database.ins.buckets),
        "The number of buckets in the ins table head, defaults to {}."
    )
    (
        "table.ins.expected",
        setting<uint64_t>(&configured.database.ins.expected),
        "The expected element count of the ins table, defaults to {}."
    )
    (
        "table.ins.size",
        setting<uint64_t>(&configured.database.ins.size),
        "The minimum allocation of the ins table body, defaults to {}."
    )
    (
        "table.ins.rate",
        setting<uint16_t>(&configured.database.ins.rate),
        "The percentage expansion of the ins table body, defaults to {}."
    )

    /* table.outs */
    (
        "table.outs.buckets",
        setting<uint32_t>(&configured.database.outs.buckets),
        "The number of buckets in the outs table head, defaults to {} (0 disables address index)."
    )
    (
        "table.outs.expected",
        setting<uint64_t>(&configured.database.outs.expected),
        "The expected element count of the outs table, defaults to {}."
    )
    (
        "table.outs.size",
        setting<uint64_t>(&configured.database.outs.size),
        "The minimum allocation of the outs table body, defaults to {}."
    )
    (
        "table.outs.rate",
        setting<uint16_t>(&configured.database.outs.rate),
        "The percentage expansion of the outs table body, defaults to {}."
    )

    /* table.tx */
    (
        "table.tx.buckets",
        setting<uint32_t>(&configured.database.tx.buckets),
        "The number of buckets in the tx table head, defaults to {}."
    )
    (
        "table.tx.expected",
        setting<uint64_t>(&configured.database.tx.expected),
        "The expected element count of the tx table, defaults to {}."
    )
    (
        "table.tx.size",
        setting<uint64_t>(&configured.database.tx.size),
        "The minimum allocation of the tx table body, defaults to {}."
    )
    (
        "table.tx.rate",
        setting<uint16_t>(&configured.database.tx.rate),
        "The percentage expansion of the tx table body, defaults to {}."
    )

    /* table.txs */
    (
        "table.txs.buckets",
        setting<uint32_t>(&configured.database.txs.buckets),
        "The number of buckets in the txs table head, defaults to {}."
    )
    (
        "table.txs.size",
        setting<uint64_t>(&configured.database.txs.size),
        "The minimum allocation of the txs table body, defaults to {}."
    )
    (
        "table.txs.rate",
        setting<uint16_t>(&configured.database.txs.rate),
        "The percentage expansion of the txs table body, defaults to {}."
    )

    /* table.candidate */
    (
        "table.candidate.buckets",
        setting<uint32_t>(&configured.database.candidate.buckets),
        "The number of buckets provisioned in the candidate table head, defaults to {}."
    )
    (
        "table.candidate.rate",
        setting<uint16_t>(&configured.database.candidate.rate),
        "The percentage expansion of the candidate table head, defaults to {}."
    )

    /* table.confirmed */
    (
        "table.confirmed.buckets",
        setting<uint32_t>(&configured.database.confirmed.buckets),
        "The number of buckets provisioned in the confirmed table head, defaults to {}."
    )
    (
        "table.confirmed.rate",
        setting<uint16_t>(&configured.database.confirmed.rate),
        "The percentage expansion of the confirmed table head, defaults to {}."
    )

    /* table.strong */
    (
        "table.strong.buckets",
        setting<uint32_t>(&configured.database.strong.buckets),
        "The number of buckets provisioned in the strong table head, defaults to {}."
    )
    (
        "table.strong.rate",
        setting<uint16_t>(&configured.database.strong.rate),
        "The percentage expansion of the strong table head, defaults to {}."
    )

    /* table.scan */
    (
        "table.scan.buckets",
        setting<uint32_t>(&configured.database.scan.buckets),
        "The number of buckets provisioned in the scan table head, defaults to {}."
    )
    (
        "table.scan.size",
        setting<uint64_t>(&configured.database.scan.size),
        "The minimum allocation of the scan table body, defaults to {}."
    )
    (
        "table.scan.rate",
        setting<uint16_t>(&configured.database.scan.rate),
        "The percentage expansion of the scan table body, defaults to {}."
    )

    /* table.wtxid */
    (
        "table.wtxid.buckets",
        setting<uint32_t>(&configured.database.wtxid.buckets),
        "The number of buckets in the wtxid table head, defaults to {} (0 disables)."
    )
    (
        "table.wtxid.expected",
        setting<uint64_t>(&configured.database.wtxid.expected),
        "The expected element count of the wtxid table, defaults to {}."
    )
    (
        "table.wtxid.size",
        setting<uint64_t>(&configured.database.wtxid.size),
        "The minimum allocation of the wtxid table body, defaults to {}."
    )
    (
        "table.wtxid.rate",
        setting<uint16_t>(&configured.database.wtxid.rate),
        "The percentage expansion of the wtxid table body, defaults to {}."
    )

    /* table.rig */
    (
        "table.rig.buckets",
        setting<uint32_t>(&configured.database.rig.buckets),
        "The number of buckets in the rig table head, defaults to {}."
    )
    (
        "table.rig.size",
        setting<uint64_t>(&configured.database.rig.size),
        "The minimum allocation of the rig table body, defaults to {}."
    )
    (
        "table.rig.rate",
        setting<uint16_t>(&configured.database.rig.rate),
        "The percentage expansion of the rig table body, defaults to {}."
    )

    /* table.worker */
    (
        "table.worker.buckets",
        setting<uint32_t>(&configured.database.worker.buckets),
        "The number of buckets in the worker table head, defaults to {}."
    )
    (
        "table.worker.size",
        setting<uint64_t>(&configured.database.worker.size),
        "The minimum allocation of the worker table body, defaults to {}."
    )
    (
        "table.worker.rate",
        setting<uint16_t>(&configured.database.worker.rate),
        "The percentage expansion of the worker table body, defaults to {}."
    )

    /* table.share */
    (
        "table.share.size",
        setting<uint64_t>(&configured.database.share.size),
        "The minimum allocation of the share table body, defaults to {}."
    )
    (
        "table.share.rate",
        setting<uint16_t>(&configured.database.share.rate),
        "The percentage expansion of the share table body, defaults to {}."
    )

    /* table.ecdsa */
    (
        "table.ecdsa.size",
        setting<uint64_t>(&configured.database.ecdsa.size),
        "The minimum allocation of each batch_ecdsa table body, defaults to {}."
    )
    (
        "table.ecdsa.rate",
        setting<uint16_t>(&configured.database.ecdsa.rate),
        "The percentage expansion of each batch_ecdsa table body, defaults to {}."
    )

    /* table.schnorr */
    (
        "table.schnorr.size",
        setting<uint64_t>(&configured.database.schnorr.size),
        "The minimum allocation of each batch_schnorr table body, defaults to {}."
    )
    (
        "table.schnorr.rate",
        setting<uint16_t>(&configured.database.schnorr.rate),
        "The percentage expansion of each batch_schnorr table body, defaults to {}."
    )

    /* table.silent */
    (
        "table.silent.size",
        setting<uint64_t>(&configured.database.silent.size),
        "The minimum allocation of each batch_silent table body, defaults to {}."
    )
    (
        "table.silent.rate",
        setting<uint16_t>(&configured.database.silent.rate),
        "The percentage expansion of each batch_silent table body, defaults to {}."
    )

    /* table.prevalid */
    (
        "table.prevalid.size",
        setting<uint64_t>(&configured.database.prevalid.size),
        "The minimum allocation of each batch_prevalid table body, defaults to {}."
    )
    (
        "table.prevalid.rate",
        setting<uint16_t>(&configured.database.prevalid.rate),
        "The percentage expansion of each batch_prevalid table body, defaults to {}."
    )

    /* table.presilent */
    (
        "table.presilent.size",
        setting<uint64_t>(&configured.database.presilent.size),
        "The minimum allocation of each batch_presilent table body, defaults to {}."
    )
    (
        "table.presilent.rate",
        setting<uint16_t>(&configured.database.presilent.rate),
        "The percentage expansion of each batch_presilent table body, defaults to {}."
    )

    /* table.prevout */
    (
        "table.prevout.buckets",
        setting<uint32_t>(&configured.database.prevout.buckets),
        "The minimum number of buckets in the prevout table head, defaults to {}."
    )
    (
        "table.prevout.size",
        setting<uint64_t>(&configured.database.prevout.size),
        "The minimum allocation of the prevout table body, defaults to {}."
    )
    (
        "table.prevout.rate",
        setting<uint16_t>(&configured.database.prevout.rate),
        "The percentage expansion of the prevout table, defaults to {}."
    )

    /* table.duplicate */
    (
        "table.duplicate.buckets",
        setting<uint32_t>(&configured.database.duplicate.buckets),
        "The minimum number of buckets in the duplicate table head, defaults to {}."
    )
    (
        "table.duplicate.expected",
        setting<uint64_t>(&configured.database.duplicate.expected),
        "The expected element count of the duplicate table, defaults to {}."
    )
    (
        "table.duplicate.size",
        setting<uint64_t>(&configured.database.duplicate.size),
        "The minimum allocation of the duplicate table body, defaults to {}."
    )
    (
        "table.duplicate.rate",
        setting<uint16_t>(&configured.database.duplicate.rate),
        "The percentage expansion of the duplicate table, defaults to {}."
    )

    /* table.state */
    (
        "table.state.buckets",
        setting<uint32_t>(&configured.database.state.buckets),
        "The number of buckets provisioned in the state table head, defaults to {}."
    )
    (
        "table.state.rate",
        setting<uint16_t>(&configured.database.state.rate),
        "The percentage expansion of the state table head, defaults to {}."
    )

    /* table.pool */
    (
        "table.pool.buckets",
        setting<uint32_t>(&configured.database.pool.buckets),
        "The number of buckets in the pool table head, defaults to {} (0 disables)."
    )
    (
        "table.pool.expected",
        setting<uint64_t>(&configured.database.pool.expected),
        "The expected element count of the pool table, defaults to {}."
    )
    (
        "table.pool.size",
        setting<uint64_t>(&configured.database.pool.size),
        "The minimum allocation of the pool table body, defaults to {}."
    )
    (
        "table.pool.rate",
        setting<uint16_t>(&configured.database.pool.rate),
        "The percentage expansion of the pool table body, defaults to {}."
    )

    /* table.spends */
    (
        "table.spends.size",
        setting<uint64_t>(&configured.database.spends.size),
        "The minimum allocation of the spends table body, defaults to {}."
    )
    (
        "table.spends.rate",
        setting<uint16_t>(&configured.database.spends.rate),
        "The percentage expansion of the spends table body, defaults to {}."
    )

    /* table.filter_bk */
    (
        "table.filter_bk.buckets",
        setting<uint32_t>(&configured.database.filter_bk.buckets),
        "The number of buckets in the filter_bk table head, defaults to {}."
    )
    (
        "table.filter_bk.size",
        setting<uint64_t>(&configured.database.filter_bk.size),
        "The minimum allocation of the filter_bk table body, defaults to {}."
    )
    (
        "table.filter_bk.rate",
        setting<uint16_t>(&configured.database.filter_bk.rate),
        "The percentage expansion of the filter_bk table body, defaults to {}."
    )

    /* table.filter_tx */
    (
        "table.filter_tx.buckets",
        setting<uint32_t>(&configured.database.filter_tx.buckets),
        "The number of buckets in the filter_tx table head, defaults to {}."
    )
    (
        "table.filter_tx.size",
        setting<uint64_t>(&configured.database.filter_tx.size),
        "The minimum allocation of the filter_tx table body, defaults to {}."
    )
    (
        "table.filter_tx.rate",
        setting<uint16_t>(&configured.database.filter_tx.rate),
        "The percentage expansion of the filter_tx table body, defaults to {}."
    )

    /* [log] */
#if defined(HAVE_LOGA)
    (
        "log.application",
        setting<bool>(&configured.log.application),
        "Enable application logging, defaults to {}."
    )
#endif
#if defined(HAVE_LOGN)
    (
        "log.news",
        setting<bool>(&configured.log.news),
        "Enable news logging, defaults to {}."
    )
#endif
#if defined(HAVE_LOGS)
    (
        "log.session",
        setting<bool>(&configured.log.session),
        "Enable session logging, defaults to {}."
    )
#endif
#if defined(HAVE_LOGP)
    (
        "log.protocol",
        setting<bool>(&configured.log.protocol),
        "Enable protocol logging, defaults to {}."
    )
#endif
#if defined(HAVE_LOGX)
    (
        "log.proxy",
        setting<bool>(&configured.log.proxy),
        "Enable proxy logging, defaults to {}."
    )
#endif
#if defined(HAVE_LOGR)
    (
        "log.remote",
        setting<bool>(&configured.log.remote),
        "Enable remote fault logging, defaults to {}."
    )
#endif
#if defined(HAVE_LOGF)
    (
        "log.fault",
        setting<bool>(&configured.log.fault),
        "Enable local fault logging, defaults to {}."
    )
#endif
#if defined(HAVE_LOGQ)
    (
        "log.quitting",
        setting<bool>(&configured.log.quitting),
        "Enable quitting logging, defaults to {}."
    )
#endif
#if defined(HAVE_LOGO)
    (
        "log.objects",
        setting<bool>(&configured.log.objects),
        "Enable objects logging, defaults to {}."
    )
#endif
#if defined(HAVE_LOGV)
    (
        "log.verbose",
        setting<bool>(&configured.log.verbose),
        "Enable verbose logging, defaults to {}."
    )
#endif
    (
        "log.console",
        setting<bool>(&configured.log.console),
        "Write the console log to a pair of rotated log files, defaults to {}."
    )
    (
        "log.limit",
        setting<uint32_t>(&configured.log.limit),
        "The maximum byte size of each pair of rotated log files, defaults to {}."
    )
    (
        "log.events",
        setting<bool>(&configured.log.events),
        "Write events to the events log file, defaults to {}."
    )
    (
        "log.thread_priority",
        setting<bool>(&configured.log.thread_priority),
        "Set the log thread to normal processing priority, defaults to {}."
    );

    return description;
}

BC_PUSH_WARNING(NO_ARRAY_TO_POINTER_DECAY)
bool parser::parse(int argc, const char* argv[], std::ostream& error) THROWS
BC_POP_WARNING()
{
    try
    {
        auto file = false;
        load_command_variables(argc, argv);
        ////load_environment_variables(environment_prefix);

        // Don't load config file if help is specified.
        if (!get_option(help_variable))
        {
            // Returns true if the settings were loaded from a file.
            file = load_configuration_variables(config_variable);
        }

        // Update bound variables in metadata.settings.
        notify(variables_);
        select_network();
        select_root();
        select_paths();
        derive_buckets();
        derive_coinbase();
        derive_signet();

        // Clear the config file path if it wasn't used.
        if (!file)
            configured.file = {};
    }
    catch (const option_exception& e)
    {
        error << format_invalid_parameter(e.what()) << std::endl;
        return false;
    }

    return true;
}

} // namespace server
} // namespace libbitcoin
