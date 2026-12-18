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
#include <bitcoin/server/protocols/protocol_btcd.hpp>

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/interfaces.hpp>
#include <bitcoin/server/parsers/parsers.hpp>
#include <bitcoin/server/serializers/serializers.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

#define CLASS protocol_btcd

// protocol_bitcoind declares 'using post = network::http::method::post',
// which shadows network::protocol::post<Derived>. Qualify explicitly.
#define POST_BTCD(method, ...) \
    this->network::protocol::template post<CLASS>(&CLASS::method, __VA_ARGS__)

using namespace system;
using namespace network;
using namespace network::rpc;
using namespace std::placeholders;
constexpr auto relaxed = std::memory_order_relaxed;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
BC_PUSH_WARNING(SMART_PTR_NOT_NEEDED)
BC_PUSH_WARNING(NO_VALUE_OR_CONST_REF_SHARED_PTR)

// Handlers (filters).
// ----------------------------------------------------------------------------

void protocol_btcd::handle_load_tx_filter(const code& ec,
    btcd_interface::load_tx_filter, bool reload,
    const std::optional<value_t>& addresses,
    const std::optional<value_t>& outpoints) NOEXCEPT
{
    if (stopped(ec))
        return;

    hashes keys{};
    if (btcd::filter_keys(keys, addresses, p2kh_, p2sh_, witness_, false))
    {
        send_error(error::btcd::invalid_parameter);
        return;
    }

    chain::points points{};
    if (btcd::filter_points(points, outpoints))
    {
        send_error(error::btcd::invalid_parameter);
        return;
    }

    if (!keys.empty() && !archive().address_enabled())
    {
        send_error(error::btcd::unimplemented);
        return;
    }

    POST_NOTIFY(do_load_tx_filter, reload, std::move(keys), std::move(points),
        gate());
}

void protocol_btcd::do_load_tx_filter(bool reload, const hashes& keys,
    const chain::points& points, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    if (reload)
    {
        address_watches_.clear();
        outpoint_watches_.clear();
    }

    histories discard{};
    code ec{ error::success };
    const auto& query = archive();
    const auto maximum = btcd_options().maximum_filters;
    const auto limit = btcd_options().maximum_history;

    for (const auto& key: keys)
    {
        if (stopping_)
            return;

        if (watch_count() >= maximum)
        {
            ec = error::btcd::misc_error;
            break;
        }

        // Prime the cursor to present, so matching reports new blocks only.
        const auto at = address_watches_.try_emplace(key, address_watch{});
        if (at.second)
        {
            if (const auto fault = query.get_confirmed_history(stopping_,
                at.first->second.cursor, discard, key, limit, turbo_))
            {
                if (fault == database::error::query_canceled)
                    return;

                address_watches_.erase(at.first);
                ec = fault;
                break;
            }
        }
    }

    for (const auto& prevout: points)
    {
        if (stopping_)
            return;

        if (ec)
            break;

        if (watch_count() >= maximum)
        {
            ec = error::btcd::misc_error;
            break;
        }

        // Prime the spender set to present, so matching reports new only.
        const auto at = outpoint_watches_.try_emplace(prevout, outpoint_watch{});
        if (at.second)
            at.first->second.spenders = get_confirmed_spenders(prevout);
    }

    const auto empty = address_watches_.empty() && outpoint_watches_.empty();
    filtering_.store(!empty, relaxed);

    POST_BTCD(complete_load_tx_filter, ec, gate);
}

void protocol_btcd::complete_load_tx_filter(const code& ec,
    const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec)
    {
        using namespace error::btcd;
        send_error(translate(ec, internal_error));
        return;
    }

    send_result({});
}

// Handlers (notifyreceived/notifyspent).
// ----------------------------------------------------------------------------
// Confirmed-block matching reuses loadtxfilter's cursor-based history matching.

void protocol_btcd::handle_notify_received(const code& ec,
    btcd_interface::notify_received,
    const std::optional<value_t>& addresses) NOEXCEPT
{
    if (stopped(ec))
        return;

    hashes keys{};
    if (btcd::filter_keys(keys, addresses, p2kh_, p2sh_, witness_, true))
    {
        send_error(error::btcd::invalid_address_or_key);
        return;
    }

    if (!keys.empty() && !archive().address_enabled())
    {
        send_error(error::btcd::unimplemented);
        return;
    }

    POST_NOTIFY(do_notify_received, std::move(keys), gate());
}

void protocol_btcd::do_notify_received(const hashes& keys,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    histories discard{};
    code ec{ error::success };
    const auto& query = archive();
    const auto limit = btcd_options().maximum_history;

    for (const auto& key: keys)
    {
        if (stopping_)
            return;

        if (watch_count() >= btcd_options().maximum_filters)
        {
            ec = error::btcd::misc_error;
            break;
        }

        // Prime the cursor to present, so matching reports new blocks only.
        const auto at = receive_watches_.try_emplace(key, address_watch{});
        if (at.second)
        {
            watching_legacy_.store(true, relaxed);
            if (const auto fault = query.get_confirmed_history(stopping_,
                at.first->second.cursor, discard, key, limit, turbo_))
            {
                if (fault == database::error::query_canceled)
                    return;

                receive_watches_.erase(at.first);
                ec = fault;
                break;
            }
        }
    }

    POST_BTCD(complete_notify_received, ec, gate);
}

