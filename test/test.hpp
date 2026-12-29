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
#ifndef LIBBITCOIN_SERVER_TEST_HPP
#define LIBBITCOIN_SERVER_TEST_HPP

#include <filesystem>
#include <format>
#include <future>
#include <bitcoin/server.hpp>

#define REQUIRE_NO_THROW_TRUE(expression) \
    BC_REQUIRE_NO_THROW(expression); \
    BC_REQUIRE(expression)

#define REQUIRE_NO_THROW_FALSE(expression) \
    BC_REQUIRE_NO_THROW(expression); \
    BC_REQUIRE(!expression)

#define TEST_NAME \
    ::bc::system::unit_test::session::instance().case_name()
#define TEST_DIRECTORY \
    test::directory
#define TEST_PATH \
    TEST_DIRECTORY + "/" + TEST_NAME

#ifdef HAVE_MSC
    BC_DISABLE_WARNING(NO_ARRAY_INDEXING)
    BC_DISABLE_WARNING(NO_GLOBAL_INIT_CALLS)
    BC_DISABLE_WARNING(NO_UNUSED_LOCAL_SMART_PTR)
    BC_DISABLE_WARNING(NO_DYNAMIC_ARRAY_INDEXING)
#endif

using namespace bc;
////using namespace bc::system;
////using namespace bc::network;
using namespace bc::server;

// Require success of a synchronous io call (the code is appended).
namespace libbitcoin {
namespace network {
namespace http {

// http status (printable by test assertions).
inline std::ostream& operator<<(std::ostream& stream, status value) NOEXCEPT
{
    BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
    stream << to_value(value);
    BC_POP_WARNING()
    return stream;
}

} // namespace http
} // namespace network
} // namespace libbitcoin

// Require success of a synchronous io call (the code is appended).
#define REQUIRE_SUCCESS(object, method, ...) \
{ \
    network::code require_ec{}; \
    (object).method(__VA_ARGS__ __VA_OPT__(,) require_ec); \
    BC_REQUIRE_EQUAL(require_ec, ::bc::network::error::success); \
}

namespace test {

// Blocking transfers of test peers (required to succeed).
template <typename Stream, typename Buffers>
inline size_t write(Stream& stream, const Buffers& buffers) NOEXCEPT
{
    network::code ec{};
    const auto size = network::io::write(stream, buffers, ec);
    BC_REQUIRE_EQUAL(ec, network::error::success);
    return size;
}

template <typename Stream, typename Buffers>
inline size_t read(Stream& stream, const Buffers& buffers) NOEXCEPT
{
    network::code ec{};
    const auto size = network::io::read(stream, buffers, ec);
    BC_REQUIRE_EQUAL(ec, network::error::success);
    return size;
}

// Blocking write of an http message (required to succeed).
template <typename Stream, typename Message>
inline void write_http(Stream& stream, Message&& message) NOEXCEPT
{
    network::code ec{};
    network::http::write(stream, std::forward<Message>(message), ec);
    BC_REQUIRE_EQUAL(ec, network::error::success);
}

// The response to a HEAD request through its header, and the text that follows
// it until close, the response to a closing GET of the same target.
template <typename Stream>
inline std::pair<std::string, std::string> get_head(Stream& stream,
    std::string_view target) NOEXCEPT
{
    namespace http = network::http;
    http::message<true, http::string_body> head{ http::verb::head, target, http::version_1_1 };
    head.set(http::field::host, "localhost");
    head.set(http::field::accept_encoding, "gzip");
    auto get = head;
    get.method(http::verb::get);
    get.keep_alive(false);
    write_http(stream, head);
    write_http(stream, get);

    constexpr std::string_view delimiter{ "\r\n\r\n" };

    // Larger than both responses, so the read ends at the close.
    std::string text(4096, '\0');
    network::code ec{};
    text.resize(network::io::read(stream, network::io::buffer(text), ec));
    BC_REQUIRE_EQUAL(ec, network::error::peer_disconnect);

    const auto size = text.find(delimiter) + delimiter.size();
    return { text.substr(0, size), text.substr(size) };
}

// The bytes of a buffer as text.
inline std::string to_string(const network::io::const_buffer& buffer) NOEXCEPT
{
    return { system::pointer_cast<const char>(buffer.data()), buffer.size() };
}

} // namespace test

namespace std {

// data_slice -> base16(data)
std::ostream& operator<<(std::ostream& stream,
    const system::data_slice& slice) NOEXCEPT;

// std::vector<Type> -> join(<<Type)
template <typename Type>
std::ostream& operator<<(std::ostream& stream,
    const std::vector<Type>& values) NOEXCEPT
{
    // Ok when testing serialize because only used for error message out.
    BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
    stream << system::serialize(values);
    BC_POP_WARNING()
    return stream;
}

// array<Type, Size> -> join(<<Type)
template <typename Type, size_t Size>
std::ostream& operator<<(std::ostream& stream,
    const std::array<Type, Size>& values) NOEXCEPT
{
    // Ok when testing serialize because only used for error message out.
    BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
    stream << system::serialize(values);
    BC_POP_WARNING()
    return stream;
}

} // namespace std

namespace test {

// Common directory for all test file creations.
// Subdirectories and/or files must be differentiated (i.e. by TEST_NAME).
// Total path length cannot exceed MAX_PATH in HAVE_WINDOWS builds.
extern const std::string directory;

bool clear(const std::filesystem::path& directory) NOEXCEPT;
bool folder(const std::filesystem::path& directory) NOEXCEPT;
bool create(const std::filesystem::path& file_path) NOEXCEPT;
bool exists(const std::filesystem::path& file_path) NOEXCEPT;
bool remove(const std::filesystem::path& file_path) NOEXCEPT;

/// Set explicit values, independent of the defaults.
void configure(server::configuration& out) NOEXCEPT;

/// Rebind default-port inbound and service bindings to ephemeral ports.
void ephemeral(server::configuration& out) NOEXCEPT;

struct directory_setup_fixture
{
    DELETE_COPY_MOVE(directory_setup_fixture);

    directory_setup_fixture() NOEXCEPT
    {
        BC_REQUIRE(clear(directory));
    }
    ~directory_setup_fixture() NOEXCEPT
    {
        BC_REQUIRE(clear(directory));
    }
};

/// A server node that retains its service acceptors, in order of creation.
class bound_server
  : public server::server_node
{
public:
    using server::server_node::server_node;

    /// The endpoint of the indexed service acceptor (requires run).
    network::io::endpoint binding(size_t index=zero) NOEXCEPT
    {
        std::promise<network::io::endpoint> bound{};
        network::io::post(strand(), [&]() NOEXCEPT
        {
            bound.set_value(acceptors_.at(index)->local().to_endpoint());
        });

        return bound.get_future().get();
    }

protected:
    network::acceptor::ptr create_service(
        network::socket::parameters&& params) NOEXCEPT override
    {
        acceptors_.push_back(server_node::create_service(std::move(params)));
        return acceptors_.back();
    }

private:
    std::vector<network::acceptor::ptr> acceptors_{};
};

} // namespace test

#endif