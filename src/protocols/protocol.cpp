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
#include <bitcoin/server/protocols/protocol.hpp>

#include <algorithm>
#include <unordered_set>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using namespace std::placeholders;

size_t protocol::get_pruned_height() const NOEXCEPT
{
    if (!node_settings().limited_blocks)
        return {};

    const auto& system_ = system_settings();
    const auto milestone = get_active_height(system_.milestone.hash());
    const auto checkpoint = get_active_height(system_.top_checkpoint().hash());
    return std::max(milestone, checkpoint);
}

// private
size_t protocol::get_active_height(const hash_digest& hash) const NOEXCEPT
{
    const auto& query = archive();
    const auto link = query.to_header(hash);
    chain::context ctx{};

    // Uses candidate header vs. confirmed block so stripping shows at heights
    // below top checkpoint and milestone while still syncing. May result in a
    // weak branch milestone block implying a pruned height that doesn't confirm
    // (ok), which can't happen for checkpoints. Can be mitigated by setting
    // stripped on object when it's a milestone or checked object and pruning is
    // enabled. Pruning can be enabled after storage of non-stripped blocks,
    // which does not strip them.
    return query.get_context(ctx, link) &&
        query.is_candidate_header(link) ? ctx.height : zero;
}

void protocol::get_states(const node::tx_links_cptr& links, bool conflicts,
    node::pool_states_handler&& handler) NOEXCEPT
{
    if (links->empty())
    {
        handler(error::success, to_shared<database::pool_states>());
        return;
    }

    // This is a shared instance multiply-derived from network::protocol.
    const auto self = dynamic_cast<network::protocol&>(*this)
        .shared_from_sibling<server::protocol, network::protocol>();

    get_pool_states(links, conflicts,
        std::bind(&protocol::handle_get_states, self, _1, _2,
            std::move(handler)));
}

void protocol::get_stranded_states(const node::tx_links_cptr& links,
    bool conflicts, node::pool_states_handler&& handler) NOEXCEPT
{
    if (links->empty())
    {
        handler(error::success, to_shared<database::pool_states>());
        return;
    }

    // This is a shared instance multiply-derived from network::protocol.
    const auto self = dynamic_cast<network::protocol&>(*this)
        .shared_from_sibling<server::protocol, network::protocol>();

    get_pool_states(links, conflicts,
        std::bind(&protocol::handle_get_stranded_states, self, _1, _2,
            std::move(handler)));
}

void protocol::get_components(const node::pool_receipts_cptr& receipts,
    node::pool_components_handler&& handler) NOEXCEPT
{
    if (receipts->empty())
    {
        handler(error::success, to_shared<database::pool_components>());
        return;
    }

    // This is a shared instance multiply-derived from network::protocol.
    const auto self = dynamic_cast<network::protocol&>(*this)
        .shared_from_sibling<server::protocol, network::protocol>();

    get_pool_components(receipts,
        std::bind(&protocol::handle_get_components, self, _1, _2,
            std::move(handler)));
}

// private
void protocol::handle_get_states(const code& ec,
    const node::pool_states_cptr& states,
    const node::pool_states_handler& handler) NOEXCEPT
{
    network::io::post(channel_->service(), std::bind(handler, ec, states));
}

// private
void protocol::handle_get_stranded_states(const code& ec,
    const node::pool_states_cptr& states,
    const node::pool_states_handler& handler) NOEXCEPT
{
    network::io::post(channel_->strand(), std::bind(handler, ec, states));
}

// private
void protocol::handle_get_components(const code& ec,
    const node::pool_components_cptr& components,
    const node::pool_components_handler& handler) NOEXCEPT
{
    network::io::post(channel_->service(), std::bind(handler, ec, components));
}

code protocol::get_receipts(database::pool_receipts& out,
    const std::atomic_bool& cancel, const hash_digest& key, size_t limit,
    bool conflicts, database::pool_outcome outcome) const NOEXCEPT
{
    if (conflicts || outcome == database::pool_outcome::expected)
        return error::success;

    database::address_totals confirmed{};
    database::pool_receipts receipts{};
    if (const auto ec = archive().get_address_totals(cancel, confirmed,
        receipts, key, limit))
        return ec;

    out.insert(out.end(), receipts.cbegin(), receipts.cend());
    return error::success;
}

code protocol::get_pending(pending_histories& pending,
    database::tx_links& links, database::pool_receipts& receipts,
    const std::atomic_bool& cancel, const hash_digest& key, size_t limit,
    bool conflicts, database::pool_outcome outcome) const NOEXCEPT
{
    const auto turbo = database_settings().turbo;
    auto& [history, unconfirmed] = pending.emplace_back();
    if (const auto ec = archive().get_unconfirmed_history(cancel, history,
        unconfirmed, key, limit, turbo))
        return ec;

    if (const auto ec = get_receipts(receipts, cancel, key, limit, conflicts,
        outcome))
        return ec;

    links.insert(links.end(), unconfirmed.cbegin(), unconfirmed.cend());
    return error::success;
}

bool protocol::get_pending_links(database::tx_links& out,
    pending_histories& pending,
    const database::pool_states& states) const NOEXCEPT
{
    const auto& query = archive();
    std::unordered_set<database::tx_link::integer> seen{};
    for (auto& [history, unconfirmed]: pending)
    {
        if (!database::history::filter_sort_and_dedup(history, unconfirmed,
            states))
            return false;

        for (const auto& item: history)
        {
            const auto link = query.to_tx(item.tx.hash());
            if (seen.insert(link.value).second)
                out.push_back(link);
        }
    }

    return true;
}

void protocol::get_presented_states(const node::tx_links_cptr& links,
    const node::pool_receipts_cptr& receipts, bool conflicts,
    database::pool_outcome outcome,
    node::pool_states_handler&& handler) NOEXCEPT
{
    if (conflicts)
        get_pool_states(links, conflicts, std::move(handler));
    else
        get_unconfirmed_states(links, receipts, outcome, std::move(handler));
}

void protocol::get_outcome_states(const node::tx_links_cptr& links,
    const node::pool_receipts_cptr& receipts, bool conflicts,
    database::pool_outcome outcome,
    node::pool_states_handler&& handler) NOEXCEPT
{
    if (links->empty())
    {
        handler(error::success, to_shared<database::pool_states>());
        return;
    }

    // This is a shared instance multiply-derived from network::protocol.
    const auto self = dynamic_cast<network::protocol&>(*this)
        .shared_from_sibling<server::protocol, network::protocol>();

    get_presented_states(links, receipts, conflicts, outcome,
        std::bind(&protocol::handle_get_states, self, _1, _2,
            std::move(handler)));
}

void protocol::get_address_states(const node::tx_links_cptr& links,
    const std::atomic_bool& cancel, const hash_digest& key, size_t limit,
    bool conflicts, database::pool_outcome outcome,
    node::pool_states_handler&& handler) NOEXCEPT
{
    if (links->empty())
    {
        handler(error::success, to_shared<database::pool_states>());
        return;
    }

    const auto receipts = to_shared<database::pool_receipts>();
    if (const auto ec = get_receipts(*receipts, cancel, key, limit, conflicts,
        outcome))
    {
        handler(ec, {});
        return;
    }

    get_outcome_states(links, receipts, conflicts, outcome,
        std::move(handler));
}

} // namespace server
} // namespace libbitcoin