void protocol_btcd::complete_notify_received(const code& ec,
    const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec)
    {
        using namespace error::btcd;
        send_error(translate(ec, internal_error));
        return;
    }

    send_result({});
}

void protocol_btcd::handle_stop_notify_received(const code& ec,
    btcd_interface::stop_notify_received,
    const std::optional<value_t>& addresses) NOEXCEPT
{
    if (stopped(ec))
        return;

    hashes keys{};
    if (btcd::filter_keys(keys, addresses, p2kh_, p2sh_, witness_, true))
    {
        send_error(error::btcd::invalid_address_or_key);
        return;
    }

    POST_NOTIFY(do_stop_notify_received, std::move(keys));
    send_result({});
}

void protocol_btcd::do_stop_notify_received(const hashes& keys) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    for (const auto& key: keys)
        receive_watches_.erase(key);

    if (receive_watches_.empty() && spent_watches_.empty())
        watching_legacy_.store(false, relaxed);
}

void protocol_btcd::handle_notify_spent(const code& ec,
    btcd_interface::notify_spent,
    const std::optional<value_t>& outpoints) NOEXCEPT
{
    if (stopped(ec))
        return;

    chain::points points{};
    if (btcd::filter_points(points, outpoints))
    {
        send_error(error::btcd::deserialization_error);
        return;
    }

    POST_NOTIFY(do_notify_spent, std::move(points), gate());
}

void protocol_btcd::do_notify_spent(const chain::points& points,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    code ec{ error::success };

    for (const auto& prevout: points)
    {
        if (stopping_)
            return;

        if (watch_count() >= btcd_options().maximum_filters)
        {
            ec = error::btcd::misc_error;
            break;
        }

        if (spent_watches_.try_emplace(prevout, outpoint_watch{}).second)
            watching_legacy_.store(true, relaxed);
    }

    POST_BTCD(complete_notify_spent, ec, gate);
}

void protocol_btcd::complete_notify_spent(const code& ec,
    const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec)
    {
        using namespace error::btcd;
        send_error(translate(ec, internal_error));
        return;
    }

    send_result({});
}

void protocol_btcd::handle_stop_notify_spent(const code& ec,
    btcd_interface::stop_notify_spent,
    const std::optional<value_t>& outpoints) NOEXCEPT
{
    if (stopped(ec))
        return;

    chain::points points{};
    if (btcd::filter_points(points, outpoints))
    {
        send_error(error::btcd::deserialization_error);
        return;
    }

    POST_NOTIFY(do_stop_notify_spent, std::move(points));
    send_result({});
}

void protocol_btcd::do_stop_notify_spent(const chain::points& points) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    for (const auto& prevout: points)
        spent_watches_.erase(prevout);

    if (receive_watches_.empty() && spent_watches_.empty())
        watching_legacy_.store(false, relaxed);
}

// Handlers (rescan).
// ----------------------------------------------------------------------------

void protocol_btcd::handle_rescan(const code& ec, btcd_interface::rescan,
    const std::string& beginblock, const std::optional<value_t>& addresses,
    const std::optional<value_t>& outpoints,
    const std::string& endblock) NOEXCEPT
{
    if (stopped(ec))
        return;

    hash_digest begin_hash{};
    hash_digest end_hash{};
    if (!decode_hash(begin_hash, beginblock) ||
        (!endblock.empty() && !decode_hash(end_hash, endblock)))
    {
        send_error(error::btcd::deserialization_error);
        return;
    }

    hashes keys{};
    if (btcd::filter_keys(keys, addresses, p2kh_, p2sh_, witness_, false))
    {
        send_error(error::btcd::invalid_parameter);
        return;
    }

    chain::points points{};
    if (btcd::filter_points(points, outpoints))
    {
        send_error(error::btcd::deserialization_error);
        return;
    }

    const auto& query = archive();
    const auto watching = !keys.empty() || !points.empty();
    if (watching && !query.address_enabled())
    {
        send_error(error::btcd::unimplemented);
        return;
    }

    size_t begin{};
    const auto first = query.to_header(begin_hash);
    if (!query.is_confirmed_block(first) || !query.get_height(begin, first))
    {
        send_error(error::btcd::invalid_address_or_key);
        return;
    }

    size_t end{};
    auto last = query.to_top_confirmed();
    if (endblock.empty())
    {
        if (!query.get_height(end, last))
        {
            send_error(error::btcd::internal_error);
            return;
        }
    }
    else
    {
        last = query.to_header(end_hash);
        if (!query.is_confirmed_block(last) || !query.get_height(end, last))
        {
            send_error(error::btcd::invalid_address_or_key);
            return;
        }
    }

    if (begin > end)
    {
        send_error(error::btcd::invalid_parameter);
        return;
    }

    PARALLEL(do_rescan, std::move(keys), std::move(points), begin, end, last,
        gate());
}

