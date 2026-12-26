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

#include <chrono>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/error/error.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using namespace system::chain;

constexpr uint32_t payment_version = 2;
constexpr std::chrono::hours day{ 24 };

// payment
// ----------------------------------------------------------------------------

// Coinbase outputs are spendable by the next block at coinbase maturity.
static bool is_mature(const database::unspent_output& unspent,
    size_t top) NOEXCEPT
{
    return !unspent.confirmed() || !is_zero(unspent.position) ||
        add1(top) >= unspent.height + coinbase_maturity;
}

static script to_change(const short_hash& hash) NOEXCEPT
{
    return { script::to_pay_witness_key_hash_pattern(hash) };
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

uint64_t faucet::to_fee(size_t count, const script& payee,
    double fee_rate) NOEXCEPT
{
    static const input largest
    {
        point{}, script{}, witness
        {
            data_stack
            {
                data_chunk(max_endorsement_size),
                data_chunk(ec_compressed_size)
            }
        }, max_input_sequence
    };

    const transaction payment
    {
        payment_version, inputs(count, largest),
        {
            { zero, payee }, { zero, to_change({}) }
        }, zero
    };

    return to_ceilinged_integer<uint64_t>(fee_rate * payment.virtual_size());
}

transaction::cptr faucet::to_payment(const database::outpoints& spent,
    const ec_secret& key, const script& payee, uint64_t amount,
    double fee_rate) NOEXCEPT
{
    ec_compressed point{};
    if (!secret_to_public(point, key))
        return {};

    uint64_t funds{};
    inputs spends{};
    spends.reserve(spent.size());
    for (const auto& prevout: spent)
    {
        funds = ceilinged_add(funds, prevout.value());
        spends.emplace_back(prevout.point(), script{}, max_input_sequence);
    }

    const auto hash = bitcoin_short_hash(point);
    const auto fee = to_fee(spent.size(), payee, fee_rate);
    const auto cost = ceilinged_add(amount, fee);

    BC_ASSERT(funds >= cost);
    outputs pays{ { amount, payee } };
    const auto change = floored_subtract(funds, cost);
    if (change >= minimum_change)
        pays.emplace_back(change, to_change(hash));

    // A witness key hash is signed under its key hash output script (bip143).
    const transaction payment{ payment_version, spends, pays, zero };
    const script subscript{ script::to_pay_key_hash_pattern(hash) };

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

    return to_shared<transaction>(payment_version, spends, pays, zero);
}

// claims
// ----------------------------------------------------------------------------

faucet::faucet(uint64_t amount, double fee_rate, uint32_t cooldown_minutes,
    uint64_t daily_limit) NOEXCEPT
  : amount_(amount),
    fee_rate_(fee_rate),
    cooldown_(cooldown_minutes),
    daily_limit_(daily_limit)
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

// private
void faucet::release(const claim& closed) NOEXCEPT
{
    for (const auto& prevout: closed.spent)
        held_.erase(prevout.point());
}

code faucet::open(size_t& out, const std::string& client,
    const hash_digest& payee, time at) NOEXCEPT
{
    // Each is evaluated, as both erase their expired claims.
    const auto client_limited = limited(clients_, client, at);
    const auto payee_limited = limited(payees_, payee, at);
    if (client_limited || payee_limited)
        return error::faucet_cooldown;

    // The day starts with its first claim.
    if (is_zero(paid_) || at - day_ >= day)
    {
        paid_ = zero;
        day_ = at;
    }

    const auto paid = ceilinged_add(paid_, amount_);
    if (!is_zero(daily_limit_) && paid > daily_limit_)
        return error::faucet_exhausted;

    paid_ = paid;
    clients_[client] = at;
    payees_[payee] = at;
    out = ++sequence_;
    claims_.emplace(out, claim{ client, payee, at });
    return error::success;
}

code faucet::fund(database::outpoints& out, size_t claim,
    const database::unspent_outputs& unspent, size_t top,
    const script& payee) NOEXCEPT
{
    BC_ASSERT(claims_.contains(claim));

    out.clear();
    uint64_t funds{};
    for (const auto& output: unspent)
    {
        if (out.size() == maximum_inputs)
            break;

        if (!is_mature(output, top) || held_.contains(output.out.point()))
            continue;

        out.push_back(output.out);
        funds = ceilinged_add(funds, output.out.value());
        const auto fee = to_fee(out.size(), payee, fee_rate_);
        if (funds < ceilinged_add(amount_, fee))
            continue;

        for (const auto& prevout: out)
            held_.insert(prevout.point());

        claims_.at(claim).spent = out;
        return error::success;
    }

    return error::faucet_unfunded;
}

void faucet::close(size_t claim, bool paid) NOEXCEPT
{
    const auto it = claims_.find(claim);
    BC_ASSERT(it != claims_.end());

    auto& closed = it->second;
    if (paid)
    {
        // A claim opened before the payment may read its outputs as unspent.
        closed.last = sequence_;
    }
    else
    {
        std::erase_if(clients_, [&](const auto& limit) NOEXCEPT
        {
            return limit.first == closed.client && limit.second == closed.at;
        });

        std::erase_if(payees_, [&](const auto& limit) NOEXCEPT
        {
            return limit.first == closed.payee && limit.second == closed.at;
        });

        // The claim is of the day unless the day started after it.
        if (closed.at >= day_)
            paid_ = floored_subtract(paid_, amount_);

        release(closed);
        claims_.erase(it);
    }

    // The outputs of a paid claim are released when no such claim is open.
    const auto is_open = [](const auto& entry) NOEXCEPT
    {
        return is_zero(entry.second.last);
    };

    const auto open = std::find_if(claims_.begin(), claims_.end(), is_open);
    const auto first = open == claims_.end() ? add1(sequence_) : open->first;
    std::erase_if(claims_, [&](const auto& entry) NOEXCEPT
    {
        const auto& settled = entry.second;
        if (is_zero(settled.last) || settled.last >= first)
            return false;

        release(settled);
        return true;
    });
}

uint64_t faucet::paid(time at) const NOEXCEPT
{
    return at - day_ >= day ? zero : paid_;
}

} // namespace server
} // namespace libbitcoin
