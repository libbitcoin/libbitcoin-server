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
#include <bitcoin/server/protocols/protocol_esplora.hpp>

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

#define CLASS protocol_esplora

using namespace system;
using namespace system::json;
using namespace database;
using namespace std::placeholders;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

// The numbers of confirmed and unconfirmed txs of an address txs request.
constexpr size_t address_page = 25;
constexpr size_t mempool_page = 50;

// The address index is keyed by the hash of the output script.
bool protocol_esplora::to_key(hash_digest& out,
    const std::optional<hash_cptr>& hash,
    const std::optional<std::string>& address) NOEXCEPT
{
    if (hash.has_value())
    {
        out = *hash.value();
        return true;
    }

    if (!address.has_value())
        return false;

    chain::script script{};
    if (output_script(script, address.value(), p2kh_, p2sh_, witness_))
        return false;

    out = sha256_hash(script.to_data(false));
    return true;
}

// address
// ----------------------------------------------------------------------------

void protocol_esplora::handle_get_address(const code& ec, interface::address,
    uint8_t media, std::optional<hash_cptr> hash,
    std::optional<std::string> address) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (media != json)
    {
        send_not_acceptable();
        return;
    }

    hash_digest key{};
    if (!to_key(key, hash, address))
    {
        send_bad_request();
        return;
    }

    if (!archive().address_enabled())
    {
        send_not_implemented();
        return;
    }

    PARALLEL(do_get_address, key, address, gate());
}

void protocol_esplora::do_get_address(const hash_digest& key,
    const std::optional<std::string>& address,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& query = archive();
    const auto limit = options().maximum_history;
    address_totals chain{};
    const auto receipts = to_shared<pool_receipts>();
    const auto unconfirmed = to_shared<histories>();
    const auto links = to_shared<tx_links>();
    histories confirmed{};
    height_link cursor{};

    auto ec = query.get_address_totals(stopping_, chain, *receipts, key,
        limit);
    if (!ec)
        ec = query.get_confirmed_history(stopping_, cursor, confirmed, key,
            limit, true);
    if (!ec)
        ec = query.get_unconfirmed_history(stopping_, *unconfirmed, *links,
            key, limit, true);

    if (ec)
    {
        POST(complete_get_receipts, ec, chain, confirmed.size(), receipts,
            zero, key, address, gate);
        return;
    }

    get_states(links, BIND(finish_get_address, _1, _2, chain,
        confirmed.size(), receipts, unconfirmed, links, key, address, gate));
}

void protocol_esplora::finish_get_address(const code& ec,
    const node::pool_states_cptr& states, const address_totals& chain,
    size_t chain_txs, const node::pool_receipts_cptr& receipts,
    const std::shared_ptr<histories>& unconfirmed,
    const node::tx_links_cptr& links, const hash_digest& key,
    const std::optional<std::string>& address,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    auto result = ec;
    if (!result && !history::filter_sort_and_dedup(*unconfirmed, *links,
        *states))
        result = database::error::integrity;

    POST(complete_get_receipts, result, chain, chain_txs, receipts,
        unconfirmed->size(), key, address, gate);
}

// Mempool totals are of the conflict outcome of least value.
void protocol_esplora::complete_get_receipts(const code& ec,
    const address_totals& chain, size_t chain_txs,
    const node::pool_receipts_cptr& receipts, size_t mempool_txs,
    const hash_digest& key, const std::optional<std::string>& address,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec || receipts->empty())
    {
        complete_get_address(ec, chain, chain_txs, {}, mempool_txs, key,
            address, gate);
        return;
    }

    get_unconfirmed_totals(receipts, BIND(handle_get_totals, _1, _2, _3,
        chain, chain_txs, mempool_txs, key, address, gate));
}

void protocol_esplora::handle_get_totals(const code& ec,
    const address_totals& worst, const address_totals&,
    const address_totals& chain, size_t chain_txs, size_t mempool_txs,
    const hash_digest& key, const std::optional<std::string>& address,
    const gate_t::ptr& gate) NOEXCEPT
{
    POST(complete_get_address, ec, chain, chain_txs, worst, mempool_txs, key,
        address, gate);
}

