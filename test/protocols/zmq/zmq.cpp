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
#include "zmq_setup_fixture.hpp"

using namespace system;
using zmtp_stream = network::zmtp::stream;
using zmq_protocol = protocol_zmq;
using peer_socket = network::io::socket;

// Test infrastructure (synchronous ZMTP subscriber peer).
// ----------------------------------------------------------------------------

static network::wire_tx::view::cptr to_tx(const data_chunk& data)
{
    using view = network::wire_tx::view;
    return emplace_shared<const view>(data_chunk{ data }, false, true);
}

static network::wire_block::view::cptr to_block(const data_chunk& data)
{
    using view = network::wire_block::view;
    return emplace_shared<const view>(data_chunk{ data }, true);
}

// Build a command frame with the given name and trailing content.
static data_chunk command(const std::string& name, const data_chunk& content)
{
    data_chunk body{};
    const auto size = possible_narrow_cast<uint8_t>(name.size());
    body.push_back(size);
    body.insert(body.end(), name.begin(), name.end());
    body.insert(body.end(), content.begin(), content.end());
    return zmtp_stream::frame_encode(body, true, false);
}

// Build a READY command advertising the given socket type.
static data_chunk ready(const std::string& type)
{
    const std::string key{ "Socket-Type" };
    const auto key_size = possible_narrow_cast<uint8_t>(key.size());
    const auto type_size = possible_narrow_cast<uint32_t>(type.size());
    const auto value_size = to_big_endian(type_size);

    data_chunk meta{};
    meta.push_back(key_size);
    meta.insert(meta.end(), key.begin(), key.end());
    meta.insert(meta.end(), value_size.begin(), value_size.end());
    meta.insert(meta.end(), type.begin(), type.end());
    return command("READY", meta);
}

// Synchronously write the whole buffer to the peer socket.
static void peer_write(peer_socket& peer, const data_chunk& data)
{
    const network::io::const_buffer out{ data.data(), data.size() };
    test::write(peer, out);
}

// Synchronously read one frame (flags and body) from the peer socket.
static void peer_read_frame(peer_socket& peer, uint8_t& flags,
    data_chunk& body)
{
    uint8_t head{};
    const network::io::mutable_buffer in{ &head, sizeof(head) };
    test::read(peer, in);
    flags = head;

    size_t length{};
    if (is_zero(flags & zmtp_stream::flag_long))
    {
        uint8_t size{};
        const network::io::mutable_buffer one{ &size, sizeof(size) };
        test::read(peer, one);
        length = size;
    }
    else
    {
        data_array<sizeof(uint64_t)> size{};
        const network::io::mutable_buffer eight{ size.data(), size.size() };
        test::read(peer, eight);
        length = possible_narrow_cast<size_t>(from_big_endian<uint64_t>(size));
    }

    body.assign(length, 0x00);
    if (body.empty())
        return;

    const network::io::mutable_buffer rest{ body.data(), body.size() };
    test::read(peer, rest);
}

// Synchronously read one whole (multipart) message from the peer socket.
static data_stack peer_read_message(peer_socket& peer)
{
    data_stack parts{};
    auto more = true;
    while (more)
    {
        uint8_t flags{};
        data_chunk body{};
        peer_read_frame(peer, flags, body);
        parts.push_back(body);
        more = !is_zero(flags & zmtp_stream::flag_more);
    }

    return parts;
}

// Synchronously read to require that the server has closed the connection.
static void peer_read_closed(peer_socket& peer)
{
    uint8_t byte{};
    network::code ec{};
    const network::io::mutable_buffer in{ &byte, sizeof(byte) };
    network::io::read(peer, in, ec);
    BC_REQUIRE(ec);
}

// Synchronously perform the peer (SUB) side of the ZMTP handshake.
static void peer_handshake(peer_socket& peer)
{
    peer_write(peer, zmtp_stream::make_greeting(false, false));

    data_chunk theirs(zmtp_stream::greeting_size, 0x00);
    const network::io::mutable_buffer in{ theirs.data(), theirs.size() };
    test::read(peer, in);
    uint8_t minor{};
    bool curve{};
    bool as_server{};
    BC_REQUIRE(zmtp_stream::parse_greeting(theirs, minor, curve, as_server));

    peer_write(peer, ready("SUB"));
    uint8_t flags{};
    data_chunk body{};
    peer_read_frame(peer, flags, body);
    BC_REQUIRE(!is_zero(flags & zmtp_stream::flag_command));
}

