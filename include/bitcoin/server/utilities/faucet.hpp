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

#include <chrono>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

/// The claims of the faucet, limited for each client and each paid script by
/// the cooldown and for all by the day, the unspent outputs funding a claim
/// held from the others. Not thread safe.
class BCS_API faucet
{
public:
    DELETE_COPY_MOVE_DESTRUCT(faucet);

    using clock = std::chrono::steady_clock;
    using time = clock::time_point;
    using open_handler = std::function<void(const code&, size_t)>;
    using fund_handler = std::function<void(const code&,
        const database::outpoints&)>;
    using paid_handler = std::function<void(const code&, uint64_t)>;

    /// Unspent outputs spent by a payment at most.
    static constexpr size_t maximum_inputs = 100;

    /// Satoshis of change below which it is left to the fee.
    static constexpr uint64_t minimum_change = 294;

    /// The satoshis of unspent outputs, spendable by a payment, immature or
    /// unconfirmed and not paid by the faucet.
    struct balance
    {
        uint64_t spendable{};
        uint64_t immature{};
        uint64_t unconfirmed{};
    };

    /// The balance of the unspent outputs of the faucet, of the top height.
    static balance to_balance(const database::unspent_outputs& unspent,
        size_t top) NOEXCEPT;

    /// The satoshis of fee of a payment to the payee with change, of the count
    /// of inputs, each signature of the largest size.
    static uint64_t to_fee(size_t count, const system::chain::script& payee,
        double fee_rate) NOEXCEPT;

    /// The signed payment of the amount to the payee, spending the outputs of
    /// the key, change returned to the key. Null if not signed.
    static system::chain::transaction::cptr to_payment(
        const database::outpoints& spent, const system::ec_secret& key,
        const system::chain::script& payee, uint64_t amount,
        double fee_rate) NOEXCEPT;

    /// The satoshis and fee rate of a claim, the minutes between the claims of
    /// a client or payee (zero disables) and the satoshis of a day (zero is
    /// unlimited).
    faucet(uint64_t amount, double fee_rate, uint32_t cooldown_minutes,
        uint64_t daily_limit) NOEXCEPT;

    /// Open a claim of the client paying the payee at the time, limiting its
    /// client, its payee and the day, otherwise faucet_cooldown or
    /// faucet_exhausted.
    code open(size_t& out, const std::string& client,
        const system::hash_digest& payee, time at) NOEXCEPT;

    /// Hold the unspent outputs of the top height that fund the open claim,
    /// in order, immature coinbases and outputs held by another claim passed
    /// over, otherwise faucet_unfunded.
    code fund(database::outpoints& out, size_t claim,
        const database::unspent_outputs& unspent, size_t top,
        const system::chain::script& payee) NOEXCEPT;

    /// Close the open claim. If not paid its limits and outputs are released,
    /// otherwise its outputs once each claim opened before the payment closes.
    void close(size_t claim, bool paid) NOEXCEPT;

    /// The satoshis of the claims of the day of the time, paid or open.
    uint64_t paid(time at) const NOEXCEPT;

private:
    struct claim
    {
        std::string client;
        system::hash_digest payee;
        time at;

        // The outputs held and, once paid, the last claim opened before.
        database::outpoints spent{};
        size_t last{};
    };

    using clients = std::unordered_map<std::string, time>;
    using payees = std::unordered_map<system::hash_digest, time>;

    // The claim of the key is within the cooldown, expired claims erased.
    template <typename Claims>
    bool limited(Claims& claims, const typename Claims::key_type& key,
        time at) const NOEXCEPT;

    void release(const claim& closed) NOEXCEPT;

    // These are thread safe.
    const uint64_t amount_;
    const double fee_rate_;
    const std::chrono::minutes cooldown_;
    const uint64_t daily_limit_;

    // These are not thread safe.
    time day_{};
    uint64_t paid_{};
    size_t sequence_{};
    clients clients_{};
    payees payees_{};
    std::map<size_t, claim> claims_{};
    std::unordered_set<system::chain::point> held_{};
};

} // namespace server
} // namespace libbitcoin

#endif
