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

// tip
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(esplora__tip_height__text__expected)
{
    BC_REQUIRE_EQUAL(get_text("/blocks/tip/height"), "9");
}

BC_AUTO_TEST_CASE(esplora__tip_hash__text__expected)
{
    BC_REQUIRE_EQUAL(get_text("/blocks/tip/hash"), encode_hash(test::block9.hash()));
}

// block-height
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(esplora__block_height__genesis__expected)
{
    BC_REQUIRE_EQUAL(get_text("/block-height/0"), encode_hash(test::genesis.hash()));
}

BC_AUTO_TEST_CASE(esplora__block_height__top__expected)
{
    BC_REQUIRE_EQUAL(get_text("/block-height/9"), encode_hash(test::block9.hash()));
}

BC_AUTO_TEST_CASE(esplora__block_height__above_top__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/block-height/10"), http::status::not_found);
}

// block
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(esplora__block__by_hash__expected)
{
    const auto hash = encode_hash(test::block1.hash());
    const auto response = get_json("/block/" + hash);
    BC_REQUIRE(response.is_object());

    const auto& object = response.as_object();
    BC_REQUIRE_EQUAL(object.at("id").as_string(), hash);
    BC_REQUIRE_EQUAL(object.at("height").as_int64(), 1);
    BC_REQUIRE_EQUAL(object.at("tx_count").as_int64(), 1);
    BC_REQUIRE_EQUAL(object.at("version").as_int64(), test::block1.header().version());
    BC_REQUIRE_EQUAL(object.at("timestamp").as_int64(), test::block1.header().timestamp());
    BC_REQUIRE_EQUAL(object.at("bits").as_int64(), test::block1.header().bits());
    BC_REQUIRE_EQUAL(object.at("nonce").as_int64(), test::block1.header().nonce());
    BC_REQUIRE_EQUAL(object.at("merkle_root").as_string(), encode_hash(test::block1.header().merkle_root()));
    BC_REQUIRE_EQUAL(object.at("previousblockhash").as_string(), encode_hash(test::genesis.hash()));
}

BC_AUTO_TEST_CASE(esplora__block__genesis__no_previous)
{
    const auto response = get_json("/block/" + encode_hash(test::genesis.hash()));
    BC_REQUIRE(response.is_object());
    BC_REQUIRE_EQUAL(response.as_object().at("height").as_int64(), 0);
    BC_REQUIRE(!response.as_object().contains("previousblockhash"));
}

