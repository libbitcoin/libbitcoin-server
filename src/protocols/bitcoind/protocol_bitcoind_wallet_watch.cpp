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
#include <bitcoin/server/protocols/protocol_bitcoind_wallet.hpp>

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/serializers/serializers.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

#define CLASS protocol_bitcoind_wallet

using namespace system;
using namespace network::rpc;
using namespace std::placeholders;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

constexpr size_t coinbase_maturity = 100;
constexpr uint32_t default_range_end = 999;
constexpr int64_t wallet_version = 169900;

static json::object to_error(error::bitcoind::error_t ec,
    const std::string& message) NOEXCEPT
{
    return
    {
        { "code", static_cast<int64_t>(ec) },
        { "message", message }
    };
}

void protocol_bitcoind_wallet::stopping(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    canceled_.store(true);
    protocol_bitcoind_dispatch<rpc_interface>::stopping(ec);
}

// Wallet lifecycle.
// ----------------------------------------------------------------------------

// Wallets are channel state, watch-only and without passphrase.
void protocol_bitcoind_wallet::handle_create_wallet(const code& ec,
    rpc_interface::create_wallet, const std::string& wallet_name,
    bool disable_private_keys, bool blank,
    const std::optional<std::string>& passphrase, bool,
    bool descriptors, const std::optional<bool>&,
    bool external_signer) NOEXCEPT
{
    if (stopped(ec))
        return;

    if (!disable_private_keys || !descriptors || external_signer ||
        (passphrase.has_value() && !passphrase->empty()))
    {
        send_error_message(error::bitcoind::wallet_error,
            "Only watch-only descriptor wallets are supported.");
        return;
    }

    if (wallets_.contains(wallet_name))
    {
        send_error_message(error::bitcoind::wallet_error,
            "Wallet \"" + wallet_name + "\" already exists.");
        return;
    }

    wallets_.emplace(wallet_name, watch_wallet{ blank, {} });
    send_result(json::value(json::object{ { "name", wallet_name } }));
}

void protocol_bitcoind_wallet::handle_load_wallet(const code& ec,
    rpc_interface::load_wallet, const std::string& filename,
    const std::optional<bool>&) NOEXCEPT
{
    if (stopped(ec))
        return;

    if (wallets_.contains(filename))
    {
        send_error_message(error::bitcoind::wallet_already_loaded,
            "Wallet \"" + filename + "\" is already loaded.");
        return;
    }

    send_error_message(error::bitcoind::wallet_not_found,
        "Wallet \"" + filename + "\" does not exist.");
}

void protocol_bitcoind_wallet::handle_unload_wallet(const code& ec,
    rpc_interface::unload_wallet,
    const std::optional<std::string>& wallet_name,
    const std::optional<bool>&) NOEXCEPT
{
    if (stopped(ec))
        return;

    std::string name{};
    const auto endpoint = endpoint_wallet(name);
    if (wallet_name.has_value())
    {
        if (endpoint && name != wallet_name.value())
        {
            send_error_message(error::bitcoind::invalid_parameter,
                "RPC endpoint wallet and wallet_name parameter specify "
                "different wallets");
            return;
        }

        name = wallet_name.value();
    }
    else if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    if (!is_one(wallets_.erase(name)))
    {
        send_wallet_error(error::bitcoind::wallet_not_found);
        return;
    }

    send_result(json::value(json::object{ { "warning", "" } }));
}

void protocol_bitcoind_wallet::handle_list_wallets(const code& ec,
    rpc_interface::list_wallets) NOEXCEPT
{
    if (stopped(ec))
        return;

    json::array names{};
    for (const auto& wallet: wallets_)
        names.push_back(json::value(wallet.first));

    send_result(json::value(std::move(names)));
}

void protocol_bitcoind_wallet::handle_list_wallet_dir(const code& ec,
    rpc_interface::list_wallet_dir) NOEXCEPT
{
    if (stopped(ec))
        return;

    send_result(json::value(json::object{ { "wallets", json::array{} } }));
}

void protocol_bitcoind_wallet::handle_get_wallet_info(const code& ec,
    rpc_interface::get_wallet_info) NOEXCEPT
{
    if (stopped(ec))
        return;

    std::string name{};
    if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    const auto blank = wallets_.at(name).blank;
    scan_wallet(name, scan_depth::count,
        BIND(complete_get_wallet_info, _1, _2, blank));
}

void protocol_bitcoind_wallet::complete_get_wallet_info(const code& ec,
    const wallet_scan& scan, bool blank) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        send_error(ec);
        return;
    }

    send_result(json::value(json::object
    {
        { "walletname", scan.name },
        { "walletversion", wallet_version },
        { "format", "sqlite" },
        { "txcount", scan.txcount },
        { "keypoolsize", 0 },
        { "keypoolsize_hd_internal", 0 },
        { "paytxfee", 0.0 },
        { "private_keys_enabled", false },
        { "avoid_reuse", false },
        { "scanning", false },
        { "descriptors", true },
        { "external_signer", false },
        { "blank", blank },
        {
            "lastprocessedblock", json::object
            {
                { "hash", encode_hash(scan.hash) },
                { "height", scan.height }
            }
        }
    }));
}

// Descriptors.
// ----------------------------------------------------------------------------

// Each request is a public descriptor with its checksum.
void protocol_bitcoind_wallet::handle_import_descriptors(const code& ec,
    rpc_interface::import_descriptors, const array_t& requests) NOEXCEPT
{
    if (stopped(ec))
        return;

    std::string name{};
    if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    auto& wallet = wallets_.at(name);
    auto& list = wallet.descriptors;
    json::array results{};
    for (const auto& request: requests)
    {
        watch_descriptor entry{};
        if (const auto failure = to_descriptor(entry, request))
        {
            results.push_back(json::object
            {
                { "success", false },
                { "error", to_error(failure->first, failure->second) }
            });

            continue;
        }

        // An active descriptor replaces the active one of its type and branch.
        if (entry.active)
        {
            const auto type = to_address_type(entry.descriptor);
            for (auto& other: list)
                if (other.active && other.internal == entry.internal &&
                    to_address_type(other.descriptor) == type)
                    other.active = false;
        }

        // A labeled descriptor labels the address of each of its scripts.
        if (!entry.label.empty())
        {
            for (const auto& script: entry.descriptor.scripts(zero))
            {
                const auto address = to_address(script, p2kh_, p2sh_,
                    witness_);

                if (!address.empty())
                    wallet.labels.insert_or_assign(script.hash(),
                        watch_label{ address, entry.label, true });
            }
        }

        const auto same = std::find_if(list.begin(), list.end(),
            [&](const watch_descriptor& other) NOEXCEPT
            {
                return other.descriptor == entry.descriptor;
            });

        if (same == list.end())
            list.push_back(std::move(entry));
        else
            *same = std::move(entry);

        results.push_back(json::object{ { "success", true } });
    }

    send_result(json::value(std::move(results)));
}

void protocol_bitcoind_wallet::handle_list_descriptors(const code& ec,
    rpc_interface::list_descriptors, bool private_) NOEXCEPT
{
    if (stopped(ec))
        return;

    std::string name{};
    if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    if (private_)
    {
        send_error_message(error::bitcoind::wallet_error,
            "Can't get descriptor string.");
        return;
    }

    json::array descriptors{};
    for (const auto& entry: wallets_.at(name).descriptors)
    {
        json::object item
        {
            { "desc", entry.descriptor.encoded() },
            { "timestamp", entry.timestamp },
            { "active", entry.active }
        };

        if (entry.active)
            item["internal"] = entry.internal;

        if (entry.descriptor.ranged())
        {
            item["range"] = json::array{ entry.begin, entry.end };
            item["next"] = entry.next;
            item["next_index"] = entry.next;
        }

        descriptors.push_back(std::move(item));
    }

    send_result(json::value(json::object
    {
        { "wallet_name", name },
        { "descriptors", std::move(descriptors) }
    }));
}

// Balances and coins.
// ----------------------------------------------------------------------------

void protocol_bitcoind_wallet::handle_get_balances(const code& ec,
    rpc_interface::get_balances) NOEXCEPT
{
    if (stopped(ec))
        return;

    std::string name{};
    if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    scan_wallet(name, scan_depth::coins,
        BIND(complete_get_balances, _1, _2));
}

