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
    scan_wallet(name, scan_depth::count, [this, blank](const code& ec,
        const wallet_scan& scan) NOEXCEPT
    {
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
    });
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

    auto& list = wallets_.at(name).descriptors;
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

    scan_wallet(name, scan_depth::coins, [this](const code& ec,
        const wallet_scan& scan) NOEXCEPT
    {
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
    });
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

    const auto minimum = to_count(minconf);
    scan_wallet(name, scan_depth::coins, [this, minimum](const code& ec,
        const wallet_scan& scan) NOEXCEPT
    {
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
    });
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
    scan_wallet(name, scan_depth::coins, [this, minimum, maximum,
        include_unsafe, filter = std::move(filter)](const code& ec,
        const wallet_scan& scan) NOEXCEPT
    {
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

            item["label"] = "";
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
    });
}

// Addresses.
// ----------------------------------------------------------------------------

void protocol_bitcoind_wallet::handle_get_new_address(const code& ec,
    rpc_interface::get_new_address, const std::string&,
    const std::optional<std::string>& address_type) NOEXCEPT
{
    if (stopped(ec))
        return;

    issue_address(address_type, false);
}

void protocol_bitcoind_wallet::handle_get_raw_change_address(const code& ec,
    rpc_interface::get_raw_change_address,
    const std::optional<std::string>& address_type) NOEXCEPT
{
    if (stopped(ec))
        return;

    issue_address(address_type, true);
}

// Each issued address advances its descriptor, past any used index.
void protocol_bitcoind_wallet::issue_address(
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

    scan_wallet(name, scan_depth::keys, [this, name, position](const code& ec,
        const wallet_scan& scan) NOEXCEPT
    {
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
        send_result(json::value(address));
    });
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

    std::vector<bool> internals{};
    for (const auto& entry: wallets_.at(name).descriptors)
        internals.push_back(entry.internal);

    scan_wallet(name, scan_depth::keys, [this, address, script,
        internals](const code& ec, const wallet_scan& scan) NOEXCEPT
    {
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
        json::object out
        {
            { "address", address },
            { "scriptPubKey", encode_base16(script.to_data(false)) },
            { "ismine", mine },
            { "solvable", mine },
            { "iswatchonly", false },
            { "isscript", is_script },
            { "iswitness", witness },
            { "labels", json::array{} }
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
            out["ischange"] = internals.at(index);
        }

        send_result(json::value(std::move(out)));
    });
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
        scan->account.branches.emplace_back(entry.descriptor);

    PARALLEL(do_scan_wallet, scan, gate());
}

void protocol_bitcoind_wallet::do_scan_wallet(const wallet_scan_ptr& scan,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& query = archive();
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

// Utilities.
// ----------------------------------------------------------------------------

// A json number as a count, negative as zero.
size_t protocol_bitcoind_wallet::to_count(double value) NOEXCEPT
{
    return value > 0.0 ? static_cast<size_t>(value) : zero;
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
