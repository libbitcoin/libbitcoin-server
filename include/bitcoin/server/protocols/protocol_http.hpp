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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_HTTP_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_HTTP_HPP

#include <bitcoin/server/channels/channels.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/protocols/protocol.hpp>

namespace libbitcoin {
namespace server {
    
/// Abstract base for HTTP protocols, thread safe.
class BCS_API protocol_http
  : public server::protocol,
    public network::protocol_http,
    protected network::tracker<server::protocol_http>
{
protected:
    inline protocol_http(const auto& session,
        const network::channel::ptr& channel,
        const options_t& options) NOEXCEPT
      : server::protocol(session, channel),
        network::protocol_http(session, channel, options),
        network::tracker<server::protocol_http>(session->log)
    {
    }

    using network::protocol_http::notify;
    using network::protocol_http::send_bad_target;
    using node::protocol::notify;

    /// Override to capture websocket and downgraded requests.
    void handle_receive_websocket(const code& ec,
        const network::http::method::websocket::cptr& websocket) NOEXCEPT override;
    void handle_receive_stream(const code& ec,
        const network::http::method::stream::cptr& stream) NOEXCEPT override;

    /// Override to dispatch websocket and downgraded messages.
    virtual void dispatch_websocket(
        const network::http::request& request) NOEXCEPT;

    /// Cache request for serialization (requires strand).
    void set_request(const network::http::request_cptr& request) NOEXCEPT;

    /// Obtain cached request and clear cache (requires strand).
    network::http::request_cptr reset_request() NOEXCEPT;

    /// Obtain cached request without clearing cache (requires strand).
    const network::http::request_cptr& get_request() const NOEXCEPT;

    /// Response to cached request, with its version and common, access control
    /// and coding headers, clearing cache (requires strand).
    network::http::response to_response(network::http::status status) NOEXCEPT;

    /// Senders, responding to the cached request (requires strand).
    void send_json(system::json::value&& model) NOEXCEPT;
    void send_text(std::string&& text) NOEXCEPT;
    void send_chunk(system::data_chunk&& bytes) NOEXCEPT;
    void send_file(network::http::file&& file,
        network::http::media_type type) NOEXCEPT;
    void send_span(network::http::span_body::value_type&& span,
        network::http::media_type type) NOEXCEPT;
    void send_buffer(network::http::buffer_body::value_type&& buffer,
        network::http::media_type type) NOEXCEPT;
    void send_empty() NOEXCEPT;

    /// Send an embedded page, revalidated by its entity tag.
    void send_page(network::http::span_body::value_type&& span,
        network::http::media_type type, const std::string& tag) NOEXCEPT;
    void send_not_modified(const std::string& tag) NOEXCEPT;

    /// Send size bytes of the media type, written into the socket buffer.
    using wire_writer = std::function<bool(const system::data_slab&)>;
    void send_stream(size_t size, wire_writer&& writer,
        network::http::media_type type) NOEXCEPT;

    /// Error senders, responding to the cached request (requires strand).
    void send_bad_request() NOEXCEPT;
    void send_not_found() NOEXCEPT;
    void send_not_acceptable() NOEXCEPT;
    void send_forbidden() NOEXCEPT;
    void send_not_implemented() NOEXCEPT;
    void send_method_not_allowed() NOEXCEPT;
    void send_service_unavailable() NOEXCEPT;
    void send_internal_server_error(const code& reason) NOEXCEPT;

    /// Respond to a websocket message, its target provided by its body.
    void send_bad_target(const code& reason,
        const std::string& target) NOEXCEPT;

    /// Error senders, responding to the request.
    /// A websocket is not closed by a bad request.
    void send_bad_request(
        const network::http::request& request) NOEXCEPT override;
    void send_not_found(
        const network::http::request& request) NOEXCEPT override;
    void send_not_acceptable(
        const network::http::request& request) NOEXCEPT override;
    void send_forbidden(
        const network::http::request& request) NOEXCEPT override;
    void send_not_implemented(
        const network::http::request& request) NOEXCEPT override;
    void send_method_not_allowed(
        const network::http::request& request) NOEXCEPT override;
    void send_service_unavailable(
        const network::http::request& request) NOEXCEPT override;
    void send_internal_server_error(const code& reason,
        const network::http::request& request) NOEXCEPT override;

    /// Fault the node if the writer fails, otherwise handle_complete.
    void handle_stream(const code& ec) NOEXCEPT;

private:
    // This is protected by strand.
    network::http::request_cptr request_{};
};

} // namespace server
} // namespace libbitcoin

#endif