void protocol_bitcoind_wallet::complete_get_balances(const code& ec,
    const wallet_scan& scan) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        send_error(ec);
        return;
    }

    uint64_t trusted{};
    uint64_t pending{};
    uint64_t immature{};
    for (const auto& coin: to_coins(scan))
    {
        const auto value = coin.output->out.value();
        if (coin.immature)
            immature += value;
        else if (is_zero(coin.confirmations))
            pending += value;
        else
            trusted += value;
    }

    send_result(json::value(json::object
    {
        {
            "mine", json::object
            {
                { "trusted", to_btc(trusted) },
                { "untrusted_pending", to_btc(pending) },
                { "immature", to_btc(immature) }
            }
        },
        {
            "lastprocessedblock", json::object
            {
                { "hash", encode_hash(scan.hash) },
                { "height", scan.height }
            }
        }
    }));
}

void protocol_bitcoind_wallet::handle_get_balance(const code& ec,
    rpc_interface::get_balance, const std::optional<std::string>& dummy,
    double minconf, bool, bool) NOEXCEPT
{
    if (stopped(ec))
        return;

    if (dummy.has_value() && dummy.value() != "*")
    {
        send_error_message(error::bitcoind::method_deprecated,
            "dummy first argument must be excluded or set to \"*\".");
        return;
    }

    std::string name{};
    if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    scan_wallet(name, scan_depth::coins,
        BIND(complete_get_balance, _1, _2, to_count(minconf)));
}

void protocol_bitcoind_wallet::complete_get_balance(const code& ec,
    const wallet_scan& scan, size_t minimum) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        send_error(ec);
        return;
    }

    uint64_t balance{};
    for (const auto& coin: to_coins(scan))
        if (!coin.immature && coin.confirmations >= minimum)
            balance += coin.output->out.value();

    send_result(to_btc(balance));
}

void protocol_bitcoind_wallet::handle_list_unspent(const code& ec,
    rpc_interface::list_unspent, double minconf, double maxconf,
    const array_t& addresses, bool include_unsafe,
    const std::optional<object_t>&) NOEXCEPT
{
    if (stopped(ec))
        return;

    std::string name{};
    if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    std::unordered_set<hash_digest> filter{};
    for (const auto& address: addresses)
    {
        chain::script script{};
        if (!std::holds_alternative<string_t>(address.value()) ||
            output_script(script, std::get<string_t>(address.value()), p2kh_,
                p2sh_, witness_))
        {
            send_error_message(error::bitcoind::invalid_address_or_key,
                "Invalid Bitcoin address");
            return;
        }

        filter.insert(script.hash());
    }

    const auto minimum = to_count(minconf);
    const auto maximum = to_count(maxconf);
    scan_wallet(name, scan_depth::coins,
        BIND(complete_list_unspent,
            _1, _2, minimum, maximum, include_unsafe, std::move(filter),
            to_view(name)));
}

void protocol_bitcoind_wallet::complete_list_unspent(const code& ec,
    const wallet_scan& scan, size_t minimum, size_t maximum,
    bool include_unsafe, const std::unordered_set<hash_digest>& filter,
    const wallet_view& view) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        send_error(ec);
        return;
    }

    json::array out{};
    for (const auto& coin: to_coins(scan))
    {
        const auto& point = coin.output->out.point();
        const auto& key = coin.owner->key;
        const auto safe = !is_zero(coin.confirmations);
        if (coin.immature || coin.confirmations < minimum ||
            coin.confirmations > maximum ||
            (!safe && !include_unsafe) ||
            (!filter.empty() && !filter.contains(key)))
            continue;

        json::object item
        {
            { "txid", encode_hash(point.hash()) },
            { "vout", point.index() }
        };

        const auto& branch = scan.account.branches.at(coin.owner->branch);
        const auto script = get_watched_script(branch, key);
        const auto address = to_address(script, p2kh_, p2sh_, witness_);
        if (!address.empty())
            item["address"] = address;

        const auto& parent = branch.descriptor;
        if (const auto label = to_label(scan, view, key))
            item["label"] = label.value();

        item["scriptPubKey"] = encode_base16(script.to_data(false));
        item["amount"] = to_btc(coin.output->out.value());
        item["confirmations"] = coin.confirmations;
        item["spendable"] = false;
        item["solvable"] = true;
        item["parent_descs"] = json::array{ parent.encoded() };
        item["safe"] = safe;
        out.push_back(std::move(item));
    }

    send_result(json::value(std::move(out)));
}

// Addresses.
// ----------------------------------------------------------------------------

void protocol_bitcoind_wallet::handle_get_new_address(const code& ec,
    rpc_interface::get_new_address, const std::string& label,
    const std::optional<std::string>& address_type) NOEXCEPT
{
    if (stopped(ec))
        return;

    if (label == "*")
    {
        send_error_message(error::bitcoind::wallet_invalid_label_name,
            "Invalid label name");
        return;
    }

    issue_address(label, address_type, false);
}

void protocol_bitcoind_wallet::handle_get_raw_change_address(const code& ec,
    rpc_interface::get_raw_change_address,
    const std::optional<std::string>& address_type) NOEXCEPT
{
    if (stopped(ec))
        return;

    issue_address({}, address_type, true);
}

// Each issued address advances its descriptor, past any used index, and an
// issued receive address is labeled.
void protocol_bitcoind_wallet::issue_address(const std::string& label,
    const std::optional<std::string>& address_type, bool internal) NOEXCEPT
{
    std::string name{};
    if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    const auto type = address_type.value_or("bech32");
    if (type != "legacy" && type != "p2sh-segwit" && type != "bech32" &&
        type != "bech32m")
    {
        send_error_message(error::bitcoind::invalid_address_or_key,
            "Unknown address type '" + type + "'");
        return;
    }

    const auto& list = wallets_.at(name).descriptors;
    const auto match = std::find_if(list.begin(), list.end(),
        [&](const watch_descriptor& entry) NOEXCEPT
        {
            return entry.active && entry.internal == internal &&
                to_address_type(entry.descriptor) == type;
        });

    if (match == list.end())
    {
        send_error_message(error::bitcoind::wallet_keypool_ran_out,
            "Error: This wallet has no available keys");
        return;
    }

    const auto position = sign_cast<size_t>(
        std::distance(list.begin(), match));

    scan_wallet(name, scan_depth::keys,
        BIND(complete_issue_address,
            _1, _2, name, position, label, internal));
}

void protocol_bitcoind_wallet::complete_issue_address(const code& ec,
    const wallet_scan& scan, const std::string& name, size_t position,
    const std::string& label, bool internal) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        send_error(ec);
        return;
    }

    const auto wallet = wallets_.find(name);
    if (wallet == wallets_.end() ||
        position >= wallet->second.descriptors.size())
    {
        send_wallet_error(error::bitcoind::wallet_not_found);
        return;
    }

    auto& entry = wallet->second.descriptors.at(position);
    const auto& branch = scan.account.branches.at(position);
    const auto index = std::max(entry.next, branch.next);
    const auto scripts = entry.descriptor.scripts(index);
    const auto address = scripts.empty() ? std::string{} :
        to_address(scripts.front(), p2kh_, p2sh_, witness_);

    if (address.empty())
    {
        send_error_message(error::bitcoind::wallet_keypool_ran_out,
            "Error: This wallet has no available keys");
        return;
    }

    entry.next = add1(index);
    if (!internal)
        wallet->second.labels.insert_or_assign(scripts.front().hash(),
            watch_label{ address, label, true });

    send_result(json::value(address));
}

void protocol_bitcoind_wallet::handle_get_address_info(const code& ec,
    rpc_interface::get_address_info, const std::string& address) NOEXCEPT
{
    if (stopped(ec))
        return;

    std::string name{};
    if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    chain::script script{};
    if (output_script(script, address, p2kh_, p2sh_, witness_))
    {
        send_error_message(error::bitcoind::invalid_address_or_key,
            "Invalid address");
        return;
    }

    scan_wallet(name, scan_depth::keys,
        BIND(complete_get_address_info,
            _1, _2, address, script, to_view(name)));
}

