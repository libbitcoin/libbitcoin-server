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
#ifndef LIBBITCOIN_SERVER_UTILITIES_FAUCET_HPP
#define LIBBITCOIN_SERVER_UTILITIES_FAUCET_HPP

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/utilities/native_watcher.hpp>

namespace libbitcoin {
namespace server {

/// Faucet claim limits and spendable coins (not thread safe).
class BCS_API faucet
{
public:
    DELETE_COPY_MOVE_DESTRUCT(faucet);

    using clock = std::chrono::steady_clock;
    using time = clock::time_point;
    using claim_handler = std::function<void(const code&,
        const system::chain::transaction::cptr&)>;

    /// Claim of client to payee.
    struct claim
    {
        std::string client{};
        system::chain::script payee{};
        time at{};
    };

    /// Funds and limits of client, no remaining if day is not limited.
    struct state
    {
        uint64_t spendable{};
        std::chrono::seconds next_claim{};
        std::optional<uint64_t> daily_remaining{};
        std::chrono::seconds daily_reset{};
    };

    using state_handler = std::function<void(const code&, const state&)>;

    /// Maximum inputs of payment.
    static constexpr size_t maximum_inputs = 100;

    /// Satoshis below which change is left to fee.
    static constexpr uint64_t minimum_change = 294;

    /// Fee of payment with change, signatures of maximum size.
    static uint64_t to_fee(size_t count, const system::chain::script& payee,
        double fee_rate) NOEXCEPT;

    /// Signed payment to payee, change to key, null if not signed.
    static system::chain::transaction::cptr to_payment(
        const database::outpoints& spent, const system::ec_secret& key,
        const system::chain::script& payee, uint64_t amount,
        double fee_rate) NOEXCEPT;

    /// Zero cooldown or daily limit disables limit.
    faucet(uint64_t amount, double fee_rate, uint32_t cooldown_minutes,
        uint64_t daily_limit) NOEXCEPT;

    /// Limit client, payee and day, or faucet_cooldown|faucet_exhausted.
    code open(const claim& claim) NOEXCEPT;

    /// Release limits of unpaid claim.
    void release(const claim& claim) NOEXCEPT;

    /// Drop all coins.
    void clear() NOEXCEPT;

    /// Apply tx to coins, unconfirmed outputs spendable only if payment.
    void update(const watched_tx& tx, bool payment) NOEXCEPT;

    /// Select coins mature above top to pay payee, or faucet_unfunded.
    code fund(database::outpoints& out, size_t top,
        const system::chain::script& payee) const NOEXCEPT;

    /// State of client at time, funds mature above top.
    state get_state(const std::string& client, time at,
        size_t top) const NOEXCEPT;

private:
    using clients = std::unordered_map<std::string, time>;
    using payees = std::unordered_map<system::hash_digest, time>;
    using coins = std::unordered_map<system::chain::point,
        database::unspent_output>;

    // Erases expired claims.
    template <typename Claims>
    bool limited(Claims& claims, const typename Claims::key_type& key,
        time at) const NOEXCEPT;

    // These are thread safe.
    const uint64_t amount_;
    const double fee_rate_;
    const std::chrono::minutes cooldown_;
    const uint64_t daily_limit_;

    // These are not thread safe.
    time day_{};
    uint64_t paid_{};
    clients clients_{};
    payees payees_{};
    coins coins_{};
    std::unordered_set<system::chain::point> spent_{};
};

} // namespace server
} // namespace libbitcoin

#endif
