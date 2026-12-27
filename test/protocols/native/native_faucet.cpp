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
#include "../../test.hpp"
#include "native_setup_fixture.hpp"

namespace http = network::http;

// The key of secret one and its witness key hash address (bip173).
#define FAUCET_KEY "KwDiBf89QgGbjEhKnhXJuH7LrciVrZi3qYjgd9M7rFU73sVHnoWn"
#define FAUCET_ADDRESS "bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kv8f3t4"
#define PAYEE_ADDRESS "1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa"

#define OTHER_ADDRESS "12c6DSiU4Rq3P4ZxziKxzrL5LmMBrzjrJX"

static const system::chain::script& faucet_script() NOEXCEPT
{
    using namespace system;
    static const system::settings mainnet{ chain::selection::mainnet };
    static const auto instance = wallet::address{ FAUCET_ADDRESS }
        .output_script(mainnet.prefix);
    return instance;
}

// Tx of value to script, with missing prevout.
static system::chain::transaction to_deposit(uint32_t index, uint64_t value,
    const system::chain::script& script) NOEXCEPT
{
    using namespace system::chain;
    return
    {
        1, inputs{ { point{ system::one_hash, index }, {}, max_uint32 } },
        outputs{ { value, script } }, 0
    };
}

// Block of tx, following tx of index in coinbase position.
static system::chain::block to_block(const system::hash_digest& parent,
    uint32_t index, const system::chain::transaction& tx) NOEXCEPT
{
    using namespace system::chain;
    return
    {
        header{ 1, parent, tx.hash(false), 0x41424344, 0x1d00ffff, 0 },
        transactions{ to_deposit(index, 1, {}), tx }
    };
}

static const system::chain::transaction deposit = to_deposit(1, 1'000'000,
    faucet_script());
static const system::chain::block empty1 = to_block(test::block0_hash,
    11, to_deposit(2, 1, {}));
static const system::chain::block funded1 = to_block(test::block0_hash,
    13, deposit);
static const system::chain::block funded2 = to_block(empty1.hash(), 14,
    deposit);
static const system::chain::block empty3 = to_block(funded2.hash(),
    15, to_deposit(4, 1, {}));

static bool confirm(test::query_t& query, const system::chain::block& block,
    uint32_t height) NOEXCEPT
{
    return query.set(block, database::context{ 0, height, 0 }, {}, false,
        false) && query.push_confirmed(query.to_header(block.hash()), true);
}

static node::header_t to_link(const test::query_t& query,
    const system::chain::block& block) NOEXCEPT
{
    return query.to_header(block.hash()).value;
}

static void configure_faucet(server::configuration& config) NOEXCEPT
{
    using deployment = system::chain::chain_state::deployment;
    config.bitcoin.bip9_bit0_deployment.start = deployment::always_active;
    config.bitcoin.bip9_bit1_deployment.start = deployment::always_active;
    config.network.enable_relay = true;
    config.node.currency_window_minutes = 0;
    config.node.pool.minimum_fee_rate = 0.0;
    config.server.wallet.faucet_private_key_ = FAUCET_KEY;
    config.server.wallet.faucet_cooldown_minutes = 0;
}

struct native_faucet_setup_fixture
  : native_setup_fixture
{
    inline native_faucet_setup_fixture()
      : native_setup_fixture([](test::query_t& query)
        {
            return query.initialize(test::genesis) &&
                confirm(query, empty1, 1);
        }, configure_faucet, test::web_pages, true)
    {
    }
};

struct native_faucet_funded_setup_fixture
  : native_setup_fixture
{
    inline native_faucet_funded_setup_fixture()
      : native_setup_fixture([](test::query_t& query)
        {
            return query.initialize(test::genesis) &&
                confirm(query, funded1, 1);
        }, configure_faucet, test::web_pages, true)
    {
    }
};

struct native_faucet_cooldown_setup_fixture
  : native_setup_fixture
{
    inline native_faucet_cooldown_setup_fixture()
      : native_setup_fixture([](test::query_t& query)
        {
            return query.initialize(test::genesis) &&
                confirm(query, funded1, 1);
        }, [](server::configuration& config)
        {
            configure_faucet(config);
            config.server.wallet.faucet_cooldown_minutes = 10;
        }, test::web_pages, true)
    {
    }
};

