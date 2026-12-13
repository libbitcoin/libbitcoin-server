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
#include "../test.hpp"

BC_AUTO_TEST_SUITE(faucet_tests)

using namespace system;
using namespace system::chain;
using namespace std::chrono_literals;
using faucet = server::faucet;
using unspent = database::unspent_output;

constexpr uint64_t amount = 100'000;
constexpr size_t top = 500;
static const ec_secret key{ base16_hash("0101010101010101010101010101010101010101010101010101010101010101") };
static const script payee{ script::to_pay_witness_key_hash_pattern(short_hash{ 0x42 }) };
static const hash_digest payee1{ 0x01 };
static const hash_digest payee2{ 0x02 };

static ec_compressed to_point() NOEXCEPT
{
    ec_compressed point{};
    secret_to_public(point, key);
    return point;
}

static script to_change() NOEXCEPT
{
    return script::to_pay_witness_key_hash_pattern(bitcoin_short_hash(to_point()));
}

// An unspent output of the value, distinguished by its index.
static unspent confirmed(uint32_t index, uint64_t value, size_t height=one, size_t position=one) NOEXCEPT
{
    return { { { hash_digest{ 0x07 }, index }, value }, height, position };
}

static unspent unconfirmed(uint32_t index, uint64_t value) NOEXCEPT
{
    return confirmed(index, value, unspent::unused_height, unspent::unconfirmed_position);
}

static bool is_signed(const transaction& tx, uint32_t index, uint64_t value) NOEXCEPT
{
    const auto& stack = tx.inputs_ptr()->at(index)->witness().stack();
    const auto& endorse = *stack.front();
    const script subscript{ script::to_pay_key_hash_pattern(bitcoin_short_hash(to_point())) };
    ec_signature signature{};
    return stack.size() == two &&
        *stack.back() == to_chunk(to_point()) &&
        ecdsa::decode_signature(signature, { endorse.begin(), std::prev(endorse.end()) }, false) &&
        tx.check_signature(signature, *stack.back(), subscript, index, value, endorse.back(), script_version::segwit, flags::bip143_rule);
}

// to_payment

BC_AUTO_TEST_CASE(faucet__to_payment__no_outputs__null)
{
    BC_REQUIRE(!faucet::to_payment({}, top, key, payee, amount, 1.0));
}

BC_AUTO_TEST_CASE(faucet__to_payment__invalid_key__null)
{
    BC_REQUIRE(!faucet::to_payment({ confirmed(0, 1'000'000) }, top, null_hash, payee, amount, 1.0));
}

BC_AUTO_TEST_CASE(faucet__to_payment__funded__pays_amount_and_change)
{
    const auto tx = faucet::to_payment({ confirmed(3, 1'000'000) }, top, key, payee, amount, 1.0);
    BC_REQUIRE(tx);
    BC_REQUIRE(tx->is_valid());
    BC_REQUIRE_EQUAL(tx->version(), 2u);
    BC_REQUIRE_EQUAL(tx->locktime(), 0u);
    BC_REQUIRE_EQUAL(tx->inputs(), 1u);
    BC_REQUIRE_EQUAL(tx->inputs_ptr()->front()->point().index(), 3u);
    BC_REQUIRE_EQUAL(tx->outputs(), 2u);
    BC_REQUIRE_EQUAL(tx->outputs_ptr()->front()->value(), amount);
    BC_REQUIRE(tx->outputs_ptr()->front()->script() == payee);
    BC_REQUIRE(tx->outputs_ptr()->back()->script() == to_change());
}

BC_AUTO_TEST_CASE(faucet__to_payment__funded__fee_at_least_rate_of_size)
{
    const auto tx = faucet::to_payment({ confirmed(0, 1'000'000) }, top, key, payee, amount, 2.0);
    BC_REQUIRE(tx);
    BC_REQUIRE(tx->outputs_ptr()->back()->value() <= 1'000'000 - amount - 2 * tx->virtual_size());
    BC_REQUIRE(tx->outputs_ptr()->back()->value() >= 1'000'000 - amount - 2 * add1(tx->virtual_size()));
}