void protocol_bitcoind_wallet::complete_get_address_info(const code& ec,
    const wallet_scan& scan, const std::string& address,
    const chain::script& script, const wallet_view& view) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        send_error(ec);
        return;
    }

    const auto key = script.hash();
    const auto& branches = scan.account.branches;
    const auto owner = std::find_if(branches.begin(), branches.end(),
        [&](const watched_branch& branch) NOEXCEPT
        {
            return branch.keys.contains(key);
        });

    const auto mine = owner != branches.end();
    const auto& ops = script.ops();
    const auto witness = chain::script::is_pay_witness_pattern(ops);
    const auto is_script = chain::script::is_pay_script_hash_pattern(ops)
        || chain::script::is_pay_witness_script_hash_pattern(ops);

    json::array labels{};
    if (const auto label = to_label(scan, view, key))
        labels.push_back(json::value(label.value()));

    json::object out
    {
        { "address", address },
        { "scriptPubKey", encode_base16(script.to_data(false)) },
        { "ismine", mine },
        { "solvable", mine },
        { "iswatchonly", false },
        { "isscript", is_script },
        { "iswitness", witness },
        { "labels", std::move(labels) }
    };

    if (witness)
    {
        out["witness_version"] = script.version_value();
        out["witness_program"] = encode_base16(*script.witness_program());
    }

    if (mine)
    {
        const auto index = sign_cast<size_t>(
            std::distance(branches.begin(), owner));
        out["parent_desc"] = owner->descriptor.encoded();
        out["ischange"] = view.internals.at(index);
    }

    send_result(json::value(std::move(out)));
}

// The address index makes a rescan unnecessary.
void protocol_bitcoind_wallet::handle_rescan_block_chain(const code& ec,
    rpc_interface::rescan_block_chain, double start_height,
    const std::optional<double>& stop_height) NOEXCEPT
{
    if (stopped(ec))
        return;

    std::string name{};
    if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    const auto top = archive().get_top_confirmed();
    const auto start = to_count(start_height);
    const auto stop = stop_height.has_value() ? to_count(*stop_height) : top;
    if (start > stop || stop > top)
    {
        send_error_message(error::bitcoind::invalid_parameter,
            "Invalid start_height or stop_height");
        return;
    }

    send_result(json::value(json::object
    {
        { "start_height", start },
        { "stop_height", stop }
    }));
}

// History.
// ----------------------------------------------------------------------------

void protocol_bitcoind_wallet::handle_get_transaction(const code& ec,
    rpc_interface::get_transaction, const std::string& txid, bool,
    bool verbose) NOEXCEPT
{
    if (stopped(ec))
        return;

    std::string name{};
    if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    hash_digest hash{};
    if (!decode_hash(hash, txid))
    {
        send_error_message(error::bitcoind::invalid_parameter,
            "txid must be hexadecimal string (not '" + txid + "') and "
            "length of it must be divisible by 2");
        return;
    }

    read_history(name, false,
        BIND(finish_get_transaction,
            _1, hash, verbose, to_view(name)));
}

code protocol_bitcoind_wallet::finish_get_transaction(wallet_scan& scan,
    const hash_digest& hash, bool verbose,
    const wallet_view& view) const NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& history = scan.history;
    const auto item = std::find_if(history.begin(), history.end(),
        [&](const wallet_tx& item) NOEXCEPT
        {
            return scan.txs.at(item.index).hash == hash;
        });

    if (item == history.end())
    {
        scan.failed = failure
        {
            error::bitcoind::invalid_address_or_key,
            "Invalid or non-wallet transaction id"
        };

        return error::success;
    }

    const auto& tx = scan.txs.at(item->index);
    const auto full = archive().get_transaction(tx.link, true);
    if (!full)
        return database::error::integrity;

    uint64_t credit{};
    if (!is_immature(tx, item->depth))
        for (const auto& output: tx.outputs)
            credit = ceilinged_add(credit, output.value);

    const auto debit = possible_sign_cast<int64_t>(item->debit);
    const auto value = possible_sign_cast<int64_t>(item->value);
    const auto fee = is_zero(item->debit) ? 0 : value - debit;
    const auto net = possible_sign_cast<int64_t>(credit) - debit;

    json::object out{ { "amount", to_amount(net - fee) } };
    if (!is_zero(item->debit))
        out["fee"] = to_amount(fee);

    inject_wallet_tx(out, scan, *item, *full);

    json::array details{};
    if (!list_entries(details, scan, view, *item, 0, false, {}, false))
        return database::error::integrity;

    out["details"] = std::move(details);
    out["hex"] = encode_base16(full->to_data(true));
    if (verbose)
    {
        auto decoded = value_from(bc::bitcoind(*full, flags_));
        inject_scripts(decoded.as_object(), *full);
        out["decoded"] = std::move(decoded);
    }

    out["lastprocessedblock"] = json::object
    {
        { "hash", encode_hash(scan.hash) },
        { "height", scan.height }
    };

    scan.result = json::value(std::move(out));
    return error::success;
}

// Entries are taken newest first and returned oldest first.
void protocol_bitcoind_wallet::handle_list_transactions(const code& ec,
    rpc_interface::list_transactions, const std::optional<std::string>& label,
    double count, double skip, bool) NOEXCEPT
{
    if (stopped(ec))
        return;

    std::string name{};
    if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    if (count < 0.0)
    {
        send_error_message(error::bitcoind::invalid_parameter,
            "Negative count");
        return;
    }

    if (skip < 0.0)
    {
        send_error_message(error::bitcoind::invalid_parameter,
            "Negative from");
        return;
    }

    const auto filter = label.has_value() && label.value() != "*" ? label :
        std::optional<std::string>{};

    const auto taken = to_count(count);
    const auto skipped = to_count(skip);
    read_history(name, false,
        BIND(finish_list_transactions,
            _1, filter, taken, skipped, to_view(name)));
}

code protocol_bitcoind_wallet::finish_list_transactions(wallet_scan& scan,
    const std::optional<std::string>& filter, size_t taken, size_t skipped,
    const wallet_view& view) const NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto ordered = to_ordered(scan);
    const auto wanted = ceilinged_add(taken, skipped);

    json::array entries{};
    for (auto it = ordered.rbegin(); it != ordered.rend(); ++it)
    {
        if (!list_entries(entries, scan, view, **it, 0, true, filter,
            false))
            return database::error::integrity;

        if (entries.size() >= wanted)
            break;
    }

    const auto first = std::min(skipped, entries.size());
    const auto last = first + std::min(taken, entries.size() - first);

    json::array out{};
    for (auto at = last; at > first; --at)
        out.push_back(std::move(entries.at(sub1(at))));

    scan.result = json::value(std::move(out));
    return error::success;
}

// A block of a branch not confirmed lists its wallet txs as removed.
void protocol_bitcoind_wallet::handle_list_since_block(const code& ec,
    rpc_interface::list_since_block,
    const std::optional<std::string>& blockhash, double target_confirmations,
    bool, bool include_removed, bool include_change,
    const std::optional<std::string>& label) NOEXCEPT
{
    if (stopped(ec))
        return;

    std::string name{};
    if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    if (target_confirmations < 1.0)
    {
        send_error_message(error::bitcoind::invalid_parameter,
            "Invalid parameter");
        return;
    }

    if (label.has_value() && label.value() == "*")
    {
        send_error_message(error::bitcoind::wallet_invalid_label_name,
            "Invalid label name");
        return;
    }

    std::optional<hash_digest> since{};
    if (blockhash.has_value() && !blockhash->empty())
    {
        hash_digest hash{};
        if (!decode_hash(hash, blockhash.value()))
        {
            send_error_message(error::bitcoind::invalid_parameter,
                "blockhash must be hexadecimal string (not '" +
                blockhash.value() + "') and length of it must be divisible "
                "by 2");
            return;
        }

        since = hash;
    }

    const auto target = to_count(target_confirmations);
    read_history(name, false,
        BIND(finish_list_since_block,
            _1, since, target, include_removed, include_change, label,
            to_view(name)));
}