// Subscribe to a topic (3.1 command dialect).
static void peer_subscribe(peer_socket& peer, std::string_view topic)
{
    peer_write(peer, command("SUBSCRIBE", { topic.begin(), topic.end() }));
}

// Cancel a topic subscription (3.1 command dialect).
static void peer_cancel(peer_socket& peer, std::string_view topic)
{
    peer_write(peer, command("CANCEL", { topic.begin(), topic.end() }));
}

// Send PING and require echoed PONG, proving all prior frames consumed by
// server (stream is ordered).
static void peer_ping_pong(peer_socket& peer)
{
    const auto context_bytes = base16_chunk("0011223344556677");
    data_chunk ping{ 0x00, 0x00 };
    ping.insert(ping.end(), context_bytes.begin(), context_bytes.end());
    peer_write(peer, command("PING", ping));

    uint8_t flags{};
    data_chunk body{};
    peer_read_frame(peer, flags, body);
    BC_REQUIRE(!is_zero(flags & zmtp_stream::flag_command));

    std::string name{};
    std::span<const uint8_t> echo{};
    const std::span<const uint8_t> frame{ body };
    BC_REQUIRE(zmtp_stream::command_name(name, echo, frame));
    BC_REQUIRE_EQUAL(name, "PONG");
}

// CURVE peer (synchronous, driven by a client cipher).
// ----------------------------------------------------------------------------

using zmtp_cipher = network::zmtp::cipher;

// Synchronously perform the peer (SUB) side of the CURVE handshake.
static void peer_curve_handshake(peer_socket& peer, zmtp_cipher& client)
{
    peer_write(peer, zmtp_stream::make_greeting(false, true));
    data_chunk theirs(zmtp_stream::greeting_size, 0x00);
    const network::io::mutable_buffer in{ theirs.data(), theirs.size() };
    test::read(peer, in);

    uint8_t minor{};
    bool curve{};
    bool as_server{};
    BC_REQUIRE(zmtp_stream::parse_greeting(theirs, minor, curve, as_server));
    BC_REQUIRE(curve);
    BC_REQUIRE(as_server);

    data_chunk hello{};
    BC_REQUIRE(client.hello(hello));
    peer_write(peer, zmtp_stream::frame_encode(hello, true, false));

    uint8_t flags{};
    data_chunk welcome{};
    peer_read_frame(peer, flags, welcome);
    BC_REQUIRE(!is_zero(flags & zmtp_stream::flag_command));

    data_chunk initiate{};
    const auto metadata = zmtp_stream::make_property("Socket-Type", "SUB");
    BC_REQUIRE(client.initiate(initiate, welcome, metadata));
    peer_write(peer, zmtp_stream::frame_encode(initiate, true, false));

    data_chunk ready{};
    peer_read_frame(peer, flags, ready);
    BC_REQUIRE(!is_zero(flags & zmtp_stream::flag_command));

    data_chunk peer_metadata{};
    BC_REQUIRE(client.complete(peer_metadata, ready));

    std::string type{};
    BC_REQUIRE(zmtp_stream::ready_socket_type(type, peer_metadata));
    BC_REQUIRE_EQUAL(type, "PUB");
}

// Box and send a SUBSCRIBE command (3.1 dialect) for the topic.
static void peer_curve_subscribe(peer_socket& peer, zmtp_cipher& client,
    std::string_view topic)
{
    const std::string name{ "SUBSCRIBE" };
    data_chunk body{};
    body.push_back(possible_narrow_cast<uint8_t>(name.size()));
    body.insert(body.end(), name.begin(), name.end());
    body.insert(body.end(), topic.begin(), topic.end());

    data_chunk message{};
    BC_REQUIRE(client.encode(message, zmtp_cipher::payload_command, body));
    peer_write(peer, zmtp_stream::frame_encode(message, false, false));
}

// Synchronously read and unbox one whole multipart message.
static data_stack peer_curve_read_message(peer_socket& peer,
    zmtp_cipher& client)
{
    data_stack parts{};
    auto more = true;
    while (more)
    {
        uint8_t flags{};
        data_chunk message{};
        peer_read_frame(peer, flags, message);

        uint8_t payload{};
        data_chunk body{};
        BC_REQUIRE(client.decode(payload, body, message));
        parts.push_back(body);
        more = !is_zero(payload & zmtp_cipher::payload_more);
    }

    return parts;
}