void protocol_btcd::do_rescan(const hashes& keys, const chain::points& points,
    size_t begin, size_t end, const database::header_link& last,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    database::touches matched{};
    const auto& query = archive();
    const auto limit = btcd_options().maximum_history;
    for (const auto& key: keys)
    {
        database::touches part{};
        if (const auto fault = query.get_confirmed_touches(stopping_, part,
            key, begin, end, limit, turbo_))
        {
            if (fault != database::error::query_canceled)
            {
                POST_BTCD(complete_rescan, fault, nullptr, nullptr, gate);
            }

            return;
        }

        matched.insert(matched.end(), part.cbegin(), part.cend());
    }

    for (const auto& prevout: points)
    {
        if (stopping_)
            return;

        database::touches part{};
        if (const auto fault = query.get_confirmed_touches(part, prevout,
            begin, end))
        {
            POST_BTCD(complete_rescan, fault, nullptr, nullptr, gate);
            return;
        }

        matched.insert(matched.end(), part.cbegin(), part.cend());
    }

    // A transaction can touch more than one of the watched outputs.
    database::touch::sort_and_merge(matched);

    header_cptr header{};
    notifications found{};
    auto height = max_size_t;
    for (const auto& touch: matched)
    {
        if (stopping_)
            return;

        if (touch.height != height)
        {
            height = touch.height;
            const auto link = query.to_confirmed(height);
            header = query.get_header(link);
            if (!header || query.is_pruned_block(link))
            {
                constexpr auto code = error::btcd::invalid_address_or_key;
                POST_BTCD(complete_rescan, code, nullptr, nullptr, gate);
                return;
            }
        }

        std::string tx{};
        if (!get_tx_text(tx, touch.link))
        {
            constexpr auto code = database::error::integrity;
            POST_BTCD(complete_rescan, code, nullptr, nullptr, gate);
            return;
        }

        const auto position = touch.position;
        if (touch.spends)
        {
            found.emplace_back("redeemingtx",
                serialize_legacy(std::string{ tx }, header, height, position));
        }

        if (touch.funds)
        {
            found.emplace_back("recvtx",
                serialize_legacy(std::move(tx), header, height, position));
        }
    }

    // Matches are by height, so the end block must still be confirmed.
    const auto top = query.get_header(last);
    if (!query.is_confirmed_block(last) || !top)
    {
        constexpr auto code = error::btcd::invalid_address_or_key;
        POST_BTCD(complete_rescan, code, nullptr, nullptr, gate);
        return;
    }

    POST_BTCD(complete_rescan, error::success,
        emplace_shared<notifications>(std::move(found)),
        emplace_shared<array_t>(array_t
        {
            encode_hash(top->get_hash()),
            to64(end),
            top->timestamp()
        }), gate);
}

void protocol_btcd::complete_rescan(const code& ec,
    const notifications_ptr& found, const array_ptr& finished,
    const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec)
    {
        using namespace error::btcd;
        send_error(translate(ec, internal_error));
        return;
    }

    for (auto& [method, params]: *found)
        send_notification(method, std::move(params));

    send_notification("rescanfinished", std::move(*finished));
    send_result({});
}

void protocol_btcd::handle_rescan_blocks(const code& ec,
    btcd_interface::rescan_blocks,
    const std::optional<value_t>& blockhashes) NOEXCEPT
{
    if (stopped(ec))
        return;

    const auto list = blockhashes.value_or(array_t{});
    if (!std::holds_alternative<array_t>(list.value()))
    {
        send_error(error::btcd::invalid_params);
        return;
    }

    hash_digest hash{};
    hashes block_hashes{};
    for (const auto& item: std::get<array_t>(list.value()))
    {
        // btcd wraps the hash parse failure as an internal error.
        if (!std::holds_alternative<string_t>(item.value()) ||
            !decode_hash(hash, std::get<string_t>(item.value())))
        {
            send_error(error::btcd::internal_error);
            return;
        }

        block_hashes.push_back(hash);
    }

    if (!archive().address_enabled())
    {
        send_error(error::btcd::unimplemented);
        return;
    }

    POST_NOTIFY(do_rescan_blocks, emplace_shared<hashes>(
        std::move(block_hashes)), gate());
}

// Snapshot the watch-list, so the query runs parallel (not on the strand).
void protocol_btcd::do_rescan_blocks(const hashes_ptr& block_hashes,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    hashes keys{};
    keys.reserve(address_watches_.size());
    for (const auto& watch: address_watches_)
        keys.push_back(watch.first);

    chain::points points{};
    points.reserve(outpoint_watches_.size());
    for (const auto& watch: outpoint_watches_)
        points.push_back(watch.first);

    PARALLEL(do_rescan_watches, block_hashes, std::move(keys),
        std::move(points), gate);
}

