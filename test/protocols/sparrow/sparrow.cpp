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
#include "../electrum/electrum_setup_fixture.hpp"

using namespace system;

static const code not_implemented{ server::error::electrum::method_not_found };
static const code invalid_args{ server::error::electrum::invalid_args };
static const code bad_request{ server::error::electrum::bad_request };

BC_FIXTURE_TEST_SUITE(sparrow_tests, sparrow_ten_block_setup_fixture)

// inherited electrum interface

BC_AUTO_TEST_CASE(sparrow__handshake__electrum_version__negotiated)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));
}

BC_AUTO_TEST_CASE(sparrow__blockchain_numblocks_subscribe__ten_block_store__returns_9)
{
    BC_REQUIRE(handshake(electrum::version::v1_0));

    const auto response = get(R"({"id":900,"method":"blockchain.numblocks.subscribe","params":[]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_int64());
    BC_REQUIRE_EQUAL(response.at("result").as_int64(), 9);
}

BC_AUTO_TEST_CASE(sparrow__unknown_method__electrum_terminal__method_not_found)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto result = get_error(R"({"id":901,"method":"server.bogus","params":[]})" "\n");
    BC_REQUIRE_EQUAL(result, not_implemented.value());
}

// server.features

BC_AUTO_TEST_CASE(sparrow__server_features__not_indexed__no_silent_payments)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":902,"method":"server.features","params":[]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());
    BC_REQUIRE(!response.at("result").as_object().contains("silent_payments"));
}

// sparrow interface

BC_AUTO_TEST_CASE(sparrow__blockchain_block_stats__stub__method_not_found)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto result = get_error(R"({"id":903,"method":"blockchain.block.stats","params":[5]})" "\n");
    BC_REQUIRE_EQUAL(result, not_implemented.value());
}

BC_AUTO_TEST_CASE(sparrow__blockchain_block_stats__missing_arguments__invalid_params)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":903,"method":"blockchain.block.stats","params":[]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), network::rpc::reserved::invalid_params);
}

BC_AUTO_TEST_CASE(sparrow__blockchain_silentpayments_subscribe__not_indexed__method_not_found)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto request = R"({"id":904,"method":"blockchain.silentpayments.subscribe","params":["0000000000000000000000000000000000000000000000000000000000000001","020000000000000000000000000000000000000000000000000000000000000002"]})" "\n";
    BC_REQUIRE_EQUAL(get_error(request), not_implemented.value());
}

BC_AUTO_TEST_CASE(sparrow__blockchain_silentpayments_unsubscribe__not_subscribed__address)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":905,"method":"blockchain.silentpayments.unsubscribe","params":["0000000000000000000000000000000000000000000000000000000000000001","020000000000000000000000000000000000000000000000000000000000000002"]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_string());
}

BC_AUTO_TEST_CASE(sparrow__blockchain_silentpayments_unsubscribe__invalid_scan_key__invalid_args)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto request = R"({"id":906,"method":"blockchain.silentpayments.unsubscribe","params":["0000000000000000000000000000000000000000000000000000000000000000","020000000000000000000000000000000000000000000000000000000000000002"]})" "\n";
    BC_REQUIRE_EQUAL(get_error(request), invalid_args.value());
}

BC_AUTO_TEST_CASE(sparrow__blockchain_silentpayments_unsubscribe__pipelined_request__own_ids)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto request = R"({"id":909,"method":"blockchain.silentpayments.unsubscribe","params":["0000000000000000000000000000000000000000000000000000000000000001","020000000000000000000000000000000000000000000000000000000000000002"]})" "\n" R"({"id":910,"method":"server.ping","params":[]})" "\n";
    const auto response1 = get(request);
    const auto response2 = receive();
    BC_REQUIRE_MESSAGE(response1.is_object() && response1.as_object().contains("result"), serialize(response1));
    BC_REQUIRE_MESSAGE(response2.is_object() && response2.as_object().contains("result"), serialize(response2));
    BC_REQUIRE_EQUAL(response1.at("id").as_int64(), 909);
    BC_REQUIRE_EQUAL(response2.at("id").as_int64(), 910);
    REQUIRE_NO_THROW_TRUE(response1.at("result").is_string());
    REQUIRE_NO_THROW_TRUE(response2.at("result").is_null());
}