// Construct a CURVE client for the fixture server (bob) as alice (rfc7748).
static zmtp_cipher curve_client()
{
    const auto alice_secret = base16_array(
        "77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a");
    const auto alice_public = base16_array(
        "8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a");
    const auto bob_public = base16_array(
        "de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f");
    return { alice_secret, alice_public, bob_public };
}

// Send boxed PING and require boxed PONG, proving all prior frames consumed by
// server (stream is ordered).
static void peer_curve_ping_pong(peer_socket& peer, zmtp_cipher& client)
{
    const std::string name{ "PING" };
    data_chunk body{};
    body.push_back(possible_narrow_cast<uint8_t>(name.size()));
    body.insert(body.end(), name.begin(), name.end());
    const auto ping = base16_chunk("00000011223344556677");
    body.insert(body.end(), ping.begin(), ping.end());

    data_chunk message{};
    BC_REQUIRE(client.encode(message, zmtp_cipher::payload_command, body));
    peer_write(peer, zmtp_stream::frame_encode(message, false, false));

    uint8_t flags{};
    data_chunk pong{};
    peer_read_frame(peer, flags, pong);

    uint8_t payload{};
    data_chunk reply{};
    BC_REQUIRE(client.decode(payload, reply, pong));
    BC_REQUIRE(!is_zero(payload & zmtp_cipher::payload_command));

    std::string echo_name{};
    std::span<const uint8_t> echo{};
    const std::span<const uint8_t> frame{ reply };
    BC_REQUIRE(zmtp_stream::command_name(echo_name, echo, frame));
    BC_REQUIRE_EQUAL(echo_name, "PONG");
}

// Synchronously attempt CURVE handshake, returning frame following INITIATE
// (READY if authorized, otherwise ERROR).
static data_chunk peer_curve_initiate(peer_socket& peer, zmtp_cipher& client)
{
    peer_write(peer, zmtp_stream::make_greeting(false, true));
    data_chunk theirs(zmtp_stream::greeting_size, 0x00);
    const network::io::mutable_buffer in{ theirs.data(), theirs.size() };
    test::read(peer, in);

    uint8_t minor{};
    bool curve{};
    bool as_server{};
    BC_REQUIRE(zmtp_stream::parse_greeting(theirs, minor, curve, as_server));

    data_chunk hello{};
    BC_REQUIRE(client.hello(hello));
    peer_write(peer, zmtp_stream::frame_encode(hello, true, false));

    uint8_t flags{};
    data_chunk welcome{};
    peer_read_frame(peer, flags, welcome);

    data_chunk initiate{};
    const auto metadata = zmtp_stream::make_property("Socket-Type", "SUB");
    BC_REQUIRE(client.initiate(initiate, welcome, metadata));
    peer_write(peer, zmtp_stream::frame_encode(initiate, true, false));

    data_chunk reply{};
    peer_read_frame(peer, flags, reply);
    BC_REQUIRE(!is_zero(flags & zmtp_stream::flag_command));
    return reply;
}

// Service (server with a subscribed peer).
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(zmq_tests, zmq_ten_block_setup_fixture)

BC_AUTO_TEST_CASE(zmq__handshake__v31_peer__ready)
{
    peer_handshake(socket_);
    peer_ping_pong(socket_);
}

BC_AUTO_TEST_CASE(zmq__hashblock__organized__reversed_hash_and_sequence)
{
    peer_handshake(socket_);
    peer_subscribe(socket_, "hashblock");
    peer_ping_pong(socket_);

    const auto link = query_.to_confirmed(1);
    const auto header = query_.get_header(link);
    BC_REQUIRE(header);
    const auto expected = to_chunk(reverse_copy(header->hash()));

    notify(node::chases::organized{ link });
    const auto first = peer_read_message(socket_);
    BC_REQUIRE_EQUAL(first.size(), 3u);
    BC_REQUIRE_EQUAL(first.at(0), to_chunk(std::string{ "hashblock" }));
    BC_REQUIRE_EQUAL(first.at(1), expected);
    BC_REQUIRE_EQUAL(first.at(2), base16_chunk("00000000"));

    // The per-topic sequence increments after each publication.
    notify(node::chases::organized{ link });
    const auto second = peer_read_message(socket_);
    BC_REQUIRE_EQUAL(second.size(), 3u);
    BC_REQUIRE_EQUAL(second.at(2), base16_chunk("01000000"));
}