void protocol_btcd::do_rescan_watches(const hashes_ptr& block_hashes,
    const hashes& keys, const chain::points& points,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    sizes heights{};
    const auto& query = archive();
    std::vector<database::header_link> links{};
    std::vector<std::pair<hash_digest, size_t>> named{};

    // Resolve named blocks to heights (result retains request order).
    for (auto& hash: *block_hashes)
    {
        if (stopping_)
            return;

        size_t height{};
        const auto link = query.to_header(hash);
        if (!query.is_confirmed_block(link) || !query.get_height(height, link))
        {
            constexpr auto code = error::btcd::invalid_address_or_key;
            POST_BTCD(complete_rescan_blocks, code, nullptr, gate);
            return;
        }

        if (!links.empty() && query.to_parent(link) != links.back())
        {
            constexpr auto code = error::btcd::invalid_parameter;
            POST_BTCD(complete_rescan_blocks, code, nullptr, gate);
            return;
        }

        links.push_back(link);
        heights.insert(height);
        named.emplace_back(std::move(hash), height);
    }

    // Match the snapshot against the range of the named heights.
    matches matched{};
    const auto limit = btcd_options().maximum_history;
    const auto low = heights.empty() ? zero : *heights.cbegin();
    const auto high = heights.empty() ? zero : *heights.crbegin();
    const auto match = [&](const database::touches& touches) NOEXCEPT
    {
        for (const auto& touch: touches)
            if (heights.contains(touch.height))
                matched[touch.height].emplace(touch.position, touch.link);
    };

    for (const auto& key: keys)
    {
        if (heights.empty())
            break;

        database::touches part{};
        if (const auto fault = query.get_confirmed_touches(stopping_, part,
            key, low, high, limit, turbo_))
        {
            if (fault != database::error::query_canceled)
            {
                POST_BTCD(complete_rescan_blocks, fault, nullptr, gate);
            }

            return;
        }

        match(part);
    }

    for (const auto& prevout: points)
    {
        if (stopping_)
            return;

        if (heights.empty())
            break;

        database::touches part{};
        if (const auto fault = query.get_confirmed_touches(part, prevout, low,
            high))
        {
            POST_BTCD(complete_rescan_blocks, fault, nullptr, gate);
            return;
        }

        match(part);
    }

    // Matches are by height, so each named block must still be confirmed.
    for (const auto& link: links)
    {
        if (!query.is_confirmed_block(link) || query.is_pruned_block(link))
        {
            constexpr auto code = error::btcd::invalid_address_or_key;
            POST_BTCD(complete_rescan_blocks, code, nullptr, gate);
            return;
        }
    }

    array_t discovered{};
    for (const auto& [hash, height]: named)
    {
        if (stopping_)
            return;

        const auto at = matched.find(height);
        if (at != matched.cend() && !at->second.empty())
        {
            array_t txs{};
            if (!serialize_matches(txs, at->second))
            {
                constexpr auto code = error::btcd::internal_error;
                POST_BTCD(complete_rescan_blocks, code, nullptr, gate);
                return;
            }

            discovered.emplace_back(object_t
            {
                { "hash", encode_hash(hash) },
                { "transactions", std::move(txs) }
            });
        }
    }

    POST_BTCD(complete_rescan_blocks, error::success,
        emplace_shared<array_t>(std::move(discovered)), gate);
}

void protocol_btcd::complete_rescan_blocks(const code& ec,
    const array_ptr& discovered, const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec)
    {
        using namespace error::btcd;
        send_error(translate(ec, internal_error));
        return;
    }

    send_result(std::move(*discovered));
}

// Handlers (transactions).
// ----------------------------------------------------------------------------

void protocol_btcd::handle_search_raw_transactions(const code& ec,
    btcd_interface::search_raw_transactions, const std::string& address,
    double verbose, double skip, double count, double prevouts, bool reverse,
    const array_t& filteraddrs) NOEXCEPT
{
    if (stopped(ec))
        return;

    if (!archive().address_enabled())
    {
        send_error(error::btcd::misc_error);
        return;
    }

    hashes keys{};
    if (btcd::search_keys(keys, address, p2kh_, p2sh_, witness_))
    {
        send_error(error::btcd::invalid_address_or_key);
        return;
    }

    int64_t level{}, first{}, extra{}, requested{};
    if (!to_integer(level, verbose)   || !to_integer(first, skip) ||
        !to_integer(requested, count) || !to_integer(extra, prevouts))
    {
        send_error(error::btcd::invalid_params);
        return;
    }

    if (is_zero(requested))
    {
        send_result(null_t{});
        return;
    }

    std::set<std::string> filter{};
    for (const auto& item: filteraddrs)
    {
        if (!std::holds_alternative<string_t>(item.value()))
        {
            send_error(error::btcd::invalid_params);
            return;
        }

        filter.emplace(std::get<string_t>(item.value()));
    }

    PARALLEL(do_search_raw_transactions, std::move(keys), !is_zero(level),
        limit<size_t>(first, zero, max_size_t),
        limit<size_t>(requested, one, max_size_t), !is_zero(extra), reverse,
        std::move(filter), gate());
}

