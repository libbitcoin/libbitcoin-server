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

void protocol_native::handle_post_faucet(const code& ec,
    interface::faucet_claim, uint8_t, uint8_t media, const std::string& payee) NOEXCEPT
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

    const auto script = address.output_script(prefix);
    const auto& own = server_settings().wallet.faucet_address;
    if (script == own.output_script(prefix))
    {
        send_bad_request();
        return;
    }

    claim_faucet(opposite().host(), script,
        BIND(handle_claim_faucet, _1, _2, media, gate()));
}

// private
void protocol_native::handle_claim_faucet(const code& ec,
    const chain::transaction::cptr& tx, uint8_t media,
    const gate_t::ptr& gate) NOEXCEPT
{
    POST(complete_faucet, ec, tx, media, gate);
}

// private
void protocol_native::complete_faucet(const code& ec,
    const chain::transaction::cptr& tx, uint8_t media,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec == error::faucet_cooldown || ec == error::faucet_exhausted ||
        ec == error::faucet_unfunded || ec == node::error::pooling_disabled)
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

// handle_get_faucet
// ----------------------------------------------------------------------------

void protocol_native::handle_get_faucet(const code& ec, interface::faucet,
    uint8_t, uint8_t media) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (media != json)
    {
        send_not_acceptable();
        return;
    }

    if (!server_settings().wallet.faucet_address ||
        !archive().address_enabled())
    {
        send_not_implemented();
        return;
    }

    get_faucet_state(opposite().host(),
        BIND(handle_faucet_state, _1, _2, gate()));
}

// private
void protocol_native::handle_faucet_state(const code& ec,
    const server::faucet::state& state, const gate_t::ptr& gate) NOEXCEPT
{
    POST(complete_faucet_state, ec, state, gate);
}

// private
void protocol_native::complete_faucet_state(const code& ec,
    const server::faucet::state& state, const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec == node::error::pooling_disabled)
    {
        send_refused(ec);
        return;
    }

    if (ec)
    {
        send_internal_server_error(ec);
        return;
    }

    using namespace system::json;
    const auto& remaining = state.daily_remaining;
    const auto left = remaining ? value(*remaining) : value(nullptr);
    const auto reset = remaining ? value(state.daily_reset.count()) :
        value(nullptr);

    send_json(object
    {
        { "spendable", state.spendable },
        { "next_claim_seconds", state.next_claim.count() },
        { "daily_remaining", left },
        { "daily_reset_seconds", reset }
    });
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
