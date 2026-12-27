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
#include <bitcoin/server/chasers/chaser_faucet.hpp>

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/settings.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

#define CLASS chaser_faucet

using namespace system;
using namespace network;
using namespace node;
using namespace std::placeholders;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

chaser_faucet::chaser_faucet(full_node& node,
    const settings::wallet_settings& wallet) NOEXCEPT
  : chaser(node),
    node_(node),
    wallet_(wallet),
    turbo_(node.database_settings().turbo),
    faucet_(wallet_.faucet_amount, wallet_.faucet_fee_rate,
        wallet_.faucet_cooldown_minutes, wallet_.faucet_daily_limit)
{
}

// start/stop
// ----------------------------------------------------------------------------

code chaser_faucet::start() NOEXCEPT
{
    if (!enabled())
        return error::success;

    // Construct is too early for initialized settings.
    const auto& prefix = system_settings().prefix;
    key_ = wallet_.faucet_address.output_script(prefix).hash();

    auto& branch = account_.branches.emplace_back();
    branch.used.push_back({ 0_u32, key_ });
    branch.keys.emplace(key_, 0_u32);

    SUBSCRIBE_CHASE(handle_chase, _1, _2);

    if (is_current_chain(true))
    {
        POST(do_load);
    }

    return error::success;
}

void chaser_faucet::stopping(const code& ec) NOEXCEPT
{
    stopping_.store(true);
    POST(do_stopping, ec);
}

void chaser_faucet::do_stopping(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());

    for (const auto& request: requests_)
        request.handler(ec, {});

    requests_.clear();
}

// event handlers
// ----------------------------------------------------------------------------

bool chaser_faucet::handle_chase(const code&, event_value value) NOEXCEPT
{
    if (closed())
        return false;

    switch (to_chase(value))
    {
        case chase::block:
        {
            POST(do_block, to_payload<chase::block>(value).link);
            break;
        }
        case chase::reorganized:
        {
            POST(do_reorganized, to_payload<chase::reorganized>(value).link);
            break;
        }
        case chase::transaction:
        {
            POST(do_transaction, to_payload<chase::transaction>(value).link);
            break;
        }
        case chase::stop:
        {
            return false;
        }
        default:
        {
            break;
        }
    }

    return true;
}

// Top is read first, so block organized during load is applied again.
void chaser_faucet::do_load() NOEXCEPT
{
    BC_ASSERT(stranded());
    if (closed())
        return;

    last_ = database::header_link::terminal;
    size_t height{};
    const auto& query = archive();
    const auto top = query.to_top_confirmed();
    if (top.is_terminal() || !query.get_height(height, top))
    {
        fault(database::error::integrity);
        return;
    }

    std::vector<watched_tx> txs{};
    const auto ec = get_watched_txs(txs, query, stopping_, account_, zero,
        turbo_);

    if (ec == database::error::query_canceled)
        return;

    if (ec)
    {
        fault(ec);
        return;
    }

    faucet_.clear();
    apply(txs);
    height_ = height;
    last_ = top;
}

void chaser_faucet::do_block(header_t link) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (closed())
        return;

    // Block was included in load.
    if (last_ == link)
        return;

    // Blocks are not announced unless chain is current.
    const auto& query = archive();
    if (!loaded() || query.to_parent(link) != last_)
    {
        do_load();
        return;
    }

    update(query.to_transactions(link));
    last_ = link;
    ++height_;
}

void chaser_faucet::do_reorganized(header_t link) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (closed() || !loaded())
        return;

    if (last_ != link)
    {
        last_ = database::header_link::terminal;
        return;
    }

    const auto& query = archive();
    update(query.to_transactions(link));
    last_ = query.to_parent(link);
    --height_;
}

void chaser_faucet::do_transaction(transaction_t link) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (closed() || !loaded())
        return;

    update({ link });
}

// claims
// ----------------------------------------------------------------------------

void chaser_faucet::claim(const std::string& client,
    const chain::script& payee, faucet::claim_handler&& handler) NOEXCEPT
{
    if (closed())
    {
        handler(network::error::service_stopped, {});
        return;
    }

    POST(do_claim, client, payee, std::move(handler));
}