code protocol_bitcoind_wallet::finish_list_since_block(wallet_scan& scan,
    const std::optional<hash_digest>& since, size_t target,
    bool include_removed, bool include_change,
    const std::optional<std::string>& label,
    const wallet_view& view) const NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& query = archive();
    std::optional<size_t> fork{};
    std::unordered_set<database::tx_link::integer> stale{};
    if (since.has_value())
    {
        auto block = query.to_header(since.value());
        if (block.is_terminal())
        {
            scan.failed = failure
            {
                error::bitcoind::invalid_address_or_key,
                "Block not found"
            };

            return error::success;
        }

        while (!query.is_confirmed_block(block))
        {
            for (const auto link: query.to_transactions(block))
                stale.insert(link);

            block = query.to_parent(block);
            if (block.is_terminal())
                return database::error::integrity;
        }

        size_t height{};
        if (!query.get_height(height, block))
            return database::error::integrity;

        fork = height;
    }

    const auto ordered = to_ordered(scan);
    uint64_t threshold{ max_uint64 };
    if (fork.has_value())
        threshold = add1(floored_subtract(scan.height, fork.value()));

    json::array transactions{};
    json::array removed{};
    for (const auto item: ordered)
    {
        if (system::absolute(item->depth) < threshold &&
            !list_entries(transactions, scan, view, *item, 0, true, label,
                include_change))
            return database::error::integrity;

        const auto& link = scan.txs.at(item->index).link;
        if (include_removed && stale.contains(link.value) &&
            !list_entries(removed, scan, view, *item, min_int64, true,
                label, include_change))
            return database::error::integrity;
    }

    const auto depth = std::min(target, add1(scan.height));
    const auto last = add1(scan.height) - depth;
    const auto lastblock = query.get_header_key(query.to_confirmed(last));

    json::object out{ { "transactions", std::move(transactions) } };
    if (include_removed)
        out["removed"] = std::move(removed);

    out["lastblock"] = encode_hash(lastblock);
    scan.result = json::value(std::move(out));
    return error::success;
}

// Received.
// ----------------------------------------------------------------------------

void protocol_bitcoind_wallet::handle_get_received_by_address(const code& ec,
    rpc_interface::get_received_by_address, const std::string& address,
    double minconf, bool include_immature_coinbase) NOEXCEPT
{
    if (stopped(ec))
        return;

    std::string name{};
    if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    chain::script script{};
    if (output_script(script, address, p2kh_, p2sh_, witness_))
    {
        send_error_message(error::bitcoind::invalid_address_or_key,
            "Invalid Bitcoin address");
        return;
    }

    const auto key = script.hash();
    const auto minimum = to_count(minconf);
    read_history(name, true,
        BIND(finish_get_received_by_address,
            _1, key, minimum, include_immature_coinbase));
}

code protocol_bitcoind_wallet::finish_get_received_by_address(
    wallet_scan& scan, const hash_digest& key, size_t minimum,
    bool include_immature_coinbase) const NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& branches = scan.account.branches;
    if (std::ranges::none_of(branches,
        [&](const watched_branch& branch) NOEXCEPT
        {
            return branch.keys.contains(key);
        }))
    {
        scan.failed = failure
        {
            error::bitcoind::wallet_error, "Address not found in wallet"
        };

        return error::success;
    }

    const auto tallies = to_tallies(scan, minimum,
        include_immature_coinbase);

    const auto tally = tallies.find(key);
    scan.result = to_btc(tally == tallies.end() ? 0 : tally->second.amount);
    return error::success;
}

void protocol_bitcoind_wallet::handle_get_received_by_label(const code& ec,
    rpc_interface::get_received_by_label, const std::string& label,
    double minconf, bool include_immature_coinbase) NOEXCEPT
{
    if (stopped(ec))
        return;

    std::string name{};
    if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    if (label == "*")
    {
        send_error_message(error::bitcoind::wallet_invalid_label_name,
            "Invalid label name");
        return;
    }

    const auto minimum = to_count(minconf);
    read_history(name, true,
        BIND(finish_get_received_by_label,
            _1, label, minimum, include_immature_coinbase, to_view(name)));
}

code protocol_bitcoind_wallet::finish_get_received_by_label(wallet_scan& scan,
    const std::string& label, size_t minimum, bool include_immature_coinbase,
    const wallet_view& view) const NOEXCEPT
{
    BC_ASSERT(!stranded());

    uint64_t amount{};
    for (const auto& [key, tally]: to_tallies(scan, minimum,
        include_immature_coinbase))
        if (to_label(scan, view, key) == label)
            amount = ceilinged_add(amount, tally.amount);

    scan.result = to_btc(amount);
    return error::success;
}

void protocol_bitcoind_wallet::handle_list_received_by_address(
    const code& ec, rpc_interface::list_received_by_address, double minconf,
    bool include_empty, bool, const std::optional<std::string>& address_filter,
    bool include_immature_coinbase) NOEXCEPT
{
    if (stopped(ec))
        return;

    std::optional<hash_digest> filter{};
    if (address_filter.has_value())
    {
        chain::script script{};
        if (output_script(script, address_filter.value(), p2kh_, p2sh_,
            witness_))
        {
            send_error_message(error::bitcoind::wallet_error,
                "address_filter parameter was invalid");
            return;
        }

        filter = script.hash();
    }

    list_received(false, to_count(minconf), include_empty, filter,
        include_immature_coinbase);
}

void protocol_bitcoind_wallet::handle_list_received_by_label(const code& ec,
    rpc_interface::list_received_by_label, double minconf,
    bool include_empty, bool, bool include_immature_coinbase) NOEXCEPT
{
    if (stopped(ec))
        return;

    list_received(true, to_count(minconf), include_empty, {},
        include_immature_coinbase);
}

// The address book lists labeled addresses and used receive addresses.
void protocol_bitcoind_wallet::list_received(bool by_label, size_t minimum,
    bool include_empty, const std::optional<hash_digest>& filter,
    bool immature) NOEXCEPT
{
    std::string name{};
    if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    read_history(name, true,
        BIND(finish_list_received,
            _1, by_label, minimum, include_empty, filter, immature,
            to_view(name)));
}

code protocol_bitcoind_wallet::finish_list_received(wallet_scan& scan,
    bool by_label, size_t minimum, bool include_empty,
    const std::optional<hash_digest>& filter, bool immature,
    const wallet_view& view) const NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto tallies = to_tallies(scan, minimum, immature);
    const auto confirmations = [](int64_t depth) NOEXCEPT
    {
        return depth == max_int64 ? 0 : depth;
    };

    json::array out{};
    std::map<std::string, wallet_tally> labels{};
    for (const auto& [key, entry]: to_book(scan, view))
    {
        if (!entry.receive ||
            (filter.has_value() && key != filter.value()))
            continue;

        const auto found = tallies.find(key);
        if (found == tallies.end() && !include_empty)
            continue;

        const auto tally = found == tallies.end() ? wallet_tally{} :
            found->second;

        if (by_label)
        {
            auto& total = labels[entry.label];
            total.amount = ceilinged_add(total.amount, tally.amount);
            total.depth = std::min(total.depth, tally.depth);
            continue;
        }

        json::array txids{};
        for (const auto& txid: tally.txids)
            txids.push_back(json::value(encode_hash(txid)));

        out.push_back(json::object
        {
            { "address", entry.address },
            { "amount", to_btc(tally.amount) },
            { "confirmations", confirmations(tally.depth) },
            { "label", entry.label },
            { "txids", std::move(txids) }
        });
    }

    for (const auto& [label, total]: labels)
    {
        out.push_back(json::object
        {
            { "amount", to_btc(total.amount) },
            { "confirmations", confirmations(total.depth) },
            { "label", label }
        });
    }

    scan.result = json::value(std::move(out));
    return error::success;
}

// Labels.
// ----------------------------------------------------------------------------

void protocol_bitcoind_wallet::handle_set_label(const code& ec,
    rpc_interface::set_label, const std::string& address,
    const std::string& label) NOEXCEPT
{
    if (stopped(ec))
        return;

    std::string name{};
    if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    if (label == "*")
    {
        send_error_message(error::bitcoind::wallet_invalid_label_name,
            "Invalid label name");
        return;
    }

    chain::script script{};
    if (output_script(script, address, p2kh_, p2sh_, witness_))
    {
        send_error_message(error::bitcoind::invalid_address_or_key,
            "Invalid Bitcoin address");
        return;
    }

    const auto key = script.hash();
    const auto encoded = to_address(script, p2kh_, p2sh_, witness_);
    scan_wallet(name, scan_depth::keys,
        BIND(complete_set_label,
            _1, _2, name, key, encoded, label));
}