// Chain is not current, so pool is closed.
struct native_faucet_stale_setup_fixture
  : native_setup_fixture
{
    inline native_faucet_stale_setup_fixture()
      : native_setup_fixture([](test::query_t& query)
        {
            return query.initialize(test::genesis) &&
                confirm(query, funded1, 1);
        }, [](server::configuration& config)
        {
            configure_faucet(config);
            config.node.currency_window_minutes = 60;
            config.server.wallet.faucet_cooldown_minutes = 10;
        }, test::web_pages, true)
    {
    }
};

struct native_faucet_no_address_setup_fixture
  : native_setup_fixture
{
    inline native_faucet_no_address_setup_fixture()
      : native_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](server::configuration& config)
        {
            config.server.wallet.faucet_private_key_ = FAUCET_KEY;
            config.database.outs.buckets = 0;
        })
    {
    }
};

BC_FIXTURE_TEST_SUITE(native_tests, native_ten_block_setup_fixture)

// faucet
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(native__faucet_claim__no_key__not_implemented)
{
    BC_REQUIRE(post_response("/v1/faucet?format=json", PAYEE_ADDRESS).result() == http::status::not_implemented);
}

BC_AUTO_TEST_CASE(native__faucet__no_key__not_implemented)
{
    BC_REQUIRE(get_response("/v1/faucet?format=json").result() == http::status::not_implemented);
}

BC_AUTO_TEST_CASE(native__faucet__text_or_data__not_acceptable)
{
    BC_REQUIRE(get_response("/v1/faucet?format=text").result() == http::status::not_acceptable);
    BC_REQUIRE(get_response("/v1/faucet?format=data").result() == http::status::not_acceptable);
}

BC_AUTO_TEST_CASE(native__faucet_claim__extra_segment__bad_request)
{
    BC_REQUIRE(post_response("/v1/faucet/" PAYEE_ADDRESS "?format=json", PAYEE_ADDRESS).result() == http::status::bad_request);
}

BC_AUTO_TEST_CASE(native__faucet_claim__no_media__not_acceptable)
{
    BC_REQUIRE(post_response("/v1/faucet", PAYEE_ADDRESS).result() == http::status::not_acceptable);
}

BC_AUTO_TEST_CASE(native__configuration__no_faucet_key__null_faucet_address)
{
    const auto response = get_json("/v1/configuration?format=json");
    const auto& wallet = response.as_object().at("wallet").as_object();
    BC_REQUIRE(wallet.at("faucet_address").is_null());
    BC_REQUIRE_EQUAL(wallet.at("faucet_amount").as_int64(), 100'000);
    BC_REQUIRE_EQUAL(wallet.at("faucet_fee_rate").as_double(), 1.0);
    BC_REQUIRE_EQUAL(wallet.at("faucet_cooldown_minutes").as_int64(), 10);
    BC_REQUIRE_EQUAL(wallet.at("faucet_daily_limit").as_int64(), 10'000'000);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_faucet_tests, native_faucet_setup_fixture)

BC_AUTO_TEST_CASE(native__faucet_claim__no_address__bad_request)
{
    BC_REQUIRE(post_response("/v1/faucet?format=json", "").result() == http::status::bad_request);
}

BC_AUTO_TEST_CASE(native__faucet_claim__data__bad_request)
{
    BC_REQUIRE(post_response("/v1/faucet?format=json", PAYEE_ADDRESS, "application/octet-stream").result() == http::status::bad_request);
}

BC_AUTO_TEST_CASE(native__faucet_claim__invalid_address__bad_request)
{
    BC_REQUIRE(post_response("/v1/faucet?format=json", "invalid").result() == http::status::bad_request);
}

BC_AUTO_TEST_CASE(native__faucet_claim__other_network_address__bad_request)
{
    BC_REQUIRE(post_response("/v1/faucet?format=json", "tb1qw508d6qejxtdg4y5r3zarvary0c5xw7kxpjzsx").result() == http::status::bad_request);
}

BC_AUTO_TEST_CASE(native__faucet_claim__faucet_address__bad_request)
{
    BC_REQUIRE(post_response("/v1/faucet?format=json", FAUCET_ADDRESS).result() == http::status::bad_request);
}

BC_AUTO_TEST_CASE(native__faucet_claim__unfunded__service_unavailable_faucet_unfunded)
{
    const auto response = post_response("/v1/faucet?format=json", PAYEE_ADDRESS);
    BC_REQUIRE(response.result() == http::status::service_unavailable);
    BC_REQUIRE_EQUAL(response.body(), "faucet_unfunded");
}

BC_AUTO_TEST_CASE(native__faucet_claim__unfunded_twice__not_held_or_limited)
{
    BC_REQUIRE(post_response("/v1/faucet?format=json", PAYEE_ADDRESS).result() == http::status::service_unavailable);
    BC_REQUIRE_EQUAL(post_response("/v1/faucet?format=json", PAYEE_ADDRESS).body(), "faucet_unfunded");
}

BC_AUTO_TEST_CASE(native__faucet__unfunded__expected)
{
    const auto response = get_json("/v1/faucet?format=json");
    const auto& state = response.as_object();
    BC_REQUIRE_EQUAL(state.at("spendable").to_number<uint64_t>(), 0u);
    BC_REQUIRE_EQUAL(state.at("next_claim_seconds").as_int64(), 0);
    BC_REQUIRE_EQUAL(state.at("daily_remaining").to_number<uint64_t>(), 10'000'000u);
    BC_REQUIRE_EQUAL(state.at("daily_reset_seconds").as_int64(), 0);
}

BC_AUTO_TEST_CASE(native__ws_faucet__unfunded__object)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/faucet?format=json").find("\"spendable\":0") != std::string::npos);
}