BC_AUTO_TEST_SUITE_END()

// sparrow silent payments (indexed)

// BIP352 send_and_receive_test_vectors.json: "Simple send: two inputs".
static chain::input to_input(const hash_digest& hash, const data_chunk& script,
    const data_chunk& prevout) NOEXCEPT
{
    chain::input in{ { hash, 0 }, { script, false }, {}, max_uint32 };
    const chain::script prevout_script{ prevout, false };
    in.prevout = to_shared<chain::output>(0u, prevout_script);
    return in;
}

static const chain::transaction simple_send
{
    2u,
    chain::inputs
    {
        to_input
        (
            base16_hash("f4184fc596403b9d638783cf57adfe4c75c605f6356fbc91338530e9831e9e16"),
            base16_chunk("483046022100ad79e6801dd9a8727f342f31c71c4912866f59dc6e7981878e92c5844a0ce929022100fb0d2393e813968648b9753b7e9871d90ab3d815ebf91820d704b19f4ed224d621025a1e61f898173040e20616d43e9f496fba90338a39faa1ed98fcbaeee4dd9be5"),
            base16_chunk("76a91419c2f3ae0ca3b642bd3e49598b8da89f50c1416188ac")
        ),
        to_input
        (
            base16_hash("a1075db55d416d3ca199f55b6084e2115b9345e16c5cf302fc80e9d5fbf5d48d"),
            base16_chunk("48304602210086783ded73e961037e77d49d9deee4edc2b23136e9728d56e4491c80015c3a63022100fda4c0f21ea18de29edbce57f7134d613e044ee150a89e2e64700de2d4e83d4e2103bd85685d03d111699b15d046319febe77f8de5286e9e512703cdee1bf3be3792"),
            base16_chunk("76a914d9317c66f54ff0a152ec50b1d19c25be50c8e15988ac")
        )
    },
    chain::outputs
    {
        { 0u, chain::script{ base16_chunk("51203e9fce73d4e77a4809908e3c3a2e54ee147b9312dc5044a193d1fc85de46e3c1"), false } }
    },
    0u
};

// Block 10 of the simple send alone.
static chain::block simple_block() NOEXCEPT
{
    const chain::header header{ 1u, test::block9_hash, {}, 1u, 2u, 3u };
    return { header, { simple_send } };
}

/// Silent payments enabled from genesis,
/// simple send confirmed in block 10 and indexed.
struct sparrow_silent_setup_fixture
  : electrum_setup_fixture
{
    inline sparrow_silent_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            const auto block = simple_block();
            const auto hash = simple_send.hash(false);
            const database::context ctx{ 0, 10, 0 };
            return test::setup_ten_block_store(query)
                && query.set(block, ctx, {}, false, false)
                && query.push_confirmed(query.to_header(block.hash()), true)
                && query.set_silent(query.to_tx(hash), simple_send);
        }, true, [](configuration& config)
        {
            config.node.silent_start_height = 0;
            config.database.initialize(config.bitcoin, false, true, true, 0);
        }, service::sparrow)
    {
    }
};

BC_FIXTURE_TEST_SUITE(sparrow_silent_tests, sparrow_silent_setup_fixture)

BC_AUTO_TEST_CASE(sparrow__server_features__indexed__silent_payments)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":902,"method":"server.features","params":[]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto& result = response.at("result").as_object();
    REQUIRE_NO_THROW_TRUE(result.at("silent_payments").is_array());

    const auto& versions = result.at("silent_payments").as_array();
    BC_REQUIRE_EQUAL(versions.size(), one);
    BC_REQUIRE_EQUAL(versions.at(0).as_int64(), server::protocol_sparrow::silent_payments_version);
    BC_REQUIRE_EQUAL(result.at("server_version").as_string(), "server_name");
}

