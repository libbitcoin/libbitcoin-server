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
#include <bitcoin/server/protocols/protocol_native.hpp>

#include <atomic>
#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using namespace std::placeholders;

#define CLASS protocol_native

// The vsize of a fee histogram bin (electrs).
constexpr size_t histogram_bin = 50'000;

// The vsize of a projected block histogram bin.
constexpr size_t projection_bin = 20'000;

// Fee estimates, by mode and confirmation target in blocks.
using mode_t = node::estimate_mode;
constexpr std::array<std::pair<mode_t, std::string_view>, 4> estimate_modes
{
    std::pair{ mode_t::economical, "economical" },
    std::pair{ mode_t::conservative, "conservative" },
    std::pair{ mode_t::geometric, "geometric" },
    std::pair{ mode_t::basic, "basic" }
};
constexpr std::array<size_t, 5> estimate_targets{ 1, 3, 6, 12, 144 };
constexpr auto estimate_count = estimate_modes.size() * estimate_targets.size();

BC_PUSH_WARNING(NO_INCOMPLETE_SWITCH)
BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

void protocol_native::handle_get_tx(const code& ec, interface::tx, uint8_t,
    uint8_t media, const hash_cptr& hash, bool witness) NOEXCEPT
{
    if (stopped(ec))
        return;

    const auto& query = archive();
    const auto link = query.to_tx(*hash);
    if (query.is_pruned_tx(link))
    {
        send_not_found();
        return;
    }

    if (const auto tx = query.get_transaction(link, witness))
    {
        const auto size = tx->serialized_size(witness);
        switch (media)
        {
            case data:
                send_chunk(to_bin(*tx, size, witness));
                return;
            case text:
                send_text(to_hex(*tx, size, witness));
                return;
            case json:
                send_json(value_from(tx));
                return;
        }
    }

    send_not_found();
}

void protocol_native::handle_get_tx_header(const code& ec,
    interface::tx_header, uint8_t, uint8_t media,
    const hash_cptr& hash) NOEXCEPT
{
    if (stopped(ec))
        return;

    const auto& query = archive();
    const auto link = query.find_confirmed_block(*hash);
    if (link.is_terminal())
    {
        send_not_found();
        return;
    }

    const auto header = query.get_header(link);
    if (!header)
    {
        send_internal_server_error(database::error::integrity);
        return;
    }

    constexpr auto size = chain::header::serialized_size();
    switch (media)
    {
        case data:
            send_chunk(to_bin(*header, size));
            return;
        case text:
            send_text(to_hex(*header, size));
            return;
        case json:
            auto model = value_from(header);
            inject(model, {}, link);
            send_json(std::move(model));
            return;
    }

    send_not_found();
}

void protocol_native::handle_get_tx_details(const code& ec,
    interface::tx_details, uint8_t, uint8_t media,
    const hash_cptr& hash) NOEXCEPT
{
    if (stopped(ec))
        return;

    if (media != json)
    {
        send_not_acceptable();
        return;
    }

    const auto& query = archive();
    const auto link = query.to_tx(*hash);

    // Missing tx.
    if (link.is_terminal())
    {
        send_not_found();
        return;
    }

    uint64_t value{}, spend{};
    size_t nominal{}, maximal{};
    const auto coinbase = query.is_coinbase(link);
    if (!query.get_tx_sizes(nominal, maximal, link) ||
        !query.get_tx_value(value, link) ||
        !query.get_tx_spend(spend, link) ||
        (!coinbase && is_subtract_overflow(value, spend)))
    {
        send_internal_server_error(database::error::integrity);
        return;
    }

    // sigops and wtxid are not cached, so removed for now.
    system::json::object object
    {
        { "segregated", maximal != nominal },
        { "coinbase", coinbase },
        { "nominal", nominal },
        { "maximal", maximal },
        { "weight", chain::weighted_size(nominal, maximal) },
        { "virtual", chain::virtual_size(nominal, maximal) },
        { "value", value },
        { "spend", spend },
        { "fee", floored_subtract(value, spend) }
    };

    if (query.is_pruned_tx(link))
        erase_witness_sizes(object);

    const auto block = query.find_strong(link);
    if (!block.is_terminal() && query.is_confirmed_block(block))
    {
        size_t position{};
        database::context context{};
        if (!query.get_context(context, block) ||
            !query.get_tx_position(position, link, block))
        {
            send_internal_server_error(database::error::integrity);
            return;
        }

        object["confirmed"] = system::json::object
        {
            { "height", context.height },
            { "position", position }
        };

        send_json(std::move(object));
        return;
    }

    const auto details = std::make_shared<system::json::object>(
        std::move(object));
    get_stranded_states(to_shared(database::tx_links{ link.value }), true,
        BIND(complete_get_tx_details, _1, _2, link, details, gate()));
}