BC_AUTO_TEST_CASE(faucet__to_payment__funded__signed)
{
    const auto tx = faucet::to_payment({ confirmed(0, 1'000'000) }, top, key, payee, amount, 1.0);
    BC_REQUIRE(tx);
    BC_REQUIRE(is_signed(*tx, 0, 1'000'000));
}

BC_AUTO_TEST_CASE(faucet__to_payment__two_outputs_required__both_spent_and_signed)
{
    const auto tx = faucet::to_payment({ confirmed(0, 60'000), confirmed(1, 70'000) }, top, key, payee, amount, 1.0);
    BC_REQUIRE(tx);
    BC_REQUIRE_EQUAL(tx->inputs(), 2u);
    BC_REQUIRE(is_signed(*tx, 0, 60'000));
    BC_REQUIRE(is_signed(*tx, 1, 70'000));
    BC_REQUIRE(tx->outputs_ptr()->back()->value() <= 130'000 - amount - tx->virtual_size());
}

BC_AUTO_TEST_CASE(faucet__to_payment__first_output_sufficient__second_unspent)
{
    const auto tx = faucet::to_payment({ confirmed(0, 500'000), confirmed(1, 500'000) }, top, key, payee, amount, 1.0);
    BC_REQUIRE(tx);
    BC_REQUIRE_EQUAL(tx->inputs(), 1u);
}

BC_AUTO_TEST_CASE(faucet__to_payment__fee_unfunded__null)
{
    BC_REQUIRE(!faucet::to_payment({ confirmed(0, amount) }, top, key, payee, amount, 1.0));
}

BC_AUTO_TEST_CASE(faucet__to_payment__fee_funded_by_second_output__both_spent)
{
    const auto tx = faucet::to_payment({ confirmed(0, amount), confirmed(1, 50'000) }, top, key, payee, amount, 1.0);
    BC_REQUIRE(tx);
    BC_REQUIRE_EQUAL(tx->inputs(), 2u);
}

BC_AUTO_TEST_CASE(faucet__to_payment__change_below_minimum__left_to_fee)
{
    const auto tx = faucet::to_payment({ confirmed(0, amount + 300) }, top, key, payee, amount, 1.0);
    BC_REQUIRE(tx);
    BC_REQUIRE_EQUAL(tx->outputs(), 1u);
    BC_REQUIRE_EQUAL(tx->outputs_ptr()->front()->value(), amount);
    BC_REQUIRE(is_signed(*tx, 0, amount + 300));
}

BC_AUTO_TEST_CASE(faucet__to_payment__immature_coinbase__null)
{
    BC_REQUIRE(!faucet::to_payment({ confirmed(0, 1'000'000, top - 98, zero) }, top, key, payee, amount, 1.0));
}

BC_AUTO_TEST_CASE(faucet__to_payment__mature_coinbase__spent)
{
    BC_REQUIRE(faucet::to_payment({ confirmed(0, 1'000'000, top - 99, zero) }, top, key, payee, amount, 1.0));
}

BC_AUTO_TEST_CASE(faucet__to_payment__immature_coinbase_then_output__output_spent)
{
    const auto tx = faucet::to_payment({ confirmed(0, 1'000'000, top, zero), confirmed(1, 1'000'000, top) }, top, key, payee, amount, 1.0);
    BC_REQUIRE(tx);
    BC_REQUIRE_EQUAL(tx->inputs(), 1u);
    BC_REQUIRE_EQUAL(tx->inputs_ptr()->front()->point().index(), 1u);
}

BC_AUTO_TEST_CASE(faucet__to_payment__unconfirmed_output__spent)
{
    BC_REQUIRE(faucet::to_payment({ unconfirmed(0, 1'000'000) }, top, key, payee, amount, 1.0));
}

BC_AUTO_TEST_CASE(faucet__to_payment__more_than_maximum_inputs_required__null)
{
    const database::unspent_outputs outputs(add1(faucet::maximum_inputs), confirmed(0, 1'000));
    BC_REQUIRE(!faucet::to_payment(outputs, top, key, payee, amount, 1.0));
}

// to_balance

BC_AUTO_TEST_CASE(faucet__to_balance__no_outputs__zero)
{
    const auto balance = faucet::to_balance({}, top);
    BC_REQUIRE_EQUAL(balance.spendable, 0u);
    BC_REQUIRE_EQUAL(balance.immature, 0u);
}

BC_AUTO_TEST_CASE(faucet__to_balance__confirmed_and_unconfirmed__spendable)
{
    const auto balance = faucet::to_balance({ confirmed(0, 1'000), unconfirmed(1, 2'000) }, top);
    BC_REQUIRE_EQUAL(balance.spendable, 3'000u);
    BC_REQUIRE_EQUAL(balance.immature, 0u);
}

BC_AUTO_TEST_CASE(faucet__to_balance__immature_and_mature_coinbase__split)
{
    const auto balance = faucet::to_balance({ confirmed(0, 1'000, top - 98, zero), confirmed(1, 2'000, top - 99, zero) }, top);
    BC_REQUIRE_EQUAL(balance.spendable, 2'000u);
    BC_REQUIRE_EQUAL(balance.immature, 1'000u);
}

// reserve

BC_AUTO_TEST_CASE(faucet__reserve__first__held)
{
    faucet instance{ amount, 10, 0 };
    faucet::claim::ptr claim{};
    BC_REQUIRE(!instance.reserve(claim, "client1", payee1, faucet::time{}));
    BC_REQUIRE(claim);
}

BC_AUTO_TEST_CASE(faucet__reserve__held__faucet_busy)
{
    faucet instance{ amount, 10, 0 };
    faucet::claim::ptr claim1{};
    faucet::claim::ptr claim2{};
    BC_REQUIRE(!instance.reserve(claim1, "client1", payee1, faucet::time{}));
    BC_REQUIRE_EQUAL(instance.reserve(claim2, "client2", payee2, faucet::time{}), server::error::faucet_busy);
    BC_REQUIRE(!claim2);
}

BC_AUTO_TEST_CASE(faucet__reserve__released_unpaid__held)
{
    faucet instance{ amount, 10, 0 };
    faucet::claim::ptr claim{};
    BC_REQUIRE(!instance.reserve(claim, "client1", payee1, faucet::time{}));
    claim.reset();
    BC_REQUIRE(!instance.reserve(claim, "client1", payee1, faucet::time{}));
}

BC_AUTO_TEST_CASE(faucet__reserve__paid_client_within_cooldown__faucet_cooldown)
{
    faucet instance{ amount, 10, 0 };
    faucet::claim::ptr claim{};
    BC_REQUIRE(!instance.reserve(claim, "client1", payee1, faucet::time{}));
    claim->paid();
    claim.reset();
    BC_REQUIRE_EQUAL(instance.reserve(claim, "client1", payee2, faucet::time{ 9min }), server::error::faucet_cooldown);
    BC_REQUIRE(!claim);
}

BC_AUTO_TEST_CASE(faucet__reserve__paid_payee_within_cooldown__faucet_cooldown)
{
    faucet instance{ amount, 10, 0 };
    faucet::claim::ptr claim{};
    BC_REQUIRE(!instance.reserve(claim, "client1", payee1, faucet::time{}));
    claim->paid();
    claim.reset();
    BC_REQUIRE_EQUAL(instance.reserve(claim, "client2", payee1, faucet::time{ 9min }), server::error::faucet_cooldown);
}

BC_AUTO_TEST_CASE(faucet__reserve__cooldown_refused__not_held)
{
    faucet instance{ amount, 10, 0 };
    faucet::claim::ptr claim{};
    BC_REQUIRE(!instance.reserve(claim, "client1", payee1, faucet::time{}));
    claim->paid();
    claim.reset();
    BC_REQUIRE_EQUAL(instance.reserve(claim, "client1", payee1, faucet::time{}), server::error::faucet_cooldown);
    BC_REQUIRE(!instance.reserve(claim, "client2", payee2, faucet::time{}));
}

BC_AUTO_TEST_CASE(faucet__reserve__other_client_and_payee_within_cooldown__held)
{
    faucet instance{ amount, 10, 0 };
    faucet::claim::ptr claim{};
    BC_REQUIRE(!instance.reserve(claim, "client1", payee1, faucet::time{}));
    claim->paid();
    claim.reset();
    BC_REQUIRE(!instance.reserve(claim, "client2", payee2, faucet::time{ 1min }));
}

BC_AUTO_TEST_CASE(faucet__reserve__cooldown_elapsed__held)
{
    faucet instance{ amount, 10, 0 };
    faucet::claim::ptr claim{};
    BC_REQUIRE(!instance.reserve(claim, "client1", payee1, faucet::time{}));
    claim->paid();
    claim.reset();
    BC_REQUIRE(!instance.reserve(claim, "client1", payee1, faucet::time{ 10min }));
}

BC_AUTO_TEST_CASE(faucet__reserve__zero_cooldown__held)
{
    faucet instance{ amount, 0, 0 };
    faucet::claim::ptr claim{};
    BC_REQUIRE(!instance.reserve(claim, "client1", payee1, faucet::time{}));
    claim->paid();
    claim.reset();
    BC_REQUIRE(!instance.reserve(claim, "client1", payee1, faucet::time{}));
}

BC_AUTO_TEST_CASE(faucet__reserve__daily_limit_paid__faucet_exhausted)
{
    faucet instance{ amount, 0, amount + sub1(amount) };
    faucet::claim::ptr claim{};
    BC_REQUIRE(!instance.reserve(claim, "client1", payee1, faucet::time{}));
    claim->paid();
    claim.reset();
    BC_REQUIRE_EQUAL(instance.reserve(claim, "client2", payee2, faucet::time{ 23h }), server::error::faucet_exhausted);
    BC_REQUIRE(!claim);
}

BC_AUTO_TEST_CASE(faucet__reserve__daily_limit_unpaid__held)
{
    faucet instance{ amount, 0, amount };
    faucet::claim::ptr claim{};
    BC_REQUIRE(!instance.reserve(claim, "client1", payee1, faucet::time{}));
    claim.reset();
    BC_REQUIRE(!instance.reserve(claim, "client2", payee2, faucet::time{}));
}

BC_AUTO_TEST_CASE(faucet__reserve__daily_limit_below_amount__faucet_exhausted)
{
    faucet instance{ amount, 0, sub1(amount) };
    faucet::claim::ptr claim{};
    BC_REQUIRE_EQUAL(instance.reserve(claim, "client1", payee1, faucet::time{}), server::error::faucet_exhausted);
}

BC_AUTO_TEST_CASE(faucet__reserve__day_elapsed__held)
{
    faucet instance{ amount, 0, amount };
    faucet::claim::ptr claim{};
    BC_REQUIRE(!instance.reserve(claim, "client1", payee1, faucet::time{}));
    claim->paid();
    claim.reset();
    BC_REQUIRE(!instance.reserve(claim, "client2", payee2, faucet::time{ 24h }));
}

// paid

BC_AUTO_TEST_CASE(faucet__paid__none__zero)
{
    const faucet instance{ amount, 0, 0 };
    BC_REQUIRE_EQUAL(instance.paid(faucet::time{}), 0u);
}

BC_AUTO_TEST_CASE(faucet__paid__unpaid_claim__zero)
{
    faucet instance{ amount, 0, 0 };
    faucet::claim::ptr claim{};
    BC_REQUIRE(!instance.reserve(claim, "client1", payee1, faucet::time{}));
    claim.reset();
    BC_REQUIRE_EQUAL(instance.paid(faucet::time{}), 0u);
}

BC_AUTO_TEST_CASE(faucet__paid__two_within_day__twice_amount)
{
    faucet instance{ amount, 0, 0 };
    faucet::claim::ptr claim{};
    BC_REQUIRE(!instance.reserve(claim, "client1", payee1, faucet::time{}));
    claim->paid();
    claim.reset();
    BC_REQUIRE(!instance.reserve(claim, "client2", payee2, faucet::time{ 1h }));
    claim->paid();
    claim.reset();
    BC_REQUIRE_EQUAL(instance.paid(faucet::time{ 23h }), amount + amount);
}

BC_AUTO_TEST_CASE(faucet__paid__day_elapsed__zero)
{
    faucet instance{ amount, 0, 0 };
    faucet::claim::ptr claim{};
    BC_REQUIRE(!instance.reserve(claim, "client1", payee1, faucet::time{}));
    claim->paid();
    claim.reset();
    BC_REQUIRE_EQUAL(instance.paid(faucet::time{ 24h }), 0u);
}

BC_AUTO_TEST_SUITE_END()
