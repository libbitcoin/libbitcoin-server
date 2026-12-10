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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_ADMIN_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_ADMIN_HPP

#include <atomic>
#include <bitcoin/server/channels/channels.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/interfaces.hpp>
#include <bitcoin/server/protocols/protocol_native.hpp>

namespace libbitcoin {
namespace server {

class BCS_API protocol_admin
  : public protocol_native,
    protected network::tracker<protocol_admin>
{
public:
    // Replace base class delayed (administration precedes chain currency).
    static constexpr bool delayed{ false };

    typedef std::shared_ptr<protocol_admin> ptr;
    using admin_interface = server::interface::admin;
    using admin_dispatcher = network::rpc::dispatcher<admin_interface>;

    inline protocol_admin(const auto& session,
        const network::channel::ptr& channel,
        const options_t& options) NOEXCEPT
      : protocol_native(session, channel, options),
        network::tracker<protocol_admin>(session->log),
        log_interest_(system::emplace_shared<interest_t>(session->log)),
        event_interest_(system::emplace_shared<interest_t>(session->log,
            zero, network::logger::topic::events)),
        mining_interest_(system::emplace_shared<interest_t>(session->log,
            zero, network::logger::topic::events))
    {
    }

    void start() NOEXCEPT override;
    void stopping(const code& ec) NOEXCEPT override;

protected:
    template <class Derived, typename Method, typename... Args>
    inline void subscribe(Method&& method, Args&&... args) NOEXCEPT
    {
        admin_dispatcher_.subscribe(BIND_SHARED(method, args));
    }

    /// Dispatch.
    bool try_dispatch_object(
        const network::http::request& request) NOEXCEPT override;
    void dispatch_websocket(
        const network::http::request& request) NOEXCEPT override;

    /// True if the configuration presents the admin section.
    bool administrative() const NOEXCEPT override;

    /// Event handlers.
    /// -----------------------------------------------------------------------

    bool handle_log(const code& ec, uint8_t level, time_t zulu,
        const std::string& message) NOEXCEPT;
    bool handle_event(const code& ec, uint8_t event_,
        const network::logger::event_value& value,
        const network::logger::time& point) NOEXCEPT;
    bool handle_mining(const code& ec, uint8_t event_,
        const network::logger::event_value& value,
        const network::logger::time& point) NOEXCEPT;

    /// Interface handlers.
    /// -----------------------------------------------------------------------

    void handle_get_log_subscribe(const code& ec,
        admin_interface::log_subscribe, uint8_t version,
        uint64_t filter) NOEXCEPT;
    void handle_get_event_subscribe(const code& ec,
        admin_interface::event_subscribe, uint8_t version,
        uint64_t filter) NOEXCEPT;
    void handle_get_mining(const code& ec,
        admin_interface::mining, uint8_t version) NOEXCEPT;
    void handle_get_mining_subscribe(const code& ec,
        admin_interface::mining_subscribe, uint8_t version) NOEXCEPT;
    void handle_get_metrics(const code& ec,
        admin_interface::metrics, uint8_t version) NOEXCEPT;

protected:
    /// Notification event handlers (protocol strand).
    /// -----------------------------------------------------------------------
    void do_event(uint8_t event_, uint64_t zulu, uint64_t value) NOEXCEPT;
    void do_log(uint8_t level, uint64_t zulu,
        const std::string& message) NOEXCEPT;
    void do_mining(uint8_t event_,
        const network::logger::object& value) NOEXCEPT;

private:
    using interest_t = network::logger::interest;
    using estimates = std::array<std::optional<uint64_t>, 4>;
    using peers_t = node::chaser_metrics::peers;
    using totals_t = node::chaser_metrics::totals;
    using tally_t = node::mining_pool::tally;

    // The measures of a metrics request, obtained in turn.
    struct measures
    {
        estimates rates{};
        peers_t peers{};
        totals_t totals{};
        tally_t tally{};
    };

    using measures_ptr = std::shared_ptr<measures>;

    // Confirmation targets of the fee estimates, in blocks.
    static constexpr std::array<size_t, 4> targets{ 2, 6, 12, 144 };

    // Utils.
    static uint64_t to_zulu(const network::logger::time& point) NOEXCEPT;
    mining_view mining() const NOEXCEPT;
    system::json::value mining_snapshot() const NOEXCEPT;
    void render_peers(std::string& out, const peers_t& peers,
        const totals_t& totals) const NOEXCEPT;
    void render_chain(std::string& out) const NOEXCEPT;
    void render_store(std::string& out) const NOEXCEPT;
    void render_mining(std::string& out, const tally_t& tally) const NOEXCEPT;
    void render_identity(std::string& out) const NOEXCEPT;
    void render_process(std::string& out) const NOEXCEPT;
    void render_system(std::string& out) const NOEXCEPT;
    void render_services(std::string& out) const NOEXCEPT;
    void render_fees(std::string& out, const estimates& rates) const NOEXCEPT;
    void estimate_fees(size_t index, const measures_ptr& out) NOEXCEPT;
    void handle_estimate(const code& ec, uint64_t rate, size_t index,
        const measures_ptr& out) NOEXCEPT;
    void do_estimate(const code& ec, uint64_t rate, size_t index,
        const measures_ptr& out) NOEXCEPT;
    void handle_measures(const code& ec, const peers_t& peers,
        const totals_t& totals, const measures_ptr& out) NOEXCEPT;
    void do_measures(const code& ec, const peers_t& peers,
        const totals_t& totals, const measures_ptr& out) NOEXCEPT;
    void handle_tally(const code& ec, const tally_t& tally,
        const measures_ptr& out) NOEXCEPT;
    void do_tally(const code& ec, const tally_t& tally,
        const measures_ptr& out) NOEXCEPT;
    void send_metrics(const measures& values) NOEXCEPT;

    // These are thread safe.
    const interest_t::ptr log_interest_;
    const interest_t::ptr event_interest_;
    const interest_t::ptr mining_interest_;

    // These are protected by strand.
    admin_dispatcher admin_dispatcher_{};
    bool log_subscribed_{};
    bool event_subscribed_{};
    bool mining_subscribed_{};
};

} // namespace server
} // namespace libbitcoin

#endif
