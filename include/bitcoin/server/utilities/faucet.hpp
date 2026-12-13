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

#include <atomic>
#include <chrono>
#include <unordered_map>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

/// The claims of the faucet, one held at a time, limited for each client and
/// each paid script by the cooldown and for all by the day. Thread safe.
class BCS_API faucet
{
public:
    DELETE_COPY_MOVE_DESTRUCT(faucet);

    using clock = std::chrono::steady_clock;
    using time = clock::time_point;

    /// A claim in payment, the faucet held by it until destructed.
    class BCS_API claim
    {
    public:
        DELETE_COPY_MOVE(claim);
        typedef std::shared_ptr<claim> ptr;

        claim(faucet& faucet, const std::string& client,
            const system::hash_digest& payee, time at) NOEXCEPT;
        ~claim() NOEXCEPT;

        /// The claim is paid, limiting its client, its payee and the day.
        void paid() NOEXCEPT;

    private:
        // These are thread safe.
        faucet& faucet_;
        const std::string client_;
        const system::hash_digest payee_;
        const time at_;
    };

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

    /// The signed payment of the amount to the payee, spending the unspent
    /// outputs of the key in order, immature coinbases passed over, change
    /// returned to the key. Null if the outputs do not fund it.
    static system::chain::transaction::cptr to_payment(
        const database::unspent_outputs& unspent, size_t top,
        const system::ec_secret& key, const system::chain::script& payee,
        uint64_t amount, double fee_rate) NOEXCEPT;

    /// The satoshis of a claim, the minutes between the claims of a client or
    /// payee (zero disables) and the satoshis of a day (zero is unlimited).
    faucet(uint64_t amount, uint32_t cooldown_minutes,
        uint64_t daily_limit) NOEXCEPT;

    /// Hold the faucet for a claim of the client paying the payee at the time,
    /// otherwise faucet_busy, faucet_cooldown or faucet_exhausted.
    code reserve(claim::ptr& out, const std::string& client,
        const system::hash_digest& payee, time at=clock::now()) NOEXCEPT;

    /// The satoshis paid within the day of the time.
    uint64_t paid(time at=clock::now()) const NOEXCEPT;

private:
    using clients = std::unordered_map<std::string, time>;
    using payees = std::unordered_map<system::hash_digest, time>;

    // The claim of the key is within the cooldown, expired claims erased.
    template <typename Claims>
    bool limited(Claims& claims, const typename Claims::key_type& key,
        time at) const NOEXCEPT;

    void release() NOEXCEPT;
    void pay(const std::string& client, const system::hash_digest& payee,
        time at) NOEXCEPT;

    // These are thread safe.
    const uint64_t amount_;
    const std::chrono::minutes cooldown_;
    const uint64_t daily_limit_;

    // This is thread safe.
    std::atomic_bool busy_{};

    // These are thread safe, written only while busy is held.
    std::atomic<time> day_{};
    std::atomic<uint64_t> paid_{};

    // These are accessed only while busy is held.
    clients clients_{};
    payees payees_{};
};

} // namespace server
} // namespace libbitcoin

#endif
