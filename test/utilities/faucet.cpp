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
#include "../test.hpp"

BC_AUTO_TEST_SUITE(faucet_tests)

using namespace system;
using namespace system::chain;
using namespace std::chrono_literals;
using faucet = server::faucet;

constexpr uint64_t amount = 100'000;
constexpr size_t top = 500;
constexpr uint64_t fee1 = 141;
constexpr uint64_t fee2 = 209;
static const ec_secret key
{
    base16_hash("0101010101010101010101010101010101010101010101010101010101010101")
};

static const script payee
{
    script::to_pay_witness_key_hash_pattern(short_hash{ 0x42 })
};

static const script payee2
{
    script::to_pay_witness_key_hash_pattern(short_hash{ 0x43 })
};

static const script payee3
{
    script::to_pay_witness_key_hash_pattern(short_hash{ 0x44 })
};

static ec_compressed to_point() NOEXCEPT
{
    ec_compressed point{};
    secret_to_public(point, key);
    return point;
}

static script to_change() NOEXCEPT
{
    const auto hash = bitcoin_short_hash(to_point());
    return script::to_pay_witness_key_hash_pattern(hash);
}

// An output of the value, distinguished by its index.
static database::outpoint prevout(uint32_t index, uint64_t value) NOEXCEPT
{
    return { { hash_digest{ 0x07 }, index }, value };
}

// Tx distinguished by tag, with output of value.
static watched_tx to_tx(uint8_t tag, uint64_t value,
    const std::optional<size_t>& height=one, size_t position=one) NOEXCEPT
{
    watched_tx tx{};
    tx.hash = hash_digest{ tag };
    tx.height = height;
    tx.position = position;
    tx.outputs.push_back({ 0, value, {} });
    return tx;
}

// As above, spending output of another.
static watched_tx to_spend(uint8_t tag, uint64_t value, uint8_t spent,
    const std::optional<size_t>& height={}) NOEXCEPT
{
    auto tx = to_tx(tag, value, height);
    tx.inputs.push_back({ { hash_digest{ spent }, 0 }, 0, {} });
    return tx;
}

static void deposit(faucet& instance, uint8_t first, uint8_t count,
    uint64_t value) NOEXCEPT
{
    for (uint8_t tag{}; tag < count; ++tag)
        instance.update(to_tx(first + tag, value), false);
}