void protocol_esplora::complete_get_address(const code& ec,
    const address_totals& chain, size_t chain_txs,
    const address_totals& mempool, size_t mempool_txs,
    const hash_digest& key, const std::optional<std::string>& address,
    const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec == database::error::depth_limited)
    {
        send_bad_request();
        return;
    }

    if (ec)
    {
        send_internal_server_error(ec);
        return;
    }

    object out{};
    if (address.has_value())
        out["address"] = address.value();
    else
        out["scripthash"] = encode_base16(key);

    const auto to_stats = [](const address_totals& totals, size_t txs) NOEXCEPT
    {
        return object
        {
            { "funded_txo_count", totals.funded_count },
            { "funded_txo_sum", totals.funded_value },
            { "spent_txo_count", totals.spent_count },
            { "spent_txo_sum", totals.spent_value },
            { "tx_count", txs }
        };
    };

    out["chain_stats"] = to_stats(chain, chain_txs);
    out["mempool_stats"] = to_stats(mempool, mempool_txs);

    send_json(std::move(out));
}

// address/txs
// ----------------------------------------------------------------------------

void protocol_esplora::handle_get_address_txs(const code& ec,
    interface::address_txs, uint8_t media, std::optional<hash_cptr> hash,
    std::optional<std::string> address) NOEXCEPT
{
    if (stopped(ec))
        return;

    return get_address_txs(media, hash, address, {}, true, true);
}

void protocol_esplora::handle_get_address_txs_chain(const code& ec,
    interface::address_txs_chain, uint8_t media,
    std::optional<hash_cptr> hash, std::optional<std::string> address,
    std::optional<hash_cptr> last_seen) NOEXCEPT
{
    if (stopped(ec))
        return;

    return get_address_txs(media, hash, address, last_seen, false, true);
}

void protocol_esplora::handle_get_address_txs_mempool(const code& ec,
    interface::address_txs_mempool, uint8_t media,
    std::optional<hash_cptr> hash, std::optional<std::string> address) NOEXCEPT
{
    if (stopped(ec))
        return;

    return get_address_txs(media, hash, address, {}, true, false);
}

// common
void protocol_esplora::get_address_txs(uint8_t media,
    const std::optional<hash_cptr>& hash,
    const std::optional<std::string>& address,
    const std::optional<hash_cptr>& last_seen, bool mempool,
    bool chain) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (media != json)
    {
        send_not_acceptable();
        return;
    }

    hash_digest key{};
    if (!to_key(key, hash, address))
    {
        send_bad_request();
        return;
    }

    if (!archive().address_enabled())
    {
        send_not_implemented();
        return;
    }

    PARALLEL(do_get_address_txs, key, last_seen, mempool, chain, gate());
}

void protocol_esplora::do_get_address_txs(const hash_digest& key,
    const std::optional<hash_cptr>& last_seen, bool mempool, bool chain,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& query = archive();
    const auto limit = options().maximum_history;
    const auto unconfirmed = to_shared<histories>();
    const auto confirmed = to_shared<histories>();
    const auto links = to_shared<tx_links>();
    height_link cursor{};
    code ec{};

    if (mempool)
        ec = query.get_unconfirmed_history(stopping_, *unconfirmed, *links,
            key, limit, true);
    if (!ec && chain)
        ec = query.get_confirmed_history(stopping_, cursor, *confirmed, key,
            limit, true);

    if (ec)
    {
        POST(complete_get_address_txs, ec, histories{}, histories{},
            last_seen, gate);
        return;
    }

    get_states(links, BIND(finish_get_address_txs, _1, _2, unconfirmed, links,
        confirmed, last_seen, gate));
}

void protocol_esplora::finish_get_address_txs(const code& ec,
    const node::pool_states_cptr& states,
    const std::shared_ptr<histories>& unconfirmed,
    const node::tx_links_cptr& links,
    const std::shared_ptr<histories>& confirmed,
    const std::optional<hash_cptr>& last_seen,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    auto result = ec;
    if (!result && !history::filter_sort_and_dedup(*unconfirmed, *links,
        *states))
        result = database::error::integrity;

    POST(complete_get_address_txs, result, std::move(*unconfirmed),
        std::move(*confirmed), last_seen, gate);
}