void protocol_bitcoind_wallet::complete_set_label(const code& ec,
    const wallet_scan& scan, const std::string& name, const hash_digest& key,
    const std::string& encoded, const std::string& label) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        send_error(ec);
        return;
    }

    const auto wallet = wallets_.find(name);
    if (wallet == wallets_.end())
    {
        send_wallet_error(error::bitcoind::wallet_not_found);
        return;
    }

    const auto mine = std::ranges::any_of(scan.account.branches,
        [&](const watched_branch& branch) NOEXCEPT
        {
            return branch.keys.contains(key);
        });

    wallet->second.labels.insert_or_assign(key,
        watch_label{ encoded, label, mine });

    send_result(null_t{});
}

void protocol_bitcoind_wallet::handle_list_labels(const code& ec,
    rpc_interface::list_labels,
    const std::optional<std::string>& purpose) NOEXCEPT
{
    if (stopped(ec))
        return;

    std::string name{};
    if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    if (purpose.has_value() && purpose.value() != "send" &&
        purpose.value() != "receive" && purpose.value() != "refund")
    {
        send_error_message(error::bitcoind::invalid_address_or_key,
            "'" + purpose.value() + "' is not a valid purpose, should be one "
            "of 'send', 'receive' or 'refund'");
        return;
    }

    scan_wallet(name, scan_depth::keys,
        BIND(complete_list_labels,
            _1, _2, purpose, to_view(name)));
}

void protocol_bitcoind_wallet::complete_list_labels(const code& ec,
    const wallet_scan& scan, const std::optional<std::string>& purpose,
    const wallet_view& view) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        send_error(ec);
        return;
    }

    std::set<std::string> labels{};
    for (const auto& entry: to_book(scan, view))
    {
        const auto& label = entry.second;
        const auto kind = label.receive ? "receive" : "send";
        if (!purpose.has_value() || purpose.value() == kind)
            labels.insert(label.label);
    }

    json::array out{};
    for (const auto& label: labels)
        out.push_back(json::value(label));

    send_result(json::value(std::move(out)));
}

void protocol_bitcoind_wallet::handle_get_addresses_by_label(const code& ec,
    rpc_interface::get_addresses_by_label, const std::string& label) NOEXCEPT
{
    if (stopped(ec))
        return;

    std::string name{};
    if (const auto selected = select_wallet(name))
    {
        send_wallet_error(selected);
        return;
    }

    if (label == "*")
    {
        send_error_message(error::bitcoind::wallet_invalid_label_name,
            "Invalid label name");
        return;
    }

    scan_wallet(name, scan_depth::keys,
        BIND(complete_get_addresses_by_label,
            _1, _2, label, to_view(name)));
}

void protocol_bitcoind_wallet::complete_get_addresses_by_label(const code& ec,
    const wallet_scan& scan, const std::string& label,
    const wallet_view& view) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        send_error(ec);
        return;
    }

    json::object out{};
    for (const auto& entry: to_book(scan, view))
    {
        const auto& book = entry.second;
        if (book.label == label)
            out[book.address] = json::object
            {
                { "purpose", book.receive ? "receive" : "send" }
            };
    }

    if (out.empty())
    {
        send_error_message(error::bitcoind::wallet_invalid_label_name,
            "No addresses with label " + label);
        return;
    }

    send_result(json::value(std::move(out)));
}

// Scans.
// ----------------------------------------------------------------------------

// The wallet named by the endpoint path (/wallet/<name>), if any.
bool protocol_bitcoind_wallet::endpoint_wallet(std::string& name) const NOEXCEPT
{
    BC_ASSERT(stranded());

    constexpr std::string_view prefix{ "/wallet/" };
    const auto& request = get_request();
    if (!request)
        return false;

    wallet::uri uri{};
    if (!uri.decode(request->target()))
        return false;

    const auto path = uri.path();
    if (!path.starts_with(prefix))
        return false;

    name = path.substr(prefix.size());
    return true;
}

// The wallet of the endpoint, else the only one loaded.
code protocol_bitcoind_wallet::select_wallet(std::string& name) const NOEXCEPT
{
    BC_ASSERT(stranded());

    if (endpoint_wallet(name))
    {
        if (!wallets_.contains(name))
            return error::bitcoind::wallet_not_found;

        return error::success;
    }

    if (wallets_.empty())
        return error::bitcoind::wallet_not_found;

    if (!is_one(wallets_.size()))
        return error::bitcoind::wallet_not_specified;

    name = wallets_.begin()->first;
    return error::success;
}

void protocol_bitcoind_wallet::send_wallet_error(const code& ec) NOEXCEPT
{
    if (ec == error::bitcoind::wallet_not_specified)
        send_error_message(ec, "Wallet file not specified (must request "
            "wallet RPC through /wallet/<filename> uri-path).");
    else
        send_error_message(ec, "Requested wallet does not exist or is not "
            "loaded");
}

void protocol_bitcoind_wallet::scan_wallet(const std::string& name,
    scan_depth depth, wallet_scan::handler&& handler) NOEXCEPT
{
    BC_ASSERT(stranded());

    const auto scan = to_shared<wallet_scan>();
    scan->name = name;
    scan->depth = depth;
    scan->complete = std::move(handler);
    for (const auto& entry: wallets_.at(name).descriptors)
        scan->account.branches.push_back(
        {
            .descriptor = entry.descriptor,
            .next = entry.next
        });

    PARALLEL(do_scan_wallet, scan, gate());
}

void protocol_bitcoind_wallet::do_scan_wallet(const wallet_scan_ptr& scan,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& query = archive();
    if (!query.address_enabled())
    {
        POST(complete_wallet_scan, error::bitcoind::method_not_found, scan,
            gate);
        return;
    }

    const auto limit = options().maximum_history;
    scan->height = query.get_top_confirmed();
    scan->hash = query.get_top_confirmed_hash();

    watched_walks walks{};
    for (auto& branch: scan->account.branches)
    {
        const auto ec = scan->depth == scan_depth::keys ?
            scan_branch(branch, query, canceled_, limit, watch_gap, turbo_) :
            scan_branch(walks, branch, query, canceled_, limit, watch_gap,
                turbo_);

        if (ec)
        {
            POST(complete_wallet_scan, ec, scan, gate);
            return;
        }
    }

    code ec{};
    switch (scan->depth)
    {
        case scan_depth::count:
            ec = scan_count(scan, gate, walks);
            break;
        case scan_depth::coins:
            ec = scan_coins(scan, gate, walks);
            break;
        case scan_depth::history:
            ec = scan_history(scan, gate, walks);
            break;
        case scan_depth::keys:
        default:
            break;
    }

    if (ec || scan->depth == scan_depth::keys)
        POST(complete_wallet_scan, ec, scan, gate);
}

// Confirmed txs are counted here, unconfirmed by pool state.
code protocol_bitcoind_wallet::scan_count(const wallet_scan_ptr& scan,
    const gate_t::ptr& gate, const watched_walks& walks) NOEXCEPT
{
    BC_ASSERT(!stranded());

    size_t confirmed{};
    const auto pending = to_shared<database::tx_links>();
    if (const auto ec = get_watched_count(confirmed, *pending, archive(),
        canceled_, scan->account, walks, options().maximum_history, turbo_))
        return ec;

    get_states(pending, true,
        BIND(handle_count_states, _1, _2, scan, gate, confirmed));

    return error::success;
}

void protocol_bitcoind_wallet::handle_count_states(const code& ec,
    const node::pool_states_cptr& states, const wallet_scan_ptr& scan,
    const gate_t::ptr& gate, size_t confirmed) NOEXCEPT
{
    if (!ec)
    {
        scan->txcount = confirmed;
        for (const auto& state: *states)
            if (state.second.state == database::tx_state::confirmable)
                ++scan->txcount;
    }

    POST(complete_wallet_scan, ec, scan, gate);
}

// The unspent outputs of each used key, pending outputs by pool state.
code protocol_bitcoind_wallet::scan_coins(const wallet_scan_ptr& scan,
    const gate_t::ptr& gate, const watched_walks& walks) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& query = archive();
    const auto limit = options().maximum_history;
    std::unordered_set<hash_digest> unique{};
    const auto pending = to_shared<database::tx_links>();
    const auto& branches = scan->account.branches;
    for (size_t branch{}; branch < branches.size(); ++branch)
    {
        for (const auto& script: branches.at(branch).used)
        {
            if (!unique.insert(script.key).second)
                continue;

            auto& unspent = scan->unspent.emplace_back();
            unspent.branch = branch;
            unspent.key = script.key;
            const auto walk = walks.find(script.key);
            const auto ec = walk == walks.end() ?
                query.get_unspent(canceled_, unspent.outputs, unspent.pending,
                    script.key, limit, turbo_) :
                query.get_unspent(canceled_, unspent.outputs, unspent.pending,
                    walk->second.outputs, turbo_);

            if (ec)
                return ec;

            const auto txs = database::pending_output::to_txs(unspent.pending);
            pending->insert(pending->end(), txs.begin(), txs.end());
        }
    }

    get_states(pending, true, BIND(handle_coin_states, _1, _2, scan, gate));
    return error::success;
}

