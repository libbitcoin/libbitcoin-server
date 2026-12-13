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
#include <bitcoin/server/utilities/faucet.hpp>

#include <atomic>
#include <chrono>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/error/error.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using namespace system::chain;

constexpr std::chrono::hours day{ 24 };

// faucet::claim
// ----------------------------------------------------------------------------

faucet::claim::claim(faucet& faucet, const std::string& client,
    const hash_digest& payee, time at) NOEXCEPT
  : faucet_(faucet), client_(client), payee_(payee), at_(at)
{
}

faucet::claim::~claim() NOEXCEPT
{
    faucet_.release();
}

void faucet::claim::paid() NOEXCEPT
{
    faucet_.pay(client_, payee_, at_);
}

// payment
// ----------------------------------------------------------------------------

// Coinbase outputs are spendable by the next block at coinbase maturity.
static bool is_mature(const database::unspent_output& unspent,
    size_t top) NOEXCEPT
{
    return !unspent.confirmed() || !is_zero(unspent.position) ||
        add1(top) >= unspent.height + coinbase_maturity;
}

// The payment spending the outputs of the key's witness key hash, signed.
static transaction::cptr to_spend(const database::outpoints& spent,
    const outputs& pays, const ec_secret& key,
    const ec_compressed& point) NOEXCEPT
{
    constexpr uint32_t version = 2;
    inputs spends{};
    spends.reserve(spent.size());
    for (const auto& prevout: spent)
        spends.emplace_back(prevout.point(), script{}, max_input_sequence);

    // A witness key hash is signed under its key hash output script (bip143).
    const transaction payment{ version, spends, pays, zero };
    const script subscript
    {
        script::to_pay_key_hash_pattern(bitcoin_short_hash(point))
    };

    spends.clear();
    for (uint32_t index{}; index < spent.size(); ++index)
    {
        endorsement signature{};
        const auto& prevout = spent.at(index);
        if (!payment.create_endorsement(signature, key, subscript, index,
            prevout.value(), coverage::hash_all, script_version::segwit,
            flags::bip143_rule))
            return {};

        spends.emplace_back(prevout.point(), script{}, witness
        {
            data_stack{ signature, to_chunk(point) }
        }, max_input_sequence);
    }

    return to_shared<transaction>(version, spends, pays, zero);
}

faucet::balance faucet::to_balance(const database::unspent_outputs& unspent,
    size_t top) NOEXCEPT
{
    balance out{};
    for (const auto& output: unspent)
    {
        auto& value = is_mature(output, top) ? out.spendable : out.immature;
        value = ceilinged_add(value, output.out.value());
    }

    return out;
}

transaction::cptr faucet::to_payment(const database::unspent_outputs& unspent,
    size_t top, const ec_secret& key, const script& payee, uint64_t amount,
    double fee_rate) NOEXCEPT
{
    ec_compressed point{};
    if (!secret_to_public(point, key))
        return {};

    const script change
    {
        script::to_pay_witness_key_hash_pattern(bitcoin_short_hash(point))
    };

    uint64_t funds{};
    database::outpoints spent{};
    for (const auto& output: unspent)
    {
        if (!is_mature(output, top))
            continue;

        if (spent.size() == maximum_inputs)
            break;

        spent.push_back(output.out);
        funds = ceilinged_add(funds, output.out.value());
        if (funds < amount)
            continue;

        // The fee is that of the payment with change, sized as signed, each
        // signature of the payment up to two bytes larger (a virtual byte).
        const auto sized = to_spend(spent,
        {
            { amount, payee }, { funds - amount, change }
        }, key, point);

        if (!sized)
            return {};

        const auto size = sized->virtual_size() + spent.size();
        const auto fee = to_ceilinged_integer<uint64_t>(fee_rate * size);
        if (funds - amount < fee)
            continue;

        const auto remainder = funds - amount - fee;
        if (remainder < minimum_change)
            return to_spend(spent, { { amount, payee } }, key, point);

        return to_spend(spent,
        {
            { amount, payee }, { remainder, change }
        }, key, point);
    }

    return {};
}

// claims
// ----------------------------------------------------------------------------

faucet::faucet(uint64_t amount, uint32_t cooldown_minutes,
    uint64_t daily_limit) NOEXCEPT
  : amount_(amount), cooldown_(cooldown_minutes), daily_limit_(daily_limit)
{
}

// private
template <typename Claims>
bool faucet::limited(Claims& claims, const typename Claims::key_type& key,
    time at) const NOEXCEPT
{
    std::erase_if(claims, [&](const auto& claim) NOEXCEPT
    {
        return at - claim.second >= cooldown_;
    });

    return claims.contains(key);
}

code faucet::reserve(claim::ptr& out, const std::string& client,
    const hash_digest& payee, time at) NOEXCEPT
{
    if (busy_.exchange(true))
        return error::faucet_busy;

    // Each is evaluated, as both erase their expired claims.
    const auto client_limited = limited(clients_, client, at);
    const auto payee_limited = limited(payees_, payee, at);
    if (client_limited || payee_limited)
    {
        release();
        return error::faucet_cooldown;
    }

    // The day starts with its first payment, paid reset before the day.
    if (is_zero(paid_.load()) || at - day_.load() >= day)
    {
        paid_.store(zero);
        day_.store(at);
    }

    if (!is_zero(daily_limit_) &&
        ceilinged_add(paid_.load(), amount_) > daily_limit_)
    {
        release();
        return error::faucet_exhausted;
    }

    // The claim holds the faucet until destructed.
    out = std::make_shared<claim>(*this, client, payee, at);
    return error::success;
}

uint64_t faucet::paid(time at) const NOEXCEPT
{
    // The day is read before paid, as paid is reset before the day.
    const auto elapsed = at - day_.load() >= day;
    const auto paid = paid_.load();
    return elapsed ? zero : paid;
}

// private
void faucet::release() NOEXCEPT
{
    busy_.store(false);
}

// private
void faucet::pay(const std::string& client, const hash_digest& payee,
    time at) NOEXCEPT
{
    BC_ASSERT(busy_.load());
    clients_[client] = at;
    payees_[payee] = at;
    paid_.store(ceilinged_add(paid_.load(), amount_));
}

} // namespace server
} // namespace libbitcoin