BC_AUTO_TEST_CASE(sparrow__blockchain_silentpayments_subscribe__indexed__result_then_history)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":908,"method":"blockchain.silentpayments.subscribe","params":["0f694e068028a717f8af6b9411f9a133dd3565258714cc226594b34db90c1f2c","025cc9856d6f8375350e123978daac200c260cb5b5ae83106cab90484dcd8fcf36"]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());

    const auto& result = response.at("result").as_object();
    BC_REQUIRE_EQUAL(result.at("address").as_string(), "sp1qqgste7k9hx0qftg6qmwlkqtwuy6cycyavzmzj85c6qdfhjdpdjtdgqjuexzk6murw56suy3e0rd2cgqvycxttddwsvgxe2usfpxumr70xc9pkqwv");
    BC_REQUIRE_EQUAL(result.at("start_height").to_number<uint64_t>(), 0u);
    BC_REQUIRE_EQUAL(result.at("labels").as_array().size(), 1u);

    const auto notification = receive();
    REQUIRE_NO_THROW_TRUE(notification.at("method").is_string());
    BC_REQUIRE_EQUAL(notification.at("method").as_string(), "blockchain.silentpayments.subscribe");

    const auto& params = notification.at("params").as_array();
    BC_REQUIRE_EQUAL(params.size(), 3u);
    BC_REQUIRE_EQUAL(params.at(0).as_object().at("address").as_string(), result.at("address").as_string());
    BC_REQUIRE_EQUAL(params.at(1).to_number<double>(), 1.0);

    const auto& history = params.at(2).as_array();
    BC_REQUIRE_EQUAL(history.size(), 1u);

    const auto& entry = history.at(0).as_object();
    BC_REQUIRE_EQUAL(entry.at("height").to_number<uint64_t>(), 10u);
    BC_REQUIRE_EQUAL(entry.at("tx_hash").as_string(), encode_hash(simple_send.hash(false)));
    BC_REQUIRE_EQUAL(entry.at("tweak_key").as_string(), "024ac253c216532e961988e2a8ce266a447c894c781e52ef6cee902361db960004");
}

BC_AUTO_TEST_CASE(sparrow__blockchain_silentpayments_subscribe__above_maximum_labels__invalid_args)
{
    config_.server.sparrow.maximum_labels = 1;
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto request = R"({"id":911,"method":"blockchain.silentpayments.subscribe","params":["0f694e068028a717f8af6b9411f9a133dd3565258714cc226594b34db90c1f2c","025cc9856d6f8375350e123978daac200c260cb5b5ae83106cab90484dcd8fcf36",0,[1,2]]})" "\n";
    BC_REQUIRE_EQUAL(get_error(request), invalid_args.value());
}

BC_AUTO_TEST_SUITE_END()

/// The simple send indexed at tx link 5, with every block's scan start mapped.
struct sparrow_silent_mapped_setup_fixture
  : electrum_setup_fixture
{
    inline sparrow_silent_mapped_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            const auto genesis = test::genesis.hash();
            return test::setup_ten_block_store(query)
                && query.set_silent(5, simple_send)
                && query.set_scan_start(query.to_header(genesis), 0)
                && query.set_scan_start(query.to_header(test::block1_hash), 0)
                && query.set_scan_start(query.to_header(test::block2_hash), 0)
                && query.set_scan_start(query.to_header(test::block3_hash), 0)
                && query.set_scan_start(query.to_header(test::block4_hash), 0)
                && query.set_scan_start(query.to_header(test::block5_hash), 1)
                && query.set_scan_start(query.to_header(test::block6_hash), 1)
                && query.set_scan_start(query.to_header(test::block7_hash), 1)
                && query.set_scan_start(query.to_header(test::block8_hash), 1)
                && query.set_scan_start(query.to_header(test::block9_hash), 1);
        }, true, [](configuration& config)
        {
            config.node.silent_start_height = 0;
            config.database.initialize(config.bitcoin, false, true, true, 0);
        }, service::sparrow)
    {
    }
};