void protocol_bitcoind_wallet::handle_coin_states(const code& ec,
    const node::pool_states_cptr& states, const wallet_scan_ptr& scan,
    const gate_t::ptr& gate) NOEXCEPT
{
    auto result = ec;
    for (auto& unspent: scan->unspent)
    {
        if (result)
            break;

        if (!database::unspent_output::filter_sort_and_dedup(unspent.outputs,
            unspent.pending, *states))
            result = database::error::integrity;
    }

    POST(complete_wallet_scan, result, scan, gate);
}

void protocol_bitcoind_wallet::complete_wallet_scan(const code& ec,
    const wallet_scan_ptr& scan, const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    scan->complete(ec, *scan);
}

// History scans.
// ----------------------------------------------------------------------------
// Unlike other wallet queries, history includes txs conflicted by a confirmed
// tx, and txs of blocks no longer confirmed, as these remain in the store.

void protocol_bitcoind_wallet::read_history(const std::string& name,
    bool outcomes, wallet_scan::finisher&& finish) NOEXCEPT
{
    BC_ASSERT(stranded());

    const auto scan = to_shared<wallet_scan>();
    scan->name = name;
    scan->depth = scan_depth::history;
    scan->outcomes = outcomes;
    scan->finish = std::move(finish);
    scan->complete = BIND(send_scan_result, _1, _2);

    for (const auto& entry: wallets_.at(name).descriptors)
        scan->account.branches.push_back(
        {
            .descriptor = entry.descriptor,
            .next = entry.next
        });

    PARALLEL(do_scan_wallet, scan, gate());
}

// Each tx with its value, its debit to the wallet, its prevouts, its depth if
// confirmed or conflicted by a confirmed tx, and the spenders of its prevouts.
code protocol_bitcoind_wallet::scan_history(const wallet_scan_ptr& scan,
    const gate_t::ptr& gate, const watched_walks& walks) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& query = archive();
    const auto& txs = scan->txs;
    if (const auto ec = get_watched_txs(scan->txs, query, canceled_,
        scan->account, walks, options().maximum_history, turbo_))
        return ec;

    auto& history = scan->history;
    history.resize(txs.size());
    std::unordered_map<database::tx_link::integer, size_t> positions{};
    for (size_t index{}; index < txs.size(); ++index)
    {
        history.at(index).index = index;
        positions.emplace(txs.at(index).link.value, index);
    }

    std::atomic_bool fail{};
    const auto top = scan->height;
    const auto policy = poolstl::execution::par_if(turbo_);
    std::for_each(policy, history.begin(), history.end(),
        [&](wallet_tx& item) NOEXCEPT
        {
            if (canceled_ || fail)
                return;

            const auto& tx = txs.at(item.index);
            for (const auto& input: tx.inputs)
                item.debit = ceilinged_add(item.debit, input.value);

            for (const auto& output: query.to_outputs(tx.link))
            {
                uint64_t value{};
                if (!query.get_value(value, output))
                {
                    fail = true;
                    return;
                }

                item.value = ceilinged_add(item.value, value);
            }

            item.prevouts = query.to_prevouts(tx.link);
            if (tx.height.has_value())
            {
                item.depth = to_depth(top, tx.height.value());
                item.time = tx.time;
                return;
            }

            for (const auto prevout: item.prevouts)
            {
                if (prevout == database::output_link::terminal)
                    continue;

                for (const auto spender: query.to_spenders(prevout))
                {
                    const auto rival = query.to_input_tx(spender);
                    if (rival.is_terminal() || rival == tx.link)
                        continue;

                    size_t height{};
                    if (query.get_tx_height(height, rival))
                        item.depth = std::min(item.depth,
                            -to_depth(top, height));
                    else if (!positions.contains(rival.value))
                        item.rivals.push_back(rival.value);
                }
            }
        });

    if (fail)
        return database::error::integrity;

    if (canceled_)
        return database::error::query_canceled;

    std::unordered_map<database::output_link::integer, std::vector<size_t>>
        spends{};
    for (const auto& item: history)
        for (const auto prevout: item.prevouts)
            if (prevout != database::output_link::terminal)
                spends[prevout].push_back(item.index);

    const auto pending = to_shared<database::tx_links>();
    for (auto& item: history)
    {
        std::set<size_t> others{};
        for (const auto prevout: item.prevouts)
            if (prevout != database::output_link::terminal)
                for (const auto other: spends.at(prevout))
                    if (other != item.index)
                        others.insert(other);

        for (const auto other: others)
            item.conflicts.push_back(txs.at(other).hash);

        auto& rivals = item.rivals;
        std::ranges::sort(rivals);
        const auto [first, last] = std::ranges::unique(rivals);
        rivals.erase(first, last);

        const auto& tx = txs.at(item.index);
        if (!tx.height.has_value())
            pending->push_back(tx.link.value);

        pending->insert(pending->end(), rivals.begin(), rivals.end());
    }

    get_states(pending, true, BIND(handle_history_states, _1, _2, scan, gate));
    return error::success;
}

// Pool state sets the time and trust of each unconfirmed tx, and the pooled
// rivals outside the wallet.
void protocol_bitcoind_wallet::handle_history_states(const code& ec,
    const node::pool_states_cptr& states, const wallet_scan_ptr& scan,
    const gate_t::ptr& gate) NOEXCEPT
{
    if (ec)
    {
        POST(complete_wallet_scan, ec, scan, gate);
        return;
    }

    const auto& query = archive();
    const auto& txs = scan->txs;
    auto& history = scan->history;
    const auto confirmable = [&](database::tx_link::integer link) NOEXCEPT
    {
        const auto found = states->find(link);
        return found != states->end() &&
            found->second.state == database::tx_state::confirmable;
    };

    std::unordered_map<hash_digest, size_t> positions{};
    for (auto& item: history)
    {
        const auto& tx = txs.at(item.index);
        positions.emplace(tx.hash, item.index);
        if (!tx.height.has_value())
        {
            if (const auto found = states->find(tx.link.value);
                found != states->end())
                item.time = found->second.time;

            item.confirmable = confirmable(tx.link.value);
        }

        for (const auto rival: item.rivals)
            if (confirmable(rival))
                item.pooled.push_back(query.get_tx_key(rival));
    }

    // Trusted if confirmed, or confirmable with each input spending a wallet
    // output of a trusted tx.
    std::vector<std::optional<bool>> trusted(history.size());
    std::function<bool(size_t)> is_trusted = [&](size_t index) NOEXCEPT
    {
        auto& known = trusted.at(index);
        if (known.has_value())
            return known.value();

        const auto& item = history.at(index);
        const auto& tx = txs.at(index);
        known = item.depth > 0;
        if (is_zero(item.depth) && item.confirmable &&
            !is_zero(item.debit) && tx.inputs.size() == item.prevouts.size())
        {
            known = std::ranges::all_of(tx.inputs,
                [&](const watched_input& input) NOEXCEPT
                {
                    const auto parent = positions.find(input.prevout.hash());
                    return parent != positions.end() &&
                        is_trusted(parent->second);
                });
        }

        return known.value();
    };

    for (auto& item: history)
        item.trusted = is_trusted(item.index);

    if (scan->outcomes)
    {
        const auto receipts = to_shared(get_watched_receipts(txs, *states));
        get_components(receipts,
            BIND(handle_history_components, _1, _2, scan, gate));
        return;
    }

    finish_history(error::success, scan, gate);
}