void protocol_native::complete_get_tx_details(const code& ec,
    const node::pool_states_cptr& states, const database::tx_link& link,
    const std::shared_ptr<system::json::object>& details,
    const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec)
    {
        send_internal_server_error(ec);
        return;
    }

    if (is_confirmable(*states, link))
        (*details)["confirmable"] = true;

    const auto pooled = states->find(link.value);
    if (pooled != states->cend())
        (*details)["time"] = pooled->second.time;

    send_json(std::move(*details));
}

void protocol_native::handle_get_tx_subscribe(const code& ec,
    interface::tx_subscribe, uint8_t, uint8_t media, bool stop) NOEXCEPT
{
    if (stopped(ec))
        return;

    tx_subscribe_.store(to_media(stop, media), std::memory_order_relaxed);
    send_empty();
}

// notify
void protocol_native::do_transaction(node::transaction_t link,
    media_type media) NOEXCEPT
{
    BC_ASSERT(stranded());

    const auto hash = archive().get_tx_key(link);
    switch (to_value(media))
    {
        case data:
            notify_chunk(to_chunk(hash));
            return;
        case text:
            notify_text(encode_base16(hash));
            return;
        case json:
            notify_json("tx", value_from(encode_hash(hash)));
            return;
    }
}

void protocol_native::handle_post_tx_broadcast(const code& ec,
    interface::tx_broadcast, uint8_t, uint8_t media,
    const chain::transaction::cptr& tx) NOEXCEPT
{
    if (stopped(ec))
        return;

    submit_tx(tx, false, media);
}

void protocol_native::handle_post_tx_test(const code& ec,
    interface::tx_test, uint8_t, uint8_t media,
    const chain::transaction::cptr& tx) NOEXCEPT
{
    if (stopped(ec))
        return;

    submit_tx(tx, true, media);
}

// private
void protocol_native::submit_tx(const chain::transaction::cptr& tx,
    bool test, uint8_t media) NOEXCEPT
{
    // A single tx is the minimal package.
    submit(to_shared(chain::transaction_cptrs{ tx }), test,
        BIND(handle_submit_tx, _1, _2, tx, media, gate()));
}

// private
void protocol_native::handle_submit_tx(const code& ec, size_t,
    const chain::transaction::cptr& tx, uint8_t media,
    const gate_t::ptr& gate) NOEXCEPT
{
    POST(complete_submit_tx, ec, tx, media, gate);
}

// private
void protocol_native::complete_submit_tx(const code& ec,
    const chain::transaction::cptr& tx, uint8_t media,
    const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec && ec != node::error::duplicate_transaction)
    {
        send_rejected(ec);
        return;
    }

    const auto hash = tx->hash(false);
    switch (media)
    {
        case data:
            send_chunk(to_chunk(hash));
            return;
        case text:
            send_text(encode_base16(hash));
            return;
        case json:
            send_json(value_from(encode_hash(hash)));
            return;
    }

    send_not_found();
}