BC_FIXTURE_TEST_SUITE(sparrow_silent_mapped_tests, sparrow_silent_mapped_setup_fixture)

BC_AUTO_TEST_CASE(sparrow__blockchain_silentpayments_subscribe__mapped_height_start__scans_from_start)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":908,"method":"blockchain.silentpayments.subscribe","params":["0f694e068028a717f8af6b9411f9a133dd3565258714cc226594b34db90c1f2c","025cc9856d6f8375350e123978daac200c260cb5b5ae83106cab90484dcd8fcf36",9]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    BC_REQUIRE_EQUAL(response.at("result").as_object().at("start_height").to_number<uint64_t>(), 9u);

    const auto notification = receive();
    const auto& params = notification.at("params").as_array();
    BC_REQUIRE_EQUAL(params.at(1).to_number<double>(), 1.0);
    BC_REQUIRE_EQUAL(params.at(2).as_array().size(), 0u);
}

BC_AUTO_TEST_CASE(sparrow__blockchain_silentpayments_subscribe__height_start_below_row__scans_row)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":908,"method":"blockchain.silentpayments.subscribe","params":["0f694e068028a717f8af6b9411f9a133dd3565258714cc226594b34db90c1f2c","025cc9856d6f8375350e123978daac200c260cb5b5ae83106cab90484dcd8fcf36",4]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto notification = receive();
    const auto& params = notification.at("params").as_array();
    BC_REQUIRE_EQUAL(params.at(2).as_array().size(), 1u);
}

BC_AUTO_TEST_CASE(sparrow__blockchain_silentpayments_subscribe__time_start__scans_from_mtp_floor)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":908,"method":"blockchain.silentpayments.subscribe","params":["0f694e068028a717f8af6b9411f9a133dd3565258714cc226594b34db90c1f2c","025cc9856d6f8375350e123978daac200c260cb5b5ae83106cab90484dcd8fcf36",1231470988]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto notification = receive();
    const auto& params = notification.at("params").as_array();
    BC_REQUIRE_EQUAL(params.at(2).as_array().size(), 0u);
}

BC_AUTO_TEST_SUITE_END()

// The simple send as 2001 distinct txs.
static chain::transactions simple_sends() NOEXCEPT
{
    chain::transactions txs(2001);
    std::generate(txs.begin(), txs.end(), [locktime = 0u]() mutable NOEXCEPT
    {
        const auto inputs = simple_send.inputs_ptr();
        const auto outputs = simple_send.outputs_ptr();
        return chain::transaction{ 2u, inputs, outputs, locktime++ };
    });

    return txs;
}

// The simple sends confirmed in block 10 and indexed.
static bool confirm_simple_sends(test::query_t& query) NOEXCEPT
{
    const auto txs = simple_sends();
    const auto header = simple_block().header();
    const chain::block block{ header, chain::transactions{ txs } };
    const database::context ctx{ 0, 10, 0 };
    return query.set(block, ctx, {}, false, false)
        && query.push_confirmed(query.to_header(block.hash()), true)
        && std::all_of(txs.begin(), txs.end(), [&](const auto& tx)
        {
            const auto link = query.to_tx(tx.hash(false));
            return query.set_silent(link, simple_send);
        });
}

// Silent payments from genesis, with a backlog that does not admit two pages.
static void configure_paged(configuration& config) NOEXCEPT
{
    config.node.silent_start_height = 0;
    config.database.initialize(config.bitcoin, false, true, true, 0);
    config.server.sparrow.maximum_backlog = 256 * network::kilobyte;
}

/// Simple sends confirmed in block 10 and indexed, with a backlog that does not
/// admit two pages.
struct sparrow_silent_paged_setup_fixture
  : electrum_setup_fixture
{
    inline sparrow_silent_paged_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query)
                && confirm_simple_sends(query);
        }, true, configure_paged, service::sparrow)
    {
    }
};

