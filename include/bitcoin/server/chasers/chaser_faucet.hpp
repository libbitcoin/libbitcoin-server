/**
 * Copyright (c) 2011-2027 libbitcoin developers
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
#ifndef LIBBITCOIN_SERVER_CHASERS_CHASER_FAUCET_HPP
#define LIBBITCOIN_SERVER_CHASERS_CHASER_FAUCET_HPP

#include <atomic>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/settings.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

/// Track coins of faucet address and pay claims in order.
class BCS_API chaser_faucet
  : public node::chaser
{
public:
    DELETE_COPY_MOVE_DESTRUCT(chaser_faucet);

    chaser_faucet(node::full_node& node,
        const settings::wallet_settings& wallet) NOEXCEPT;

    code start() NOEXCEPT override;
    void stopping(const code& ec) NOEXCEPT override;

    /// Pay payee, null tx if not submitted.
    void claim(const std::string& client, const system::chain::script& payee,
        faucet::claim_handler&& handler) NOEXCEPT;

    /// Funds and limits of client.
    void get_state(const std::string& client,
        faucet::state_handler&& handler) NOEXCEPT;

protected:
    virtual bool handle_chase(const code& ec,
        node::event_value value) NOEXCEPT;

    virtual void do_stopping(const code& ec) NOEXCEPT;
    virtual void do_load() NOEXCEPT;
    virtual void do_block(node::header_t link) NOEXCEPT;
    virtual void do_reorganized(node::header_t link) NOEXCEPT;
    virtual void do_transaction(node::transaction_t link) NOEXCEPT;
    virtual void do_claim(const std::string& client,
        const system::chain::script& payee,
        const faucet::claim_handler& handler) NOEXCEPT;
    virtual void do_get_state(const std::string& client,
        const faucet::state_handler& handler) NOEXCEPT;

private:
    struct request
    {
        faucet::claim claim{};
        faucet::claim_handler handler{};
    };

    bool enabled() const NOEXCEPT;
    bool loaded() const NOEXCEPT;
    bool is_payment(const database::tx_link& link) const NOEXCEPT;

    void update(const database::tx_links& links) NOEXCEPT;
    void apply(const std::vector<watched_tx>& txs) NOEXCEPT;

    void do_pay() NOEXCEPT;
    void handle_submit(const code& ec, size_t index,
        const system::chain::transaction::cptr& tx) NOEXCEPT;
    void do_submitted(const code& ec,
        const system::chain::transaction::cptr& tx) NOEXCEPT;
    void complete(const code& ec, const system::chain::transaction::cptr& tx,
        bool paid) NOEXCEPT;

    // These are thread safe.
    node::full_node& node_;
    const settings::wallet_settings& wallet_;
    const bool turbo_;
    std::atomic_bool stopping_{};

    // These are protected by strand.
    faucet faucet_;
    watched_account account_{};
    system::hash_digest key_{};
    std::deque<request> requests_{};
    database::header_link last_{};
    size_t height_{};
};

} // namespace server
} // namespace libbitcoin

#endif