void protocol_native::handle_get_template_subscribe(const code& ec,
    interface::template_subscribe, uint8_t, uint8_t media, bool stop) NOEXCEPT
{
    if (stopped(ec))
        return;

    // Templates are built for notification only while demanded.
    const auto prior = template_subscribe_.exchange(to_media(stop, media));
    if (prior == media_type::unknown && !stop)
        demand_template(true);
    else if (prior != media_type::unknown && stop)
        demand_template(false);

    send_empty();
}

// notify
void protocol_native::do_template(node::height_t height,
    media_type media) NOEXCEPT
{
    BC_ASSERT(stranded());

    const auto value = possible_narrow_cast<uint32_t>(height);
    switch (to_value(media))
    {
        case data:
            notify_chunk(to_chunk(to_little_endian(value)));
            return;
        case text:
            notify_text(encode_base16(to_little_endian(value)));
            return;
        case json:
            notify_json("template", value);
            return;
    }
}

void protocol_native::handle_get_template(const code& ec,
    interface::template_, uint8_t, uint8_t media, uint32_t height) NOEXCEPT
{
    if (stopped(ec))
        return;

    if (media != json)
    {
        send_not_acceptable();
        return;
    }

    get_template_view(height, template_view::summary, media);
}

void protocol_native::handle_get_template_txs(const code& ec,
    interface::template_txs, uint8_t, uint8_t media, uint32_t height) NOEXCEPT
{
    if (stopped(ec))
        return;

    get_template_view(height, template_view::txs, media);
}

void protocol_native::handle_get_template_txs_details(const code& ec,
    interface::template_txs_details, uint8_t, uint8_t media,
    uint32_t height) NOEXCEPT
{
    if (stopped(ec))
        return;

    get_template_view(height, template_view::details, media);
}

// private
// The template of the next block is held, and blocks above it are those the
// pool drains to after it.
void protocol_native::get_template_view(uint32_t height, template_view view,
    uint8_t media) NOEXCEPT
{
    if (height <= archive().get_top_confirmed())
    {
        send_not_found();
        return;
    }

    get_template(false,
        BIND(handle_template, _1, _2, height, view, media, gate()));
}

void protocol_native::handle_template(const code& ec,
    const node::block_template::cptr& held, uint32_t height,
    template_view view, uint8_t media, const gate_t::ptr& gate) NOEXCEPT
{
    POST(complete_get_template, ec, held, height, view, media, gate);
}

void protocol_native::complete_get_template(const code& ec,
    const node::block_template::cptr& held, uint32_t height,
    template_view view, uint8_t media, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec)
    {
        send_template_error(ec);
        return;
    }

    const auto next = add1(archive().get_top_confirmed());
    if (height < next)
    {
        send_not_found();
        return;
    }

    // A template held for another height is of a chain that has since moved.
    if (held->context.height != next)
    {
        get_template(false,
            BIND(handle_template, _1, _2, height, view, media, gate));
        return;
    }

    if (height == next)
    {
        send_template_view(held->context, held->links, held->fees, view,
            media);
        return;
    }

    get_successor(held->sequence, height,
        BIND(handle_successor, _1, _2, held, height, view, media, gate));
}

void protocol_native::handle_successor(const code& ec,
    const node::pool_template_cptr& successor,
    const node::block_template::cptr& held, uint32_t height,
    template_view view, uint8_t media, const gate_t::ptr& gate) NOEXCEPT
{
    POST(complete_get_successor, ec, successor, held, height, view, media,
        gate);
}

// A successor of a template since replaced is taken from the replacement.
void protocol_native::complete_get_successor(const code& ec,
    const node::pool_template_cptr& successor,
    const node::block_template::cptr& held, uint32_t height,
    template_view view, uint8_t media, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec)
    {
        send_template_error(ec);
        return;
    }

    if (!successor)
    {
        if (template_generation() != held->sequence)
            get_template(false,
                BIND(handle_template, _1, _2, height, view, media, gate));
        else
            send_not_found();

        return;
    }

    auto context = held->context;
    context.height = height;
    send_template_view(context, successor->links, successor->fees, view,
        media);
}