/// Nothing indexed, with a backlog that does not admit two pages.
struct sparrow_silent_later_setup_fixture
  : electrum_setup_fixture
{
    inline sparrow_silent_later_setup_fixture()
      : electrum_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, true, configure_paged, service::sparrow)
    {
    }
};

BC_FIXTURE_TEST_SUITE(sparrow_silent_paged_tests, sparrow_silent_paged_setup_fixture)

BC_AUTO_TEST_CASE(sparrow__blockchain_silentpayments_subscribe__history_above_backlog__all_pages)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":908,"method":"blockchain.silentpayments.subscribe","params":["0f694e068028a717f8af6b9411f9a133dd3565258714cc226594b34db90c1f2c","025cc9856d6f8375350e123978daac200c260cb5b5ae83106cab90484dcd8fcf36"]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto notification1 = receive();
    const auto notification2 = receive();
    const auto notification3 = receive();
    BC_REQUIRE(notification1.is_object());
    BC_REQUIRE(notification2.is_object());
    BC_REQUIRE(notification3.is_object());

    const auto& params1 = notification1.at("params").as_array();
    const auto& params2 = notification2.at("params").as_array();
    const auto& params3 = notification3.at("params").as_array();
    BC_REQUIRE_EQUAL(params1.at(1).to_number<double>(), 1000.0 / 2001.0);
    BC_REQUIRE_EQUAL(params2.at(1).to_number<double>(), 2000.0 / 2001.0);
    BC_REQUIRE_EQUAL(params3.at(1).to_number<double>(), 1.0);
    BC_REQUIRE_EQUAL(params1.at(2).as_array().size(), 1000u);
    BC_REQUIRE_EQUAL(params2.at(2).as_array().size(), 1000u);
    BC_REQUIRE_EQUAL(params3.at(2).as_array().size(), 1u);
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(sparrow_silent_later_tests, sparrow_silent_later_setup_fixture)

BC_AUTO_TEST_CASE(sparrow__blockchain_silentpayments_subscribe__later_scan_above_backlog__all_pages)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":909,"method":"blockchain.silentpayments.subscribe","params":["0f694e068028a717f8af6b9411f9a133dd3565258714cc226594b34db90c1f2c","025cc9856d6f8375350e123978daac200c260cb5b5ae83106cab90484dcd8fcf36"]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));

    const auto initial = receive();
    BC_REQUIRE(initial.is_object());
    BC_REQUIRE(confirm_simple_sends(query_));
    notify(node::chases::organized{ query_.to_header(simple_block().hash()).value });

    const auto notification1 = receive();
    const auto notification2 = receive();
    const auto notification3 = receive();
    BC_REQUIRE(notification1.is_object());
    BC_REQUIRE(notification2.is_object());
    BC_REQUIRE(notification3.is_object());

    const auto& params0 = initial.at("params").as_array();
    const auto& params1 = notification1.at("params").as_array();
    const auto& params2 = notification2.at("params").as_array();
    const auto& params3 = notification3.at("params").as_array();
    BC_REQUIRE_EQUAL(params0.at(1).to_number<double>(), 1.0);
    BC_REQUIRE_EQUAL(params0.at(2).as_array().size(), 0u);
    BC_REQUIRE_EQUAL(params1.at(1).to_number<double>(), 1000.0 / 2001.0);
    BC_REQUIRE_EQUAL(params2.at(1).to_number<double>(), 2000.0 / 2001.0);
    BC_REQUIRE_EQUAL(params3.at(1).to_number<double>(), 1.0);
    BC_REQUIRE_EQUAL(params1.at(2).as_array().size(), 1000u);
    BC_REQUIRE_EQUAL(params2.at(2).as_array().size(), 1000u);
    BC_REQUIRE_EQUAL(params3.at(2).as_array().size(), 1u);
}

BC_AUTO_TEST_SUITE_END()