void protocol_btcd::do_search_raw_transactions(const hashes& keys,
    bool verbose, size_t skip, size_t count, bool prevouts, bool reverse,
    const std::set<std::string>& filter, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    database::touches matched{};
    const auto& query = archive();
    const auto limit = btcd_options().maximum_history;
    const auto conflicts = btcd_options().conflicts;
    const database::pool_outcome outcome{ btcd_options().balance };
    const auto links = to_shared<database::tx_links>();
    const auto pending = to_shared<pending_histories>();
    const auto receipts = to_shared<database::pool_receipts>();
    for (const auto& key: keys)
    {
        database::touches part{};
        auto& [history, unconfirmed] = pending->emplace_back();
        auto fault = query.get_confirmed_touches(stopping_, part, key, zero,
            max_size_t, limit, turbo_);

        if (!fault)
            fault = query.get_unconfirmed_history(stopping_, history,
                unconfirmed, key, limit, turbo_);

        if (!fault)
            fault = get_receipts(*receipts, stopping_, key, limit, conflicts,
                outcome);

        if (fault)
        {
            if (fault == database::error::query_canceled)
                return;

            POST_BTCD(complete_search_raw_transactions, fault,
                to_shared<array_t>(), gate);
            return;
        }

        matched.insert(matched.end(), part.cbegin(), part.cend());
        links->insert(links->end(), unconfirmed.cbegin(), unconfirmed.cend());
    }

    // A transaction can pay more than one of the searched scripts.
    if (keys.size() > one)
        database::touch::sort_and_merge(matched);

    const auto confirmed = to_shared<database::tx_links>();
    confirmed->reserve(matched.size());
    for (const auto& touch: matched)
        confirmed->push_back(touch.link);

    get_outcome_states(links, receipts, conflicts, outcome,
        BIND(finish_search_raw_transactions, _1, _2, confirmed, pending,
            verbose, skip, count, prevouts, reverse, filter, gate));
}

void protocol_btcd::finish_search_raw_transactions(const code& ec,
    const node::pool_states_cptr& states,
    const std::shared_ptr<database::tx_links>& confirmed,
    const std::shared_ptr<pending_histories>& pending, bool verbose,
    size_t skip, size_t count, bool prevouts, bool reverse,
    const std::set<std::string>& filter, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    if (ec)
    {
        POST_BTCD(complete_search_raw_transactions, ec, to_shared<array_t>(),
            gate);
        return;
    }

    // Confirmed in block order then pooled, btcd's default order.
    const auto& query = archive();
    auto& links = *confirmed;
    std::unordered_set<database::tx_link::integer> seen{};
    for (auto& [history, unconfirmed]: *pending)
    {
        if (!database::history::filter_sort_and_dedup(history, unconfirmed,
            *states))
        {
            POST_BTCD(complete_search_raw_transactions,
                error::btcd::internal_error, to_shared<array_t>(), gate);
            return;
        }

        for (const auto& item: history)
        {
            const auto link = query.to_tx(item.tx.hash());
            if (seen.insert(link.value).second)
                links.push_back(link);
        }
    }

    if (reverse)
        std::reverse(links.begin(), links.end());

    array_t found{};
    for (const auto& link: links)
    {
        if (stopping_)
            return;

        if (to_bool(skip))
        {
            --skip;
            continue;
        }

        if (found.size() == count)
            break;

        if (query.is_pruned_tx(link))
        {
            constexpr auto code = error::btcd::invalid_address_or_key;
            POST_BTCD(complete_search_raw_transactions, code,
                to_shared<array_t>(), gate);
            return;
        }

        if (!verbose)
        {
            std::string text{};
            if (!get_tx_text(text, link))
            {
                POST_BTCD(complete_search_raw_transactions,
                    error::btcd::internal_error, to_shared<array_t>(), gate);
                return;
            }

            found.emplace_back(std::move(text));
            continue;
        }

        const auto tx = query.get_transaction(link, true);
        if (!tx)
        {
            POST_BTCD(complete_search_raw_transactions,
                error::btcd::internal_error, to_shared<array_t>(), gate);
            return;
        }

        auto model = btcd::search_transaction(query, link, *tx, filter,
            prevouts, p2kh_, p2sh_, witness_, flags_);
        found.emplace_back(system::json::value{ std::move(model) });
    }

    POST_BTCD(complete_search_raw_transactions, error::success,
        emplace_shared<array_t>(std::move(found)), gate);
}

void protocol_btcd::complete_search_raw_transactions(const code& ec,
    const array_ptr& found, const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec)
    {
        using namespace error::btcd;
        send_error(translate(ec, internal_error));
        return;
    }

    // btcd reports an address without transactions as -5 (no tx info).
    if (found->empty())
    {
        send_error(error::btcd::invalid_address_or_key);
        return;
    }

    send_result(std::move(*found));
}

// Notification event handlers.
// ----------------------------------------------------------------------------