void chaser_faucet::do_claim(const std::string& client,
    const chain::script& payee, const faucet::claim_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (closed())
    {
        handler(network::error::service_stopped, {});
        return;
    }

    if (!loaded())
    {
        handler(node::error::pooling_disabled, {});
        return;
    }

    const faucet::claim claim{ client, payee, faucet::clock::now() };
    if (const auto ec = faucet_.open(claim))
    {
        handler(ec, {});
        return;
    }

    requests_.push_back({ claim, handler });
    if (is_one(requests_.size()))
        do_pay();
}

void chaser_faucet::get_state(const std::string& client,
    faucet::state_handler&& handler) NOEXCEPT
{
    if (closed())
    {
        handler(network::error::service_stopped, {});
        return;
    }

    POST(do_get_state, client, std::move(handler));
}

void chaser_faucet::do_get_state(const std::string& client,
    const faucet::state_handler& handler) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (closed())
    {
        handler(network::error::service_stopped, {});
        return;
    }

    if (!loaded())
    {
        handler(node::error::pooling_disabled, {});
        return;
    }

    handler(error::success, faucet_.get_state(client, faucet::clock::now(),
        height_));
}

// private
void chaser_faucet::do_pay() NOEXCEPT
{
    BC_ASSERT(stranded());
    if (closed())
        return;

    database::outpoints spent{};
    const auto& payee = requests_.front().claim.payee;
    if (const auto ec = faucet_.fund(spent, height_, payee))
    {
        complete(ec, {}, false);
        return;
    }

    const auto tx = faucet::to_payment(spent, wallet_.faucet_private_key,
        payee, wallet_.faucet_amount, wallet_.faucet_fee_rate);

    if (!tx)
    {
        complete(error::faucet_unsigned, {}, false);
        return;
    }

    // Single tx is minimal package.
    node_.submit(to_shared(chain::transaction_cptrs{ tx }), false,
        BIND(handle_submit, _1, _2, tx));
}

// private
void chaser_faucet::handle_submit(const code& ec, size_t,
    const chain::transaction::cptr& tx) NOEXCEPT
{
    POST(do_submitted, ec, tx);
}

// private
void chaser_faucet::do_submitted(const code& ec,
    const chain::transaction::cptr& tx) NOEXCEPT
{
    BC_ASSERT(stranded());
    if (closed())
        return;

    const auto paid = !ec || ec == node::error::duplicate_transaction;
    if (paid)
        update({ archive().to_tx(tx->hash(false)) });

    complete(ec, tx, paid);
}

// private
void chaser_faucet::complete(const code& ec,
    const chain::transaction::cptr& tx, bool paid) NOEXCEPT
{
    BC_ASSERT(stranded());

    const auto request = std::move(requests_.front());
    requests_.pop_front();
    if (!paid)
        faucet_.release(request.claim);

    request.handler(ec, tx);
    if (!requests_.empty())
    {
        POST(do_pay);
    }
}

// utility
// ----------------------------------------------------------------------------

// private
bool chaser_faucet::enabled() const NOEXCEPT
{
    return wallet_.faucet_address && archive().address_enabled();
}

// private
bool chaser_faucet::loaded() const NOEXCEPT
{
    BC_ASSERT(stranded());
    return !last_.is_terminal();
}

// private
bool chaser_faucet::is_payment(const database::tx_link& link) const NOEXCEPT
{
    const auto& query = archive();
    const auto prevouts = query.to_prevouts(link);
    return !prevouts.empty() && std::ranges::all_of(prevouts,
        [&](const auto& prevout) NOEXCEPT
        {
            const auto script = query.get_output_script(prevout);
            return script && script->hash() == key_;
        });
}

// private
void chaser_faucet::update(const database::tx_links& links) NOEXCEPT
{
    BC_ASSERT(stranded());

    const auto& query = archive();
    database::address_touches touches{};
    if (query.get_address_touches(stopping_, touches, links))
        return;

    database::tx_links touched{};
    for (size_t index{}; index < links.size(); ++index)
        if (contains(touches.at(index).keys, key_))
            touched.push_back(links.at(index));

    std::vector<watched_tx> txs{};
    const auto ec = get_watched_txs(txs, query, stopping_, account_, touched,
        turbo_);

    if (ec == database::error::query_canceled)
        return;

    if (ec)
    {
        fault(ec);
        return;
    }

    apply(txs);
}

// private
void chaser_faucet::apply(const std::vector<watched_tx>& txs) NOEXCEPT
{
    BC_ASSERT(stranded());

    for (const auto& tx: txs)
        faucet_.update(tx, !tx.height && is_payment(tx.link));
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
