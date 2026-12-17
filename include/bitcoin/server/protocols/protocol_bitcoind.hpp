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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_BITCOIND_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_BITCOIND_HPP

#include <bitcoin/server/channels/channels.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/protocols/protocol_http.hpp>

namespace libbitcoin {
namespace server {
namespace bitcoind
{
    /// A method and the version that introduced it.
    struct introduction
    {
        std::string_view name;
        version since;
    };

    /// The methods introduced after the minimum version, by name.
    inline constexpr std::array introductions
    {
        introduction{ "abortprivatebroadcast", version::v31_0 },
        introduction{ "getmempoolcluster", version::v31_0 },
        introduction{ "getmempoolfeeratediagram", version::v31_0 },
        introduction{ "getprivatebroadcastinfo", version::v31_0 },
        introduction{ "addhdkey", version::v32_0 },
        introduction{ "derivehdkey", version::v32_0 },
        introduction{ "exportasmap", version::v32_0 },
        introduction{ "exportwatchonlywallet", version::v32_0 },
        introduction{ "getopenrpcinfo", version::v32_0 },
        introduction{ "rpc.discover", version::v32_0 }
    };

    /// The version that introduced the method (the minimum if not listed).
    constexpr version introduced(std::string_view name) NOEXCEPT
    {
        for (const auto& entry: introductions)
            if (entry.name == name)
                return entry.since;

        return versions.front();
    }

    /// The dotted form of a version (major.minor.patch).
    inline std::string to_string(version value) NOEXCEPT
    {
        constexpr uint32_t major = 10'000;
        constexpr uint32_t minor = 100;
        const auto number = to_value(value);
        return std::to_string(number / major) + "." +
            std::to_string((number % major) / minor) + "." +
            std::to_string(number % minor);
    }