BC_AUTO_TEST_CASE(zmq__rawtx__wire_tx__wire_transaction_and_sequence)
{
    peer_handshake(socket_);
    peer_subscribe(socket_, "rawtx");
    peer_ping_pong(socket_);

    const auto expected = test::block1.transactions_ptr()->front()->to_data(true);
    broadcast(emplace_shared<const network::wire_tx>(to_tx(expected)));
    const auto first = peer_read_message(socket_);
    BC_REQUIRE_EQUAL(first.size(), 3u);
    BC_REQUIRE_EQUAL(first.at(0), to_chunk("rawtx"));
    BC_REQUIRE_EQUAL(first.at(1), expected);
    BC_REQUIRE_EQUAL(first.at(2), base16_chunk("00000000"));

    broadcast(emplace_shared<const network::wire_tx>(to_tx(expected)));
    const auto second = peer_read_message(socket_);
    BC_REQUIRE_EQUAL(second.size(), 3u);
    BC_REQUIRE_EQUAL(second.at(2), base16_chunk("01000000"));
}

BC_AUTO_TEST_CASE(zmq__rawblock__wire_block__wire_block_and_sequence)
{
    peer_handshake(socket_);
    peer_subscribe(socket_, "rawblock");
    peer_ping_pong(socket_);

    const auto expected = test::block1.to_data(true);
    broadcast(emplace_shared<const network::wire_block>(to_block(expected), true));
    const auto first = peer_read_message(socket_);
    BC_REQUIRE_EQUAL(first.size(), 3u);
    BC_REQUIRE_EQUAL(first.at(0), to_chunk("rawblock"));
    BC_REQUIRE_EQUAL(first.at(1), expected);
    BC_REQUIRE_EQUAL(first.at(2), base16_chunk("00000000"));

    broadcast(emplace_shared<const network::wire_block>(to_block(expected), true));
    const auto second = peer_read_message(socket_);
    BC_REQUIRE_EQUAL(second.size(), 3u);
    BC_REQUIRE_EQUAL(second.at(2), base16_chunk("01000000"));
}

BC_AUTO_TEST_CASE(zmq__rawtx__wire_block_then_wire_tx__block_transactions_then_transaction)
{
    peer_handshake(socket_);
    peer_subscribe(socket_, "rawtx");
    peer_ping_pong(socket_);

    const auto expected = test::block1.transactions_ptr()->front()->to_data(true);
    broadcast(emplace_shared<const network::wire_block>(to_block(test::block1.to_data(true)), true));
    broadcast(emplace_shared<const network::wire_tx>(to_tx(expected)));
    const auto first = peer_read_message(socket_);
    BC_REQUIRE_EQUAL(first.size(), 3u);
    BC_REQUIRE_EQUAL(first.at(0), to_chunk("rawtx"));
    BC_REQUIRE_EQUAL(first.at(1), expected);
    BC_REQUIRE_EQUAL(first.at(2), base16_chunk("00000000"));

    const auto second = peer_read_message(socket_);
    BC_REQUIRE_EQUAL(second.size(), 3u);
    BC_REQUIRE_EQUAL(second.at(0), to_chunk("rawtx"));
    BC_REQUIRE_EQUAL(second.at(2), base16_chunk("01000000"));
}

BC_AUTO_TEST_CASE(zmq__rawblock__reorganized_wire_block__not_published)
{
    peer_handshake(socket_);
    peer_subscribe(socket_, "raw");
    peer_ping_pong(socket_);

    const auto expected = test::block1.to_data(true);
    broadcast(emplace_shared<const network::wire_block>(to_block(expected), false));
    broadcast(emplace_shared<const network::wire_block>(to_block(expected), true));
    BC_REQUIRE_EQUAL(peer_read_message(socket_).at(0), to_chunk("rawtx"));
    BC_REQUIRE_EQUAL(peer_read_message(socket_).at(0), to_chunk("rawtx"));
    BC_REQUIRE_EQUAL(peer_read_message(socket_).at(0), to_chunk("rawblock"));
}

