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
#include <bitcoin/server/utilities/faucet.hpp>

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

// Coinbase is spendable in next block at maturity.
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

    // Witness key hash is signed under key hash script (bip143).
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

    return to_shared<transaction>(payment_version, spends, pays, 0_u32);
}

// limits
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

code faucet::open(const claim& claim) NOEXCEPT
{
    // Both are evaluated, as each erases expired claims.
    const auto payee = claim.payee.hash();
    const auto client_limited = limited(clients_, claim.client, claim.at);
    const auto payee_limited = limited(payees_, payee, claim.at);
    if (client_limited || payee_limited)
        return error::faucet_cooldown;

    // Day starts with first claim.
    if (is_zero(paid_) || claim.at - day_ >= day)
    {
        paid_ = zero;
        day_ = claim.at;
    }

    const auto paid = ceilinged_add(paid_, amount_);
    if (!is_zero(daily_limit_) && paid > daily_limit_)
        return error::faucet_exhausted;

    paid_ = paid;
    clients_[claim.client] = claim.at;
    payees_[payee] = claim.at;
    return error::success;
}

void faucet::release(const claim& claim) NOEXCEPT
{
    const auto payee = claim.payee.hash();
    std::erase_if(clients_, [&](const auto& limit) NOEXCEPT
    {
        return limit.first == claim.client && limit.second == claim.at;
    });

    std::erase_if(payees_, [&](const auto& limit) NOEXCEPT
    {
        return limit.first == payee && limit.second == claim.at;
    });

    // Claim of previous day is not counted in this one.
    if (claim.at >= day_)
        paid_ = floored_subtract(paid_, amount_);
}

// coins
// ----------------------------------------------------------------------------

void faucet::clear() NOEXCEPT
{
    coins_.clear();
    spent_.clear();
}

void faucet::update(const watched_tx& tx, bool payment) NOEXCEPT
{
    using unspent = database::unspent_output;

    for (const auto& input: tx.inputs)
    {
        spent_.insert(input.prevout);
        coins_.erase(input.prevout);
    }

    const auto confirmed = tx.height.has_value();
    const auto height = tx.height.value_or(unspent::unused_height);
    const auto position = confirmed ? tx.position :
        unspent::unconfirmed_position;

    for (const auto& output: tx.outputs)
    {
        const point out{ tx.hash, output.index };
        if ((confirmed || payment) && !spent_.contains(out))
            coins_.insert_or_assign(out,
                unspent{ { out, output.value }, height, position });
        else
            coins_.erase(out);
    }
}

code faucet::fund(database::outpoints& out, size_t top,
    const script& payee) const NOEXCEPT
{
    out.clear();
    database::unspent_outputs mature{};
    mature.reserve(coins_.size());
    for (const auto& coin: coins_)
        if (is_mature(coin.second, top))
            mature.push_back(coin.second);

    // Confirmed first, then value descending.
    std::ranges::sort(mature, [](const auto& left, const auto& right) NOEXCEPT
    {
        return left.confirmed() == right.confirmed() ?
            left.out.value() > right.out.value() : left.confirmed();
    });

    if (mature.size() > maximum_inputs)
        mature.resize(maximum_inputs);

    uint64_t funds{};
    for (const auto& coin: mature)
    {
        out.push_back(coin.out);
        funds = ceilinged_add(funds, coin.out.value());
        const auto fee = to_fee(out.size(), payee, fee_rate_);
        if (funds >= ceilinged_add(amount_, fee))
            return error::success;
    }

    return error::faucet_unfunded;
}

// state
// ----------------------------------------------------------------------------

faucet::state faucet::get_state(const std::string& client, time at,
    size_t top) const NOEXCEPT
{
    using namespace std::chrono;
    const auto until = [&](const time& end) NOEXCEPT
    {
        return end > at ? ceil<seconds>(end - at) : seconds::zero();
    };

    state out{};
    for (const auto& coin: coins_)
        if (is_mature(coin.second, top))
            out.spendable = ceilinged_add(out.spendable,
                coin.second.out.value());

    const auto claimed = clients_.find(client);
    if (claimed != clients_.end())
        out.next_claim = until(claimed->second + cooldown_);

    if (is_zero(daily_limit_))
        return out;

    const auto open = !is_zero(paid_) && at - day_ < day;
    out.daily_remaining = floored_subtract(daily_limit_, open ? paid_ : zero);
    if (open)
        out.daily_reset = until(day_ + day);

    return out;
}

} // namespace server
} // namespace libbitcoin