void protocol_esplora::complete_get_address_txs(const code& ec,
    const histories& unconfirmed, const histories& confirmed,
    const std::optional<hash_cptr>& last_seen, const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec == database::error::depth_limited)
    {
        send_bad_request();
        return;
    }

    if (ec)
    {
        send_internal_server_error(ec);
        return;
    }

    // The interface sorts newest first, the index sorts oldest first.
    auto first = confirmed.crbegin();
    if (last_seen.has_value())
    {
        const auto seen = std::find_if(first, confirmed.crend(),
            [&](const auto& item) NOEXCEPT
            {
                return item.tx.hash() == *last_seen.value();
            });

        if (seen == confirmed.crend())
        {
            send_not_found();
            return;
        }

        first = std::next(seen);
    }

    const auto& query = archive();
    auto pruned = false;
    const auto append = [&](array& out, const history& item) NOEXCEPT
    {
        object tx{};
        const auto link = query.to_tx(item.tx.hash());
        if ((pruned = query.is_pruned(link)) || !to_tx(tx, link))
            return false;

        out.emplace_back(std::move(tx));
        return true;
    };

    array out{};
    const auto pooled = std::min(mempool_page, unconfirmed.size());
    const auto pooled_end = std::next(unconfirmed.crbegin(), pooled);
    for (auto item = unconfirmed.crbegin(); item != pooled_end; ++item)
    {
        if (!append(out, *item))
        {
            if (pruned)
                send_not_found();
            else
                send_internal_server_error(database::error::integrity);

            return;
        }
    }

    const auto remaining = std::distance(first, confirmed.crend());
    const auto paged = std::min(address_page, to_unsigned(remaining));
    const auto paged_end = std::next(first, paged);
    for (auto item = first; item != paged_end; ++item)
    {
        if (!append(out, *item))
        {
            if (pruned)
                send_not_found();
            else
                send_internal_server_error(database::error::integrity);

            return;
        }
    }

    send_json(std::move(out));
}

// address/utxo
// ----------------------------------------------------------------------------

void protocol_esplora::handle_get_address_utxo(const code& ec,
    interface::address_utxo, uint8_t media, std::optional<hash_cptr> hash,
    std::optional<std::string> address) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (media != json)
    {
        send_not_acceptable();
        return;
    }

    hash_digest key{};
    if (!to_key(key, hash, address))
    {
        send_bad_request();
        return;
    }

    if (!archive().address_enabled())
    {
        send_not_implemented();
        return;
    }

    PARALLEL(do_get_address_utxo, key, gate());
}

void protocol_esplora::do_get_address_utxo(const hash_digest& key,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto unspent = to_shared<unspent_outputs>();
    const auto pending = to_shared<pending_outputs>();
    if (const auto ec = archive().get_unspent(stopping_, *unspent, *pending,
        key, options().maximum_history, true))
    {
        POST(complete_get_address_utxo, ec, unspent_outputs{}, gate);
        return;
    }

    get_states(to_shared(pending_output::to_txs(*pending)),
        BIND(finish_get_address_utxo, _1, _2, unspent, pending, gate));
}

void protocol_esplora::finish_get_address_utxo(const code& ec,
    const node::pool_states_cptr& states,
    const std::shared_ptr<unspent_outputs>& unspent,
    const std::shared_ptr<pending_outputs>& pending,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    auto result = ec;
    if (!result && !unspent_output::filter_sort_and_dedup(*unspent, *pending,
        *states))
        result = database::error::integrity;

    POST(complete_get_address_utxo, result, std::move(*unspent), gate);
}

void protocol_esplora::complete_get_address_utxo(const code& ec,
    const unspent_outputs& unspent, const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec == database::error::depth_limited)
    {
        send_bad_request();
        return;
    }

    if (ec)
    {
        send_internal_server_error(ec);
        return;
    }

    const auto& query = archive();
    array out{};
    for (const auto& item: unspent)
    {
        const auto& point = item.out.point();
        out.emplace_back(object
        {
            { "txid", encode_hash(point.hash()) },
            { "vout", point.index() },
            { "value", item.out.value() },
            { "status", to_status(query.to_tx(point.hash())) }
        });
    }

    send_json(std::move(out));
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
