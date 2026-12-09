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
#ifndef LIBBITCOIN_SERVER_CHANNELS_CHANNEL_MINING_HPP
#define LIBBITCOIN_SERVER_CHANNELS_CHANNEL_MINING_HPP

#include <bitcoin/server/channels/channel_submit.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/settings.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

class session;

/// Mining state of a channel: its rigs, the jobs of held templates issued to
/// them and their difficulty. Requires the channel strand unless noted.
class BCS_API channel_mining
  : public channel_submit
{
public:
    using job = rig::job;
    using service_t = node::mining_pool::service_t;
    using transport_t = node::mining_pool::transport_t;
    using work = node::mining_pool::work;

    /// A block mined by a worker, held to its outcome.
    struct mined
    {
        size_t height{};
        database::worker_link worker{};
        work block{};
    };

    /// Notifications of the channel, implemented by its mining protocol.
    struct BCS_API notifier
    {
        DEFAULT_COPY_MOVE_DESTRUCT(notifier);
        notifier() = default;

        /// Issue the job to the rig, notifying the miner.
        virtual void send_job(rig& rig, const job::cptr& job,
            bool clean) NOEXCEPT = 0;
    };

    DELETE_COPY_MOVE_DESTRUCT(channel_mining);

    /// Attach the notifier and subscribe to template replacement.
    void start_mining(notifier& sink) NOEXCEPT;

    /// Detach the notifier, removing the rigs and ending their jobs.
    void stop_mining() NOEXCEPT;

    /// Bytes of coinbase extranonce, of the rig and of the miner.
    virtual size_t extranonce_size() const NOEXCEPT = 0;

    /// True if jobs carry a signet solution, so only the nonce is rolled.
    bool is_signed() const NOEXCEPT;

    /// The coinbase prefix of the job, derived for a pool template.
    system::data_chunk job_prefix(const job& job) const NOEXCEPT;

    /// The transport of a mining channel.
    static transport_t to_transport(bool noised, bool websocket,
        bool secure) NOEXCEPT;

    /// Register the rig with the pool, then its workers.
    void register_rig(const rig::ptr& rig, service_t service,
        transport_t transport, const std::string& client, size_t extranonce,
        network::result_handler&& handler) NOEXCEPT;

    /// Add the worker to the rig, authorized by the pool once the rig is
    /// registered.
    void authorize_worker(const rig::ptr& rig, const std::string& name,
        rig::worker&& worker, network::result_handler&& handler) NOEXCEPT;

    /// Credit an accepted share to the worker, or count one rejected
    /// against its rig.
    void credit_share(const database::worker_link& worker, bool accepted,
        const work& share) NOEXCEPT;

    /// Record a block found by the worker, once the block is archived.
    void found_block(const database::worker_link& worker,
        const work& block) NOEXCEPT;

    /// Add or remove a mining rig of the connection.
    void add_rig(uint32_t id, const rig::ptr& rig) NOEXCEPT;
    void remove_rig(uint32_t id) NOEXCEPT;

    /// The mining rig of the identifier, empty if none.
    rig::ptr find_rig(uint32_t id) const NOEXCEPT;

    /// The mining rigs of the connection, including those registering.
    size_t rig_count() const NOEXCEPT;

    /// The difficulty of a new rig, of the hash rate if automatic.
    double start_difficulty(double hash_rate) const NOEXCEPT;

    /// Demand templates and issue jobs to new rigs.
    void start_jobs() NOEXCEPT;

    /// Set the difficulty of the rig, at or above its floor.
    void suggest(rig& rig, double difficulty) NOEXCEPT;

    /// Issue the current job again at rig difficulty and a later time.
    void refresh(rig& rig) NOEXCEPT;

    /// Move the difficulty of the rig toward the share interval.
    void retarget(rig& rig) NOEXCEPT;

    /// Hold a mined block to its outcome, and release it (default if it is
    /// not held).
    void set_mined(const system::hash_digest& hash,
        const mined& block) NOEXCEPT;
    mined take_mined(const system::hash_digest& hash) NOEXCEPT;

    /// The timer of the miner's authorization (thread safe).
    const network::deadline::ptr& authorize_timer() const NOEXCEPT;

protected:
    channel_mining(const std::shared_ptr<server::session>& session,
        const network::logger& log, network::channel& channel,
        const settings::mining_server& options) NOEXCEPT;

private:
    // Shares counted (or the share interval multiplied) before a retarget.
    static constexpr size_t retarget_shares = 16;

    // Share intervals without a share before the difficulty decays.
    static constexpr size_t decay_intervals = 4;

    // Retarget bounds on the ratio of target to observed share interval.
    static constexpr double minimum_ratio = 0.25;
    static constexpr double maximum_ratio = 4.0;
    static constexpr double lower_dead_band = 0.8;
    static constexpr double upper_dead_band = 1.25;

    using gate_ptr = network::channel::gate_t::ptr;

    static double job_difficulty(double difficulty, uint32_t bits) NOEXCEPT;

    std::shared_ptr<channel_mining> self() NOEXCEPT;
    bool canceled(const code& ec) NOEXCEPT;
    void handle_stop(const code& ec) NOEXCEPT;
    void handle_registered(const code& ec, const database::rig_link& link,
        const system::data_chunk& extranonce, const rig::ptr& rig,
        const network::result_handler& handler,
        const gate_ptr& gate) NOEXCEPT;
    void do_registered(const code& ec, const database::rig_link& link,
        const system::data_chunk& extranonce, const rig::ptr& rig,
        const network::result_handler& handler,
        const gate_ptr& gate) NOEXCEPT;
    void authorize_workers(const rig::ptr& rig,
        const network::result_handler& handler,
        const gate_ptr& gate) NOEXCEPT;
    void handle_authorized(const code& ec, const database::worker_link& link,
        const rig::ptr& rig, const std::string& name,
        const network::result_handler& handler,
        const gate_ptr& gate) NOEXCEPT;
    void do_authorized(const code& ec, const database::worker_link& link,
        const rig::ptr& rig, const std::string& name,
        const network::result_handler& handler,
        const gate_ptr& gate) NOEXCEPT;
    bool handle_chase(const code& ec, node::event_value value) NOEXCEPT;
    void handle_subscribe(const code& ec, node::object_key key) NOEXCEPT;
    void do_subscribe(const code& ec, node::object_key key) NOEXCEPT;
    void handle_template(const code& ec,
        const node::block_template::cptr& held) NOEXCEPT;
    void do_template(const code& ec,
        const node::block_template::cptr& held) NOEXCEPT;
    double floor(const rig& rig) const NOEXCEPT;
    void start_decay() NOEXCEPT;
    void handle_decay(const code& ec) NOEXCEPT;
    void start_easy(const system::chain::context& ctx,
        uint32_t timestamp) NOEXCEPT;
    void handle_easy(const code& ec) NOEXCEPT;
    void start_signing() NOEXCEPT;
    void handle_signing(const code& ec) NOEXCEPT;
    bool set_suffix(const rig& rig, job& job) const NOEXCEPT;

    // These are thread safe.
    const std::shared_ptr<server::session> session_;
    network::channel& channel_;
    const settings::mining_server& options_;
    const network::deadline::ptr decay_timer_;
    const network::deadline::ptr easy_timer_;
    const network::deadline::ptr sign_timer_;
    const network::deadline::ptr authorize_timer_;
    std::atomic_bool active_{};

    // These are protected by strand.
    notifier* sink_{};
    node::object_key key_{};
    database::rig_links registered_{};
    size_t registering_{};
    bool watching_{};
    std::unordered_map<uint32_t, rig::ptr> rigs_{};
    std::unordered_map<system::hash_digest, mined> mined_{};
};

} // namespace server
} // namespace libbitcoin

#endif