BC_AUTO_TEST_CASE(zmq__subscribe__rawtx__wire_tx_and_block_demanded)
{
    peer_handshake(socket_);
    peer_subscribe(socket_, "rawtx");
    peer_ping_pong(socket_);
    BC_REQUIRE(wire_tx_demanded());
    BC_REQUIRE(wire_block_demanded());
}

BC_AUTO_TEST_CASE(zmq__subscribe__rawblock__wire_block_demanded)
{
    peer_handshake(socket_);
    peer_subscribe(socket_, "rawblock");
    peer_ping_pong(socket_);
    BC_REQUIRE(!wire_tx_demanded());
    BC_REQUIRE(wire_block_demanded());
}

BC_AUTO_TEST_CASE(zmq__subscribe__raw_prefix__wire_demanded)
{
    BC_REQUIRE(!wire_tx_demanded());
    BC_REQUIRE(!wire_block_demanded());

    peer_handshake(socket_);
    peer_subscribe(socket_, "raw");
    peer_ping_pong(socket_);
    BC_REQUIRE(wire_tx_demanded());
    BC_REQUIRE(wire_block_demanded());

    peer_cancel(socket_, "raw");
    peer_ping_pong(socket_);
    BC_REQUIRE(!wire_tx_demanded());
    BC_REQUIRE(!wire_block_demanded());
}

BC_AUTO_TEST_CASE(zmq__subscribe__hash_prefix__wire_undemanded)
{
    peer_handshake(socket_);
    peer_subscribe(socket_, "hash");
    peer_ping_pong(socket_);
    BC_REQUIRE(!wire_tx_demanded());
    BC_REQUIRE(!wire_block_demanded());
}

BC_AUTO_TEST_CASE(zmq__subscribe__overlapping_prefixes_cancel_longer__wire_tx_demanded)
{
    peer_handshake(socket_);
    peer_subscribe(socket_, "raw");
    peer_subscribe(socket_, "rawtx");
    peer_cancel(socket_, "rawtx");
    peer_ping_pong(socket_);
    BC_REQUIRE(wire_tx_demanded());
    BC_REQUIRE(wire_block_demanded());
}

BC_AUTO_TEST_CASE(zmq__subscribe__overlapping_prefixes_cancel_shorter__wire_tx_demanded)
{
    peer_handshake(socket_);
    peer_subscribe(socket_, "raw");
    peer_subscribe(socket_, "rawtx");
    peer_cancel(socket_, "raw");
    peer_ping_pong(socket_);
    BC_REQUIRE(wire_tx_demanded());
    BC_REQUIRE(wire_block_demanded());
}

BC_AUTO_TEST_CASE(zmq__subscribe__cancel_unsubscribed_prefix__wire_tx_demanded)
{
    peer_handshake(socket_);
    peer_subscribe(socket_, "rawtx");
    peer_cancel(socket_, "raw");
    peer_ping_pong(socket_);
    BC_REQUIRE(wire_tx_demanded());
    BC_REQUIRE(wire_block_demanded());
}

BC_AUTO_TEST_CASE(zmq__hashtx__overlapping_prefixes_cancel_longer__published)
{
    peer_handshake(socket_);
    peer_subscribe(socket_, "hash");
    peer_subscribe(socket_, "hashtx");
    peer_cancel(socket_, "hashtx");
    peer_ping_pong(socket_);

    const auto hash = test::block1.transactions_ptr()->front()->hash(false);
    notify(node::chases::transaction{ query_.to_tx(hash).value });
    const auto message = peer_read_message(socket_);
    BC_REQUIRE_EQUAL(message.size(), 3u);
    BC_REQUIRE_EQUAL(message.at(0), to_chunk("hashtx"));
    BC_REQUIRE_EQUAL(message.at(1), to_chunk(reverse_copy(hash)));
}

BC_AUTO_TEST_CASE(zmq__sequence__organized__reversed_hash_and_connected_label)
{
    peer_handshake(socket_);
    peer_subscribe(socket_, "sequence");
    peer_ping_pong(socket_);

    const auto link = query_.to_confirmed(1);
    const auto header = query_.get_header(link);
    BC_REQUIRE(header);
    auto expected = to_chunk(reverse_copy(header->hash()));
    expected.push_back('C');

    notify(node::chases::organized{ link });
    const auto message = peer_read_message(socket_);
    BC_REQUIRE_EQUAL(message.size(), 3u);
    BC_REQUIRE_EQUAL(message.at(0), to_chunk("sequence"));
    BC_REQUIRE_EQUAL(message.at(1), expected);
}