BC_AUTO_TEST_CASE(native__ws_faucet_claim__unfunded__faucet_unfunded)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_get_text("/v1/faucet?format=json\n" PAYEE_ADDRESS).find("faucet_unfunded") != std::string::npos);
}

BC_AUTO_TEST_CASE(native__configuration__faucet_key__faucet_address_without_key)
{
    const auto response = get_json("/v1/configuration?format=json");
    const auto& wallet = response.as_object().at("wallet").as_object();
    BC_REQUIRE_EQUAL(wallet.at("faucet_address").as_string(), FAUCET_ADDRESS);
    BC_REQUIRE(!wallet.contains("faucet_private_key"));
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_faucet_event_tests, native_faucet_setup_fixture)

BC_AUTO_TEST_CASE(native__faucet_claim__funding_block__paid)
{
    BC_REQUIRE(confirm(query_, funded2, 2));
    deliver(node::chases::block{ to_link(query_, funded2) });
    BC_REQUIRE(post_response("/v1/faucet?format=text", PAYEE_ADDRESS).result() == http::status::ok);
}

BC_AUTO_TEST_CASE(native__faucet_claim__funding_block_unannounced__faucet_unfunded)
{
    BC_REQUIRE(confirm(query_, funded2, 2));
    BC_REQUIRE_EQUAL(post_response("/v1/faucet?format=text", PAYEE_ADDRESS).body(), "faucet_unfunded");
}

BC_AUTO_TEST_CASE(native__faucet_claim__funding_block_missed__paid)
{
    BC_REQUIRE(confirm(query_, funded2, 2));
    BC_REQUIRE(confirm(query_, empty3, 3));
    deliver(node::chases::block{ to_link(query_, empty3) });
    BC_REQUIRE(post_response("/v1/faucet?format=text", PAYEE_ADDRESS).result() == http::status::ok);
}

BC_AUTO_TEST_CASE(native__faucet_claim__loaded_blocks_announced__paid)
{
    BC_REQUIRE(confirm(query_, funded2, 2));
    BC_REQUIRE(confirm(query_, empty3, 3));
    deliver(node::chases::block{ to_link(query_, empty3) });
    deliver(node::chases::block{ to_link(query_, funded2) });
    deliver(node::chases::block{ to_link(query_, empty3) });
    BC_REQUIRE(post_response("/v1/faucet?format=text", PAYEE_ADDRESS).result() == http::status::ok);
}