    /// The bitcoind user agent form of a version.
    inline std::string to_subversion(version value) NOEXCEPT
    {
        return "/Satoshi:" + to_string(value) + "/";
    }
} // namespace bitcoind

/// Common base for bitcoind interface subgroup protocols, and terminal default
/// responder. Subgroup protocols carry their own interface dispatchers and are
/// attached to channel before this class, which is attached last. Subgroup
/// claims each request it dispatches (via channel latch), so default responses
/// are sent here exactly once and only when no subgroup has claimed request.
class BCS_API protocol_bitcoind
  : public server::protocol_http,
    protected network::tracker<protocol_bitcoind>
{
public:
    // Replace base class channel_t (json-rpc websocket reader body).
    using channel_t = channel_bitcoind;

    // Replace base class options_t with service settings, so a derived service
    // (btcd) reports its own configured section (see sessions.hpp).
    using options_t = settings::bitcoind_server;

    typedef std::shared_ptr<protocol_bitcoind> ptr;

    inline protocol_bitcoind(const auto& session,
        const network::channel::ptr& channel,
        const options_t& options) NOEXCEPT
      : server::protocol_http(session, channel, options),
        network::tracker<protocol_bitcoind>(session->log),
        channel_(std::dynamic_pointer_cast<channel_t>(channel)),
        options_(options),
        p2kh_(session->system_settings().prefix.p2kh),
        p2sh_(session->system_settings().prefix.p2sh),
        flags_(session->system_settings().flags()),
        witness_(session->system_settings().prefix.p2w),
        context_(session->system_settings().prefix)
    {
    }

    void start() NOEXCEPT override;

protected:
    using post = network::http::method::post;
    using options_verb = network::http::method::options;
    using totals_handler = std::function<void(const code& ec, uint64_t sent,
        uint64_t received)>;

    /// Configuration options of the service (bitcoind or a derivation).
    inline const options_t& options() const NOEXCEPT
    {
        return options_;
    }

    /// The interface version of the channel (requires strand).
    inline server::bitcoind::version interface_version() const NOEXCEPT
    {
        return channel_->version();
    }

    /// The channel has been upgraded to websocket.
    inline bool websocket() const NOEXCEPT
    {
        return channel_->websocket();
    }

    /// The channel is secured by tls.
    inline bool secure() const NOEXCEPT
    {
        return channel_->secure();
    }

    /// The user agent of the channel's first http request (requires strand).
    inline const std::string& client() const NOEXCEPT
    {
        return channel_->client();
    }

    /// The credential username that authorized the channel (requires strand).
    inline const std::string& username() const NOEXCEPT
    {
        return channel_->username();
    }

    /// Set the credential username that authorized the channel (requires
    /// strand).
    inline void set_username(const std::string& username) NOEXCEPT
    {
        channel_->set_username(username);
    }

    /// The interface version of the channel is at least the specified version.
    inline bool at_least(server::bitcoind::version version) const NOEXCEPT
    {
        return interface_version() >= version;
    }

    /// The method exists at the interface version of the channel.
    inline bool is_active(std::string_view method) const NOEXCEPT
    {
        return at_least(server::bitcoind::introduced(method));
    }

    /// Terminal dispatch (unclaimed requests only).
    void handle_receive_get(const code& ec,
        const network::http::method::get::cptr& get) NOEXCEPT override;
    void handle_receive_head(const code& ec,
        const network::http::method::head::cptr& head) NOEXCEPT override;
    void handle_receive_options(const code& ec,
        const network::http::method::options::cptr& options) NOEXCEPT override;
    void handle_receive_post(const code& ec,
        const post::cptr& post) NOEXCEPT override;
    void dispatch_websocket(
        const network::http::request& request) NOEXCEPT override;

    /// The method names reported by help (channel-registered on start).
    std::string help_names() const NOEXCEPT;

    /// Senders.
    void send_error(const code& ec) NOEXCEPT;
    void send_error(const code& ec, const code& close_reason) NOEXCEPT;
    void send_error(const code& ec,
        network::rpc::value_option&& error) NOEXCEPT;
    void send_error_message(const code& ec, std::string&& message) NOEXCEPT;
    void send_text(std::string&& hexidecimal) NOEXCEPT;
    void send_result(network::rpc::value_option&& result) NOEXCEPT;

    /// Send a hex string result of size characters, written in place.
    using hex_writer = std::function<bool(const system::data_slab&)>;
    bool send_hex(size_t size, hex_writer&& writer) NOEXCEPT;

    /// Cache rpc response context for serialization (requires strand).
    void set_rpc_request(network::rpc::version version,
        const network::rpc::id_option& id,
        const network::http::request_cptr& request) NOEXCEPT;
    void set_rpc_request(const network::rpc::request_t& message) NOEXCEPT;

    void capture_totals(totals_handler&& handler) NOEXCEPT;
    network::diagnostics::collector to_collector(
        const network::diagnostics::rows_ptr& captured) NOEXCEPT;

    /// The output script model.
    virtual system::json::value script_public_key(
        const system::chain::script& script) const NOEXCEPT;

    /// Add the output script context and input script form to a tx model.
    virtual void inject_scripts(system::json::object& out,
        const system::chain::transaction& tx) const NOEXCEPT;

    /// Add the block context of a tx to its model.
    virtual void inject_context(system::json::object& out,
        const database::tx_link& link) const NOEXCEPT;

    /// Retains a connected channel, and does not reconnect upon stop.
    static network::net::channel_notifier to_once() NOEXCEPT;

    /// The rpc error for a dispatch parameter fault, success for other faults.
    virtual code to_parameter_error(const code& ec) const NOEXCEPT;

    /// The rpc error for an undecodable hex parameter, given the default.
    virtual code to_hex_error(const code& ec) const NOEXCEPT;

    /// Answer a dispatch parameter fault, stop the channel for other faults.
    void handle_dispatch_fault(const code& ec) NOEXCEPT;

private:
    // Diagnostic row capture.
    void handle_row(network::diagnostics::row&& value,
        const network::diagnostics::rows_ptr& captured) NOEXCEPT;
    void do_add_row(const network::diagnostics::row& value,
        const network::diagnostics::rows_ptr& captured) NOEXCEPT;

    // Totals capture.
    void handle_captured_totals(const code& ec,
        const network::diagnostics::rows_ptr& captured,
        const totals_handler& handler) NOEXCEPT;
    void handle_fetch_totals(const code& ec,
        const network::net::totals::cptr& totals,
        const network::diagnostics::rows_ptr& captured,
        const totals_handler& handler) NOEXCEPT;
    void do_invoke_totals(const code& ec,
        const network::net::totals::cptr& totals,
        const network::diagnostics::rows_ptr& captured,
        const totals_handler& handler) NOEXCEPT;

    // Senders.
    bool text_envelope(std::string& head) const NOEXCEPT;
    void send_rpc(network::rpc::response_t&& model) NOEXCEPT;
    void send_rpc(network::rpc::response_t&& model,
        const code& close_reason) NOEXCEPT;

    // Clear the cached rpc response context (requires strand).
    void reset_rpc_context() NOEXCEPT;

    // These are protected by strand.
    network::rpc::version version_{};
    network::rpc::id_option id_{};

    // This is mostly thread safe, and used in a thread safe manner.
    const channel_t::ptr channel_;

protected:
    // These are thread safe.
    const options_t& options_;
    const uint8_t p2kh_;
    const uint8_t p2sh_;
    const uint32_t flags_;
    const std::string witness_;
    const system::wallet::context context_;
};

} // namespace server
} // namespace libbitcoin

#endif