BC_AUTO_TEST_CASE(zmq__subscribe__empty_prefix__all_topics_published)
{
    peer_handshake(socket_);
    peer_subscribe(socket_, "");
    peer_ping_pong(socket_);

    // The empty prefix matches every topic, published in this order.
    notify(node::chases::organized{ query_.to_confirmed(1) });
    broadcast(emplace_shared<const network::wire_block>(to_block(test::block1.to_data(true)), true));
    BC_REQUIRE_EQUAL(peer_read_message(socket_).at(0), to_chunk("hashtx"));
    BC_REQUIRE_EQUAL(peer_read_message(socket_).at(0), to_chunk("hashblock"));
    BC_REQUIRE_EQUAL(peer_read_message(socket_).at(0), to_chunk("sequence"));
    BC_REQUIRE_EQUAL(peer_read_message(socket_).at(0), to_chunk("rawtx"));
    BC_REQUIRE_EQUAL(peer_read_message(socket_).at(0), to_chunk("rawblock"));
}

BC_AUTO_TEST_CASE(zmq__sequence__reorganized__reversed_hash_and_disconnected_label)
{
    peer_handshake(socket_);
    peer_subscribe(socket_, "sequence");
    peer_ping_pong(socket_);

    const auto link = query_.to_confirmed(1);
    const auto header = query_.get_header(link);
    BC_REQUIRE(header);
    auto expected = to_chunk(reverse_copy(header->hash()));
    expected.push_back('D');

    notify(node::chases::reorganized{ link });
    const auto message = peer_read_message(socket_);
    BC_REQUIRE_EQUAL(message.size(), 3u);
    BC_REQUIRE_EQUAL(message.at(0), to_chunk("sequence"));
    BC_REQUIRE_EQUAL(message.at(1), expected);
}

BC_AUTO_TEST_CASE(zmq__maximum_subscriptions__third_subscription__channel_closed)
{
    peer_handshake(socket_);

    // The fixture limit is two, and there is no response to carry a reject.
    peer_subscribe(socket_, "hashtx");
    peer_subscribe(socket_, "rawtx");
    peer_subscribe(socket_, "hashblock");
    peer_read_closed(socket_);
}

BC_AUTO_TEST_CASE(zmq__maximum_subscriptions__cancel_unsubscribed_prefix__channel_closed)
{
    peer_handshake(socket_);
    peer_subscribe(socket_, "hashtx");
    peer_subscribe(socket_, "rawtx");
    peer_cancel(socket_, "hash");
    peer_subscribe(socket_, "hashblock");
    peer_read_closed(socket_);
}

BC_AUTO_TEST_CASE(zmq__maximum_subscriptions__cancelled__subscription_released)
{
    peer_handshake(socket_);

    // The fixture limit is two, and the cancels release both subscriptions.
    peer_subscribe(socket_, "hashtx");
    peer_subscribe(socket_, "rawtx");
    peer_cancel(socket_, "hashtx");
    peer_cancel(socket_, "rawtx");
    peer_subscribe(socket_, "hashblock");
    peer_ping_pong(socket_);

    // The cancelled topics precede hashblock but are no longer published.
    notify(node::chases::organized{ query_.to_confirmed(1) });
    const auto message = peer_read_message(socket_);
    BC_REQUIRE_EQUAL(message.size(), 3u);
    BC_REQUIRE_EQUAL(message.at(0), to_chunk("hashblock"));
}

BC_AUTO_TEST_CASE(zmq__hashtx__transaction__reversed_hash_and_sequence)
{
    peer_handshake(socket_);
    peer_subscribe(socket_, "hashtx");
    peer_ping_pong(socket_);

    const auto hash = test::block1.transactions_ptr()->front()->hash(false);
    notify(node::chases::transaction{ query_.to_tx(hash).value });
    const auto message = peer_read_message(socket_);
    BC_REQUIRE_EQUAL(message.size(), 3u);
    BC_REQUIRE_EQUAL(message.at(0), to_chunk("hashtx"));
    BC_REQUIRE_EQUAL(message.at(1), to_chunk(reverse_copy(hash)));
    BC_REQUIRE_EQUAL(message.at(2), base16_chunk("00000000"));
}

