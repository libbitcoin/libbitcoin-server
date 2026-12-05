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
#include <bitcoin/server/protocols/protocol_electrum.hpp>

#include <ranges>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

#define CLASS protocol_electrum

using namespace system;
using namespace network::rpc;
using namespace std::placeholders;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

// get_balance
// ----------------------------------------------------------------------------

void protocol_electrum::handle_blockchain_scripthash_get_balance(const code& ec,
    rpc_interface::blockchain_scripthash_get_balance,
    const std::string& scripthash) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped(ec))
        return;

    if (!at_least(electrum::version::v1_1) ||
         at_least(electrum::version::v1_7))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    hash_digest hash{};
    if (!decode_hash(hash, scripthash))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    get_balance(hash);
}

// common
void protocol_electrum::get_balance(const hash_digest& hash) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (!archive().address_enabled())
    {
        send_code(error::electrum::method_not_found);
        return;
    }

    PARALLEL(do_get_balance, hash, gate());
}

void protocol_electrum::do_get_balance(const hash_digest& hash,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());
    const auto& query = archive();
    const auto limit = options().maximum_history;
    database::address_totals chain{};
    const auto receipts = to_shared<database::pool_receipts>();
    const auto ec = query.get_address_totals(stopping_, chain, *receipts,
        hash, limit);

    const auto confirmed = floored_subtract(chain.funded_value,
        chain.spent_value);

    POST(complete_get_receipts, ec, confirmed, receipts, gate);
}

// Unconfirmed is the pool's change to confirmed, in the balance outcome.
void protocol_electrum::complete_get_receipts(const code& ec,
    uint64_t confirmed, const node::pool_receipts_cptr& receipts,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec || receipts->empty())
    {
        complete_get_balance(ec, confirmed, {}, gate);
        return;
    }

    get_unconfirmed_totals(receipts, options().balance,
        BIND(handle_get_totals, _1, _2, _3, _4, confirmed, gate));
}

void protocol_electrum::handle_get_totals(const code& ec,
    const database::address_totals& totals, size_t, size_t,
    uint64_t confirmed, const gate_t::ptr& gate) NOEXCEPT
{
    const auto unconfirmed = to_signed(totals.funded_value) -
        to_signed(totals.spent_value);

    POST(complete_get_balance, ec, confirmed, unconfirmed, gate);
}

void protocol_electrum::complete_get_balance(const code& ec,
    uint64_t confirmed, int64_t unconfirmed, const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped())
        return;

    if (ec)
    {
        using namespace error::electrum;
        send_code(translate(ec, daemon_error));
        return;
    }

    send_result(object_t
    {
        { "confirmed", confirmed },
        { "unconfirmed", unconfirmed }
    });
}

// get_history
// ----------------------------------------------------------------------------
// undocumented change in v1.6 (mempool canonical ordering, always ordered).

void protocol_electrum::handle_blockchain_scripthash_get_history(const code& ec,
    rpc_interface::blockchain_scripthash_get_history,
    const std::string& scripthash) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped(ec))
        return;

    if (!at_least(electrum::version::v1_1) ||
         at_least(electrum::version::v1_7))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    hash_digest hash{};
    if (!decode_hash(hash, scripthash))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    get_history(hash);
}

// common
void protocol_electrum::get_history(const system::hash_digest& hash,
    bool wrap) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (!archive().address_enabled())
    {
        send_code(error::electrum::method_not_found);
        return;
    }

    PARALLEL(do_get_history, hash, wrap, gate());
}

void protocol_electrum::do_get_history(const hash_digest& hash,
    bool wrap, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());
    database::height_link cursor{};
    const auto histories = to_shared<database::histories>();
    const auto unconfirmed = to_shared<database::tx_links>();
    if (const auto ec = archive().get_history(stopping_, cursor, *histories,
        *unconfirmed, hash, options().maximum_history, turbo_))
    {
        POST(complete_get_history, ec, histories, wrap, gate);
        return;
    }

    get_address_states(unconfirmed, stopping_, hash, options().maximum_history,
        options().conflicts, options().balance,
        BIND(finish_get_history, _1, _2, histories, unconfirmed, wrap, gate));
}

void protocol_electrum::finish_get_history(const code& ec,
    const node::pool_states_cptr& states, const histories_ptr& histories,
    const node::tx_links_cptr& unconfirmed, bool wrap,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());
    auto result = ec;
    if (!result && !history::filter_sort_and_dedup(*histories, *unconfirmed,
        *states))
        result = database::error::integrity;

    POST(complete_get_history, result, histories, wrap, gate);
}

void protocol_electrum::complete_get_history(const code& ec,
    const histories_ptr& histories, bool wrap, const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped())
        return;

    if (ec)
    {
        using namespace error::electrum;
        send_code(translate(ec, daemon_error));
        return;
    }

    send_result(wrapped(transform(*histories), "history", wrap));
}

// get_mempool
// ----------------------------------------------------------------------------
// undocumented change in v1.6 (mempool canonical ordering, always ordered).

void protocol_electrum::handle_blockchain_scripthash_get_mempool(const code& ec,
    rpc_interface::blockchain_scripthash_get_mempool,
    const std::string& scripthash) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped(ec))
        return;

    if (!at_least(electrum::version::v1_1) ||
         at_least(electrum::version::v1_7))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    hash_digest hash{};
    if (!decode_hash(hash, scripthash))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    get_mempool(hash);
}

