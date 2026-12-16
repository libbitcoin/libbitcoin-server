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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_RPC_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_RPC_HPP

#include <string_view>
#include <bitcoin/server/channels/channels.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/protocols/protocol_http.hpp>

namespace libbitcoin {
namespace server {

/// Universal json-rpc service protocol, common shape of a service (and its
/// derivations) over channel_rpc. Carries interface dispatcher and claims each
/// request defined by interface, deferring all others to protocol attached last
/// (see handle_unclaimed). Protocols attached to one channel (e.g. a handshake)
/// therefore publish disjoint interfaces. Responses carry request context of
/// channel, so a service is served identically over tcp/s (by downgrade),
/// http/s and ws/s (by upgrade).
template <typename Interface>
class protocol_rpc
  : public server::protocol_http
{
public:
    using rpc_dispatcher = network::rpc::dispatcher<Interface>;

    /// Subscribe to all http methods, the interface is served by post and ws.
    void start() NOEXCEPT override
    {
        BC_ASSERT(stranded());
        if (started())
            return;

        // Publish served method names (e.g. for help).
        register_methods(names);
        allow("OPTIONS");
        allow("POST");
        network::protocol_http::start();
    }

    void stopping(const code& ec) NOEXCEPT override
    {
        BC_ASSERT(stranded());
        rpc_dispatcher_.stop(ec);
        server::protocol_http::stopping(ec);
    }

protected:
    inline protocol_rpc(const auto& session,
        const network::channel::ptr& channel,
        const options_t& options) NOEXCEPT
      : server::protocol_http(session, channel, options),
        channel_(std::dynamic_pointer_cast<channel_rpc>(channel))
    {
    }

    /// The post transport of the interface.
    void handle_receive_post(const code& ec,
        const network::http::method::post::cptr& post) NOEXCEPT override
    {
        BC_ASSERT(stranded());
        if (stopped(ec))
            return;

        // A protocol attached earlier owns the method (overrides this one).
        if (claimed())
            return;

        // Enforce http host header (if any hosts are configured).
        if (!is_allowed_host(*post, post->version()))
        {
            set_claimed();
            send_bad_host(*post);
            return;
        }

        // Enforce http origin policy (if any origins are configured).
        if (!is_allowed_origin(*post, post->version()))
        {
            set_claimed();
            send_forbidden(*post);
            return;
        }

        // Endpoint accepts only json-rpc posts.
        if (!post->body().template contains<network::rpc::request>())
        {
            set_claimed();
            send_bad_request(*post);
            return;
        }

        const auto& message =
            post->body().template get<network::rpc::request>().message;

        // Senders respond to the cached request.
        set_request(post);

        // Defer methods not claimed by the interface.
        if (!claims(message.method))
        {
            handle_unclaimed(message);
            return;
        }

        // Claim the request (informs the protocol attached last).
        set_claimed();

        // The credential may be restricted to a subset of interface methods.
        if (!permitted(message.method))
        {
            send_forbidden();
            return;
        }

        if (const auto code = rpc_dispatcher_.notify(message))
            handle_dispatch_fault(code);
    }

    /// Json-rpc is served over post (and ws/tcp), other methods are not.
    void handle_receive_get(const code& ec,
        const network::http::method::get::cptr& get) NOEXCEPT override
    {
        method_not_allowed(ec, get);
    }

    void handle_receive_head(const code& ec,
        const network::http::method::head::cptr& head) NOEXCEPT override
    {
        method_not_allowed(ec, head);
    }

    void handle_receive_put(const code& ec,
        const network::http::method::put::cptr& put) NOEXCEPT override
    {
        method_not_allowed(ec, put);
    }

    void handle_receive_delete(const code& ec,
        const network::http::method::delete_::cptr& delete_) NOEXCEPT override
    {
        method_not_allowed(ec, delete_);
    }

    void handle_receive_trace(const code& ec,
        const network::http::method::trace::cptr& trace) NOEXCEPT override
    {
        method_not_allowed(ec, trace);
    }

    /// Cors preflight, with the host and origin policy of post.
    void handle_receive_options(const code& ec,
        const network::http::method::options::cptr& options) NOEXCEPT override
    {
        BC_ASSERT(stranded());
        if (stopped(ec) || claimed())
            return;

        set_claimed();

        // Enforce http host header (if any hosts are configured).
        if (!is_allowed_host(*options, options->version()))
        {
            send_bad_host(*options);
            return;
        }

        // Enforce http origin policy (if any origins are configured).
        if (!is_allowed_origin(*options, options->version()))
        {
            send_forbidden(*options);
            return;
        }

        send_ok(*options);
    }

    void handle_receive_connect(const code& ec,
        const network::http::method::connect::cptr& connect) NOEXCEPT override
    {
        method_not_allowed(ec, connect);
    }

    /// The websocket (and downgrade) transport of the interface.
    void dispatch_websocket(
        const network::http::request& request) NOEXCEPT override
    {
        BC_ASSERT(stranded());

        // A protocol attached earlier owns the method (overrides this one).
        if (claimed())
            return;

        // ws frames carry no headers, so ws authorization is enforced here.
        if (!in_band() && !authorized())
        {
            set_claimed();
            send_code(network::error::unauthorized,
                network::error::unauthorized);
            return;
        }

        // Websocket frames are parsed as json-rpc requests (channel body type).
        if (!request.body().template contains<network::rpc::request>())
        {
            stop(error::invalid_argument);
            return;
        }

        const auto& message =
            request.body().template get<network::rpc::request>().message;

        // Defer methods not claimed by the interface.
        if (!claims(message.method))
        {
            handle_unclaimed(message);
            return;
        }

        // Claim the request (informs the protocol attached last).
        set_claimed();

        // The credential may be restricted to a subset of interface methods.
        if (!in_band() && !permitted(message.method))
        {
            send_code(network::error::unauthorized,
                network::error::unauthorized);
            return;
        }

        if (const auto code = rpc_dispatcher_.notify(message))
            handle_dispatch_fault(code);
    }

    /// True if the interface claims the method, by default if it defines it.
    virtual bool claims(const std::string& method) const NOEXCEPT
    {
        return rpc_dispatcher::contains(method);
    }

    /// True if the interface authorizes a ws/tcp channel itself, so its
    /// methods precede authorization and are not restricted by credential.
    virtual bool in_band() const NOEXCEPT
    {
        return false;
    }

    /// Invoked for a request not claimed by interface, which protocol attached
    /// last overrides to respond (all others defer by default).
    virtual void handle_unclaimed(
        const network::rpc::request_t&) NOEXCEPT
    {
    }

    /// Respond once (closing) to a method other than post, unless claimed.
    template <typename Pointer>
    void method_not_allowed(const code& ec,
        const Pointer& request) NOEXCEPT
    {
        BC_ASSERT(stranded());
        if (stopped(ec) || claimed())
            return;

        set_claimed();
        send_method_not_allowed(*request);
    }

    /// Answer a dispatch parameter fault, stop the channel for other faults.
    virtual void handle_dispatch_fault(const code& ec) NOEXCEPT
    {
        BC_ASSERT(stranded());

        if (!network::error::is_parameter_fault(ec))
        {
            stop(ec);
            return;
        }

        send_error(
        {
            .code = network::rpc::reserved::invalid_params,
            .message = ec.message()
        });
    }

    /// Handler wiring (dispatcher subscription).
    template <class Derived, typename Method, typename... Args>
    inline void subscribe(Method&& method, Args&&... args) NOEXCEPT
    {
        rpc_dispatcher_.subscribe(BIND_SHARED(method, args));
    }

    /// Senders, default completion (requires strand).
    /// -----------------------------------------------------------------------

    inline void send_code(const code& ec) NOEXCEPT
    {
        send_code(ec, default_handler());
    }

    inline void send_error(network::rpc::result_t&& error) NOEXCEPT
    {
        send_error(std::move(error), default_handler());
    }

    inline void send_result(network::rpc::value_t&& result) NOEXCEPT
    {
        send_result(std::move(result), default_handler());
    }

    inline void send_notification(network::rpc::version version,
        network::rpc::string_t&& method,
        network::rpc::params_t&& params) NOEXCEPT
    {
        send_notification(version, std::move(method), std::move(params),
            default_handler());
    }

    /// Senders, closing upon completion (requires strand).
    /// -----------------------------------------------------------------------

    inline void send_code(const code& ec, const code& close_reason) NOEXCEPT
    {
        using self = protocol_rpc<Interface>;
        send_code(ec, std::bind(&self::handle_complete,
            shared_from_base<self>(), std::placeholders::_1, close_reason));
    }

    /// Senders, caller completion (requires strand).
    /// -----------------------------------------------------------------------

    inline void send_code(const code& ec,
        network::result_handler&& handler) NOEXCEPT
    {
        send_error(
        {
            .code = ec.value(),
            .message = ec.message()
        }, std::move(handler));
    }

    inline void send_error(network::rpc::result_t&& error,
        network::result_handler&& handler) NOEXCEPT
    {
        send_response(channel_->to_error(std::move(error)),
            std::move(handler));
    }

    inline void send_result(network::rpc::value_t&& result,
        network::result_handler&& handler) NOEXCEPT
    {
        send_response(channel_->to_result(std::move(result)),
            std::move(handler));
    }

    inline void send_notification(network::rpc::version version,
        network::rpc::string_t&& method, network::rpc::params_t&& params,
        network::result_handler&& handler) NOEXCEPT
    {
        channel_->send_notification(version, std::move(method),
            std::move(params), std::move(handler));
    }

private:
    // The implemented method names of the interface.
    static constexpr auto name_data =
        network::rpc::method_names<Interface::methods>();
    static constexpr std::string_view names
    {
        name_data.data(), name_data.size()
    };

    // Socket writes body alone on a full duplex transport (ws frame or
    // downgraded stream), and full http response otherwise.
    inline void send_response(network::rpc::response_t&& model,
        network::result_handler&& handler) NOEXCEPT
    {
        using namespace network::http;
        auto message = to_response(status::ok);
        message.set(field::content_type,
            from_media_type(media_type::application_json));
        message.body() = network::rpc::response{ {}, std::move(model) };
        message.prepare_payload();
        channel_->send(std::move(message), std::move(handler));
    }

    inline network::result_handler default_handler() NOEXCEPT
    {
        using self = protocol_rpc<Interface>;
        return std::bind(&self::handle_send,
            shared_from_base<self>(), std::placeholders::_1);
    }

    // This is mostly thread safe, and used in a thread safe manner.
    const channel_rpc::ptr channel_;

    // This is protected by strand.
    rpc_dispatcher rpc_dispatcher_{};
};

/// Dispatcher subscription for the rpc interface of the CLASS.
#define SUBSCRIBE_RPC(method, ...) \
    subscribe<CLASS>(&CLASS::method, __VA_ARGS__)

} // namespace server
} // namespace libbitcoin

#endif