void protocol_native::send_template_error(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec != node::error::pooling_disabled)
    {
        send_internal_server_error(ec);
        return;
    }

    if (network_settings().enable_relay)
        send_service_unavailable();
    else
        send_not_implemented();
}

void protocol_native::send_template_view(const chain::context& context,
    const database::tx_links& links, uint64_t fees, template_view view,
    uint8_t media) NOEXCEPT
{
    BC_ASSERT(stranded());

    switch (view)
    {
        case template_view::summary:
            send_template_summary(context.height, links, fees);
            return;
        case template_view::txs:
            send_template_txs(links, media);
            return;
        case template_view::details:
            send_template_txs_details(context, links, fees, media);
            return;
    }
}

void protocol_native::send_template_summary(size_t height,
    const database::tx_links& links, uint64_t fees) NOEXCEPT
{
    BC_ASSERT(stranded());
    const auto& query = archive();
    size_t nominal{}, maximal{};
    for (const auto& link: links)
    {
        size_t light{}, heavy{};
        if (!query.get_tx_sizes(light, heavy, link))
        {
            send_internal_server_error(database::error::integrity);
            return;
        }

        nominal = ceilinged_add(nominal, light);
        maximal = ceilinged_add(maximal, heavy);
    }

    auto roots = to_roots(links);
    std::vector<bool> labeled(roots.size(), false);
    size_t clusters{};
    for (size_t index{}; index < roots.size(); ++index)
    {
        const auto root = to_root(roots, index);
        if (!labeled.at(root))
        {
            labeled.at(root) = true;
            ++clusters;
        }
    }

    send_json(system::json::object
    {
        { "height", height },
        { "count", links.size() },
        { "virtual", chain::virtual_size(nominal, maximal) },
        { "weight", chain::weighted_size(nominal, maximal) },
        { "fees", fees },
        { "clusters", clusters }
    });
}

void protocol_native::send_template_txs(const database::tx_links& links,
    uint8_t media) NOEXCEPT
{
    BC_ASSERT(stranded());

    // Position zero is the coinbase, which is not of the template.
    const auto txids = archive().get_merkle_leaves(links);
    const auto size = txids.size() * hash_size;
    const auto bytes = pointer_cast<const uint8_t>(txids.data());
    switch (media)
    {
        case data:
            send_chunk(to_chunk({ bytes, std::next(bytes, size) }));
            return;
        case text:
            send_text(encode_base16({ bytes, std::next(bytes, size) }));
            return;
        case json:
        {
            system::json::array out(txids.size());
            std::ranges::transform(txids, out.begin(),
                [](const auto& hash) { return encode_hash(hash); });
            send_json(std::move(out));
            return;
        }
    }

    send_not_acceptable();
}

void protocol_native::send_template_txs_details(const chain::context& context,
    const database::tx_links& links, uint64_t fees, uint8_t media) NOEXCEPT
{
    BC_ASSERT(stranded());
    tx_details txs{};
    if (!to_tx_details(txs, links, to_roots(links)))
    {
        send_internal_server_error(database::error::integrity);
        return;
    }

    const auto weight = size_t{ node_settings().mine.coinbase_weight };
    const auto base = floored_subtract(weight, coinbase_witness_size) /
        chain::light_weight_factor;
    const auto maximal = base + coinbase_witness_size;
    const auto nominal = floored_subtract(maximal,
        coinbase_witness_size + coinbase_commitment_size);
    const auto bip42 = context.is_enabled(chain::flags::bip42_rule);
    const auto reward = ceilinged_add(to_subsidy(context.height, bip42), fees);

    tx_details out{};
    out.reserve(add1(txs.size()));
    out.push_back(tx_detail
    {
        possible_narrow_cast<uint32_t>(nominal),
        possible_narrow_cast<uint32_t>(maximal),
        reward,
        reward,
        0u,
        0u,
        0u
    });

    for (auto& tx: txs)
    {
        ++tx.cluster;
        out.push_back(tx);
    }

    send_tx_details(out, media);
}