BC_AUTO_TEST_CASE(native__faucet_claim__unapplied_block_reorganized__pooling_disabled)
{
    BC_REQUIRE(query_.set(funded2, database::context{ 0, 2, 0 }, {}, false, false));
    deliver(node::chases::reorganized{ to_link(query_, funded2) });
    BC_REQUIRE_EQUAL(post_response("/v1/faucet?format=text", PAYEE_ADDRESS).body(), "pooling disabled");
}

BC_AUTO_TEST_CASE(native__faucet_claim__block_after_unapplied_block_reorganized__paid)
{
    BC_REQUIRE(confirm(query_, funded2, 2));
    deliver(node::chases::reorganized{ to_link(query_, funded2) });
    deliver(node::chases::block{ to_link(query_, funded2) });
    BC_REQUIRE(post_response("/v1/faucet?format=text", PAYEE_ADDRESS).result() == http::status::ok);
}

BC_AUTO_TEST_CASE(native__faucet_claim__unconfirmed_deposit__faucet_unfunded)
{
    BC_REQUIRE(query_.set(deposit));
    deliver(node::chases::transaction{ query_.to_tx(deposit.hash(false)).value });
    BC_REQUIRE_EQUAL(post_response("/v1/faucet?format=text", PAYEE_ADDRESS).body(), "faucet_unfunded");
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_faucet_funded_tests, native_faucet_funded_setup_fixture)

BC_AUTO_TEST_CASE(native__faucet__funded__deposit_spendable)
{
    const auto response = get_json("/v1/faucet?format=json");
    BC_REQUIRE_EQUAL(response.as_object().at("spendable").to_number<uint64_t>(), 1'000'000u);
}