BC_AUTO_TEST_CASE(esplora__block__unknown_hash__not_found)
{
    const auto response = get_status("/block/" + encode_hash(test::mock_block10.hash()));
    BC_REQUIRE_EQUAL(response, http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__block_raw__data__matches_size)
{
    const auto hash = encode_hash(test::block1.hash());
    const auto response = get_json("/block/" + hash);
    const auto body = get_data("/block/" + hash + "/raw");
    BC_REQUIRE_EQUAL(to_signed(body.size()), response.as_object().at("size").as_int64());
}

// block/header
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(esplora__block_header__text__expected)
{
    const auto body = get_text("/block/" + encode_hash(test::block1.hash()) + "/header");
    BC_REQUIRE_EQUAL(body, encode_base16(test::block1.header().to_data()));
}

// block/status
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(esplora__block_status__confirmed__next_best)
{
    const auto response = get_json("/block/" + encode_hash(test::block1.hash()) + "/status");
    BC_REQUIRE(response.is_object());

    const auto& object = response.as_object();
    BC_REQUIRE(object.at("in_best_chain").as_bool());
    BC_REQUIRE_EQUAL(object.at("height").as_int64(), 1);
    BC_REQUIRE_EQUAL(object.at("next_best").as_string(), encode_hash(test::block2.hash()));
}

BC_AUTO_TEST_CASE(esplora__block_status__top__no_next_best)
{
    const auto response = get_json("/block/" + encode_hash(test::block9.hash()) + "/status");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE(response.as_object().at("in_best_chain").as_bool());
    BC_REQUIRE_EQUAL(response.as_object().at("height").as_int64(), 9);
    BC_REQUIRE(!response.as_object().contains("next_best"));
}

// block/txids
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(esplora__block_txids__json__expected)
{
    const auto response = get_json("/block/" + encode_hash(test::block1.hash()) + "/txids");
    BC_REQUIRE(response.is_array());
    BC_REQUIRE_EQUAL(response.as_array().size(), 1u);
}

BC_AUTO_TEST_CASE(esplora__block_txid__index_zero__matches_txids)
{
    const auto hash = encode_hash(test::block1.hash());
    const auto response = get_json("/block/" + hash + "/txids");
    const auto body = get_text("/block/" + hash + "/txid/0");
    BC_REQUIRE_EQUAL(body, response.as_array().front().as_string());
}

BC_AUTO_TEST_CASE(esplora__block_txid__above_count__not_found)
{
    const auto status = get_status("/block/" + encode_hash(test::block1.hash()) + "/txid/1");
    BC_REQUIRE_EQUAL(status, http::status::not_found);
}

// blocks
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(esplora__blocks__from_tip__ten_descending)
{
    const auto response = get_json("/blocks");
    BC_REQUIRE(response.is_array());

    const auto& array = response.as_array();
    BC_REQUIRE_EQUAL(array.size(), 10u);
    BC_REQUIRE_EQUAL(array.front().as_object().at("height").as_int64(), 9);
    BC_REQUIRE_EQUAL(array.back().as_object().at("height").as_int64(), 0);
}

BC_AUTO_TEST_CASE(esplora__blocks__from_height__truncated_at_genesis)
{
    const auto response = get_json("/blocks/5");
    BC_REQUIRE(response.is_array());

    const auto& array = response.as_array();
    BC_REQUIRE_EQUAL(array.size(), 6u);
    BC_REQUIRE_EQUAL(array.front().as_object().at("height").as_int64(), 5);
    BC_REQUIRE_EQUAL(array.back().as_object().at("height").as_int64(), 0);
}

BC_AUTO_TEST_CASE(esplora__blocks__above_top__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/blocks/10"), http::status::not_found);
}

// unknown block
// ----------------------------------------------------------------------------

BC_AUTO_TEST_CASE(esplora__block_raw__unknown_hash__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/block/" + encode_hash(null_hash) + "/raw"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__block_header__unknown_hash__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/block/" + encode_hash(null_hash) + "/header"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__block_status__unknown_hash__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/block/" + encode_hash(null_hash) + "/status"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__block_txids__unknown_hash__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/block/" + encode_hash(null_hash) + "/txids"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__compression__disabled__not_coded)
{
    const auto response = get_response("/blocks/tip/height", http::field::accept_encoding, "gzip");
    BC_REQUIRE_EQUAL(response.result(), http::status::ok);
    BC_REQUIRE(response.find(http::field::content_encoding) == response.end());
    BC_REQUIRE(response.find(http::field::vary) == response.end());
    BC_REQUIRE_EQUAL(response.body(), "9");
}

BC_AUTO_TEST_SUITE_END()

// compression
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(esplora_compression_tests, esplora_compression_setup_fixture)

BC_AUTO_TEST_CASE(esplora__compression__gzip__decoded)
{
    const auto target = "/block/" + encode_hash(test::block1.hash()) + "/txids";
    const auto response = get_response(target, http::field::accept_encoding, "gzip");
    BC_REQUIRE_EQUAL(response.result(), http::status::ok);
    BC_REQUIRE_EQUAL(response[http::field::content_encoding], "gzip");
    BC_REQUIRE_EQUAL(response[http::field::vary], "accept-encoding");
    BC_REQUIRE_EQUAL(response.body(), get_text(target));
}

BC_AUTO_TEST_CASE(esplora__compression__deflate__decoded)
{
    const auto response = get_response("/blocks/tip/height", http::field::accept_encoding, "deflate");
    BC_REQUIRE_EQUAL(response.result(), http::status::ok);
    BC_REQUIRE_EQUAL(response[http::field::content_encoding], "deflate");
    BC_REQUIRE_EQUAL(response.body(), "9");
}

BC_AUTO_TEST_CASE(esplora__compression__head__header_only)
{
    const auto head = get_head("/blocks/tip/height");
    const auto next = get_text("/blocks/tip/height");
    BC_REQUIRE(head.starts_with("HTTP/1.1 200 OK\r\n"));
    BC_REQUIRE(head.ends_with("\r\n\r\n"));
    BC_REQUIRE(head.find("Content-Encoding: gzip\r\n") != std::string::npos);
    BC_REQUIRE(head.find("Vary: accept-encoding\r\n") != std::string::npos);
    BC_REQUIRE_EQUAL(next, "9");
}

BC_AUTO_TEST_CASE(esplora__compression__identity__not_coded)
{
    const auto response = get_response("/blocks/tip/height", http::field::accept_encoding, "identity");
    BC_REQUIRE_EQUAL(response.result(), http::status::ok);
    BC_REQUIRE(response.find(http::field::content_encoding) == response.end());
    BC_REQUIRE_EQUAL(response[http::field::vary], "accept-encoding");
    BC_REQUIRE_EQUAL(response.body(), "9");
}

BC_AUTO_TEST_CASE(esplora__compression__no_accept_encoding__not_coded)
{
    const auto response = get_response("/blocks/tip/height", http::field::user_agent, "libbitcoin");
    BC_REQUIRE_EQUAL(response.result(), http::status::ok);
    BC_REQUIRE(response.find(http::field::content_encoding) == response.end());
    BC_REQUIRE_EQUAL(response.body(), "9");
}

BC_AUTO_TEST_CASE(esplora__compression__not_found__not_coded)
{
    const auto response = get_response("/block-height/10", http::field::accept_encoding, "gzip");
    BC_REQUIRE_EQUAL(response.result(), http::status::not_found);
    BC_REQUIRE(response.find(http::field::content_encoding) == response.end());
}

BC_AUTO_TEST_SUITE_END()

// unassociated block
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(esplora_header_tests, esplora_header_setup_fixture)

static std::string block10_hash() NOEXCEPT
{
    return encode_hash(test::mock_block10.hash());
}

BC_AUTO_TEST_CASE(esplora__block__unassociated__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/block/" + block10_hash()), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__block_raw__unassociated__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/block/" + block10_hash() + "/raw"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__block_header__unassociated__expected)
{
    BC_REQUIRE_EQUAL(get_text("/block/" + block10_hash() + "/header"), encode_base16(test::mock_block10.header().to_data()));
}

BC_AUTO_TEST_CASE(esplora__block_status__unconfirmed__not_in_best_chain)
{
    const auto response = get_json("/block/" + block10_hash() + "/status");
    BC_REQUIRE(response.is_object());
    BC_REQUIRE(!response.as_object().at("in_best_chain").as_bool());
    BC_REQUIRE(!response.as_object().contains("height"));
    BC_REQUIRE(!response.as_object().contains("next_best"));
}

BC_AUTO_TEST_SUITE_END()

// faulted stores
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(esplora_unassociated_tests, esplora_unassociated_setup_fixture)

BC_AUTO_TEST_CASE(esplora__blocks__unassociated__empty)
{
    const auto response = get_json("/blocks");
    BC_REQUIRE(response.is_array());
    BC_REQUIRE(response.as_array().empty());
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(esplora_misheighted_tests, esplora_misheighted_setup_fixture)

BC_AUTO_TEST_CASE(esplora__block__misheighted__zero_mediantime)
{
    const auto response = get_json("/block/" + encode_hash(test::block3_hash));
    BC_REQUIRE(response.is_object());
    BC_REQUIRE_EQUAL(response.as_object().at("height").as_int64(), 9);
    BC_REQUIRE_EQUAL(response.as_object().at("mediantime").as_int64(), 0);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(esplora_scoped_credential_tests, esplora_scoped_credential_setup_fixture)

BC_AUTO_TEST_CASE(esplora__tip_height__scoped_credential__ok)
{
    BC_REQUIRE_EQUAL(get_status("/blocks/tip/height", http::field::authorization, ESPLORA_TEST_AUTHORIZATION), http::status::ok);
}

BC_AUTO_TEST_CASE(esplora__tip_hash__scoped_credential_unlisted_method__forbidden)
{
    BC_REQUIRE_EQUAL(get_status("/blocks/tip/hash", http::field::authorization, ESPLORA_TEST_AUTHORIZATION), http::status::forbidden);
}

BC_AUTO_TEST_CASE(esplora__tip_height__no_credential__unauthorized)
{
    BC_REQUIRE_EQUAL(get_status("/blocks/tip/height"), http::status::unauthorized);
}

BC_AUTO_TEST_CASE(esplora__tip_height__no_credential__basic_challenge)
{
    const auto response = get_response("/blocks/tip/height", http::field::user_agent, "libbitcoin");
    BC_REQUIRE(response.result() == http::status::unauthorized);
    BC_REQUIRE_EQUAL(response[http::field::www_authenticate], R"(Basic realm="libbitcoin")");
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(esplora_v2_10_tests, esplora_v2_10_setup_fixture)

BC_AUTO_TEST_CASE(esplora__tip_height__v2_10__expected)
{
    BC_REQUIRE_EQUAL(get_text("/blocks/tip/height"), "9");
}

BC_AUTO_TEST_CASE(esplora__block__v2_10__ok)
{
    BC_REQUIRE_EQUAL(get_status("/block/" + encode_hash(test::block1.hash())), http::status::ok);
}

BC_AUTO_TEST_CASE(esplora__block_raw__v2_10__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/block/" + encode_hash(test::block1.hash()) + "/raw"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__block_header__v2_10__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/block/" + encode_hash(test::block1.hash()) + "/header"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__block_txid__v2_10__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/block/" + encode_hash(test::block1.hash()) + "/txid/0"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__block_txids__v2_10__ok)
{
    BC_REQUIRE_EQUAL(get_status("/block/" + encode_hash(test::block1.hash()) + "/txids"), http::status::ok);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(esplora_pruned_tests, esplora_pruned_setup_fixture)

BC_AUTO_TEST_CASE(esplora__block_raw__pruned__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/block/" + encode_hash(test::pruned_block10.hash()) + "/raw"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__block_raw__pruned_genesis__ok)
{
    BC_REQUIRE_EQUAL(get_status("/block/" + encode_hash(test::genesis.hash()) + "/raw"), http::status::ok);
}

BC_AUTO_TEST_CASE(esplora__block_txs__pruned__not_found)
{
    BC_REQUIRE_EQUAL(get_status("/block/" + encode_hash(test::pruned_block10.hash()) + "/txs"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__scripthash_txs__pruned__not_found)
{
    const auto script = test::pruned_block10.transactions_ptr()->back()->outputs_ptr()->front()->script().to_data(false);
    BC_REQUIRE_EQUAL(get_status("/scripthash/" + encode_base16(sha256_hash(script)) + "/txs"), http::status::not_found);
}

BC_AUTO_TEST_CASE(esplora__block__pruned__ok)
{
    BC_REQUIRE_EQUAL(get_status("/block/" + encode_hash(test::pruned_block10.hash())), http::status::ok);
}

BC_AUTO_TEST_CASE(esplora__block_raw__pruned_coinbase_only__ok)
{
    BC_REQUIRE_EQUAL(get_status("/block/" + encode_hash(test::block1.hash()) + "/raw"), http::status::ok);
}

BC_AUTO_TEST_SUITE_END()
