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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_MINING_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_MINING_HPP

#include <bitcoin/server/channels/channels.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/protocols/protocol_submit.hpp>
#include <bitcoin/server/settings.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

/// Outcome of a submitted share.
enum class share_outcome
{
    /// Valid work, at or below the share target.
    accepted,

    /// Accepted before.
    duplicate,

    /// Above the share target.
    low_difficulty,

    /// Not a valid header, by the code.
    invalid
};

/// Mining, common shape of protocols that issue the jobs of their channel to
/// its mining rigs, check their shares and submit the blocks they mine.
template <typename Base>
class protocol_mining
  : public protocol_submit<Base>,
    public channel_mining::notifier
{
public:
    /// Attach to the mining channel.
    void start() NOEXCEPT override;

    /// Detach from the mining channel.
    void stopping(const code& ec) NOEXCEPT override;

protected:
    using base = protocol_submit<Base>;
    using base::log;
    using job = rig::job;

    inline protocol_mining(const auto& session,
        const network::channel::ptr& channel,
        const settings::mining_server& options) NOEXCEPT
      : base(session, channel, options),
        options_(options),
        mining_(std::dynamic_pointer_cast<channel_mining>(channel))
    {
    }

    /// Check the worker's share of the job at the difficulty, with the
    /// extranonce rolled by the miner, setting its header (requires strand).
    share_outcome check_share(rig& rig, const database::worker_link& worker,
        const job& job, double difficulty, uint32_t version,
        uint32_t timestamp, uint32_t nonce,
        const system::data_chunk& rolled, system::chain::header& out,
        code& ec) NOEXCEPT;

    /// Check the worker's share of the job at the difficulty, with the
    /// coinbase (without witness) of the miner, setting its header (requires
    /// strand).
    share_outcome check_coinbase(rig& rig, const database::worker_link& worker,
        const job& job, double difficulty, uint32_t version,
        uint32_t timestamp, uint32_t nonce,
        const system::data_chunk& coinbase, system::chain::header& out,
        code& ec) NOEXCEPT;

    /// Count a worker's share refused before it is checked (requires strand).
    void reject_share(const database::worker_link& worker) NOEXCEPT;

    /// Submit the block of the worker's accepted share if it mines one, and
    /// retarget the rig (requires strand).
    void accept_share(rig& rig, const database::worker_link& worker,
        const job& job, const system::chain::header& header,
        const system::data_chunk& rolled) NOEXCEPT;

    /// Submit the block of the worker's accepted share of the miner's
    /// coinbase (without witness) if it mines one, and retarget the rig
    /// (requires strand).
    void accept_coinbase(rig& rig, const database::worker_link& worker,
        const job& job, const system::chain::header& header,
        const system::data_chunk& coinbase) NOEXCEPT;

    /// The outcome of a block mined by a rig.
    void handle_submitted(const system::hash_digest& hash,
        submission outcome, const code& ec) NOEXCEPT override;

private:
    using work = channel_mining::work;

    work to_work(const rig& rig, uint32_t target,
        const database::header_link& header) const NOEXCEPT;
    void submit_mined(const rig& rig, const database::worker_link& worker,
        const system::chain::header& header, const job& job,
        const system::data_chunk& unwitnessed) NOEXCEPT;
    share_outcome to_outcome(rig& rig, const job& job,
        double difficulty, uint32_t version, uint32_t timestamp, uint32_t nonce,
        const system::data_chunk& coinbase, system::chain::header& out,
        code& ec) NOEXCEPT;
    void credit_share(const rig& rig, const database::worker_link& worker,
        const job& job, double difficulty, share_outcome outcome) NOEXCEPT;

    // These are thread safe.
    const settings::mining_server& options_;
    const std::shared_ptr<channel_mining> mining_;
};

} // namespace server
} // namespace libbitcoin

#include <bitcoin/server/impl/protocols/protocol_mining.ipp>

#endif