// electrum does not serve the sparrow interface

BC_FIXTURE_TEST_SUITE(sparrow_electrum_tests, electrum_ten_block_setup_fixture)

BC_AUTO_TEST_CASE(electrum__blockchain_block_stats__not_sparrow__method_not_found)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto result = get_error(R"({"id":906,"method":"blockchain.block.stats","params":[5]})" "\n");
    BC_REQUIRE_EQUAL(result, not_implemented.value());
}

BC_AUTO_TEST_CASE(electrum__server_features__not_sparrow__no_silent_payments)
{
    BC_REQUIRE(handshake(electrum::version::v1_4));

    const auto response = get(R"({"id":907,"method":"server.features","params":[]})" "\n");
    BC_REQUIRE_MESSAGE(response.is_object() && response.as_object().contains("result"), serialize(response));
    REQUIRE_NO_THROW_TRUE(response.at("result").is_object());
    BC_REQUIRE(!response.at("result").as_object().contains("silent_payments"));
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(sparrow_transport_tests, sparrow_ten_block_setup_fixture)

BC_AUTO_TEST_CASE(sparrow__post__handshake__negotiated)
{
    BC_REQUIRE(post_handshake(electrum::version::v1_4));
}

BC_AUTO_TEST_CASE(sparrow__post__origin__access_control)
{
    const auto response = post_response(R"({"id":711,"method":"server.version","params":["test","1.4"]})", "http://example.com");
    BC_REQUIRE_EQUAL(response.result(), rpc_client::status::ok);
    BC_REQUIRE_EQUAL(response[network::http::field::access_control_allow_origin], "http://example.com");
}

BC_AUTO_TEST_CASE(sparrow__ws__handshake__negotiated)
{
    BC_REQUIRE(!ws_upgrade());
    BC_REQUIRE(ws_handshake(electrum::version::v1_4));
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(sparrow_scoped_credential_tests, sparrow_scoped_credential_setup_fixture)

BC_AUTO_TEST_CASE(sparrow__post__scoped_credential_unlisted_method__forbidden)
{
    const auto response = post_authorized(R"({"id":900,"method":"server.version","params":["test","1.4"]})", ELECTRUM_TEST_USERNAME, ELECTRUM_TEST_PASSWORD);
    REQUIRE_NO_THROW_TRUE(response.at("result").is_array());

    const auto status = post_status_authorized(R"({"id":901,"method":"server.banner","params":[]})", ELECTRUM_TEST_USERNAME, ELECTRUM_TEST_PASSWORD);
    BC_REQUIRE_EQUAL(status, rpc_client::status::forbidden);
}

BC_AUTO_TEST_CASE(sparrow__tcp__credentials_configured__unauthorized)
{
    const auto response = get(R"({"id":903,"method":"server.version","params":["test","1.4"]})" "\n");
    REQUIRE_NO_THROW_TRUE(response.at("error").as_object().at("code").is_int64());
    BC_REQUIRE_EQUAL(response.at("error").as_object().at("code").as_int64(), code{ network::error::unauthorized }.value());
    REQUIRE_NO_THROW_TRUE(receive().at("dropped").as_bool());
}

BC_AUTO_TEST_SUITE_END()

BC_FIXTURE_TEST_SUITE(sparrow_required_version_tests, sparrow_required_version_setup_fixture)

BC_AUTO_TEST_CASE(sparrow__handshake_timeout__required_no_version__dropped)
{
    REQUIRE_NO_THROW_TRUE(receive().at("dropped").as_bool());
}

BC_AUTO_TEST_CASE(sparrow__server_version__required_non_version_opener__bad_request_dropped)
{
    const auto code = get_error(R"({"id":1,"method":"server.ping","params":[]})" "\n");
    BC_REQUIRE_EQUAL(code, bad_request.value());
    REQUIRE_NO_THROW_TRUE(receive().at("dropped").as_bool());
}

BC_AUTO_TEST_SUITE_END()
