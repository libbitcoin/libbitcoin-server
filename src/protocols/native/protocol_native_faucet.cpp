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
#include <bitcoin/server/protocols/protocol_native.hpp>

#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

#define CLASS protocol_native

using namespace system;
using namespace network;
using namespace std::placeholders;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

// handle_post_faucet
// ----------------------------------------------------------------------------

void protocol_native::handle_post_faucet(const code& ec, interface::faucet,
    uint8_t, uint8_t media, const std::string& payee) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (!server_settings().wallet.faucet_address ||
        !archive().address_enabled())
    {
        send_not_implemented();
        return;
    }

    const auto& prefix = system_settings().prefix;
    const wallet::address address{ payee };
    if (!address || !address.matches(prefix) || address.is_silent())
    {
        send_bad_request();
        return;
    }

    // The claim holds the faucet until its payment is submitted or fails.
    faucet::claim::ptr claim{};
    const auto script = address.output_script(prefix);
    if (const auto refused = faucet().reserve(claim, opposite().host(),
        script.hash()))
    {
        send_refused(refused);
        return;
    }

    PARALLEL(do_faucet, media, script, claim, gate());
}

// private
void protocol_native::do_faucet(uint8_t media, const chain::script& payee,
    const faucet::claim::ptr& claim, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& address = server_settings().wallet.faucet_address;
    const auto key = address.output_script(system_settings().prefix).hash();

    const auto unspent = to_shared<database::unspent_outputs>();
    const auto pending = to_shared<database::pending_outputs>();
    if (const auto ec = archive().get_unspent(stopping_, *unspent, *pending,
        key, zero, turbo_))
    {
        POST(complete_faucet, ec, chain::transaction::cptr{}, media, claim,
            gate);
        return;
    }

    get_states(to_shared(database::pending_output::to_txs(*pending)), false,
        BIND(finish_faucet, _1, _2, media, payee, unspent, pending, claim,
            gate));
}

// private
void protocol_native::finish_faucet(const code& ec,
    const node::pool_states_cptr& states, uint8_t media,
    const chain::script& payee,
    const std::shared_ptr<database::unspent_outputs>& unspent,
    const std::shared_ptr<database::pending_outputs>& pending,
    const faucet::claim::ptr& claim, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    auto result = ec;
    if (!result && !database::unspent_output::filter_sort_and_dedup(*unspent,
        *pending, *states))
        result = database::error::integrity;

    chain::transaction::cptr tx{};
    if (!result)
    {
        take_deposits(*unspent);
        const auto& options = server_settings().wallet;
        tx = faucet::to_payment(*unspent, archive().get_top_confirmed(),
            options.faucet_private_key, payee, options.faucet_amount,
            options.faucet_fee_rate);

        if (!tx)
            result = error::faucet_unfunded;
    }

    if (result)
    {
        POST(complete_faucet, result, tx, media, claim, gate);
        return;
    }

    // A single tx is the minimal package.
    submit(to_shared(chain::transaction_cptrs{ tx }), false,
        BIND(handle_submit_faucet, _1, _2, tx, media, claim, gate));
}

// private
void protocol_native::handle_submit_faucet(const code& ec, size_t,
    const chain::transaction::cptr& tx, uint8_t media,
    const faucet::claim::ptr& claim, const gate_t::ptr& gate) NOEXCEPT
{
    POST(complete_faucet, ec, tx, media, claim, gate);
}

// private
void protocol_native::complete_faucet(const code& ec,
    const chain::transaction::cptr& tx, uint8_t media,
    const faucet::claim::ptr& claim, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(stranded());

    // The payment is submitted whether or not the channel has stopped.
    if (!ec)
        claim->paid();

    if (stopped())
        return;

    if (ec == error::faucet_unfunded)
    {
        send_refused(ec);
        return;
    }

    if (!tx)
    {
        send_internal_server_error(ec);
        return;
    }

    complete_submit_tx(ec, tx, media, gate);
}

