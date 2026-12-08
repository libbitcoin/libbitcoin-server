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
#include <bitcoin/server/utilities/rig.hpp>

#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

using namespace system;

rig::rig(const extranonces::prefix& prefix,
    double difficulty) NOEXCEPT
  : prefix_(prefix), window_(network::steady_clock::now()),
    difficulty_(difficulty)
{
    BC_ASSERT(prefix_);
}

const std::string& rig::key() const NOEXCEPT
{
    return key_;
}

void rig::set_key(const std::string& key) NOEXCEPT
{
    key_ = key;
}

const data_chunk& rig::extranonce() const NOEXCEPT
{
    return *prefix_;
}

const chain::script& rig::payout() const NOEXCEPT
{
    return payout_;
}

rig::party rig::payee() const NOEXCEPT
{
    return payee_;
}

void rig::set_payout(const chain::script& payout, party payee) NOEXCEPT
{
    payout_ = payout;
    payee_ = payee;
}

double rig::difficulty() const NOEXCEPT
{
    return difficulty_;
}

void rig::set_difficulty(double difficulty) NOEXCEPT
{
    difficulty_ = difficulty;
}

double rig::floor() const NOEXCEPT
{
    return floor_;
}

void rig::set_floor(double difficulty) NOEXCEPT
{
    floor_ = difficulty;
}

double rig::notified() const NOEXCEPT
{
    return notified_;
}

void rig::set_notified(double difficulty) NOEXCEPT
{
    notified_ = difficulty;
}

uint32_t rig::issue(const job::cptr& job, bool clean) NOEXCEPT
{
    const auto prior = current();
    if (prior && prior->held->previous != job->held->previous)
        superseded_ = next_;

    if (clean)
    {
        jobs_.clear();
        hashes_.clear();
    }

    if (jobs_.size() >= maximum_jobs)
        jobs_.pop_front();

    const auto id = next_++;
    jobs_.emplace_back(id, job);
    return id;
}

rig::job::cptr rig::find(uint32_t id) const NOEXCEPT
{
    const auto it = std::ranges::find(jobs_, id, &entry::first);
    return it == jobs_.end() ? job::cptr{} : it->second;
}

bool rig::issued(uint32_t id) const NOEXCEPT
{
    return id < next_;
}

bool rig::superseded(uint32_t id) const NOEXCEPT
{
    return id < superseded_;
}

rig::job::cptr rig::current() const NOEXCEPT
{
    return jobs_.empty() ? job::cptr{} : jobs_.back().second;
}

bool rig::accept(const hash_digest& hash) NOEXCEPT
{
    if (!hashes_.insert(hash).second)
        return false;

    ++accepted_;
    ++shares_;
    return true;
}

uint64_t rig::accepted() const NOEXCEPT
{
    return accepted_;
}

size_t rig::shares() const NOEXCEPT
{
    return shares_;
}

double rig::elapsed() const NOEXCEPT
{
    using seconds = std::chrono::duration<double>;
    return seconds{ network::steady_clock::now() - window_ }.count();
}

void rig::reset_window() NOEXCEPT
{
    shares_ = zero;
    window_ = network::steady_clock::now();
}

bool rig::suggest(double difficulty, double minimum) NOEXCEPT
{
    const auto floored = std::max({ minimum, floor_, difficulty });
    if (floored == difficulty_)
        return false;

    difficulty_ = floored;
    reset_window();
    return true;
}

} // namespace server
} // namespace libbitcoin