BC_AUTO_TEST_CASE(zmq__sequence__transaction__reversed_hash_and_accepted_label)
{
    peer_handshake(socket_);
    peer_subscribe(socket_, "sequence");
    peer_ping_pong(socket_);

    const auto hash = test::block1.transactions_ptr()->front()->hash(false);
    auto expected = to_chunk(reverse_copy(hash));
    expected.push_back('A');

    notify(node::chases::transaction{ query_.to_tx(hash).value });
    const auto message = peer_read_message(socket_);
    BC_REQUIRE_EQUAL(message.size(), 3u);
    BC_REQUIRE_EQUAL(message.at(0), to_chunk("sequence"));
    BC_REQUIRE_EQUAL(message.at(1).size(), 41u);
    BC_REQUIRE_EQUAL(data_chunk(message.at(1).begin(), std::next(message.at(1).begin(), 33)), expected);
    BC_REQUIRE_EQUAL(data_chunk(std::next(message.at(1).begin(), 33), message.at(1).end()), to_chunk(to_little_endian<uint64_t>(1)));
}

BC_AUTO_TEST_SUITE_END()

// CURVE mechanism.
// ----------------------------------------------------------------------------

BC_FIXTURE_TEST_SUITE(zmq_curve_tests, zmq_curve_ten_block_setup_fixture)

BC_AUTO_TEST_CASE(zmq_curve__handshake__alice_peer__ready)
{
    auto client = curve_client();
    peer_curve_handshake(socket_, client);
}

BC_AUTO_TEST_CASE(zmq_curve__handshake__null_peer__error_command)
{
    peer_write(socket_, zmtp_stream::make_greeting(false, false));
    data_chunk theirs(zmtp_stream::greeting_size, 0x00);
    const network::io::mutable_buffer in{ theirs.data(), theirs.size() };
    test::read(socket_, in);

    uint8_t minor{};
    bool curve{};
    bool as_server{};
    BC_REQUIRE(zmtp_stream::parse_greeting(theirs, minor, curve, as_server));
    BC_REQUIRE(curve);

    uint8_t flags{};
    data_chunk body{};
    peer_read_frame(socket_, flags, body);
    BC_REQUIRE(!is_zero(flags & zmtp_stream::flag_command));

    std::string name{};
    std::span<const uint8_t> reason{};
    const std::span<const uint8_t> frame{ body };
    BC_REQUIRE(zmtp_stream::command_name(name, reason, frame));
    BC_REQUIRE_EQUAL(name, "ERROR");
}

BC_AUTO_TEST_CASE(zmq_curve__hashblock__organized__boxed_notification)
{
    auto client = curve_client();
    peer_curve_handshake(socket_, client);
    peer_curve_subscribe(socket_, client, "hashblock");
    peer_curve_ping_pong(socket_, client);

    const auto link = query_.to_confirmed(1);
    const auto header = query_.get_header(link);
    BC_REQUIRE(header);
    notify(node::chases::organized{ link });

    const auto message = peer_curve_read_message(socket_, client);
    BC_REQUIRE_EQUAL(message.size(), 3u);
    BC_REQUIRE_EQUAL(message.at(0), to_chunk("hashblock"));
    BC_REQUIRE_EQUAL(message.at(1), to_chunk(reverse_copy(header->hash())));
    BC_REQUIRE_EQUAL(message.at(2), base16_chunk("00000000"));
}


BC_AUTO_TEST_CASE(zmq_curve__handshake__unauthorized_client__error_400)
{
    const zmtp_cipher::key secret{ 42 };
    zmtp_cipher::key public_key{};
    BC_REQUIRE(zmtp_cipher::to_public(public_key, secret));
    zmtp_cipher stranger{ secret, public_key, base16_array(ZMQ_CURVE_SERVER) };

    const auto reply = peer_curve_initiate(socket_, stranger);
    std::string name{};
    std::span<const uint8_t> reason{};
    const std::span<const uint8_t> frame{ reply };
    BC_REQUIRE(zmtp_stream::command_name(name, reason, frame));
    BC_REQUIRE_EQUAL(name, "ERROR");
    BC_REQUIRE_EQUAL(std::string(std::next(reason.begin()), reason.end()), "400");
}

BC_AUTO_TEST_SUITE_END()