BC_AUTO_TEST_CASE(native__faucet_claim__funded__paid_from_deposit)
{
    system::hash_digest hash{};
    const auto response = post_response("/v1/faucet?format=text", PAYEE_ADDRESS);
    BC_REQUIRE(response.result() == http::status::ok);
    BC_REQUIRE(system::decode_base16(hash, response.body()));

    const auto tx = query_.get_transaction(query_.to_tx(hash), true);
    BC_REQUIRE(tx);
    BC_REQUIRE_EQUAL(tx->inputs(), 1u);
    BC_REQUIRE_EQUAL(tx->outputs(), 2u);
    BC_REQUIRE_EQUAL(tx->inputs_ptr()->front()->point().hash(), deposit.hash(false));
    BC_REQUIRE_EQUAL(tx->outputs_ptr()->front()->value(), 100'000u);
    BC_REQUIRE(tx->outputs_ptr()->back()->script() == faucet_script());
}

BC_AUTO_TEST_CASE(native__faucet_claim__funded_twice__second_paid_from_change)
{
    system::hash_digest hash1{};
    system::hash_digest hash2{};
    BC_REQUIRE(system::decode_base16(hash1, post_response("/v1/faucet?format=text", PAYEE_ADDRESS).body()));
    BC_REQUIRE(system::decode_base16(hash2, post_response("/v1/faucet?format=text", OTHER_ADDRESS).body()));

    const auto tx = query_.get_transaction(query_.to_tx(hash2), true);
    BC_REQUIRE(tx);
    BC_REQUIRE_EQUAL(tx->inputs(), 1u);
    BC_REQUIRE_EQUAL(tx->inputs_ptr()->front()->point().hash(), hash1);
    BC_REQUIRE_EQUAL(tx->inputs_ptr()->front()->point().index(), 1u);
}

BC_AUTO_TEST_CASE(native__ws_faucet_claim__funded__hash)
{
    system::hash_digest hash{};
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(system::decode_base16(hash, ws_get_text("/v1/faucet?format=text\n" PAYEE_ADDRESS)));
    BC_REQUIRE(!query_.to_tx(hash).is_terminal());
}

BC_AUTO_TEST_CASE(native__faucet_claim__deposit_reorganized__faucet_unfunded)
{
    BC_REQUIRE(query_.pop_confirmed());
    deliver(node::chases::reorganized{ to_link(query_, funded1) });
    BC_REQUIRE_EQUAL(post_response("/v1/faucet?format=text", PAYEE_ADDRESS).body(), "faucet_unfunded");
}

BC_AUTO_TEST_CASE(native__faucet_claim__deposit_reorganized_and_reconfirmed__paid)
{
    BC_REQUIRE(query_.pop_confirmed());
    deliver(node::chases::reorganized{ to_link(query_, funded1) });
    BC_REQUIRE(query_.push_confirmed(query_.to_header(funded1.hash()), true));
    deliver(node::chases::block{ to_link(query_, funded1) });
    BC_REQUIRE(post_response("/v1/faucet?format=text", PAYEE_ADDRESS).result() == http::status::ok);
}

BC_AUTO_TEST_CASE(native__faucet_claim__deposit_spent_by_other_tx__faucet_unfunded)
{
    using namespace system::chain;
    const transaction spend{ 1, inputs{ { point{ deposit.hash(false), 0 }, {}, max_uint32 } }, outputs{ { 1, script{} } }, 0 };
    BC_REQUIRE(query_.set(spend));
    deliver(node::chases::transaction{ query_.to_tx(spend.hash(false)).value });
    BC_REQUIRE_EQUAL(post_response("/v1/faucet?format=text", PAYEE_ADDRESS).body(), "faucet_unfunded");
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_faucet_cooldown_tests, native_faucet_cooldown_setup_fixture)

BC_AUTO_TEST_CASE(native__faucet_claim__paid_client__too_many_requests_faucet_cooldown)
{
    BC_REQUIRE(post_response("/v1/faucet?format=text", PAYEE_ADDRESS).result() == http::status::ok);

    const auto response = post_response("/v1/faucet?format=text", OTHER_ADDRESS);
    BC_REQUIRE(response.result() == http::status::too_many_requests);
    BC_REQUIRE_EQUAL(response.body(), "faucet_cooldown");
}

BC_AUTO_TEST_CASE(native__faucet__paid_client__limited)
{
    BC_REQUIRE(post_response("/v1/faucet?format=text", PAYEE_ADDRESS).result() == http::status::ok);

    const auto response = get_json("/v1/faucet?format=json");
    const auto& state = response.as_object();
    BC_REQUIRE_GT(state.at("next_claim_seconds").as_int64(), 0);
    BC_REQUIRE_LE(state.at("next_claim_seconds").as_int64(), 600);
    BC_REQUIRE_EQUAL(state.at("daily_remaining").to_number<uint64_t>(), 9'900'000u);
    BC_REQUIRE_GT(state.at("daily_reset_seconds").as_int64(), 0);
    BC_REQUIRE_LE(state.at("daily_reset_seconds").as_int64(), 86'400);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_faucet_stale_tests, native_faucet_stale_setup_fixture)

BC_AUTO_TEST_CASE(native__faucet_claim__not_current__service_unavailable_pooling_disabled)
{
    const auto response = post_response("/v1/faucet?format=text", PAYEE_ADDRESS);
    BC_REQUIRE(response.result() == http::status::service_unavailable);
    BC_REQUIRE_EQUAL(response.body(), "pooling disabled");
}

BC_AUTO_TEST_CASE(native__faucet__not_current__service_unavailable_pooling_disabled)
{
    const auto response = get_response("/v1/faucet?format=json");
    BC_REQUIRE(response.result() == http::status::service_unavailable);
    BC_REQUIRE_EQUAL(response.body(), "pooling disabled");
}

BC_AUTO_TEST_CASE(native__faucet_claim__submission_refused_twice__not_limited)
{
    deliver(node::chases::block{ to_link(query_, funded1) });
    BC_REQUIRE_EQUAL(post_response("/v1/faucet?format=text", PAYEE_ADDRESS).body(), "pooling disabled");
    BC_REQUIRE_EQUAL(post_response("/v1/faucet?format=text", PAYEE_ADDRESS).body(), "pooling disabled");
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(native_faucet_no_address_tests, native_faucet_no_address_setup_fixture)

BC_AUTO_TEST_CASE(native__faucet__address_index_disabled__not_implemented)
{
    BC_REQUIRE(get_response("/v1/faucet?format=json").result() == http::status::not_implemented);
}

BC_AUTO_TEST_CASE(native__faucet_claim__address_index_disabled__not_implemented)
{
    BC_REQUIRE(post_response("/v1/faucet?format=json", PAYEE_ADDRESS).result() == http::status::not_implemented);
}

BC_AUTO_TEST_SUITE_END()