// TODO: the matchers query the store once per watch, so cost is O(watches)
// TODO: per block, per channel, against a maximum_filters ceiling. Invert to
// TODO: a scan of the block's scripts and points against the watch maps, for
// TODO: O(block) independent of the watch count.
void protocol_btcd::do_connected(node::header_t link_value) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    const auto& query = archive();
    const database::header_link link{ link_value };

    size_t height{};
    if (!query.get_height(height, link))
        return;

    const auto header = query.get_header(link);
    if (!header)
        return;

    // Cursors advance in matchers, so this stays on notification strand, and
    // receives are matched first, as each arms a spent-watch.
    const sizes heights{ height };
    array_t txs{};
    if (const auto fault = match_filters(txs, height, heights))
    {
        if (fault != database::error::query_canceled)
        {
            POST_BTCD(complete_overflow, fault);
        }

        return;
    }

    std::vector<array_t> receive_notifications{};
    if (const auto fault = match_receives(receive_notifications, header, height,
        heights))
    {
        if (fault != database::error::query_canceled)
        {
            POST_BTCD(complete_overflow, fault);
        }

        return;
    }

    std::vector<array_t> spent_notifications{};
    if (const auto fault = match_spends(spent_notifications, header, height,
        heights))
    {
        if (fault != database::error::query_canceled)
        {
            POST_BTCD(complete_overflow, fault);
        }

        return;
    }

    POST_BTCD(notify_connected, header, height,
        emplace_shared<array_t>(std::move(txs)),
        emplace_shared<std::vector<array_t>>(std::move(receive_notifications)),
        emplace_shared<std::vector<array_t>>(std::move(spent_notifications)));
}

// Filter (loadtxfilter) block-level notification.
code protocol_btcd::match_filters(array_t& out, size_t height,
    const sizes& heights) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    matches matched{};
    for (auto& [key, sub]: address_watches_)
    {
        if (stopping_)
            return database::error::query_canceled;

        if (const auto fault = match_addresses(matched, sub, key, heights))
            return fault;
    }

    for (auto& [prevout, sub]: outpoint_watches_)
    {
        if (stopping_)
            return database::error::query_canceled;

        match_outpoints(matched, sub, prevout, heights);
    }

    const auto at = matched.find(height);
    if (at != matched.cend() && !serialize_matches(out, at->second))
        return database::error::integrity;

    return error::success;
}

// Legacy (notifyreceived) individual notifications; auto-arms spent-watches.
code protocol_btcd::match_receives(std::vector<array_t>& out,
    const header_cptr& header, size_t height, const sizes& heights) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    matches received{};
    for (auto& [key, sub]: receive_watches_)
    {
        if (stopping_)
            return database::error::query_canceled;

        if (const auto fault = match_addresses(received, sub, key, heights))
            return fault;
    }

    const auto& query = archive();
    const auto at = received.find(height);
    if (at == received.cend())
        return error::success;

    for (const auto& [position, link]: at->second)
    {
        constexpr auto witness = true;
        const auto tx = query.get_transaction(link, witness);
        if (!tx)
            return database::error::integrity;

        // The address walk matches spends, which are not receives.
        bool paid{};
        const auto hash = tx->get_hash(false);
        if (const auto fault = arm_spent_watches(paid, *tx, hash))
            return fault;

        if (paid)
        {
            const auto size = tx->serialized_size(witness);
            out.push_back(serialize_legacy(to_text(*tx, size, witness),
                header, height, position));
        }
    }

    return error::success;
}

// Legacy (notifyspent, including auto-armed) one-shot notifications.
code protocol_btcd::match_spends(std::vector<array_t>& out,
    const header_cptr& header, size_t height, const sizes& heights) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    for (auto it = spent_watches_.begin(); it != spent_watches_.end();)
    {
        if (stopping_)
            return database::error::query_canceled;

        matches spent{};
        match_outpoints(spent, it->second, it->first, heights);
        const auto at = spent.find(height);
        if (at == spent.cend() || at->second.empty())
        {
            ++it;
            continue;
        }

        for (const auto& [position, link]: at->second)
        {
            std::string tx{};
            if (!get_tx_text(tx, link))
                return database::error::integrity;

            out.push_back(serialize_legacy(std::move(tx), header, height,
                position));
        }

        it = spent_watches_.erase(it);
    }

    return error::success;
}

void protocol_btcd::do_disconnected(node::header_t link_value) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    // Reset watch cursors, disconnected blocks invalidate the walks.
    for (auto& [key, sub]: address_watches_)
        sub.cursor = {};

    for (auto& [key, sub]: receive_watches_)
        sub.cursor = {};

    const database::header_link link{ link_value };
    const auto& query = archive();

    size_t height{};
    if (!query.get_height(height, link))
        return;

    const auto header = query.get_header(link);
    if (!header)
        return;

    POST_BTCD(notify_disconnected, header, height);
}

// Without conflicts a tx that is not the expected choice is not published.
void protocol_btcd::do_transaction(node::transaction_t link_value) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    const database::tx_link link{ link_value };
    if (btcd_options().conflicts)
    {
        publish_transaction(link);
        return;
    }

    constexpr auto conflicts = false;
    get_pool_states(to_shared(database::tx_links{ link.value }), conflicts,
        BIND(handle_transaction_states, _1, _2, link));
}

void protocol_btcd::handle_transaction_states(const code& ec,
    const node::pool_states_cptr& states,
    const database::tx_link& link) NOEXCEPT
{
    POST_NOTIFY(finish_transaction, ec, states, link);
}