// Sums count a conflicted pending tx only in the outcome of least value.
void protocol_bitcoind_wallet::handle_history_components(const code& ec,
    const node::pool_components_cptr& components,
    const wallet_scan_ptr& scan, const gate_t::ptr& gate) NOEXCEPT
{
    if (ec)
    {
        POST(complete_wallet_scan, ec, scan, gate);
        return;
    }

    std::unordered_set<database::tx_link::integer> conflicted{};
    std::unordered_set<database::tx_link::integer> chosen{};
    for (const auto& component: *components)
    {
        conflicted.insert(component.txs.begin(), component.txs.end());
        chosen.insert(component.pessimistic.begin(),
            component.pessimistic.end());
    }

    for (auto& item: scan->history)
    {
        const auto link = scan->txs.at(item.index).link.value;
        item.counted = item.depth > 0 || (item.confirmable &&
            (!conflicted.contains(link) || chosen.contains(link)));
    }

    finish_history(error::success, scan, gate);
}

void protocol_bitcoind_wallet::finish_history(const code& ec,
    const wallet_scan_ptr& scan, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto result = ec ? ec : scan->finish(*scan);
    POST(complete_wallet_scan, result, scan, gate);
}

void protocol_bitcoind_wallet::send_scan_result(const code& ec,
    const wallet_scan& scan) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        send_error(ec);
        return;
    }

    if (scan.failed.has_value())
    {
        send_error_message(scan.failed->first,
            std::string{ scan.failed->second });
        return;
    }

    send_result(json::value(scan.result));
}

// The fields of a wallet tx common to its entries.
void protocol_bitcoind_wallet::inject_wallet_tx(json::object& out,
    const wallet_scan& scan, const wallet_tx& item,
    const chain::transaction& tx) const NOEXCEPT
{
    const auto& query = archive();
    const auto& watched = scan.txs.at(item.index);
    out["confirmations"] = item.depth;
    if (watched.coinbase)
        out["generated"] = true;

    if (watched.height.has_value())
    {
        const auto height = watched.height.value();
        const auto block = query.get_header_key(query.to_confirmed(height));
        out["blockhash"] = encode_hash(block);
        out["blockheight"] = height;
        out["blockindex"] = watched.position;
        out["blocktime"] = watched.time;
    }
    else
    {
        out["trusted"] = item.trusted;
    }

    json::array conflicts{};
    for (const auto& hash: item.conflicts)
        conflicts.push_back(json::value(encode_hash(hash)));

    json::array pooled{};
    for (const auto& hash: item.pooled)
        pooled.push_back(json::value(encode_hash(hash)));

    out["txid"] = encode_hash(watched.hash);
    out["wtxid"] = encode_hash(tx.hash(true));
    out["walletconflicts"] = std::move(conflicts);
    out["mempoolconflicts"] = std::move(pooled);
    out["time"] = item.time;
    out["timereceived"] = item.time;
}

// The send entries of a tx debiting the wallet, unless filtered by label, then
// its receive entries if deep enough. Change is neither, unless included.
bool protocol_bitcoind_wallet::list_entries(json::array& out,
    const wallet_scan& scan, const wallet_view& view, const wallet_tx& item,
    int64_t minimum, bool verbose, const std::optional<std::string>& label,
    bool change) const NOEXCEPT
{
    const auto& watched = scan.txs.at(item.index);
    const auto tx = archive().get_transaction(watched.link, true);
    if (!tx)
        return false;

    const auto& branches = scan.account.branches;
    const auto sent = !is_zero(item.debit);
    const auto debit = possible_sign_cast<int64_t>(item.debit);
    const auto fee = debit - possible_sign_cast<int64_t>(item.value);

    struct output_entry
    {
        uint32_t index{};
        uint64_t value{};
        hash_digest key{};
        std::string address{};
        bool mine{};
    };

    std::vector<output_entry> sends{};
    std::vector<output_entry> receives{};
    const auto& outputs = *tx->outputs_ptr();
    for (uint32_t index{}; index < outputs.size(); ++index)
    {
        const auto& output = *outputs.at(index);
        const auto key = output.script().hash();
        const auto mine = std::ranges::any_of(branches,
            [&](const watched_branch& branch) NOEXCEPT
            {
                return branch.keys.contains(key);
            });

        if (sent && !change && mine && is_change(scan, view, key))
            continue;

        output_entry entry
        {
            index,
            output.value(),
            key,
            to_address(output.script(), p2kh_, p2sh_, witness_),
            mine
        };

        if (sent)
            sends.push_back(entry);

        if (mine)
            receives.push_back(std::move(entry));
    }

    if (!label.has_value())
    {
        for (const auto& entry: sends)
        {
            json::object item_entry{};
            if (!entry.address.empty())
                item_entry["address"] = entry.address;

            item_entry["category"] = "send";
            item_entry["amount"] = to_amount(
                -possible_sign_cast<int64_t>(entry.value));

            if (const auto name = to_label(scan, view, entry.key))
                item_entry["label"] = name.value();

            item_entry["vout"] = entry.index;
            item_entry["fee"] = to_amount(-fee);
            if (verbose)
                inject_wallet_tx(item_entry, scan, item, *tx);

            item_entry["abandoned"] = false;
            out.push_back(std::move(item_entry));
        }
    }

    if (item.depth < minimum)
        return true;

    for (const auto& entry: receives)
    {
        const auto name = to_label(scan, view, entry.key);
        if (label.has_value() && name != label)
            continue;

        json::array parents{};
        for (const auto& branch: branches)
            if (branch.keys.contains(entry.key))
                parents.push_back(json::value(branch.descriptor.encoded()));

        json::object item_entry{};
        if (!entry.address.empty())
            item_entry["address"] = entry.address;

        item_entry["parent_descs"] = std::move(parents);
        if (!watched.coinbase)
            item_entry["category"] = "receive";
        else if (item.depth < 1)
            item_entry["category"] = "orphan";
        else if (is_immature(watched, item.depth))
            item_entry["category"] = "immature";
        else
            item_entry["category"] = "generate";

        item_entry["amount"] = to_btc(entry.value);
        if (name.has_value())
            item_entry["label"] = name.value();

        item_entry["vout"] = entry.index;
        item_entry["abandoned"] = false;
        if (verbose)
            inject_wallet_tx(item_entry, scan, item, *tx);

        out.push_back(std::move(item_entry));
    }

    return true;
}

// Utilities.
// ----------------------------------------------------------------------------

// A json number as a count, negative as zero.
size_t protocol_bitcoind_wallet::to_count(double value) NOEXCEPT
{
    return value > 0.0 ? static_cast<size_t>(value) : zero;
}

// The confirmations of a block at height, below or at top.
int64_t protocol_bitcoind_wallet::to_depth(size_t top, size_t height) NOEXCEPT
{
    return possible_sign_cast<int64_t>(add1(floored_subtract(top, height)));
}

// A signed satoshi amount as btc.
json::value protocol_bitcoind_wallet::to_amount(int64_t satoshis) NOEXCEPT
{
    return json::value(json::decimal{ satoshis, btc_decimal_places });
}

// A coinbase tx with outputs not yet spendable.
bool protocol_bitcoind_wallet::is_immature(const watched_tx& tx,
    int64_t depth) NOEXCEPT
{
    return tx.coinbase && depth < possible_sign_cast<int64_t>(
        chain::coinbase_maturity);
}

// The wallet view captured with a request: its labels and branch roles.
protocol_bitcoind_wallet::wallet_view protocol_bitcoind_wallet::to_view(
    const std::string& name) const NOEXCEPT
{
    const auto& wallet = wallets_.at(name);
    wallet_view out{ {}, wallet.labels };
    for (const auto& entry: wallet.descriptors)
        out.internals.push_back(entry.internal);

    return out;
}

// The label of a key, a used receive key labeled empty if not otherwise.
std::optional<std::string> protocol_bitcoind_wallet::to_label(
    const wallet_scan& scan, const wallet_view& view,
    const hash_digest& key) NOEXCEPT
{
    if (const auto found = view.labels.find(key); found != view.labels.end())
        return found->second.label;

    const auto& branches = scan.account.branches;
    for (size_t index{}; index < branches.size(); ++index)
    {
        if (view.internals.at(index))
            continue;

        if (std::ranges::any_of(branches.at(index).used,
            [&](const watched_script& script) NOEXCEPT
            {
                return script.key == key;
            }))
            return std::string{};
    }

    return {};
}

// A key of an internal branch that is not labeled.
bool protocol_bitcoind_wallet::is_change(const wallet_scan& scan,
    const wallet_view& view, const hash_digest& key) NOEXCEPT
{
    if (view.labels.contains(key))
        return false;

    const auto& branches = scan.account.branches;
    for (size_t index{}; index < branches.size(); ++index)
        if (view.internals.at(index) && branches.at(index).keys.contains(key))
            return true;

    return false;
}

