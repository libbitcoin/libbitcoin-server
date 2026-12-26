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
constexpr uint64_t fee1 = 141;
constexpr uint64_t fee2 = 209;
static const ec_secret key{ base16_hash("0101010101010101010101010101010101010101010101010101010101010101") };
static const script payee{ script::to_pay_witness_key_hash_pattern(short_hash{ 0x42 }) };
static const hash_digest payee1{ 0x01 };
static const hash_digest payee2{ 0x02 };
static const hash_digest payee3{ 0x03 };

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

// An output of the value, distinguished by its index.
static database::outpoint prevout(uint32_t index, uint64_t value) NOEXCEPT
{
    return { { hash_digest{ 0x07 }, index }, value };
}

static unspent confirmed(uint32_t index, uint64_t value, size_t height=one, size_t position=one) NOEXCEPT
{
    return { prevout(index, value), height, position };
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

// to_fee

BC_AUTO_TEST_CASE(faucet__to_fee__one_input__virtual_size)
{
    BC_REQUIRE_EQUAL(faucet::to_fee(1, payee, 1.0), fee1);
}

BC_AUTO_TEST_CASE(faucet__to_fee__two_inputs__virtual_size)
{
    BC_REQUIRE_EQUAL(faucet::to_fee(2, payee, 1.0), fee2);
}

BC_AUTO_TEST_CASE(faucet__to_fee__fractional_rate__ceilinged)
{
    BC_REQUIRE_EQUAL(faucet::to_fee(1, payee, 1.5), 212u);
}

BC_AUTO_TEST_CASE(faucet__to_fee__zero_rate__zero)
{
    BC_REQUIRE_EQUAL(faucet::to_fee(1, payee, 0.0), 0u);
}

// to_payment

BC_AUTO_TEST_CASE(faucet__to_payment__invalid_key__null)
{
    BC_REQUIRE(!faucet::to_payment({ prevout(0, 1'000'000) }, null_hash, payee, amount, 1.0));
}

BC_AUTO_TEST_CASE(faucet__to_payment__one_output__pays_amount_and_change)
{
    const auto tx = faucet::to_payment({ prevout(3, 1'000'000) }, key, payee, amount, 1.0);
    BC_REQUIRE(tx);
    BC_REQUIRE(tx->is_valid());
    BC_REQUIRE_EQUAL(tx->version(), 2u);
    BC_REQUIRE_EQUAL(tx->locktime(), 0u);
    BC_REQUIRE_EQUAL(tx->inputs(), 1u);
    BC_REQUIRE_EQUAL(tx->inputs_ptr()->front()->point().index(), 3u);
    BC_REQUIRE_EQUAL(tx->outputs(), 2u);
    BC_REQUIRE_EQUAL(tx->outputs_ptr()->front()->value(), amount);
    BC_REQUIRE(tx->outputs_ptr()->front()->script() == payee);
    BC_REQUIRE_EQUAL(tx->outputs_ptr()->back()->value(), 1'000'000 - amount - fee1);
    BC_REQUIRE(tx->outputs_ptr()->back()->script() == to_change());
}

BC_AUTO_TEST_CASE(faucet__to_payment__one_output__signed)
{
    const auto tx = faucet::to_payment({ prevout(0, 1'000'000) }, key, payee, amount, 1.0);
    BC_REQUIRE(tx);
    BC_REQUIRE(is_signed(*tx, 0, 1'000'000));
}

BC_AUTO_TEST_CASE(faucet__to_payment__one_output__fee_at_least_rate_of_size)
{
    const auto tx = faucet::to_payment({ prevout(0, 1'000'000) }, key, payee, amount, 2.0);
    BC_REQUIRE(tx);
    BC_REQUIRE(tx->outputs_ptr()->back()->value() <= 1'000'000 - amount - 2 * tx->virtual_size());
}

BC_AUTO_TEST_CASE(faucet__to_payment__two_outputs__both_spent_and_signed)
{
    const auto tx = faucet::to_payment({ prevout(0, 60'000), prevout(1, 70'000) }, key, payee, amount, 1.0);
    BC_REQUIRE(tx);
    BC_REQUIRE_EQUAL(tx->inputs(), 2u);
    BC_REQUIRE(is_signed(*tx, 0, 60'000));
    BC_REQUIRE(is_signed(*tx, 1, 70'000));
    BC_REQUIRE_EQUAL(tx->outputs_ptr()->back()->value(), 130'000 - amount - fee2);
}

BC_AUTO_TEST_CASE(faucet__to_payment__change_below_minimum__left_to_fee)
{
    const auto tx = faucet::to_payment({ prevout(0, amount + fee1 + sub1(faucet::minimum_change)) }, key, payee, amount, 1.0);
    BC_REQUIRE(tx);
    BC_REQUIRE_EQUAL(tx->outputs(), 1u);
    BC_REQUIRE_EQUAL(tx->outputs_ptr()->front()->value(), amount);
    BC_REQUIRE(is_signed(*tx, 0, amount + fee1 + sub1(faucet::minimum_change)));
}

BC_AUTO_TEST_CASE(faucet__to_payment__minimum_change__paid)
{
    const auto tx = faucet::to_payment({ prevout(0, amount + fee1 + faucet::minimum_change) }, key, payee, amount, 1.0);
    BC_REQUIRE(tx);
    BC_REQUIRE_EQUAL(tx->outputs(), 2u);
    BC_REQUIRE_EQUAL(tx->outputs_ptr()->back()->value(), faucet::minimum_change);
}

// open

BC_AUTO_TEST_CASE(faucet__open__first__one)
{
    size_t claim{};
    faucet instance{ amount, 1.0, 10, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    BC_REQUIRE_EQUAL(claim, 1u);
}

BC_AUTO_TEST_CASE(faucet__open__other_client_and_payee__two)
{
    size_t claim{};
    faucet instance{ amount, 1.0, 10, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    BC_REQUIRE(!instance.open(claim, "client2", payee2, faucet::time{ 1min }));
    BC_REQUIRE_EQUAL(claim, 2u);
}

BC_AUTO_TEST_CASE(faucet__open__open_client_within_cooldown__faucet_cooldown)
{
    size_t claim{};
    faucet instance{ amount, 1.0, 10, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    BC_REQUIRE_EQUAL(instance.open(claim, "client1", payee2, faucet::time{ 9min }), server::error::faucet_cooldown);
}

BC_AUTO_TEST_CASE(faucet__open__paid_client_within_cooldown__faucet_cooldown)
{
    size_t claim{};
    faucet instance{ amount, 1.0, 10, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    instance.close(claim, true);
    BC_REQUIRE_EQUAL(instance.open(claim, "client1", payee2, faucet::time{ 9min }), server::error::faucet_cooldown);
}

BC_AUTO_TEST_CASE(faucet__open__paid_payee_within_cooldown__faucet_cooldown)
{
    size_t claim{};
    faucet instance{ amount, 1.0, 10, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    instance.close(claim, true);
    BC_REQUIRE_EQUAL(instance.open(claim, "client2", payee1, faucet::time{ 9min }), server::error::faucet_cooldown);
}

BC_AUTO_TEST_CASE(faucet__open__unpaid_client_and_payee__success)
{
    size_t claim{};
    faucet instance{ amount, 1.0, 10, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    instance.close(claim, false);
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
}

BC_AUTO_TEST_CASE(faucet__open__cooldown_elapsed__success)
{
    size_t claim{};
    faucet instance{ amount, 1.0, 10, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    instance.close(claim, true);
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{ 10min }));
}

BC_AUTO_TEST_CASE(faucet__open__zero_cooldown__success)
{
    size_t claim{};
    faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
}

BC_AUTO_TEST_CASE(faucet__open__daily_limit_paid__faucet_exhausted)
{
    size_t claim{};
    faucet instance{ amount, 1.0, 0, amount + sub1(amount) };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    instance.close(claim, true);
    BC_REQUIRE_EQUAL(instance.open(claim, "client2", payee2, faucet::time{ 23h }), server::error::faucet_exhausted);
}

BC_AUTO_TEST_CASE(faucet__open__daily_limit_open__faucet_exhausted)
{
    size_t claim{};
    faucet instance{ amount, 1.0, 0, amount };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    BC_REQUIRE_EQUAL(instance.open(claim, "client2", payee2, faucet::time{}), server::error::faucet_exhausted);
}

BC_AUTO_TEST_CASE(faucet__open__daily_limit_unpaid__success)
{
    size_t claim{};
    faucet instance{ amount, 1.0, 0, amount };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    instance.close(claim, false);
    BC_REQUIRE(!instance.open(claim, "client2", payee2, faucet::time{}));
}

BC_AUTO_TEST_CASE(faucet__open__daily_limit_below_amount__faucet_exhausted)
{
    size_t claim{};
    faucet instance{ amount, 1.0, 0, sub1(amount) };
    BC_REQUIRE_EQUAL(instance.open(claim, "client1", payee1, faucet::time{}), server::error::faucet_exhausted);
}

BC_AUTO_TEST_CASE(faucet__open__day_elapsed__success)
{
    size_t claim{};
    faucet instance{ amount, 1.0, 0, amount };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    instance.close(claim, true);
    BC_REQUIRE(!instance.open(claim, "client2", payee2, faucet::time{ 24h }));
}

// fund

BC_AUTO_TEST_CASE(faucet__fund__no_outputs__faucet_unfunded)
{
    size_t claim{};
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    BC_REQUIRE_EQUAL(instance.fund(spent, claim, {}, top, payee), server::error::faucet_unfunded);
}

BC_AUTO_TEST_CASE(faucet__fund__first_output_sufficient__second_unspent)
{
    size_t claim{};
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    BC_REQUIRE(!instance.fund(spent, claim, { confirmed(3, 500'000), confirmed(4, 500'000) }, top, payee));
    BC_REQUIRE_EQUAL(spent.size(), 1u);
    BC_REQUIRE_EQUAL(spent.front().point().index(), 3u);
    BC_REQUIRE_EQUAL(spent.front().value(), 500'000u);
}

BC_AUTO_TEST_CASE(faucet__fund__two_outputs_required__both_spent)
{
    size_t claim{};
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    BC_REQUIRE(!instance.fund(spent, claim, { confirmed(0, 60'000), confirmed(1, 70'000) }, top, payee));
    BC_REQUIRE_EQUAL(spent.size(), 2u);
}

BC_AUTO_TEST_CASE(faucet__fund__amount_and_fee__spent)
{
    size_t claim{};
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    BC_REQUIRE(!instance.fund(spent, claim, { confirmed(0, amount + fee1) }, top, payee));
}

BC_AUTO_TEST_CASE(faucet__fund__fee_unfunded__faucet_unfunded)
{
    size_t claim{};
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    BC_REQUIRE_EQUAL(instance.fund(spent, claim, { confirmed(0, amount + sub1(fee1)) }, top, payee), server::error::faucet_unfunded);
}

BC_AUTO_TEST_CASE(faucet__fund__fee_funded_by_second_output__both_spent)
{
    size_t claim{};
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    BC_REQUIRE(!instance.fund(spent, claim, { confirmed(0, amount), confirmed(1, fee2) }, top, payee));
    BC_REQUIRE_EQUAL(spent.size(), 2u);
}

BC_AUTO_TEST_CASE(faucet__fund__immature_coinbase__faucet_unfunded)
{
    size_t claim{};
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    BC_REQUIRE_EQUAL(instance.fund(spent, claim, { confirmed(0, 1'000'000, top - 98, zero) }, top, payee), server::error::faucet_unfunded);
}

BC_AUTO_TEST_CASE(faucet__fund__mature_coinbase__spent)
{
    size_t claim{};
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    BC_REQUIRE(!instance.fund(spent, claim, { confirmed(0, 1'000'000, top - 99, zero) }, top, payee));
}

BC_AUTO_TEST_CASE(faucet__fund__immature_coinbase_then_output__output_spent)
{
    size_t claim{};
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    BC_REQUIRE(!instance.fund(spent, claim, { confirmed(0, 1'000'000, top, zero), confirmed(1, 1'000'000, top) }, top, payee));
    BC_REQUIRE_EQUAL(spent.size(), 1u);
    BC_REQUIRE_EQUAL(spent.front().point().index(), 1u);
}

BC_AUTO_TEST_CASE(faucet__fund__unconfirmed_output__spent)
{
    size_t claim{};
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    BC_REQUIRE(!instance.fund(spent, claim, { unconfirmed(0, 1'000'000) }, top, payee));
}

BC_AUTO_TEST_CASE(faucet__fund__more_than_maximum_inputs_required__faucet_unfunded)
{
    size_t claim{};
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    const database::unspent_outputs outputs(add1(faucet::maximum_inputs), confirmed(0, 1'000));
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    BC_REQUIRE_EQUAL(instance.fund(spent, claim, outputs, top, payee), server::error::faucet_unfunded);
}

BC_AUTO_TEST_CASE(faucet__fund__output_held_by_open_claim__next_output_spent)
{
    size_t claim1{};
    size_t claim2{};
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    const database::unspent_outputs outputs{ confirmed(0, 500'000), confirmed(1, 500'000) };
    BC_REQUIRE(!instance.open(claim1, "client1", payee1, faucet::time{}));
    BC_REQUIRE(!instance.open(claim2, "client2", payee2, faucet::time{}));
    BC_REQUIRE(!instance.fund(spent, claim1, outputs, top, payee));
    BC_REQUIRE(!instance.fund(spent, claim2, outputs, top, payee));
    BC_REQUIRE_EQUAL(spent.size(), 1u);
    BC_REQUIRE_EQUAL(spent.front().point().index(), 1u);
}

BC_AUTO_TEST_CASE(faucet__fund__only_output_held_by_open_claim__faucet_unfunded)
{
    size_t claim1{};
    size_t claim2{};
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    const database::unspent_outputs outputs{ confirmed(0, 500'000) };
    BC_REQUIRE(!instance.open(claim1, "client1", payee1, faucet::time{}));
    BC_REQUIRE(!instance.open(claim2, "client2", payee2, faucet::time{}));
    BC_REQUIRE(!instance.fund(spent, claim1, outputs, top, payee));
    BC_REQUIRE_EQUAL(instance.fund(spent, claim2, outputs, top, payee), server::error::faucet_unfunded);
}

BC_AUTO_TEST_CASE(faucet__fund__unfunded_claim__outputs_not_held)
{
    size_t claim1{};
    size_t claim2{};
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE(!instance.open(claim1, "client1", payee1, faucet::time{}));
    BC_REQUIRE(!instance.open(claim2, "client2", payee2, faucet::time{}));
    BC_REQUIRE_EQUAL(instance.fund(spent, claim1, { confirmed(0, 50'000) }, top, payee), server::error::faucet_unfunded);
    BC_REQUIRE(!instance.fund(spent, claim2, { confirmed(0, 50'000), confirmed(1, 500'000) }, top, payee));
    BC_REQUIRE_EQUAL(spent.size(), 2u);
}

BC_AUTO_TEST_CASE(faucet__fund__output_of_unpaid_claim__spent)
{
    size_t claim1{};
    size_t claim2{};
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    const database::unspent_outputs outputs{ confirmed(0, 500'000) };
    BC_REQUIRE(!instance.open(claim1, "client1", payee1, faucet::time{}));
    BC_REQUIRE(!instance.open(claim2, "client2", payee2, faucet::time{}));
    BC_REQUIRE(!instance.fund(spent, claim1, outputs, top, payee));
    instance.close(claim1, false);
    BC_REQUIRE(!instance.fund(spent, claim2, outputs, top, payee));
}

BC_AUTO_TEST_CASE(faucet__fund__output_paid_by_later_claim__faucet_unfunded)
{
    size_t claim1{};
    size_t claim2{};
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    const database::unspent_outputs outputs{ confirmed(0, 500'000) };
    BC_REQUIRE(!instance.open(claim1, "client1", payee1, faucet::time{}));
    BC_REQUIRE(!instance.open(claim2, "client2", payee2, faucet::time{}));
    BC_REQUIRE(!instance.fund(spent, claim2, outputs, top, payee));
    instance.close(claim2, true);
    BC_REQUIRE_EQUAL(instance.fund(spent, claim1, outputs, top, payee), server::error::faucet_unfunded);
}

BC_AUTO_TEST_CASE(faucet__fund__output_paid_by_earlier_claim__faucet_unfunded)
{
    size_t claim1{};
    size_t claim2{};
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    const database::unspent_outputs outputs{ confirmed(0, 500'000) };
    BC_REQUIRE(!instance.open(claim1, "client1", payee1, faucet::time{}));
    BC_REQUIRE(!instance.open(claim2, "client2", payee2, faucet::time{}));
    BC_REQUIRE(!instance.fund(spent, claim1, outputs, top, payee));
    instance.close(claim1, true);
    BC_REQUIRE_EQUAL(instance.fund(spent, claim2, outputs, top, payee), server::error::faucet_unfunded);
}

BC_AUTO_TEST_CASE(faucet__fund__output_paid_and_earlier_claims_closed__spent)
{
    size_t claim1{};
    size_t claim2{};
    size_t claim3{};
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    const database::unspent_outputs outputs{ confirmed(0, 500'000) };
    BC_REQUIRE(!instance.open(claim1, "client1", payee1, faucet::time{}));
    BC_REQUIRE(!instance.open(claim2, "client2", payee2, faucet::time{}));
    BC_REQUIRE(!instance.fund(spent, claim1, outputs, top, payee));
    instance.close(claim1, true);
    instance.close(claim2, false);
    BC_REQUIRE(!instance.open(claim3, "client3", payee3, faucet::time{}));
    BC_REQUIRE(!instance.fund(spent, claim3, outputs, top, payee));
}

// paid

BC_AUTO_TEST_CASE(faucet__paid__none__zero)
{
    const faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE_EQUAL(instance.paid(faucet::time{}), 0u);
}

BC_AUTO_TEST_CASE(faucet__paid__open_claim__amount)
{
    size_t claim{};
    faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    BC_REQUIRE_EQUAL(instance.paid(faucet::time{}), amount);
}

BC_AUTO_TEST_CASE(faucet__paid__unpaid_claim__zero)
{
    size_t claim{};
    faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    instance.close(claim, false);
    BC_REQUIRE_EQUAL(instance.paid(faucet::time{}), 0u);
}

BC_AUTO_TEST_CASE(faucet__paid__two_paid_within_day__twice_amount)
{
    size_t claim{};
    faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    instance.close(claim, true);
    BC_REQUIRE(!instance.open(claim, "client2", payee2, faucet::time{ 1h }));
    instance.close(claim, true);
    BC_REQUIRE_EQUAL(instance.paid(faucet::time{ 23h }), amount + amount);
}

BC_AUTO_TEST_CASE(faucet__paid__unpaid_claim_of_previous_day__amount_of_day)
{
    size_t claim1{};
    size_t claim2{};
    faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE(!instance.open(claim1, "client1", payee1, faucet::time{}));
    BC_REQUIRE(!instance.open(claim2, "client2", payee2, faucet::time{ 24h }));
    instance.close(claim1, false);
    BC_REQUIRE_EQUAL(instance.paid(faucet::time{ 24h }), amount);
}

BC_AUTO_TEST_CASE(faucet__paid__day_elapsed__zero)
{
    size_t claim{};
    faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE(!instance.open(claim, "client1", payee1, faucet::time{}));
    instance.close(claim, true);
    BC_REQUIRE_EQUAL(instance.paid(faucet::time{ 24h }), 0u);
}

BC_AUTO_TEST_SUITE_END()