void protocol_btcd::finish_transaction(const code& ec,
    const node::pool_states_cptr& states,
    const database::tx_link& link) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    if (ec || stopping_ || !is_confirmable(*states, link))
        return;

    publish_transaction(link);
}

// Notifications are posted in btcd order: accepted, relevant, redeeming, then
// received.
void protocol_btcd::publish_transaction(const database::tx_link& link) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    constexpr auto witness = true;
    const auto& query = archive();
    const auto tx = query.get_transaction(link, witness);
    if (!tx)
    {
        POST_BTCD(complete_overflow, database::error::integrity);
        return;
    }

    if (subscribed_transactions_.load(relaxed))
        post_accepted(*tx, link);

    if (const auto fault = match_pool(*tx, link))
    {
        POST_BTCD(complete_overflow, fault);
    }
}

void protocol_btcd::notify_transaction(bool verbose,
    const array_ptr& params) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped() || !subscribed_transactions_.load(relaxed))
        return;

    auto notification = *params;
    send_notification(verbose ? "txacceptedverbose" : "txaccepted",
        std::move(notification));
}

void protocol_btcd::notify_pool(const text_ptr& tx, bool relevant,
    bool redeemed, bool received) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (relevant)
        send_notification("relevanttxaccepted", array_t{ *tx });

    if (redeemed)
        send_notification("redeemingtx", array_t{ *tx });

    if (received)
        send_notification("recvtx", array_t{ *tx });
}

void protocol_btcd::notify_connected(const header_cptr& header,
    size_t height, const array_ptr& txs, const legacy_ptr& received,
    const legacy_ptr& redeemed) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    // recvtx/redeemingtx (below), unlike blockconnected, don't need notifyblocks.
    if (subscribed_blocks_.load(relaxed))
    {
        // Elements are moved, as a braced initializer list always copies.
        array_t connected{};
        connected.emplace_back(encode_hash(header->get_hash()));
        connected.emplace_back(to64(height));
        connected.emplace_back(header->timestamp());
        send_notification("blockconnected", std::move(connected));

        const auto size = chain::header::serialized_size();
        array_t filtered{};
        filtered.emplace_back(to64(height));
        filtered.emplace_back(to_text(*header, size));
        filtered.emplace_back(std::move(*txs));
        send_notification("filteredblockconnected", std::move(filtered));
    }

    for (auto& params: *received)
        send_notification("recvtx", std::move(params));

    for (auto& params: *redeemed)
        send_notification("redeemingtx", std::move(params));
}

void protocol_btcd::notify_disconnected(const header_cptr& header,
    size_t height) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped() || !subscribed_blocks_.load(relaxed))
        return;

    array_t disconnected{};
    disconnected.emplace_back(encode_hash(header->get_hash()));
    disconnected.emplace_back(to64(height));
    disconnected.emplace_back(header->timestamp());
    send_notification("blockdisconnected", std::move(disconnected));

    array_t filtered{};
    filtered.emplace_back(to64(height));
    filtered.emplace_back(to_text(*header, chain::header::serialized_size()));
    send_notification("filteredblockdisconnected", std::move(filtered));
}

// Utilities.
// ----------------------------------------------------------------------------

// Called from notification strand (live) and parallel (rescan).
code protocol_btcd::match_addresses(matches& out, address_watch& sub,
    const hash_digest& key, const sizes& heights) NOEXCEPT
{
    histories delta{};
    const auto& query = archive();
    const auto limit = btcd_options().maximum_history;
    if (const auto ec = query.get_confirmed_history(stopping_, sub.cursor,
        delta, key, limit, turbo_); ec)
        return ec;

    // Entries above the matched heights are read again at their own heights.
    const auto high = *heights.crbegin();
    sub.cursor = possible_narrow_cast<cursor_t::integer>(add1(high));

    for (const auto& entry: delta)
        if (entry.confirmed() && heights.contains(entry.tx.height()))
            out[entry.tx.height()].emplace(entry.position,
                query.find_strong_tx(entry.tx.hash()));

    return error::success;
}

database::histories protocol_btcd::get_confirmed_spenders(
    const chain::point& prevout) const NOEXCEPT
{
    database::tx_links unconfirmed{};
    auto out = archive().get_spenders_history(unconfirmed, prevout);
    database::history::filter_sort_and_dedup(out, unconfirmed, {});
    return out;
}

// Called from notification strand (live) and parallel (rescan).
// TODO: uncursored, unlike match_addresses, so the full spender set is read
// TODO: and sorted on each block.
void protocol_btcd::match_outpoints(matches& out, outpoint_watch& sub,
    const point& prevout, const sizes& heights) NOEXCEPT
{
    outpoint_watch next{};
    const auto& query = archive();
    next.spenders = get_confirmed_spenders(prevout);

    // Spenders above the matched heights are new again at their own heights.
    const auto high = *heights.crbegin();
    std::erase_if(next.spenders, [high](const auto& spender) NOEXCEPT
    {
        return spender.confirmed() && spender.tx.height() > high;
    });

    for (const auto& spender: difference(next.spenders, sub.spenders))
        if (spender.confirmed() && heights.contains(spender.tx.height()))
            out[spender.tx.height()].emplace(spender.position,
                query.find_strong_tx(spender.tx.hash()));

    sub = std::move(next);
}