// private
// The unconfirmed outputs not paid by the faucet are removed, as a deposit may
// not confirm. A tx is of the faucet if each of its inputs spends its script.
uint64_t protocol_native::take_deposits(
    database::unspent_outputs& unspent) const NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& query = archive();
    const auto& address = server_settings().wallet.faucet_address;
    const auto script = address.output_script(system_settings().prefix);
    const auto is_payment = [&](const hash_digest& hash) NOEXCEPT
    {
        const auto tx = query.get_transaction(query.to_tx(hash), false);
        if (!tx || !query.populate_without_metadata(*tx))
            return false;

        const auto& inputs = *tx->inputs_ptr();
        return std::all_of(inputs.begin(), inputs.end(),
            [&](const auto& input) NOEXCEPT
            {
                return input->prevout->script() == script;
            });
    };

    uint64_t deposits{};
    std::erase_if(unspent, [&](const auto& output) NOEXCEPT
    {
        if (output.confirmed() || is_payment(output.out.point().hash()))
            return false;

        deposits = ceilinged_add(deposits, output.out.value());
        return true;
    });

    return deposits;
}

// handle_get_faucet_balance
// ----------------------------------------------------------------------------

void protocol_native::handle_get_faucet_balance(const code& ec,
    interface::faucet_balance, uint8_t, uint8_t media) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (!server_settings().wallet.faucet_address ||
        !archive().address_enabled())
    {
        send_not_implemented();
        return;
    }

    PARALLEL(do_faucet_balance, media, gate());
}

// private
void protocol_native::do_faucet_balance(uint8_t media,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    const auto& address = server_settings().wallet.faucet_address;
    const auto key = address.output_script(system_settings().prefix).hash();

    const auto unspent = to_shared<database::unspent_outputs>();
    const auto pending = to_shared<database::pending_outputs>();
    if (const auto ec = archive().get_unspent(stopping_, *unspent, *pending,
        key, zero, turbo_))
    {
        POST(complete_faucet_balance, ec, faucet::balance{}, media, gate);
        return;
    }

    get_states(to_shared(database::pending_output::to_txs(*pending)), false,
        BIND(finish_faucet_balance, _1, _2, media, unspent, pending, gate));
}

// private
void protocol_native::finish_faucet_balance(const code& ec,
    const node::pool_states_cptr& states, uint8_t media,
    const std::shared_ptr<database::unspent_outputs>& unspent,
    const std::shared_ptr<database::pending_outputs>& pending,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(!stranded());

    auto result = ec;
    if (!result && !database::unspent_output::filter_sort_and_dedup(*unspent,
        *pending, *states))
        result = database::error::integrity;

    faucet::balance balance{};
    if (!result)
    {
        const auto unconfirmed = take_deposits(*unspent);
        balance = faucet::to_balance(*unspent, archive().get_top_confirmed());
        balance.unconfirmed = unconfirmed;
    }

    POST(complete_faucet_balance, result, balance, media, gate);
}

// private
void protocol_native::complete_faucet_balance(const code& ec,
    const faucet::balance& balance, uint8_t media, const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec)
    {
        send_internal_server_error(ec);
        return;
    }

    const auto& options = server_settings().wallet;
    switch (media)
    {
        case data:
            send_chunk(to_bin(balance.spendable));
            return;
        case text:
            send_text(encode_base16(to_bin(balance.spendable)));
            return;
        case json:
            send_json(system::json::object
            {
                { "address", options.faucet_address.encoded() },
                { "spendable", balance.spendable },
                { "immature", balance.immature },
                { "unconfirmed", balance.unconfirmed },
                { "daily_paid", faucet().paid() }
            });
            return;
    }

    send_not_found();
}

// private
void protocol_native::send_refused(const code& reason) NOEXCEPT
{
    BC_ASSERT(stranded());
    const auto limited = reason == error::faucet_cooldown ||
        reason == error::faucet_exhausted;
    auto response = to_response(limited ? http::status::too_many_requests :
        http::status::service_unavailable);
    const auto media = http::from_media_type(media_type::text_plain);
    response.set(http::field::content_type, media);
    response.body() = reason.message();
    response.prepare_payload();
    SEND(std::move(response), handle_complete, _1, error::success);
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
