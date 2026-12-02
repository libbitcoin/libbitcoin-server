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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_STRATUM_SL_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_STRATUM_SL_HPP

#include <bitcoin/server/channels/channels.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/protocols/protocol_mining.hpp>
#include <bitcoin/server/protocols/protocol_sl.hpp>

namespace libbitcoin {
namespace server {

/// Stratum local solo mining, the registered session a channel paying its
/// identity, a job per held template, shares checked against the session
/// target and blocks submitted. Payouts are managed by the server.
class BCS_API protocol_stratum_sl
  : public protocol_mining<protocol_sl>,
    protected network::tracker<protocol_stratum_sl>
{
public:
    typedef std::shared_ptr<protocol_stratum_sl> ptr;
    using channel_t = channel_stratum_sl;
    using options_t = channel_t::options_t;
    using mining_t = protocol_mining<protocol_sl>;
    using register_request = network::messages::sl::register_request;
    using submit_share = network::messages::sl::submit_share;

    inline protocol_stratum_sl(const auto& session,
        const network::channel::ptr& channel,
        const options_t& options) NOEXCEPT
      : mining_t(session, channel, options),
        network::tracker<protocol_stratum_sl>(session->log),
        options_(options),
        magic_(session->network_settings().identifier),
        agent_(session->network_settings().user_agent),
        p2kh_(session->server_settings().wallet.p2kh_prefix),
        p2sh_(session->server_settings().wallet.p2sh_prefix),
        witness_(session->server_settings().wallet.witness_prefix),
        channel_(std::dynamic_pointer_cast<channel_t>(channel)),
        authorize_timer_(system::emplace_shared<network::deadline>(
            session->log, channel->strand(),
            network::seconds(options.authorize_timeout_seconds)))
    {
    }

    void start() NOEXCEPT override;
    void stopping(const code& ec) NOEXCEPT override;

protected:
    DECLARE_SEND()
    DECLARE_SUBSCRIBE_CHANNEL()

    /// Extranonce of the session and the miner.
    size_t extranonce_size() const NOEXCEPT override;

    /// Send the job, and the target if changed.
    void send_job(mining_channel& channel, const job::cptr& job,
        bool clean) NOEXCEPT override;

    /// Handlers.
    virtual bool handle_receive_register_request(const code& ec,
        const register_request::cptr& message) NOEXCEPT;
    virtual bool handle_receive_submit_share(const code& ec,
        const submit_share::cptr& message) NOEXCEPT;

private:
    using mining_job = network::messages::sl::mining_job;
    using share_status = network::messages::sl::share_status;
    using register_status = network::messages::sl::register_status;

    // The session is the one mining channel of the connection.
    static constexpr uint32_t session_id = 1;

    struct session_state
      : public mining_channel
    {
        typedef std::shared_ptr<session_state> ptr;
        using mining_channel::mining_channel;

        system::hash_digest notified_target{};
        bool registering{ true };
    };

    void register_failed(register_status status,
        const std::string& reason) NOEXCEPT;
    void send_registered() NOEXCEPT;
    bool to_job(mining_job& out, const job& job, uint32_t id) const NOEXCEPT;
    void share_responded(const submit_share& share, share_status status,
        const std::string& reason, bool found=false) NOEXCEPT;
    void share_dropped(const submit_share& share, const std::string& reason,
        const code& ec) NOEXCEPT;
    void handle_dropped(const code& ec, const code& reason) NOEXCEPT;
    bool to_payout(system::chain::script& out,
        const std::string& identity) const NOEXCEPT;
    session_state::ptr find() const NOEXCEPT;
    void handle_timeout(const code& ec) NOEXCEPT;

    // These are thread safe.
    const options_t& options_;
    const uint32_t magic_;
    const std::string agent_;
    const uint8_t p2kh_;
    const uint8_t p2sh_;
    const std::string witness_;
    const channel_t::ptr channel_;
    const network::deadline::ptr authorize_timer_;
};

} // namespace server
} // namespace libbitcoin

#endif
