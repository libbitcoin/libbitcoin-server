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

std::string rig::truncate(const std::string& text, size_t size) NOEXCEPT
{
    const auto limit = std::min(text.size(), size);
    return text.substr(zero, limit - utf8_remainder_size(text.data(), limit));
}

rig::worker rig::to_worker(const std::string& name,
    const chain::script& address) NOEXCEPT
{
    using kind = database::table::worker::address_kind;
    constexpr auto width = database::schema::worker::name;
    const auto& ops = address.ops();
    const auto dot = name.find('.');
    const auto label = dot == std::string::npos ? std::string{} :
        name.substr(add1(dot));

    worker out{ truncate(label, width) };
    if (chain::script::is_pay_key_hash_pattern(ops))
    {
        out.kind = kind::p2pkh;
        std::ranges::copy(ops.at(2).data(), out.address.begin());
    }
    else if (chain::script::is_pay_script_hash_pattern(ops))
    {
        out.kind = kind::p2sh;
        std::ranges::copy(ops.at(1).data(), out.address.begin());
    }
    else if (chain::script::is_pay_witness_key_hash_pattern(ops))
    {
        out.kind = kind::p2wpkh;
        std::ranges::copy(ops.at(1).data(), out.address.begin());
    }
    else if (chain::script::is_pay_witness_script_hash_pattern(ops))
    {
        out.kind = kind::p2wsh;
        std::ranges::copy(ops.at(1).data(), out.address.begin());
    }
    else if (chain::script::is_pay_witness_taproot_pattern(ops))
    {
        out.kind = kind::p2tr;
        std::ranges::copy(ops.at(1).data(), out.address.begin());
    }
    else
    {
        out.label = truncate(name, width);
    }

    return out;
}

data_chunk rig::to_extranonce(uint64_t channel, size_t size) NOEXCEPT
{
    const auto bytes = to_little_endian(channel);
    data_chunk out(size, 0x00);
    std::copy_n(bytes.begin(), std::min(size, bytes.size()), out.begin());
    return out;
}

data_chunk rig::to_extranonce(uint64_t channel, uint32_t id,
    size_t size) NOEXCEPT
{
    const auto bytes = to_little_endian(id);
    auto out = to_extranonce(channel, size - bytes.size());
    out.insert(out.end(), bytes.begin(), bytes.end());
    return out;
}

rig::rig(double difficulty) NOEXCEPT
  : window_(network::steady_clock::now()), difficulty_(difficulty)
{
}

const rig::registration& rig::identity() const NOEXCEPT
{
    return identity_;
}

const data_chunk& rig::extranonce() const NOEXCEPT
{
    return identity_.extranonce;
}

void rig::set_identity(registration&& identity) NOEXCEPT
{
    identity_ = std::move(identity);
}

const database::rig_link& rig::link() const NOEXCEPT
{
    return link_;
}

void rig::set_link(const database::rig_link& link) NOEXCEPT
{
    link_ = link;
}

void rig::reject() NOEXCEPT
{
    identity_.rejected = ceilinged_add(identity_.rejected, 1_u32);
}

bool rig::add_worker(const std::string& name, worker&& value) NOEXCEPT
{
    return workers_.emplace(name, std::move(value)).second;
}

bool rig::is_worker(const std::string& name) const NOEXCEPT
{
    return workers_.contains(name);
}

rig::worker& rig::get_worker(const std::string& name) NOEXCEPT
{
    return workers_.at(name);
}

const std::map<std::string, rig::worker>& rig::workers() const NOEXCEPT
{
    return workers_;
}

std::string rig::first_worker() const NOEXCEPT
{
    return workers_.empty() ? std::string{} : workers_.begin()->first;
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