void protocol_native::handle_get_txs(const code& ec, interface::txs,
    uint8_t, uint8_t) NOEXCEPT
{
    if (stopped(ec))
        return;

    send_not_implemented();
}

void protocol_native::handle_get_txs_details(const code& ec,
    interface::txs_details, uint8_t, uint8_t) NOEXCEPT
{
    if (stopped(ec))
        return;

    send_not_implemented();
}

void protocol_native::handle_get_txs_confirmed(const code& ec,
    interface::txs_confirmed, uint8_t, uint8_t) NOEXCEPT
{
    if (stopped(ec))
        return;

    send_not_implemented();
}

void protocol_native::handle_get_txs_confirmed_details(const code& ec,
    interface::txs_confirmed_details, uint8_t, uint8_t) NOEXCEPT
{
    if (stopped(ec))
        return;

    send_not_implemented();
}

void protocol_native::handle_get_txs_unconfirmed(const code& ec,
    interface::txs_unconfirmed, uint8_t, uint8_t media) NOEXCEPT
{
    if (stopped(ec))
        return;

    get_txs_unconfirmed(false, media);
}

void protocol_native::handle_get_txs_unconfirmed_details(const code& ec,
    interface::txs_unconfirmed_details, uint8_t, uint8_t media) NOEXCEPT
{
    if (stopped(ec))
        return;

    get_txs_unconfirmed(true, media);
}

void protocol_native::get_txs_unconfirmed(bool details, uint8_t media) NOEXCEPT
{
    if (details)
        get_confirmable_times(true,
            BIND(handle_txs_unconfirmed_times, _1, _2, media, gate()));
    else
        get_confirmable_txs(true,
            BIND(handle_txs_unconfirmed, _1, _2, media, gate()));
}

void protocol_native::handle_txs_unconfirmed(const code& ec,
    const node::tx_links_cptr& links, uint8_t media,
    const gate_t::ptr& gate) NOEXCEPT
{
    constexpr auto details = false;
    POST(complete_get_txs_unconfirmed, ec, links, node::pool_times_cptr{},
        details, media, gate);
}

void protocol_native::handle_txs_unconfirmed_times(const code& ec,
    const node::pool_times_cptr& times, uint8_t media,
    const gate_t::ptr& gate) NOEXCEPT
{
    constexpr auto details = true;
    POST(complete_get_txs_unconfirmed, ec, node::tx_links_cptr{}, times,
        details, media, gate);
}

void protocol_native::complete_get_txs_unconfirmed(const code& ec,
    const node::tx_links_cptr& links, const node::pool_times_cptr& times,
    bool details, uint8_t media, const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec == node::error::pooling_disabled)
    {
        if (network_settings().enable_relay)
            send_service_unavailable();
        else
            send_not_implemented();

        return;
    }

    if (ec)
    {
        send_internal_server_error(ec);
        return;
    }

    if (details)
    {
        database::tx_links txs(times->size());
        std::ranges::transform(*times, txs.begin(),
            [](const auto& pooled) NOEXCEPT { return pooled.tx; });

        tx_details out{};
        if (!to_tx_details(out, txs, to_roots(txs)))
        {
            send_internal_server_error(database::error::integrity);
            return;
        }

        for (size_t index{}; index < txs.size(); ++index)
            out.at(index).time = times->at(index).time;

        send_tx_details(out, media, true);
        return;
    }

    const auto& query = archive();
    hashes txids(links->size());
    std::ranges::transform(*links, txids.begin(),
        [&](const auto& link) NOEXCEPT { return query.get_tx_key(link); });

    const auto size = txids.size() * hash_size;
    const auto bytes = pointer_cast<const uint8_t>(txids.data());
    switch (media)
    {
        case data:
            send_chunk(to_chunk({ bytes, std::next(bytes, size) }));
            return;
        case text:
            send_text(encode_base16({ bytes, std::next(bytes, size) }));
            return;
        case json:
        {
            system::json::array out(txids.size());
            std::ranges::transform(txids, out.begin(),
                [](const auto& hash) { return encode_hash(hash); });
            send_json(std::move(out));
            return;
        }
    }

    send_not_acceptable();
}

