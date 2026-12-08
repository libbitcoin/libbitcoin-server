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
#ifndef LIBBITCOIN_SERVER_UTILITIES_RIG_HPP
#define LIBBITCOIN_SERVER_UTILITIES_RIG_HPP

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/utilities/extranonces.hpp>

namespace libbitcoin {
namespace server {

/// A mining rig of a channel, its extranonce prefix, payout, difficulty, the jobs
/// issued to it and the shares it has submitted. Not thread safe.
class BCS_API rig
{
public:
    typedef std::shared_ptr<rig> ptr;

    /// Jobs retained for share submission, the oldest dropped first.
    static constexpr size_t maximum_jobs = 16;

    /// The party that built or is paid by the coinbase of a job.
    enum class party : uint8_t
    {
        pool,
        miner
    };

    /// A job issued to the rig, of a held template.
    struct job
    {
        typedef std::shared_ptr<const job> cptr;

        node::block_template::cptr held{};
        system::data_chunk prefix{};
        system::data_chunk suffix{};
        uint32_t timestamp{};
        double difficulty{};
        party builder{};
        party payee{};
    };

    rig(const extranonces::prefix& prefix,
        double difficulty) NOEXCEPT;

    /// The coinbase extranonce prefix of the rig.
    const system::data_chunk& extranonce() const NOEXCEPT;

    /// The miners registry key of the rig.
    const std::string& key() const NOEXCEPT;
    void set_key(const std::string& key) NOEXCEPT;

    /// The script and party paid by the coinbase of the rig's jobs.
    const system::chain::script& payout() const NOEXCEPT;
    party payee() const NOEXCEPT;
    void set_payout(const system::chain::script& payout, party payee) NOEXCEPT;

    /// The share difficulty of jobs issued to the rig.
    double difficulty() const NOEXCEPT;
    void set_difficulty(double difficulty) NOEXCEPT;

    /// The difficulty floor of the rig, requested by the miner.
    double floor() const NOEXCEPT;
    void set_floor(double difficulty) NOEXCEPT;

    /// Set the difficulty, at or above the floor and the minimum, and reset
    /// the retarget window, false if unchanged.
    bool suggest(double difficulty, double minimum) NOEXCEPT;

    /// The difficulty last notified to the miner.
    double notified() const NOEXCEPT;
    void set_notified(double difficulty) NOEXCEPT;

    /// Retain the job, all others and their shares dropped if clean,
    /// returning its identifier.
    uint32_t issue(const job::cptr& job, bool clean) NOEXCEPT;

    /// The job of the identifier, empty if not retained.
    job::cptr find(uint32_t id) const NOEXCEPT;

    /// The identifier was issued, whether or not retained.
    bool issued(uint32_t id) const NOEXCEPT;

    /// The identifier was issued before a job of a later previous block.
    bool superseded(uint32_t id) const NOEXCEPT;

    /// The most recently issued job, empty if none.
    job::cptr current() const NOEXCEPT;

    /// Accept a share by its header hash, false if accepted before.
    bool accept(const system::hash_digest& hash) NOEXCEPT;

    /// Shares accepted by the rig.
    uint64_t accepted() const NOEXCEPT;

    /// Shares accepted within the retarget window.
    size_t shares() const NOEXCEPT;

    /// Seconds since the retarget window opened.
    double elapsed() const NOEXCEPT;
    void reset_window() NOEXCEPT;

private:
    using entry = std::pair<uint32_t, job::cptr>;

    const extranonces::prefix prefix_;
    std::string key_{};
    system::chain::script payout_{};
    party payee_{};
    std::deque<entry> jobs_{};
    std::unordered_set<system::hash_digest> hashes_{};
    network::steady_clock::time_point window_;
    double difficulty_;
    double floor_{};
    double notified_{};
    uint64_t accepted_{};
    size_t shares_{};
    uint32_t next_{};
    uint32_t superseded_{};
};

} // namespace server
} // namespace libbitcoin

#endif