static bool is_signed(const transaction& tx, uint32_t index,
    uint64_t value) NOEXCEPT
{
    const auto point = to_point();
    const auto& stack = tx.inputs_ptr()->at(index)->witness().stack();
    const auto& endorse = *stack.front();
    const auto& public_key = *stack.back();
    const data_slice der{ endorse.begin(), std::prev(endorse.end()) };
    const auto hash = bitcoin_short_hash(point);
    const script subscript{ script::to_pay_key_hash_pattern(hash) };
    ec_signature signature{};
    return stack.size() == two && public_key == to_chunk(point) &&
        ecdsa::decode_signature(signature, der, false) &&
        tx.check_signature(signature, public_key, subscript, index, value,
            endorse.back(), script_version::segwit, flags::bip143_rule);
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

BC_AUTO_TEST_CASE(faucet__open__other_client_and_payee__success)
{
    faucet instance{ amount, 1.0, 10, 0 };
    BC_REQUIRE(!instance.open({ "client1", payee, faucet::time{} }));
    BC_REQUIRE(!instance.open({ "client2", payee2, faucet::time{ 1min } }));
}

BC_AUTO_TEST_CASE(faucet__open__client_within_cooldown__faucet_cooldown)
{
    faucet instance{ amount, 1.0, 10, 0 };
    BC_REQUIRE(!instance.open({ "client1", payee, faucet::time{} }));
    BC_REQUIRE_EQUAL(instance.open({ "client1", payee2, faucet::time{ 9min } }), server::error::faucet_cooldown);
}

BC_AUTO_TEST_CASE(faucet__open__payee_within_cooldown__faucet_cooldown)
{
    faucet instance{ amount, 1.0, 10, 0 };
    BC_REQUIRE(!instance.open({ "client1", payee, faucet::time{} }));
    BC_REQUIRE_EQUAL(instance.open({ "client2", payee, faucet::time{ 9min } }), server::error::faucet_cooldown);
}

BC_AUTO_TEST_CASE(faucet__open__cooldown_elapsed__success)
{
    faucet instance{ amount, 1.0, 10, 0 };
    BC_REQUIRE(!instance.open({ "client1", payee, faucet::time{} }));
    BC_REQUIRE(!instance.open({ "client1", payee, faucet::time{ 10min } }));
}

BC_AUTO_TEST_CASE(faucet__open__zero_cooldown__success)
{
    faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE(!instance.open({ "client1", payee, faucet::time{} }));
    BC_REQUIRE(!instance.open({ "client1", payee, faucet::time{} }));
}

BC_AUTO_TEST_CASE(faucet__open__daily_limit__faucet_exhausted)
{
    faucet instance{ amount, 1.0, 0, amount + sub1(amount) };
    BC_REQUIRE(!instance.open({ "client1", payee, faucet::time{} }));
    BC_REQUIRE_EQUAL(instance.open({ "client2", payee2, faucet::time{ 23h } }), server::error::faucet_exhausted);
}

BC_AUTO_TEST_CASE(faucet__open__daily_limit_below_amount__faucet_exhausted)
{
    faucet instance{ amount, 1.0, 0, sub1(amount) };
    BC_REQUIRE_EQUAL(instance.open({ "client1", payee, faucet::time{} }), server::error::faucet_exhausted);
}

BC_AUTO_TEST_CASE(faucet__open__day_elapsed__success)
{
    faucet instance{ amount, 1.0, 0, amount };
    BC_REQUIRE(!instance.open({ "client1", payee, faucet::time{} }));
    BC_REQUIRE(!instance.open({ "client2", payee2, faucet::time{ 24h } }));
}

// release

BC_AUTO_TEST_CASE(faucet__release__client_and_payee__success)
{
    faucet instance{ amount, 1.0, 10, 0 };
    BC_REQUIRE(!instance.open({ "client1", payee, faucet::time{} }));
    instance.release({ "client1", payee, faucet::time{} });
    BC_REQUIRE(!instance.open({ "client1", payee, faucet::time{} }));
}

BC_AUTO_TEST_CASE(faucet__release__daily_limit__success)
{
    faucet instance{ amount, 1.0, 0, amount };
    BC_REQUIRE(!instance.open({ "client1", payee, faucet::time{} }));
    instance.release({ "client1", payee, faucet::time{} });
    BC_REQUIRE(!instance.open({ "client2", payee2, faucet::time{} }));
}

BC_AUTO_TEST_CASE(faucet__release__claim_of_previous_day__faucet_exhausted)
{
    faucet instance{ amount, 1.0, 0, amount };
    BC_REQUIRE(!instance.open({ "client1", payee, faucet::time{} }));
    BC_REQUIRE(!instance.open({ "client2", payee2, faucet::time{ 24h } }));
    instance.release({ "client1", payee, faucet::time{} });
    BC_REQUIRE_EQUAL(instance.open({ "client3", payee3, faucet::time{ 24h } }), server::error::faucet_exhausted);
}

// fund

BC_AUTO_TEST_CASE(faucet__fund__no_coins__faucet_unfunded)
{
    database::outpoints spent{};
    const faucet instance{ amount, 1.0, 0, 0 };
    BC_REQUIRE_EQUAL(instance.fund(spent, top, payee), server::error::faucet_unfunded);
}

BC_AUTO_TEST_CASE(faucet__fund__two_coins__largest_spent)
{
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    instance.update(to_tx(1, 500'000), false);
    instance.update(to_tx(2, 600'000), false);
    BC_REQUIRE(!instance.fund(spent, top, payee));
    BC_REQUIRE_EQUAL(spent.size(), 1u);
    BC_REQUIRE_EQUAL(spent.front().value(), 600'000u);
    BC_REQUIRE_EQUAL(spent.front().point().hash(), hash_digest{ 2 });
}

BC_AUTO_TEST_CASE(faucet__fund__larger_unconfirmed_payment__confirmed_spent)
{
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    instance.update(to_tx(1, 600'000, {}), true);
    instance.update(to_tx(2, 500'000), false);
    BC_REQUIRE(!instance.fund(spent, top, payee));
    BC_REQUIRE_EQUAL(spent.size(), 1u);
    BC_REQUIRE_EQUAL(spent.front().value(), 500'000u);
}

BC_AUTO_TEST_CASE(faucet__fund__two_coins_required__both_spent)
{
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    instance.update(to_tx(1, 60'000), false);
    instance.update(to_tx(2, 70'000), false);
    BC_REQUIRE(!instance.fund(spent, top, payee));
    BC_REQUIRE_EQUAL(spent.size(), 2u);
}

BC_AUTO_TEST_CASE(faucet__fund__amount_and_fee__spent)
{
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    instance.update(to_tx(1, amount + fee1), false);
    BC_REQUIRE(!instance.fund(spent, top, payee));
}

BC_AUTO_TEST_CASE(faucet__fund__fee_unfunded__faucet_unfunded)
{
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    instance.update(to_tx(1, amount + sub1(fee1)), false);
    BC_REQUIRE_EQUAL(instance.fund(spent, top, payee), server::error::faucet_unfunded);
}

BC_AUTO_TEST_CASE(faucet__fund__immature_coinbase__faucet_unfunded)
{
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    instance.update(to_tx(1, 1'000'000, top - 98, zero), false);
    BC_REQUIRE_EQUAL(instance.fund(spent, top, payee), server::error::faucet_unfunded);
}

BC_AUTO_TEST_CASE(faucet__fund__mature_coinbase__spent)
{
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    instance.update(to_tx(1, 1'000'000, top - 99, zero), false);
    BC_REQUIRE(!instance.fund(spent, top, payee));
}

BC_AUTO_TEST_CASE(faucet__fund__more_than_maximum_inputs_required__faucet_unfunded)
{
    database::outpoints spent{};
    faucet instance{ amount, 0.0, 0, 0 };
    deposit(instance, 1, 101, 999);
    BC_REQUIRE_EQUAL(instance.fund(spent, top, payee), server::error::faucet_unfunded);
}

BC_AUTO_TEST_CASE(faucet__fund__maximum_inputs_required__all_spent)
{
    database::outpoints spent{};
    faucet instance{ amount, 0.0, 0, 0 };
    deposit(instance, 1, 100, 1'000);
    BC_REQUIRE(!instance.fund(spent, top, payee));
    BC_REQUIRE_EQUAL(spent.size(), faucet::maximum_inputs);
}

// get_state

BC_AUTO_TEST_CASE(faucet__get_state__no_coins_claims_or_limit__empty)
{
    const faucet instance{ amount, 1.0, 10, 0 };
    const auto state = instance.get_state("client1", faucet::time{}, top);
    BC_REQUIRE_EQUAL(state.spendable, 0u);
    BC_REQUIRE_EQUAL(state.next_claim.count(), 0);
    BC_REQUIRE(!state.daily_remaining);
    BC_REQUIRE_EQUAL(state.daily_reset.count(), 0);
}

BC_AUTO_TEST_CASE(faucet__get_state__immature_coinbase_and_deposit__mature_and_payment_spendable)
{
    faucet instance{ amount, 1.0, 10, 0 };
    instance.update(to_tx(1, 1, top - 98, zero), false);
    instance.update(to_tx(2, 10, top - 99, zero), false);
    instance.update(to_tx(3, 100), false);
    instance.update(to_tx(4, 1'000, {}), true);
    instance.update(to_tx(5, 10'000, {}), false);
    BC_REQUIRE_EQUAL(instance.get_state("client1", faucet::time{}, top).spendable, 1'110u);
}

BC_AUTO_TEST_CASE(faucet__get_state__claimed__cooldown_of_client_only)
{
    faucet instance{ amount, 1.0, 10, 0 };
    BC_REQUIRE(!instance.open({ "client1", payee, faucet::time{} }));
    BC_REQUIRE_EQUAL(instance.get_state("client1", faucet::time{ 4min }, top).next_claim.count(), 360);
    BC_REQUIRE_EQUAL(instance.get_state("client1", faucet::time{ 4min + 1ms }, top).next_claim.count(), 360);
    BC_REQUIRE_EQUAL(instance.get_state("client1", faucet::time{ 11min }, top).next_claim.count(), 0);
    BC_REQUIRE_EQUAL(instance.get_state("client2", faucet::time{ 4min }, top).next_claim.count(), 0);
}

BC_AUTO_TEST_CASE(faucet__get_state__daily_limit_unclaimed__all_remaining)
{
    const faucet instance{ amount, 1.0, 0, amount };
    const auto state = instance.get_state("client1", faucet::time{}, top);
    BC_REQUIRE_EQUAL(state.daily_remaining.value(), amount);
    BC_REQUIRE_EQUAL(state.daily_reset.count(), 0);
}

BC_AUTO_TEST_CASE(faucet__get_state__daily_limit_claimed__less_remaining_until_reset)
{
    faucet instance{ amount, 1.0, 0, amount + 1u };
    BC_REQUIRE(!instance.open({ "client1", payee, faucet::time{} }));
    const auto state = instance.get_state("client2", faucet::time{ 23h }, top);
    BC_REQUIRE_EQUAL(state.daily_remaining.value(), 1u);
    BC_REQUIRE_EQUAL(state.daily_reset.count(), 3'600);
}

BC_AUTO_TEST_CASE(faucet__get_state__day_elapsed__all_remaining)
{
    faucet instance{ amount, 1.0, 0, amount };
    BC_REQUIRE(!instance.open({ "client1", payee, faucet::time{} }));
    const auto state = instance.get_state("client1", faucet::time{ 24h }, top);
    BC_REQUIRE_EQUAL(state.daily_remaining.value(), amount);
    BC_REQUIRE_EQUAL(state.daily_reset.count(), 0);
}

// update

BC_AUTO_TEST_CASE(faucet__update__unconfirmed_deposit__faucet_unfunded)
{
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    instance.update(to_tx(1, 500'000, {}), false);
    BC_REQUIRE_EQUAL(instance.fund(spent, top, payee), server::error::faucet_unfunded);
}

BC_AUTO_TEST_CASE(faucet__update__deposit_confirmed__spent)
{
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    instance.update(to_tx(1, 500'000, {}), false);
    instance.update(to_tx(1, 500'000), false);
    BC_REQUIRE(!instance.fund(spent, top, payee));
}

BC_AUTO_TEST_CASE(faucet__update__deposit_reorganized__faucet_unfunded)
{
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    instance.update(to_tx(1, 500'000), false);
    instance.update(to_tx(1, 500'000, {}), false);
    BC_REQUIRE_EQUAL(instance.fund(spent, top, payee), server::error::faucet_unfunded);
}

BC_AUTO_TEST_CASE(faucet__update__payment__change_spent)
{
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    instance.update(to_tx(1, 500'000), false);
    instance.update(to_spend(2, 400'000, 1), true);
    BC_REQUIRE(!instance.fund(spent, top, payee));
    BC_REQUIRE_EQUAL(spent.size(), 1u);
    BC_REQUIRE_EQUAL(spent.front().value(), 400'000u);
}

BC_AUTO_TEST_CASE(faucet__update__spend_before_deposit__change_spent)
{
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    instance.update(to_spend(2, 400'000, 1), true);
    instance.update(to_tx(1, 500'000), false);
    BC_REQUIRE(!instance.fund(spent, top, payee));
    BC_REQUIRE_EQUAL(spent.size(), 1u);
    BC_REQUIRE_EQUAL(spent.front().value(), 400'000u);
}

// clear

BC_AUTO_TEST_CASE(faucet__clear__coin__faucet_unfunded)
{
    database::outpoints spent{};
    faucet instance{ amount, 1.0, 0, 0 };
    instance.update(to_tx(1, 500'000), false);
    instance.clear();
    BC_REQUIRE_EQUAL(instance.fund(spent, top, payee), server::error::faucet_unfunded);
}

BC_AUTO_TEST_SUITE_END()