void protocol_native::handle_get_fees(const code& ec, interface::fees,
    uint8_t, uint8_t media) NOEXCEPT
{
    if (stopped(ec))
        return;

    if (media != json)
    {
        send_not_acceptable();
        return;
    }

    get_confirmable_fees(false, BIND(handle_fees, _1, _2, gate()));
}

void protocol_native::handle_get_fees_recommended(const code& ec,
    interface::fees_recommended, uint8_t, uint8_t media) NOEXCEPT
{
    if (stopped(ec))
        return;

    if (media != json)
    {
        send_not_acceptable();
        return;
    }

    get_projection(recommended_blocks,
        BIND(handle_fees_recommended, _1, _2, gate()));
}

void protocol_native::handle_get_retarget(const code& ec,
    interface::retarget, uint8_t, uint8_t media) NOEXCEPT
{
    if (stopped(ec))
        return;

    if (media != json)
    {
        send_not_acceptable();
        return;
    }

    const auto& settings = system_settings();
    if (!settings.forks.retarget)
    {
        send_not_implemented();
        return;
    }

    // The chain may reorganize below the top while reading.
    retarget_state state{};
    const auto& query = archive();
    const auto top = query.get_top_confirmed();
    const auto result = get_retarget_state(state, query, settings, top);
    if (result == database::error::not_found)
    {
        send_service_unavailable();
        return;
    }

    if (result)
    {
        send_internal_server_error(result);
        return;
    }

    const auto now = network::unix_time();
    const auto retarget = to_retarget_estimate(state, settings, now);
    const auto remaining = retarget.remaining * retarget.adjusted;

    send_json(system::json::object
    {
        { "height", retarget.height },
        { "interval", settings.retargeting_interval() },
        { "next", retarget.next },
        { "remaining", retarget.remaining },
        { "progress", retarget.progress },
        { "change", retarget.change },
        { "previous", retarget.previous },
        { "start", state.start },
        { "estimate", to_floored_integer<uint64_t>(now + remaining) },
        { "expected", retarget.expected },
        { "average", retarget.average },
        { "adjusted", retarget.adjusted },
        { "offset", retarget.offset }
    });
}

void protocol_native::handle_fees(const code& ec,
    const node::fee_rates_cptr& rates, const gate_t::ptr& gate) NOEXCEPT
{
    POST(complete_get_fees, ec, rates, gate);
}

void protocol_native::complete_get_fees(const code& ec,
    const node::fee_rates_cptr& rates, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    // Closed pool is not implemented with relay disabled, and is otherwise
    // unavailable until it opens.
    if (ec == node::error::pooling_disabled)
    {
        if (network_settings().enable_relay)
            send_service_unavailable();
        else
            send_not_implemented();

        return;
    }

    if (ec)
    {
        send_internal_server_error(ec);
        return;
    }

    system::json::object estimates{};
    for (const auto& mode: estimate_modes)
        estimates[mode.second] = system::json::object{};

    const auto summary = to_fee_summary(*rates, histogram_bin);
    const auto fees = emplace_shared<system::json::object>(system::json::object
    {
        { "count", summary.count },
        { "virtual", summary.vsize },
        { "fee", summary.fee },
        { "histogram", system::json::value_from(summary.histogram) },
        { "estimates", std::move(estimates) },
        { "projection", nullptr }
    });

    estimate_fees(zero, fees, gate);
}

