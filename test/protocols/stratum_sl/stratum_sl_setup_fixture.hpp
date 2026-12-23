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
#ifndef LIBBITCOIN_SERVER_TEST_PROTOCOLS_STRATUM_SL_STRATUM_SL_SETUP_FIXTURE
#define LIBBITCOIN_SERVER_TEST_PROTOCOLS_STRATUM_SL_STRATUM_SL_SETUP_FIXTURE

#include "../../test.hpp"
#include "../../mocks/blocks.hpp"
#include "../fixture/rpc_client.hpp"
#include "../fixture/rpc_setup_fixture.hpp"

#define STRATUM_SL_ENDPOINT "127.0.0.1"

/// The share difficulty of the fixtures, below that of the largest target.
constexpr double stratum_sl_minimum_difficulty = 1.0e-12;

struct stratum_sl_setup_fixture
  : rpc_setup_fixture
{
    DELETE_COPY_MOVE(stratum_sl_setup_fixture);

    using initializer = std::function<bool(test::query_t&)>;
    using configurator = std::function<void(configuration&)>;
    using register_request = network::messages::sl::register_request;
    using register_response = network::messages::sl::register_response;
    using mining_job = network::messages::sl::mining_job;
    using set_target = network::messages::sl::set_target;
    using submit_share = network::messages::sl::submit_share;
    using share_response = network::messages::sl::share_response;

    /// A registered session, its target and first job.
    struct started
    {
        register_response::cptr session;
        set_target::cptr target;
        mining_job::cptr job;
    };

    explicit stratum_sl_setup_fixture(const initializer& setup,
        const configurator& configure={});
    ~stratum_sl_setup_fixture();

    /// The address of a p2kh output of the fill, with the wallet's prefixes.
    static std::string address(uint8_t fill,
        system::chain::selection network=system::chain::selection::mainnet);

    // Upgrade the connection to websocket.
    network::code upgrade();

    // One message to each binary frame (read empty if dropped).
    void send(const system::data_chunk& stream);
    system::data_chunk receive();

    // Messages over tcp (read empty if dropped).
    void send_tcp(const system::data_chunk& stream);
    system::data_chunk receive_tcp();

    // The capnp stream of a message.
    template <class Message>
    static system::data_chunk to_stream(const Message& message)
    {
        const auto stream = network::messages::sl::serialize(message);
        BC_REQUIRE(stream);
        return *stream;
    }

    // The message of a capnp stream (null if another or invalid).
    template <class Message>
    static typename Message::cptr to_message(const system::data_chunk& stream)
    {
        using namespace network::messages::sl;
        const system::capnp::message message{ stream };
        const auto envelope = message.root();
        if (!message ||
            envelope.get<uint16_t>(discriminant) != Message::identifier)
            return {};

        const auto out = Message::deserialize(envelope.get_struct(member));
        return message ? out : typename Message::cptr{};
    }

    // Send the message as a binary frame.
    template <class Message>
    void send_message(const Message& message)
    {
        send(to_stream(message));
    }

    // Receive the message (null if another or dropped).
    template <class Message>
    typename Message::cptr receive_message()
    {
        return to_message<Message>(receive());
    }

    // Upgrade and register the identity, receiving the response.
    register_response::cptr register_identity(const std::string& identity,
        uint64_t hash_rate=0);

    // Register the address of 0x01, receiving the response, target and job.
    started start();

    // A share of the first job with the nonce, a zero rolled extranonce (of
    // the closed size, otherwise of four bytes).
    static submit_share to_share(const started& session, uint32_t nonce,
        uint8_t share_id=0);

    // A serialized output of the value and script.
    static system::data_chunk to_output(uint64_t value,
        const system::data_chunk& script);

    // A serialized output of the value to a p2kh of the fill.
    static system::data_chunk to_payout(uint64_t value, uint8_t fill);

    // The coinbase (unwitnessed) a miner builds of the job and share.
    static system::data_chunk to_coinbase(const mining_job& job,
        const submit_share& share);

    // The nonce of the first job that meets the block target, and its hash.
    static std::pair<uint32_t, system::hash_digest> mine(
        const started& session);
    static std::pair<uint32_t, system::hash_digest> mine(
        const started& session, const submit_share& share);

    // Submit a tx to the pool.
    using rpc_setup_fixture::submit;

private:
    rpc_client client_{ io_ };
};

/// Mainnet ten block store, every share above the block target accepted.
struct stratum_sl_ten_block_setup_fixture
  : stratum_sl_setup_fixture
{
    inline stratum_sl_ten_block_setup_fixture()
      : stratum_sl_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        })
    {
    }
};

/// As ten block, with a currency window, so the node is not current.
struct stratum_sl_not_current_setup_fixture
  : stratum_sl_setup_fixture
{
    inline stratum_sl_not_current_setup_fixture()
      : stratum_sl_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.node.currency_window_minutes = 1;
        })
    {
    }
};

/// As ten block, with a one second share interval, so difficulty decays from
/// a start target below the maximum to the maximum.
struct stratum_sl_decay_setup_fixture
  : stratum_sl_setup_fixture
{
    inline stratum_sl_decay_setup_fixture()
      : stratum_sl_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.server.stratum_sl.share_interval_seconds = 1;
            config.server.stratum_sl.start_difficulty = 4.0e-10;
        })
    {
    }
};

/// As ten block, with a configured payout address.
struct stratum_sl_payout_setup_fixture
  : stratum_sl_setup_fixture
{
    inline stratum_sl_payout_setup_fixture()
      : stratum_sl_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.server.stratum_sl.payout_address_ = address(0x42);
        })
    {
    }
};

