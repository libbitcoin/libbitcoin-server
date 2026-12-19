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
#include "../../mocks/blocks.hpp"
#include "esplora_setup_fixture.hpp"

using namespace system;
namespace http = network::http;
namespace ws = network::ws;

BC_FIXTURE_TEST_SUITE(esplora_tests, esplora_ten_block_setup_fixture)

// The coinbase of block one, the only transaction of that block.
static std::string block1_hash() NOEXCEPT
{
    return encode_hash(test::block1.hash());
}

static std::string block1_tx() NOEXCEPT
{
    return encode_hash(test::block1.transactions_ptr()->front()->hash(false));
}

// tx
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(esplora__tx__coinbase__expected)
{
    const auto response = get_json("/tx/" + block1_tx());
    BC_REQUIRE(response.is_object());

    const auto& object = response.as_object();
    BC_REQUIRE_EQUAL(object.at("txid").as_string(), block1_tx());
    BC_REQUIRE_EQUAL(object.at("version").as_int64(), 1);
    BC_REQUIRE_EQUAL(object.at("locktime").as_int64(), 0);
    BC_REQUIRE_EQUAL(object.at("fee").as_int64(), 0);
    BC_REQUIRE_EQUAL(object.at("vin").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(object.at("vout").as_array().size(), 1u);
    BC_REQUIRE(object.at("vin").as_array().front().as_object().at("is_coinbase").as_bool());
}

BC_AUTO_TEST_CASE(esplora__tx__status__confirmed)
{
    const auto response = get_json("/tx/" + block1_tx());
    const auto& status = response.as_object().at("status").as_object();
    BC_REQUIRE(status.at("confirmed").as_bool());
    BC_REQUIRE_EQUAL(status.at("block_height").as_int64(), 1);
    BC_REQUIRE_EQUAL(status.at("block_hash").as_string(), block1_hash());
}

BC_AUTO_TEST_CASE(esplora__tx__vout__addressable)
{
    const auto response = get_json("/tx/" + block1_tx());
    const auto& output = response.as_object().at("vout").as_array().front().as_object();
    BC_REQUIRE_EQUAL(output.at("scriptpubkey_type").as_string(), "p2pk");
    BC_REQUIRE(output.at("value").as_int64() > 0);
}

BC_AUTO_TEST_CASE(esplora__tx__unknown__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/tx/" + encode_hash(null_hash)), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__tx_hex__text__expected)
{
    const auto body = get_text("/tx/" + block1_tx() + "/hex");
    BC_REQUIRE_EQUAL(body, encode_base16(test::block1.transactions_ptr()->front()->to_data(true)));
}

BC_AUTO_TEST_CASE(esplora__tx_raw__data__expected)
{
    const auto body = get_data("/tx/" + block1_tx() + "/raw");
    BC_REQUIRE_EQUAL(body, test::block1.transactions_ptr()->front()->to_data(true));
}

// tx/status
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(esplora__tx_status__confirmed__expected)
{
    const auto response = get_json("/tx/" + block1_tx() + "/status");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE(response.as_object().at("confirmed").as_bool());
    BC_REQUIRE_EQUAL(response.as_object().at("block_height").as_int64(), 1);
}

// tx/outspend(s)
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(esplora__tx_outspend__unspent__expected)
{
    const auto response = get_json("/tx/" + block1_tx() + "/outspend/0");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE(!response.as_object().at("spent").as_bool());
}

BC_AUTO_TEST_CASE(esplora__tx_outspends__unspent__expected)
{
    const auto response = get_json("/tx/" + block1_tx() + "/outspends");
    BC_REQUIRE(response.is_array());
    BC_REQUIRE_EQUAL(response.as_array().size(), 1u);
    BC_REQUIRE(!response.as_array().front().as_object().at("spent").as_bool());
}

// broadcast
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(esplora__broadcast__get__method_not_allowed)
{
    BC_REQUIRE_EQUAL(get_status("/tx"), http::status::method_not_allowed);
}

BC_AUTO_TEST_CASE(esplora__broadcast__get__allow_post)
{
    const auto response = get_response("/tx", http::field::user_agent, "libbitcoin");
    BC_REQUIRE(response.result() == http::status::method_not_allowed);
    BC_REQUIRE_EQUAL(response[http::field::allow], "POST");
}

BC_AUTO_TEST_CASE(esplora__broadcast_package__get__method_not_allowed)
{
    BC_REQUIRE_EQUAL(get_status("/txs/package"), http::status::method_not_allowed);
}

BC_AUTO_TEST_CASE(esplora__broadcast__invalid_encoding__bad_request)
{
    BC_REQUIRE_EQUAL(post_status("/tx", "xxxx"), http::status::bad_request);
}

BC_AUTO_TEST_CASE(esplora__broadcast__unknown_content_type__unsupported_media_type)
{
    BC_REQUIRE_EQUAL(post_status("/tx", "xxxx", http::field::content_type, "bogus/type"), http::status::unsupported_media_type);
}

BC_AUTO_TEST_CASE(esplora__broadcast__application_json__bad_request)
{
    BC_REQUIRE_EQUAL(post_status("/tx", "[\"00\"]", http::field::content_type, "application/json"), http::status::bad_request);
}

BC_AUTO_TEST_CASE(esplora__broadcast__truncated__bad_request)
{
    BC_REQUIRE_EQUAL(post_status("/tx", "0100000001"), http::status::bad_request);
}

// The tx chaser refuses submission while the pool is closed.
BC_AUTO_TEST_CASE(esplora__broadcast__closed_pool__pooling_disabled)
{
    const code pooling_disabled{ node::error::pooling_disabled };
    const auto tx0 = encode_base16(test::genesis.transactions_ptr()->front()->to_data(true));
    BC_REQUIRE_EQUAL(post_status("/tx", tx0), http::status::bad_request);
    BC_REQUIRE_EQUAL(post_text("/tx", tx0), pooling_disabled.message());
}

// tx/merkleblock-proof
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(esplora__tx_merkleblock_proof__single__block_header_prefixed)
{
    const auto body = get_text("/tx/" + block1_tx() + "/merkleblock-proof");
    const auto header = encode_base16(test::block1.header().to_data());
    BC_REQUIRE(body.starts_with(header));
    BC_REQUIRE_GT(body.size(), header.size());
}

BC_AUTO_TEST_CASE(esplora__tx_merkleblock_proof__unknown__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/tx/" + encode_hash(null_hash) + "/merkleblock-proof"), http::status::not_found);
}

// tx/merkle-proof
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(esplora__tx_merkle_proof__single__empty_branch)
{
    const auto response = get_json("/tx/" + block1_tx() + "/merkle-proof");
    BC_REQUIRE(response.is_object());

    const auto& object = response.as_object();
    BC_REQUIRE_EQUAL(object.at("block_height").as_int64(), 1);
    BC_REQUIRE_EQUAL(object.at("pos").as_int64(), 0);
    BC_REQUIRE(object.at("merkle").as_array().empty());
}

// block/txs
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(esplora__block_txs__default__expected)
{
    const auto response = get_json("/block/" + block1_hash() + "/txs");
    BC_REQUIRE(response.is_array());
    BC_REQUIRE_EQUAL(response.as_array().size(), 1u);
    BC_REQUIRE_EQUAL(response.as_array().front().as_object().at("txid").as_string(), block1_tx());
}

BC_AUTO_TEST_CASE(esplora__block_txs__unaligned_start__bad_request)
{
    BC_REQUIRE_EQUAL(get_status("/block/" + block1_hash() + "/txs/3"), http::status::bad_request);
}

BC_AUTO_TEST_CASE(esplora__block_txs__start_above_count__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/block/" + block1_hash() + "/txs/25"), http::status::not_found);
}

// unknown tx
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(esplora__tx_status__unknown__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/tx/" + encode_hash(null_hash) + "/status"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__tx_merkle_proof__unknown__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/tx/" + encode_hash(null_hash) + "/merkle-proof"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__tx_outspend__unknown__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/tx/" + encode_hash(null_hash) + "/outspend/0"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__tx_outspend__index_above_count__unspent)
{
    const auto response = get_json("/tx/" + block1_tx() + "/outspend/5");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE_EQUAL(response.as_object().size(), 1u);
    BC_REQUIRE(!response.as_object().at("spent").as_bool());
}

BC_AUTO_TEST_CASE(esplora__tx_outspends__unknown__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/tx/" + encode_hash(null_hash) + "/outspends"), http::status::not_found);
}

BC_AUTO_TEST_SUITE_END()

// spent outputs
// ----------------------------------------------------------------------------

static std::string tx1() NOEXCEPT
{
    return encode_hash(test::block1a.transactions_ptr()->front()->hash(false));
}

static std::string tx2() NOEXCEPT
{
    return encode_hash(test::block2a.transactions_ptr()->front()->hash(false));
}

BC_FIXTURE_TEST_SUITE(esplora_witness_tests, esplora_witness_setup_fixture)

BC_AUTO_TEST_CASE(esplora__tx_outspend__spent__expected)
{
    const auto response = get_json("/tx/" + tx1() + "/outspend/1");
    BC_REQUIRE(response.is_object());

    const auto& object = response.as_object();
    BC_REQUIRE(object.at("spent").as_bool());
    BC_REQUIRE_EQUAL(object.at("txid").as_string(), tx2());
    BC_REQUIRE_EQUAL(object.at("vin").as_int64(), 1);
    BC_REQUIRE(object.at("status").as_object().at("confirmed").as_bool());
}

BC_AUTO_TEST_CASE(esplora__tx_outspends__spent__expected)
{
    const auto response = get_json("/tx/" + tx1() + "/outspends");
    BC_REQUIRE(response.is_array());
    BC_REQUIRE_EQUAL(response.as_array().size(), 2u);

    const auto& spend0 = response.as_array().at(0).as_object();
    BC_REQUIRE(spend0.at("spent").as_bool());
    BC_REQUIRE_EQUAL(spend0.at("txid").as_string(), tx2());
    BC_REQUIRE_EQUAL(spend0.at("vin").as_int64(), 0);
}

BC_AUTO_TEST_CASE(esplora__tx__witness_spend__witness_and_prevout)
{
    const auto& prevouts = *test::block1a.transactions_ptr()->front()->outputs_ptr();
    const auto response = get_json("/tx/" + tx2());
    BC_REQUIRE(response.is_object());

    const auto& inputs = response.as_object().at("vin").as_array();
    BC_REQUIRE_EQUAL(inputs.size(), 2u);

    const auto& input0 = inputs.at(0).as_object();
    BC_REQUIRE(!input0.at("is_coinbase").as_bool());
    BC_REQUIRE_EQUAL(input0.at("txid").as_string(), tx1());
    BC_REQUIRE_EQUAL(input0.at("vout").as_int64(), 0);
    BC_REQUIRE_EQUAL(input0.at("witness").as_array().size(), 1u);
    BC_REQUIRE_EQUAL(input0.at("witness").as_array().front().as_string(), "242424");
    BC_REQUIRE_EQUAL(input0.at("prevout").as_object().at("value").as_int64(), to_signed(prevouts.at(0)->value()));
    BC_REQUIRE_EQUAL(input0.at("prevout").as_object().at("scriptpubkey").as_string(), encode_base16(prevouts.at(0)->script().to_data(false)));

    const auto& input1 = inputs.at(1).as_object();
    BC_REQUIRE_EQUAL(input1.at("vout").as_int64(), 1);
    BC_REQUIRE_EQUAL(input1.at("witness").as_array().front().as_string(), "313131");
    BC_REQUIRE_EQUAL(input1.at("prevout").as_object().at("value").as_int64(), to_signed(prevouts.at(1)->value()));
}

BC_AUTO_TEST_SUITE_END()

// unconfirmed tx
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(esplora_unconfirmed_tests, esplora_unconfirmed_setup_fixture)

static std::string tx4() NOEXCEPT
{
    return encode_hash(test::tx4.hash(false));
}

BC_AUTO_TEST_CASE(esplora__tx_status__unpooled__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/tx/" + tx4() + "/status"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__tx__unpooled__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/tx/" + tx4()), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__tx_merkle_proof__unconfirmed__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/tx/" + tx4() + "/merkle-proof"), http::status::not_found);
}

BC_AUTO_TEST_SUITE_END()

// pooled tx
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(esplora_pooled_tests, esplora_pooled_address_setup_fixture)

static std::string pooled_tx() NOEXCEPT
{
    return encode_hash(test::mock_block11.transactions_ptr()->front()->hash(false));
}

BC_AUTO_TEST_CASE(esplora__tx_status__pooled__not_confirmed)
{
    const auto response = get_json("/tx/" + pooled_tx() + "/status");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE_EQUAL(response.as_object().size(), 1u);
    BC_REQUIRE(!response.as_object().at("confirmed").as_bool());
}

BC_AUTO_TEST_CASE(esplora__tx__pooled__status_not_confirmed)
{
    const auto response = get_json("/tx/" + pooled_tx());
    BC_REQUIRE(response.is_object());
    BC_REQUIRE_EQUAL(response.as_object().at("txid").as_string(), pooled_tx());
    BC_REQUIRE(!response.as_object().at("status").as_object().at("confirmed").as_bool());
}

BC_AUTO_TEST_SUITE_END()

// rival tx
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(esplora_rival_tests, esplora_rival_address_setup_fixture)

BC_AUTO_TEST_CASE(esplora__tx__rivals_without_conflicts__chosen_ok)
{
    config_.server.esplora.conflicts = false;
    config_.server.esplora.balance = database::pool_outcome::expected;
    BC_REQUIRE_EQUAL(get_status("/tx/" + encode_hash(test::rival_low.hash(false))), http::status::ok);
}

BC_AUTO_TEST_CASE(esplora__tx__rivals_without_conflicts__unchosen_not_found)
{
    config_.server.esplora.conflicts = false;
    config_.server.esplora.balance = database::pool_outcome::expected;
    BC_REQUIRE_EQUAL(get_status("/tx/" + encode_hash(test::rival_high.hash(false))), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__tx_status__rivals_without_conflicts__unchosen_not_found)
{
    config_.server.esplora.conflicts = false;
    config_.server.esplora.balance = database::pool_outcome::expected;
    BC_REQUIRE_EQUAL(get_status("/tx/" + encode_hash(test::rival_high.hash(false)) + "/status"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__tx__rivals_pessimistic__unchosen_ok)
{
    config_.server.esplora.conflicts = false;
    config_.server.esplora.balance = database::pool_outcome::pessimistic;
    BC_REQUIRE_EQUAL(get_status("/tx/" + encode_hash(test::rival_high.hash(false))), http::status::ok);
}

BC_AUTO_TEST_CASE(esplora__tx_status__rivals_optimistic__unchosen_ok)
{
    config_.server.esplora.conflicts = false;
    config_.server.esplora.balance = database::pool_outcome::optimistic;
    BC_REQUIRE_EQUAL(get_status("/tx/" + encode_hash(test::rival_high.hash(false)) + "/status"), http::status::ok);
}

BC_AUTO_TEST_SUITE_END()

// broadcast
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(esplora_broadcast_tests, esplora_broadcast_setup_fixture)

BC_AUTO_TEST_CASE(esplora__broadcast__valid__txid)
{
    const auto tx1c = encode_base16(test::tx1c.to_data(true));
    BC_REQUIRE_EQUAL(post_text("/tx", tx1c), encode_hash(test::tx1c.hash(false)));
}

BC_AUTO_TEST_CASE(esplora__broadcast__untyped_valid__txid)
{
    const auto tx1c = encode_base16(test::tx1c.to_data(true));
    BC_REQUIRE_EQUAL(post_untyped_text("/tx", tx1c), encode_hash(test::tx1c.hash(false)));
}

BC_AUTO_TEST_CASE(esplora__tx_outspend__broadcast_spender__unconfirmed)
{
    const auto tx1c = encode_base16(test::tx1c.to_data(true));
    const auto tx1c_hash = encode_hash(test::tx1c.hash(false));
    const auto funder = encode_hash(test::block1c.transactions_ptr()->front()->hash(false));
    BC_REQUIRE(!get_json("/tx/" + funder + "/outspend/0").as_object().at("spent").as_bool());
    BC_REQUIRE_EQUAL(post_text("/tx", tx1c), tx1c_hash);

    const auto response = get_json("/tx/" + funder + "/outspend/0");
    BC_REQUIRE(response.is_object());

    const auto& spend = response.as_object();
    BC_REQUIRE(spend.at("spent").as_bool());
    BC_REQUIRE_EQUAL(spend.at("txid").as_string(), tx1c_hash);
    BC_REQUIRE_EQUAL(spend.at("vin").as_int64(), 0);
    BC_REQUIRE(!spend.at("status").as_object().at("confirmed").as_bool());
}

BC_AUTO_TEST_CASE(esplora__broadcast__duplicate__txid)
{
    const auto tx1c = encode_base16(test::tx1c.to_data(true));
    BC_REQUIRE_EQUAL(post_text("/tx", tx1c), encode_hash(test::tx1c.hash(false)));
    BC_REQUIRE_EQUAL(post_text("/tx", tx1c), encode_hash(test::tx1c.hash(false)));
}

BC_AUTO_TEST_SUITE_END()

// open tx pool
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(esplora_submit_tests, esplora_submit_setup_fixture)

BC_AUTO_TEST_CASE(esplora__broadcast__genesis_coinbase__coinbase_transaction)
{
    const code coinbase_transaction{ system::error::coinbase_transaction };
    const auto tx0 = encode_base16(test::genesis.transactions_ptr()->front()->to_data(true));
    BC_REQUIRE_EQUAL(post_status("/tx", tx0), http::status::bad_request);
    BC_REQUIRE_EQUAL(post_text("/tx", tx0), coinbase_transaction.message());
}

BC_AUTO_TEST_SUITE_END()

// misassociated block
// ----------------------------------------------------------------------------

static std::string coinbase1() NOEXCEPT
{
    return encode_hash(test::block1.transactions_ptr()->front()->hash(false));
}

BC_FIXTURE_TEST_SUITE(esplora_misassociated_tests, esplora_misassociated_setup_fixture)

BC_AUTO_TEST_CASE(esplora__tx_merkleblock_proof__misassociated__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/tx/" + coinbase1() + "/merkleblock-proof"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__tx_merkle_proof__misassociated__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/tx/" + coinbase1() + "/merkle-proof"), http::status::not_found);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(esplora_v2_10_tests, esplora_v2_10_setup_fixture)

BC_AUTO_TEST_CASE(esplora__tx_hex__v2_10__ok)
{
    BC_REQUIRE_EQUAL(get_status("/tx/" + coinbase1() + "/hex"), http::status::ok);
}

BC_AUTO_TEST_CASE(esplora__tx_raw__v2_10__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/tx/" + coinbase1() + "/raw"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__tx_merkle_proof__v2_10__ok)
{
    BC_REQUIRE_EQUAL(get_status("/tx/" + coinbase1() + "/merkle-proof"), http::status::ok);
}

BC_AUTO_TEST_CASE(esplora__tx_merkleblock_proof__v2_10__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/tx/" + coinbase1() + "/merkleblock-proof"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__broadcast__v2_10__not_found)
{
    BC_REQUIRE_EQUAL(post_status("/tx", "00"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__broadcast_package__v2_10__not_found)
{
    BC_REQUIRE_EQUAL(post_status("/txs/package", "[]"), http::status::not_found);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(esplora_transaction_pruned_tests, esplora_pruned_setup_fixture)

BC_AUTO_TEST_CASE(esplora__tx__pruned__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/tx/" + encode_hash(test::pruned_block10.transactions_ptr()->back()->hash(false))), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__tx_hex__pruned__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/tx/" + encode_hash(test::pruned_block10.transactions_ptr()->back()->hash(false)) + "/hex"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__tx_outspends__pruned__unspent)
{
    const auto response = get_json("/tx/" + encode_hash(test::pruned_block10.transactions_ptr()->back()->hash(false)) + "/outspends");
    BC_REQUIRE(response.is_array());
    BC_REQUIRE_EQUAL(response.as_array().size(), 1u);
    BC_REQUIRE(!response.as_array().front().as_object().at("spent").as_bool());
}

BC_AUTO_TEST_CASE(esplora__tx_hex__pruned_coinbase__ok)
{
    BC_REQUIRE_EQUAL(get_status("/tx/" + encode_hash(test::pruned_block10.transactions_ptr()->front()->hash(false)) + "/hex"), http::status::ok);
}

BC_AUTO_TEST_SUITE_END()