// Labeled keys and used receive keys, by key.
protocol_bitcoind_wallet::watch_labels protocol_bitcoind_wallet::to_book(
    const wallet_scan& scan, const wallet_view& view) const NOEXCEPT
{
    auto out = view.labels;
    const auto& branches = scan.account.branches;
    for (size_t index{}; index < branches.size(); ++index)
    {
        if (view.internals.at(index))
            continue;

        const auto& branch = branches.at(index);
        for (const auto& used: branch.used)
        {
            if (out.contains(used.key))
                continue;

            const auto scripts = branch.descriptor.scripts(used.index);
            if (scripts.empty())
                continue;

            const auto address = to_address(scripts.front(), p2kh_, p2sh_,
                witness_);

            if (!address.empty())
                out.emplace(used.key, watch_label{ address, {}, true });
        }
    }

    return out;
}

// Txs ordered confirmed by block and position, then the others by time.
std::vector<const protocol_bitcoind_wallet::wallet_tx*>
protocol_bitcoind_wallet::to_ordered(const wallet_scan& scan) NOEXCEPT
{
    std::vector<const wallet_tx*> out{};
    for (const auto& item: scan.history)
        out.push_back(&item);

    std::ranges::stable_sort(out,
        [&](const wallet_tx* left, const wallet_tx* right) NOEXCEPT
        {
            const auto& one = scan.txs.at(left->index);
            const auto& two = scan.txs.at(right->index);
            if (one.height.has_value() != two.height.has_value())
                return one.height.has_value();

            if (one.height.has_value())
                return std::tie(one.height.value(), one.position) <
                    std::tie(two.height.value(), two.position);

            return left->time < right->time;
        });

    return out;
}

// Receipts by key of counted txs deep enough, a coinbase only once mature or
// with immature included, never unconfirmed.
protocol_bitcoind_wallet::wallet_tallies protocol_bitcoind_wallet::to_tallies(
    const wallet_scan& scan, size_t minimum, bool immature) NOEXCEPT
{
    wallet_tallies out{};
    const auto least = possible_sign_cast<int64_t>(minimum);
    for (const auto& item: scan.history)
    {
        const auto& tx = scan.txs.at(item.index);
        if (!item.counted || item.depth < least)
            continue;

        if (tx.coinbase && (item.depth < 1 ||
            (!immature && is_immature(tx, item.depth))))
            continue;

        for (const auto& output: tx.outputs)
        {
            auto& tally = out[output.key];
            tally.amount = ceilinged_add(tally.amount, output.value);
            tally.depth = std::min(tally.depth, item.depth);
            if (tally.txids.empty() || tally.txids.back() != tx.hash)
                tally.txids.push_back(tx.hash);
        }
    }

    return out;
}

// The descriptor of an importdescriptors request, else its error.
std::optional<protocol_bitcoind_wallet::failure>
protocol_bitcoind_wallet::to_descriptor(watch_descriptor& out,
    const value_t& request) const NOEXCEPT
{
    if (!std::holds_alternative<object_t>(request.value()))
        return failure{ error::bitcoind::type_error, "Expected object" };

    const auto& item = std::get<object_t>(request.value());
    const auto field = [&](const std::string& key) NOEXCEPT -> const value_t*
    {
        const auto it = item.find(key);
        return it == item.end() ? nullptr : &it->second;
    };

    const auto number = [&](const std::string& key) NOEXCEPT
        -> std::optional<double>
    {
        const auto value = field(key);
        if (!value || !std::holds_alternative<number_t>(value->value()))
            return {};

        return std::get<number_t>(value->value());
    };

    const auto boolean = [&](const std::string& key) NOEXCEPT
    {
        const auto value = field(key);
        return value && std::holds_alternative<boolean_t>(value->value()) &&
            std::get<boolean_t>(value->value());
    };

    const auto desc = field("desc");
    if (!desc || !std::holds_alternative<string_t>(desc->value()))
    {
        return failure
        {
            error::bitcoind::invalid_parameter, "Descriptor not found."
        };
    }

    const auto timestamp = field("timestamp");
    if (!timestamp)
    {
        return failure
        {
            error::bitcoind::type_error,
            "Missing required timestamp field for key"
        };
    }

    const auto& text = std::get<string_t>(desc->value());
    if (text.find('#') == std::string::npos)
    {
        return failure
        {
            error::bitcoind::invalid_address_or_key, "Missing checksum"
        };
    }

    const wallet::descriptor descriptor{ text, context_ };
    if (!descriptor)
    {
        return failure
        {
            error::bitcoind::invalid_address_or_key, "Invalid descriptor"
        };
    }

    if (descriptor.has_private_keys())
    {
        return failure
        {
            error::bitcoind::wallet_error,
            "Cannot import private keys to a wallet with private keys "
            "disabled"
        };
    }

    out = {};
    out.descriptor = descriptor;
    out.active = boolean("active");
    out.internal = boolean("internal");
    if (out.active && !descriptor.ranged())
    {
        return failure
        {
            error::bitcoind::invalid_parameter,
            "Active descriptors must be ranged"
        };
    }

    out.end = descriptor.ranged() ? default_range_end : zero;
    if (const auto end = number("range"))
    {
        out.end = possible_narrow_cast<uint32_t>(to_count(*end));
    }
    else if (const auto range = field("range"); range &&
        std::holds_alternative<array_t>(range->value()))
    {
        const auto& pair = std::get<array_t>(range->value());
        if (pair.size() != two ||
            !std::holds_alternative<number_t>(pair.front().value()) ||
            !std::holds_alternative<number_t>(pair.back().value()))
        {
            return failure
            {
                error::bitcoind::invalid_parameter,
                "Range should be of the form [begin,end]"
            };
        }

        const auto first = std::get<number_t>(pair.front().value());
        const auto last = std::get<number_t>(pair.back().value());
        out.begin = possible_narrow_cast<uint32_t>(to_count(first));
        out.end = possible_narrow_cast<uint32_t>(to_count(last));
    }

    out.next = out.begin;
    if (const auto next = number("next_index"))
        out.next = possible_narrow_cast<uint32_t>(to_count(*next));

    const auto& time = timestamp->value();
    out.timestamp = std::holds_alternative<number_t>(time) ?
        to_count(std::get<number_t>(time)) : network::unix_time();

    if (const auto label = field("label"); label &&
        std::holds_alternative<string_t>(label->value()))
        out.label = std::get<string_t>(label->value());

    if (!out.label.empty() && descriptor.ranged())
    {
        return failure
        {
            error::bitcoind::invalid_parameter,
            "Ranged descriptors should not have a label"
        };
    }

    if (!out.label.empty() && out.internal)
    {
        return failure
        {
            error::bitcoind::invalid_parameter,
            "Internal addresses should not have a label"
        };
    }

    return {};
}

// Outputs to the wallet not spent by a confirmed or confirmable tx.
protocol_bitcoind_wallet::wallet_coins protocol_bitcoind_wallet::to_coins(
    const wallet_scan& scan) NOEXCEPT
{
    wallet_coins out{};
    for (const auto& unspent: scan.unspent)
    {
        for (const auto& output: unspent.outputs)
        {
            const auto confirmations = output.confirmed() ?
                add1(floored_subtract(scan.height, output.height)) : zero;

            out.emplace_back(&output, &unspent, confirmations,
                output.confirmed() && is_zero(output.position) &&
                confirmations < coinbase_maturity);
        }
    }

    return out;
}

// The bitcoind address type of a descriptor's scripts.
std::string protocol_bitcoind_wallet::to_address_type(
    const wallet::descriptor& descriptor) NOEXCEPT
{
    const auto scripts = descriptor.scripts(zero);
    if (scripts.empty())
        return {};

    const auto& ops = scripts.front().ops();
    if (chain::script::is_pay_key_hash_pattern(ops))
        return "legacy";

    if (chain::script::is_pay_script_hash_pattern(ops))
        return "p2sh-segwit";

    if (chain::script::is_pay_witness_key_hash_pattern(ops) ||
        chain::script::is_pay_witness_script_hash_pattern(ops))
        return "bech32";

    if (chain::script::is_pay_witness_taproot_pattern(ops))
        return "bech32m";

    return {};
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