/// As ten block, with a minimum difficulty no share meets.
struct stratum_sl_difficult_setup_fixture
  : stratum_sl_setup_fixture
{
    inline stratum_sl_difficult_setup_fixture()
      : stratum_sl_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.server.stratum_sl.minimum_difficulty = 0.5;
        })
    {
    }
};

/// As ten block, with a one second authorize timeout.
struct stratum_sl_authorize_timeout_setup_fixture
  : stratum_sl_setup_fixture
{
    inline stratum_sl_authorize_timeout_setup_fixture()
      : stratum_sl_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.server.stratum_sl.authorize_timeout_seconds = 1;
        })
    {
    }
};

/// As ten block, the miner may add eight bytes of graffiti.
struct stratum_sl_graffiti_setup_fixture
  : stratum_sl_setup_fixture
{
    inline stratum_sl_graffiti_setup_fixture()
      : stratum_sl_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.server.stratum_sl.graffiti_budget = 8;
        })
    {
    }
};

/// As ten block, the miner allocates the reward to its outputs.
struct stratum_sl_miner_setup_fixture
  : stratum_sl_setup_fixture
{
    inline stratum_sl_miner_setup_fixture()
      : stratum_sl_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.server.stratum_sl.miner_outputs = 4;
        })
    {
    }
};

/// As ten block, signing signet solutions, so each rig has its own jobs.
struct stratum_sl_signed_setup_fixture
  : stratum_sl_setup_fixture
{
    inline stratum_sl_signed_setup_fixture()
      : stratum_sl_setup_fixture([](test::query_t& query)
        {
            return test::setup_ten_block_store(query);
        }, [](configuration& config)
        {
            config.server.signet.keys = { system::ec_secret{ 0x01 } };
        })
    {
    }
};

/// Store with a pooled transaction, so the template has a branch and fees.
struct stratum_sl_broadcast_setup_fixture
  : stratum_sl_setup_fixture
{
    inline stratum_sl_broadcast_setup_fixture()
      : stratum_sl_setup_fixture([](test::query_t& query)
        {
            return test::setup_broadcast_store(query);
        })
    {
    }
};

/// Regtest genesis store, where a share commonly meets the block target.
struct stratum_sl_regtest_setup_fixture
  : stratum_sl_setup_fixture
{
    inline stratum_sl_regtest_setup_fixture()
      : stratum_sl_setup_fixture([](test::query_t& query)
        {
            using namespace system::chain;
            const system::settings regtest{ selection::regtest };
            return query.initialize(regtest.genesis_block);
        }, [](configuration& config)
        {
            using namespace system::chain;
            config.bitcoin = system::settings{ selection::regtest };
            config.server.stratum_sl.payout_address_ =
                address(0x42, selection::regtest);
        })
    {
    }
};

/// As regtest, with a connection for another miner.
struct stratum_sl_two_miner_setup_fixture
  : stratum_sl_setup_fixture
{
    inline stratum_sl_two_miner_setup_fixture()
      : stratum_sl_setup_fixture([](test::query_t& query)
        {
            using namespace system::chain;
            const system::settings regtest{ selection::regtest };
            return query.initialize(regtest.genesis_block);
        }, [](configuration& config)
        {
            using namespace system::chain;
            config.bitcoin = system::settings{ selection::regtest };
            config.server.stratum_sl.connections = 2;
            config.server.stratum_sl.payout_address_ =
                address(0x42, selection::regtest);
        })
    {
        other_.connect(binding());
    }

    inline ~stratum_sl_two_miner_setup_fixture()
    {
        other_.close();
    }

    // Register the other miner, receiving its first job.
    inline mining_job::cptr start_other()
    {
        register_request request{};
        request.user_identity = "other";
        if (other_.upgrade())
            return {};

        other_.write_binary(to_stream(request));
        const auto response = other_.read_binary();
        const auto target = other_.read_binary();
        return to_message<mining_job>(other_.read_binary());
    }

private:
    rpc_client other_{ io_ };
};

/// Regtest genesis store, the miner adding graffiti and allocating the reward.
struct stratum_sl_open_regtest_setup_fixture
  : stratum_sl_setup_fixture
{
    inline stratum_sl_open_regtest_setup_fixture()
      : stratum_sl_setup_fixture([](test::query_t& query)
        {
            using namespace system::chain;
            const system::settings regtest{ selection::regtest };
            return query.initialize(regtest.genesis_block);
        }, [](configuration& config)
        {
            using namespace system::chain;
            config.bitcoin = system::settings{ selection::regtest };
            config.server.stratum_sl.payout_address_ =
                address(0x01, selection::regtest);
            config.server.stratum_sl.graffiti_budget = 8;
            config.server.stratum_sl.miner_outputs = 4;
        })
    {
    }
};

/// Regtest genesis store, open mode with a configured coinbase tag.
struct stratum_sl_tagged_open_regtest_setup_fixture
  : stratum_sl_setup_fixture
{
    inline stratum_sl_tagged_open_regtest_setup_fixture()
      : stratum_sl_setup_fixture([](test::query_t& query)
        {
            using namespace system::chain;
            const system::settings regtest{ selection::regtest };
            return query.initialize(regtest.genesis_block);
        }, [](configuration& config)
        {
            using namespace system::chain;
            config.bitcoin = system::settings{ selection::regtest };
            config.server.stratum_sl.payout_address_ =
                address(0x01, selection::regtest);
            config.server.stratum_sl.coinbase_tag = "/pool/";
            config.server.stratum_sl.graffiti_budget = 8;
            config.server.stratum_sl.miner_outputs = 4;
        })
    {
    }
};

#endif