bool protocol_btcd::serialize_matches(array_t& out,
    const matched_txs& txs) NOEXCEPT
{
    for (const auto& [position, link]: txs)
    {
        if (stopping_)
            return true;

        std::string tx{};
        if (!get_tx_text(tx, link))
            return false;

        out.emplace_back(std::move(tx));
    }

    return true;
}

bool protocol_btcd::get_tx_text(std::string& out,
    const database::tx_link& link) const NOEXCEPT
{
    size_t size{};
    constexpr auto witness = true;
    const auto& query = archive();
    if (!query.get_tx_size(size, link, witness))
        return false;

    out.assign(two * size, '\0');
    stream::out::fast sink{ out };
    write::base16::fast writer{ sink };
    return query.get_wire_tx(writer, link, witness) && writer;
}

// The amount is the sum of the output values (btcd).
void protocol_btcd::post_accepted(const chain::transaction& tx,
    const database::tx_link& link) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    if (!verbose_transactions_.load(relaxed))
    {
        const auto amount = tx.spend() /
            to_floating(chain::satoshi_per_bitcoin);

        POST_BTCD(notify_transaction, false, emplace_shared<array_t>(array_t
        {
            encode_hash(tx.hash(false)),
            amount
        }));
        return;
    }

    const auto model = btcd::verbose_transaction(archive(), link, tx, {},
        false, p2kh_, p2sh_, witness_, flags_);

    POST_BTCD(notify_transaction, true, emplace_shared<array_t>(array_t
    {
        system::json::value{ model }
    }));
}

// A pool spend leaves its spent-watch armed until confirmed (btcd).
code protocol_btcd::match_pool(const chain::transaction& tx,
    const database::tx_link& link) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    const auto relevant = is_filtered(tx);
    const auto redeemed = is_redeeming(tx);

    bool received{};
    if (const auto fault = arm_spent_watches(received, tx, tx.get_hash(false)))
        return fault;

    if (!relevant && !redeemed && !received)
        return error::success;

    std::string text{};
    if (!get_tx_text(text, link))
        return database::error::integrity;

    POST_BTCD(notify_pool, emplace_shared<std::string>(std::move(text)),
        relevant, redeemed, received);

    return error::success;
}

// Pays a filtered address, or spends a filtered outpoint or address.
bool protocol_btcd::is_filtered(const chain::transaction& tx) const NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    if (address_watches_.empty() && outpoint_watches_.empty())
        return false;

    const auto& query = archive();
    const auto paying = [&](const auto& out) NOEXCEPT
    {
        return address_watches_.contains(out->script().hash());
    };

    const auto spending = [&](const auto& in) NOEXCEPT
    {
        if (outpoint_watches_.contains(in->point()))
            return true;

        const auto prevout = query.get_output(query.to_output(in->point()));
        return prevout && address_watches_.contains(prevout->script().hash());
    };

    const auto& ins = *tx.inputs_ptr();
    const auto& outs = *tx.outputs_ptr();
    return std::any_of(outs.cbegin(), outs.cend(), paying) ||
        std::any_of(ins.cbegin(), ins.cend(), spending);
}

bool protocol_btcd::is_redeeming(const chain::transaction& tx) const NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    const auto spending = [&](const auto& in) NOEXCEPT
    {
        return spent_watches_.contains(in->point());
    };

    const auto& ins = *tx.inputs_ptr();
    return std::any_of(ins.cbegin(), ins.cend(), spending);
}

// Mirrors real btcd's auto-registration of a spent-watch on a match.
code protocol_btcd::arm_spent_watches(bool& paid, const chain::transaction& tx,
    const hash_digest& hash) NOEXCEPT
{
    BC_ASSERT(notification_strand_.running_in_this_thread());

    paid = false;
    const auto maximum = btcd_options().maximum_filters;
    uint32_t index{};
    for (const auto& out: *tx.outputs_ptr())
    {
        if (receive_watches_.contains(out->script().hash()))
        {
            paid = true;

            if (watch_count() >= maximum)
                return error::btcd::misc_error;

            spent_watches_.try_emplace(point{ hash, index }, outpoint_watch{});
        }

        ++index;
    }

    return error::success;
}

void protocol_btcd::complete_overflow(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    stop(ec);
}

// [txHex, blockDetails] wire shape of a real btcd recvtx/redeemingtx.
array_t protocol_btcd::serialize_legacy(std::string&& tx,
    const header_cptr& header, size_t height, size_t position) NOEXCEPT
{
    return array_t
    {
        std::move(tx),
        object_t
        {
            { "height", to64(height) },
            { "hash", encode_hash(header->get_hash()) },
            { "index", to64(position) },
            { "time", header->timestamp() }
        }
    };
}

// Combined DoS budget across all watch-list maps.
size_t protocol_btcd::watch_count() const NOEXCEPT
{
    return ceilinged_add(ceilinged_add(ceilinged_add(
        address_watches_.size(), outpoint_watches_.size()),
        receive_watches_.size()), spent_watches_.size());
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