// common
void protocol_electrum::get_mempool(const system::hash_digest& hash,
    bool wrap) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (!archive().address_enabled())
    {
        send_code(error::electrum::method_not_found);
        return;
    }

    PARALLEL(do_get_mempool, hash, wrap, gate());
}

void protocol_electrum::do_get_mempool(const hash_digest& hash,
    bool wrap, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());
    const auto histories = to_shared<database::histories>();
    const auto unconfirmed = to_shared<database::tx_links>();
    if (const auto ec = archive().get_unconfirmed_history(stopping_,
        *histories, *unconfirmed, hash, options().maximum_history, turbo_))
    {
        POST(complete_get_history, ec, histories, wrap, gate);
        return;
    }

    get_address_states(unconfirmed, stopping_, hash, options().maximum_history,
        options().conflicts, options().balance,
        BIND(finish_get_history, _1, _2, histories, unconfirmed, wrap, gate));
}

// list_unspent
// ----------------------------------------------------------------------------

void protocol_electrum::handle_blockchain_scripthash_list_unspent(
    const code& ec, rpc_interface::blockchain_scripthash_list_unspent,
    const std::string& scripthash) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped(ec))
        return;

    if (!at_least(electrum::version::v1_1) ||
         at_least(electrum::version::v1_7))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    hash_digest hash{};
    if (!decode_hash(hash, scripthash))
    {
        send_code(error::electrum::bad_request);
        return;
    }

    list_unspent(hash);
}

// common
void protocol_electrum::list_unspent(const system::hash_digest& hash,
    bool wrap) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (!archive().address_enabled())
    {
        send_code(error::electrum::method_not_found);
        return;
    }

    PARALLEL(do_list_unspent, hash, wrap, gate());
}

void protocol_electrum::do_list_unspent(const hash_digest& hash,
    bool wrap, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());
    const auto unspents = to_shared<database::unspent_outputs>();
    const auto pending = to_shared<database::pending_outputs>();
    if (const auto ec = archive().get_unspent(stopping_, *unspents, *pending,
        hash, options().maximum_history, turbo_))
    {
        POST(complete_list_unspent, ec, unspents, wrap, gate);
        return;
    }

    get_address_states(to_shared(database::pending_output::to_txs(*pending)),
        stopping_, hash, options().maximum_history, options().conflicts,
        options().balance,
        BIND(finish_list_unspent, _1, _2, unspents, pending, wrap, gate));
}

void protocol_electrum::finish_list_unspent(const code& ec,
    const node::pool_states_cptr& states, const unspent_outputs_ptr& unspents,
    const pending_outputs_ptr& pending, bool wrap,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());
    auto result = ec;
    using unspent = database::unspent_output;
    if (!result && !unspent::filter_sort_and_dedup(*unspents, *pending,
        *states))
        result = database::error::integrity;

    POST(complete_list_unspent, result, unspents, wrap, gate);
}

void protocol_electrum::complete_list_unspent(const code& ec,
    const unspent_outputs_ptr& unspents, bool wrap,
    const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (stopped())
        return;

    if (ec)
    {
        using namespace error::electrum;
        send_code(translate(ec, daemon_error));
        return;
    }

    send_result(wrapped(transform(*unspents), "utxos", wrap));
}

// utilities
// ----------------------------------------------------------------------------
// private/static

value_t protocol_electrum::wrapped(array_t&& out, const string_t& key,
    bool wrap) NOEXCEPT
{
    if (!wrap)
        return { std::move(out) };

    return object_t{ { key, std::move(out) } };
}

// Height is zero (rooted) or max_size_t for unconfirmed history txs.
// TODO: this can be implemented as electrum json serializers (see bitcoind).
array_t protocol_electrum::transform(const histories& ins) NOEXCEPT
{
    // to_signed() conversion is simple but sacrifices top height bit (ok).
    static_assert(to_signed(max_size_t) == -1 && is_max(max_size_t));

    array_t out(ins.size());
    std::ranges::transform(ins, out.begin(), [](const auto& in) NOEXCEPT
    {
        object_t object
        {
            { "height", to64(to_signed(in.tx.height())) },
            { "tx_hash", encode_hash(in.tx.hash()) }
        };

        if (!in.confirmed())
        {
            // Fee of max_uint64 implies missing prevout(s). Happens for a
            // block-downloaded tx queried during parallel block download when
            // prevout block(s) are not yet archived, or even if tx turned out
            // to be in an invalid block after its block download. Transaction
            // is technically never invalid absent a block context.
            object["fee"] = in.fee;
        }

        return object;
    });

    return out;
}

// Height is zero for unconfirmed unspent output txs.
// TODO: this can be implemented as electrum json serializers (see bitcoind).
array_t protocol_electrum::transform(const unspent_outputs& ins) NOEXCEPT
{
    array_t out(ins.size());
    std::ranges::transform(ins, out.begin(), [](const auto& in) NOEXCEPT
    {
        const auto& out = in.out;
        return object_t
        {
            { "tx_hash", encode_hash(out.point().hash()) },
            { "tx_pos",  out.point().index() },
            { "height",  to64(in.height) },
            { "value",   out.value() }
        };
    });

    return out;
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