// Estimates are made in turn, so that each continues one pool projection.
void protocol_native::estimate_fees(size_t index, const fees_ptr& fees,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (index == estimate_count)
    {
        get_projection(estimate_targets.back(),
            BIND(handle_projection, _1, _2, fees, gate));
        return;
    }

    // The estimator targets the next block as zero.
    const auto mode = estimate_modes.at(index / estimate_targets.size()).first;
    const auto target = estimate_targets.at(index % estimate_targets.size());
    estimate(sub1(target), mode,
        BIND(handle_estimate_fees, _1, _2, index, fees, gate));
}

void protocol_native::handle_estimate_fees(const code& ec, uint64_t rate,
    size_t index, const fees_ptr& fees, const gate_t::ptr& gate) NOEXCEPT
{
    POST(complete_estimate_fees, ec, rate, index, fees, gate);
}

// Rates are sat per virtual kilobyte, published as sat per virtual byte.
void protocol_native::complete_estimate_fees(const code& ec, uint64_t rate,
    size_t index, const fees_ptr& fees, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec == node::error::estimate_disabled ||
        ec == node::error::estimate_premature)
    {
        (*fees)["estimates"] = nullptr;
        send_json(std::move(*fees));
        return;
    }

    if (ec && ec != node::error::estimate_false)
    {
        send_internal_server_error(ec);
        return;
    }

    const auto name = estimate_modes.at(index / estimate_targets.size()).second;
    const auto target = estimate_targets.at(index % estimate_targets.size());
    auto& estimates = (*fees)["estimates"].as_object()[name].as_object();
    if (ec)
        estimates[std::to_string(target)] = nullptr;
    else
        estimates[std::to_string(target)] = to_floating(rate) / 1'000.0;

    estimate_fees(add1(index), fees, gate);
}

void protocol_native::handle_projection(const code& ec,
    const node::pool_blocks_cptr& blocks, const fees_ptr& fees,
    const gate_t::ptr& gate) NOEXCEPT
{
    POST(complete_projection, ec, blocks, fees, gate);
}

// Rates are sat per virtual byte and sizes chargeable virtual bytes.
void protocol_native::complete_projection(const code& ec,
    const node::pool_blocks_cptr& blocks, const fees_ptr& fees,
    const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    if (ec == node::error::estimate_disabled ||
        ec == node::error::estimate_premature)
    {
        send_json(std::move(*fees));
        return;
    }

    if (ec)
    {
        send_internal_server_error(ec);
        return;
    }

    (*fees)["projection"] = system::json::value_from(
        to_projection_histograms(*blocks, projection_bin));

    send_json(std::move(*fees));
}

void protocol_native::handle_fees_recommended(const code& ec,
    const node::pool_blocks_cptr& blocks, const gate_t::ptr& gate) NOEXCEPT
{
    POST(complete_fees_recommended, ec, blocks, gate);
}

// Rates are sat per virtual byte, to the sat per virtual kilobyte.
void protocol_native::complete_fees_recommended(const code& ec,
    const node::pool_blocks_cptr& blocks, const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    // Projection is not implemented with relay disabled, and is otherwise
    // unavailable until the pool opens.
    if (ec == node::error::estimate_disabled)
    {
        send_not_implemented();
        return;
    }

    if (ec == node::error::estimate_premature)
    {
        send_service_unavailable();
        return;
    }

    if (ec)
    {
        send_internal_server_error(ec);
        return;
    }

    constexpr auto per_vbyte = 1'000.0;
    const auto minimum = node_settings().pool.minimum_fee_rate_();
    const auto fees = to_recommended_fees(*blocks, minimum, one);

    send_json(system::json::object
    {
        { "fastest", to_floating(fees.fastest) / per_vbyte },
        { "half_hour", to_floating(fees.half_hour) / per_vbyte },
        { "hour", to_floating(fees.hour) / per_vbyte },
        { "economy", to_floating(fees.economy) / per_vbyte },
        { "minimum", to_floating(fees.minimum) / per_vbyte }
    });
}

BC_POP_WARNING()
BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
