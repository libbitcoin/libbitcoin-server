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
#include <numeric>
#include <optional>
#include <unordered_map>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/parsers/parsers.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using namespace network;
using namespace std::placeholders;
constexpr auto relaxed = std::memory_order_relaxed;

#define CLASS protocol_native
#define SUBSCRIBE_NATIVE(method, ...) \
    subscribe<CLASS>(&CLASS::method, __VA_ARGS__)

// A transaction from its base16 encoding, null if invalid.
static chain::transaction::cptr to_transaction(const std::string& hex) NOEXCEPT
{
    read::base16::copy reader{ hex };
    const auto tx = to_shared<chain::transaction>(reader, true);
    return tx->is_valid() && reader.is_exhausted() ? tx : nullptr;
}

// A transaction from its wire encoding, null if invalid.
static chain::transaction::cptr to_transaction(const data_chunk& data) NOEXCEPT
{
    read::bytes::copy reader{ data };
    const auto tx = to_shared<chain::transaction>(reader, true);
    return tx->is_valid() && reader.is_exhausted() ? tx : nullptr;
}

// Start.
// ----------------------------------------------------------------------------

void protocol_native::start() NOEXCEPT
{
    BC_ASSERT(stranded());

    if (started())
        return;

    allow("POST");

    // Chaser subscription is asynchronous, events may be missed.
    subscribe_chase(BIND(handle_chase, _1, _2));

    // Configuration methods.
    SUBSCRIBE_NATIVE(handle_get_configuration, _1, _2, _3, _4);

    // Top methods.
    SUBSCRIBE_NATIVE(handle_get_top, _1, _2, _3, _4);
    SUBSCRIBE_NATIVE(handle_get_top_subscribe, _1, _2, _3, _4, _5);
    SUBSCRIBE_NATIVE(handle_get_top_chain, _1, _2, _3, _4, _5);
    SUBSCRIBE_NATIVE(handle_get_top_height, _1, _2, _3, _4, _5);

    // Block methods.
    SUBSCRIBE_NATIVE(handle_get_block, _1, _2, _3, _4, _5, _6, _7, _8);
    SUBSCRIBE_NATIVE(handle_get_block_header, _1, _2, _3, _4, _5, _6, _7);
    SUBSCRIBE_NATIVE(handle_get_block_header_context, _1, _2, _3, _4, _5, _6, _7);
    SUBSCRIBE_NATIVE(handle_get_block_details, _1, _2, _3, _4, _5, _6, _7);
    SUBSCRIBE_NATIVE(handle_get_block_txs, _1, _2, _3, _4, _5, _6, _7);
    SUBSCRIBE_NATIVE(handle_get_block_txs_details, _1, _2, _3, _4, _5, _6, _7);
    SUBSCRIBE_NATIVE(handle_get_block_filter, _1, _2, _3, _4, _5, _6, _7, _8);
    SUBSCRIBE_NATIVE(handle_get_block_filter_hash, _1, _2, _3, _4, _5, _6, _7, _8);
    SUBSCRIBE_NATIVE(handle_get_block_filter_header, _1, _2, _3, _4, _5, _6, _7, _8);
    SUBSCRIBE_NATIVE(handle_get_block_tx, _1, _2, _3, _4, _5, _6, _7, _8, _9);
    SUBSCRIBE_NATIVE(handle_get_block_tx_input_script, _1, _2, _3, _4, _5, _6, _7, _8, _9);
    SUBSCRIBE_NATIVE(handle_get_block_tx_output_script, _1, _2, _3, _4, _5, _6, _7, _8, _9);
    SUBSCRIBE_NATIVE(handle_get_block_subscribe, _1, _2, _3, _4, _5);

    // Transaction methods.
    SUBSCRIBE_NATIVE(handle_get_tx, _1, _2, _3, _4, _5, _6);
    SUBSCRIBE_NATIVE(handle_get_tx_header, _1, _2, _3, _4, _5);
    SUBSCRIBE_NATIVE(handle_get_tx_details, _1, _2, _3, _4, _5);
    SUBSCRIBE_NATIVE(handle_get_tx_subscribe, _1, _2, _3, _4, _5);
    SUBSCRIBE_NATIVE(handle_post_tx_broadcast, _1, _2, _3, _4, _5);
    SUBSCRIBE_NATIVE(handle_post_tx_test, _1, _2, _3, _4, _5);

    // Input methods.
    SUBSCRIBE_NATIVE(handle_get_inputs, _1, _2, _3, _4, _5, _6);
    SUBSCRIBE_NATIVE(handle_get_input, _1, _2, _3, _4, _5, _6, _7);
    SUBSCRIBE_NATIVE(handle_get_input_script, _1, _2, _3, _4, _5, _6);
    SUBSCRIBE_NATIVE(handle_get_input_witness, _1, _2, _3, _4, _5, _6);

    // Output methods.
    SUBSCRIBE_NATIVE(handle_get_outputs, _1, _2, _3, _4, _5);
    SUBSCRIBE_NATIVE(handle_get_output, _1, _2, _3, _4, _5, _6);
    SUBSCRIBE_NATIVE(handle_get_output_script, _1, _2, _3, _4, _5, _6);
    SUBSCRIBE_NATIVE(handle_get_output_spender, _1, _2, _3, _4, _5, _6);
    SUBSCRIBE_NATIVE(handle_get_output_spenders, _1, _2, _3, _4, _5, _6);
    SUBSCRIBE_NATIVE(handle_get_output_subscribe, _1, _2, _3, _4, _5, _6, _7);

    // Address methods.
    SUBSCRIBE_NATIVE(handle_get_address, _1, _2, _3, _4, _5, _6);
    SUBSCRIBE_NATIVE(handle_get_address_confirmed, _1, _2, _3, _4, _5, _6);
    SUBSCRIBE_NATIVE(handle_get_address_unconfirmed, _1, _2, _3, _4, _5, _6);
    SUBSCRIBE_NATIVE(handle_get_address_balance, _1, _2, _3, _4, _5, _6);
    SUBSCRIBE_NATIVE(handle_get_address_subscribe, _1, _2, _3, _4, _5, _6, _7);

    // Account methods.
    SUBSCRIBE_NATIVE(handle_get_account, _1, _2, _3, _4, _5, _6, _7);
    SUBSCRIBE_NATIVE(handle_get_account_confirmed, _1, _2, _3, _4, _5, _6, _7);
    SUBSCRIBE_NATIVE(handle_get_account_unconfirmed, _1, _2, _3, _4, _5, _6, _7);
    SUBSCRIBE_NATIVE(handle_get_account_balance, _1, _2, _3, _4, _5, _6, _7);
    SUBSCRIBE_NATIVE(handle_get_account_subscribe, _1, _2, _3, _4, _5, _6, _7, _8);

    // Fee methods.
    SUBSCRIBE_NATIVE(handle_get_template, _1, _2, _3, _4, _5);
    SUBSCRIBE_NATIVE(handle_get_template_txs, _1, _2, _3, _4, _5);
    SUBSCRIBE_NATIVE(handle_get_template_txs_details, _1, _2, _3, _4, _5);
    SUBSCRIBE_NATIVE(handle_get_template_subscribe, _1, _2, _3, _4, _5);
    SUBSCRIBE_NATIVE(handle_get_fees, _1, _2, _3, _4);

    // Header methods.
    SUBSCRIBE_NATIVE(handle_get_headers, _1, _2, _3, _4);
    SUBSCRIBE_NATIVE(handle_get_headers_confirmed, _1, _2, _3, _4);
    SUBSCRIBE_NATIVE(handle_get_headers_candidate, _1, _2, _3, _4);
    SUBSCRIBE_NATIVE(handle_get_headers_top, _1, _2, _3, _4);

    // Transactions methods.
    SUBSCRIBE_NATIVE(handle_get_txs, _1, _2, _3, _4);
    SUBSCRIBE_NATIVE(handle_get_txs_details, _1, _2, _3, _4);
    SUBSCRIBE_NATIVE(handle_get_txs_confirmed, _1, _2, _3, _4);
    SUBSCRIBE_NATIVE(handle_get_txs_confirmed_details, _1, _2, _3, _4);
    SUBSCRIBE_NATIVE(handle_get_txs_unconfirmed, _1, _2, _3, _4);
    SUBSCRIBE_NATIVE(handle_get_txs_unconfirmed_details, _1, _2, _3, _4);

    // Faucet methods.
    SUBSCRIBE_NATIVE(handle_post_faucet, _1, _2, _3, _4, _5);
    SUBSCRIBE_NATIVE(handle_get_faucet, _1, _2, _3, _4);
    protocol_html::start();
}

void protocol_native::stopping(const code& ec) NOEXCEPT
{
    BC_ASSERT(stranded());
    stopping_.store(true);
    if (template_subscribe_.exchange(media_type::unknown) != media_type::unknown)
        demand_template(false);

    dispatcher_.stop(ec);
    unsubscribe_chase();
    protocol_html::stopping(ec);
}

std::string protocol_native::allowed(
    const http::request& request) const NOEXCEPT
{
    rpc::request_t model{};
    if (to_target(model, request.target()))
        return protocol_html::allowed(request);

    if (model.method == interface::faucet::name)
        return "GET, HEAD, POST";

    return takes_body(model.method) ? "POST" : "GET, HEAD";
}

// Handle post method.
// ----------------------------------------------------------------------------

void protocol_native::handle_receive_post(const code& ec,
    const http::method::post::cptr& post) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped(ec))
        return;

    if (!http::is_origin_form(post->target()))
    {
        send_bad_target({}, *post);
        return;
    }

    if (!is_allowed_origin(*post, post->version()))
    {
        send_forbidden(*post);
        return;
    }

    if (!is_allowed_host(*post, post->version()))
    {
        send_bad_host(*post);
        return;
    }

    set_request(post);

    BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
    const auto target = post->target();
    BC_POP_WARNING()

    rpc::request_t model{};
    if (const auto fault = to_target(model, target))
    {
        send_bad_target(fault, *reset_request());
        return;
    }

    to_post(model);
    if (!takes_body(model.method))
    {
        send_method_not_allowed();
        return;
    }

    if (!native_query(model, *post))
    {
        send_bad_request();
        return;
    }

    const auto media = get_media(model);
    if (media == media_type::unknown || media == media_type::text_html)
    {
        send_not_acceptable();
        return;
    }

    const auto& body = post->body();
    const auto valid = body.contains<http::string_value>() ?
        set_body(model, body.get<http::string_value>()) :
        body.contains<http::data_value>() &&
            set_body(model, body.get<http::data_value>());

    if (!valid)
    {
        send_bad_request();
        return;
    }

    // The credential may be restricted to a subset of interface methods.
    if (!permitted(model.method))
    {
        send_forbidden();
        return;
    }

    if (dispatcher_.notify(model))
        send_bad_request();
}

// Dispatch.
// ----------------------------------------------------------------------------

bool protocol_native::try_dispatch_object(const http::request& request) NOEXCEPT
{
    BC_ASSERT(stranded());

    BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
    const auto target = request.target();
    BC_POP_WARNING()

    rpc::request_t model{};
    if (const auto ec = to_target(model, target))
    {
        // A target without a version or requesting html is a page request.
        if (ec == error::missing_version || ec == error::empty_path ||
            is_page_request(request))
            return false;

        send_bad_target(ec, *reset_request());
        return true;
    }

    if (takes_body(model.method))
    {
        send_method_not_allowed();
        return true;
    }

    // No media defaults injected for an http request.
    if (!native_query(model, request))
    {
        send_bad_request();
        return true;
    }

    const auto media = get_media(model);
    if (media == media_type::unknown)
    {
        send_not_acceptable();
        return true;
    }

    // Falls through to html page dispatch.
    if (media == media_type::text_html)
        return false;

    // The credential may be restricted to a subset of interface methods.
    if (!permitted(model.method))
    {
        send_forbidden();
        return true;
    }

    if (dispatcher_.notify(model))
        send_bad_request();

    return true;
}

bool protocol_native::is_page_request(
    const http::request& request) const NOEXCEPT
{
    rpc::request_t model{ .params = rpc::object_t{} };
    return native_query(model, request) &&
        get_media(model) == media_type::text_html;
}

void protocol_native::dispatch_websocket(const http::request& request) NOEXCEPT
{
    BC_ASSERT(stranded());

    // ws frames carry no headers, so ws authorization is enforced here, not by
    // channel (established by basic auth on upgrade request).
    if (!authorized())
    {
        send_unauthorized(request);
        return;
    }

    // Native websocket interface supports only string requests.
    if (!request.body().contains<http::string_value>())
    {
        send_not_acceptable(request);
        return;
    }

    // Target with query string is passed via websocket string body, and a
    // body-bearing target is delimited from its body by the first newline.
    const auto frame = request.body().get<http::string_value>();
    const auto split = frame.find('\n');
    const auto target = frame.substr(zero, split);

    rpc::request_t model{};
    if (const auto ec = to_target(model, target))
    {
        send_bad_target(ec, request);
        return;
    }

    if (split != std::string::npos)
        to_post(model);

    // Default to json by simulating a json accept header (format overrides).
    if (!native_query(model, target, { media_type::application_json }))
    {
        send_bad_request(request);
        return;
    }

    if (get_media(model) == media_type::text_html)
    {
        send_not_acceptable(request);
        return;
    }

    if (takes_body(model.method))
    {
        if (split == std::string::npos ||
            !set_body(model, frame.substr(add1(split))))
        {
            send_bad_request(request);
            return;
        }
    }

    // The credential may be restricted to a subset of interface methods.
    if (!permitted(model.method))
    {
        send_forbidden(request);
        return;
    }

    if (dispatcher_.notify(model))
        send_bad_request(request);
}

// Senders.
// ----------------------------------------------------------------------------

void protocol_native::send_not_found(const http::request& request) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (websocket())
    {
        send_empty();
        return;
    }

    protocol_html::send_not_found(request);
}

void protocol_native::send_rejected(const code& reason) NOEXCEPT
{
    BC_ASSERT(stranded());
    auto response = to_response(http::status::bad_request);
    const auto media = http::from_media_type(media_type::text_plain);
    response.set(http::field::content_type, media);
    response.body() = reason.message();
    response.prepare_payload();
    SEND(std::move(response), handle_complete, _1, error::success);
}

// Event handlers.
// ----------------------------------------------------------------------------

bool protocol_native::handle_chase(const code&,
    node::event_value value) NOEXCEPT
{
    // Do not pass ec to stopped as it is not a call status.
    if (stopped())
        return false;

    if (!websocket())
        return true;

    switch (node::to_chase(value))
    {
        case node::chase::block:
        {
            const auto block = node::to_payload<node::chase::block>(value);

            auto media = top_subscribe_.load(relaxed);
            if (media != media_type::unknown)
            {
                POST(do_top, media);
            }

            // No block emission for a fork point (start/reorg).
            media = block_subscribe_.load(relaxed);
            if (media != media_type::unknown)
            {
                POST(do_block, block.link, media);
            }

            if (address_subscribe_.load(relaxed) != media_type::unknown)
            {
                PARALLEL(do_address_block, block.link);
            }

            if (silent_subscribe_.load(relaxed) &&
                !silent_queued_.exchange(true))
            {
                POST(do_silent_accounts);
            }

            if (output_subscribe_.load(relaxed))
            {
                POST(update_outputs);
            }

            break;
        }
        case node::chase::block_settled:
        {
            if (address_subscribe_.load(relaxed) != media_type::unknown)
            {
                POST(do_settled);
            }

            if (output_subscribe_.load(relaxed))
            {
                POST(update_outputs);
            }

            break;
        }
        case node::chase::reorganized:
        {
            const auto media = top_subscribe_.load(relaxed);
            if (media != media_type::unknown)
            {
                POST(do_top, media);
            }

            if (address_subscribe_.load(relaxed) != media_type::unknown)
            {
                PARALLEL(do_address_block,
                    node::to_payload<node::chase::reorganized>(value).link);
            }

            if (output_subscribe_.load(relaxed))
            {
                POST(update_outputs);
            }

            break;
        }
        case node::chase::headers:
        case node::chase::regressed:
        case node::chase::disorganized:
        {
            const auto media = top_subscribe_.load(relaxed);
            if (media != media_type::unknown)
            {
                POST(do_top, media);
            }

            break;
        }
        case node::chase::transaction:
        {
            const auto link =
                node::to_payload<node::chase::transaction>(value).link;

            const auto media = tx_subscribe_.load(relaxed);
            if (media != media_type::unknown)
            {
                POST(do_transaction, link, media);
            }

            if (address_subscribe_.load(relaxed) != media_type::unknown)
            {
                PARALLEL(do_address, database::tx_links{ link });
            }

            if (silent_subscribe_.load(relaxed) &&
                !silent_queued_.exchange(true))
            {
                POST(do_silent_accounts);
            }

            if (output_subscribe_.load(relaxed))
            {
                PARALLEL(do_output_tx, link);
            }

            break;
        }
        case node::chase::template_:
        {
            const auto media = template_subscribe_.load(relaxed);
            if (media != media_type::unknown)
            {
                POST(do_template,
                    node::to_payload<node::chase::template_>(value).height,
                    media);
            }

            break;
        }
        default:
        {
            break;
        }
    }

    return true;
}

// Utilities.
// ----------------------------------------------------------------------------
// private

protocol_native::media_type protocol_native::to_media(bool stop,
    uint8_t media) NOEXCEPT
{
    return stop ? media_type::unknown : static_cast<media_type>(media);
}

bool protocol_native::takes_body(const std::string& method) NOEXCEPT
{
    return
        method == interface::tx_broadcast::name ||
        method == interface::tx_test::name ||
        method == interface::faucet_claim::name;
}

// Target shared by get and post is parsed as get.
void protocol_native::to_post(rpc::request_t& model) NOEXCEPT
{
    if (model.method == interface::faucet::name)
        model.method = interface::faucet_claim::name;
}

bool protocol_native::set_body(rpc::request_t& model,
    const std::string& body) NOEXCEPT
{
    auto& params = std::get<rpc::object_t>(model.params.value());
    if (model.method == interface::faucet_claim::name)
    {
        params["payee"] = body;
        return true;
    }

    const auto tx = to_transaction(body);
    if (!tx)
        return false;

    params["transaction"] = tx;
    return true;
}

bool protocol_native::set_body(rpc::request_t& model,
    const data_chunk& body) NOEXCEPT
{
    if (model.method == interface::faucet_claim::name)
        return false;

    const auto tx = to_transaction(body);
    if (!tx)
        return false;

    std::get<rpc::object_t>(model.params.value())["transaction"] = tx;
    return true;
}

// An address of the target is resolved to its output script hash.
code protocol_native::to_target(rpc::request_t& out,
    const std::string_view& path) const NOEXCEPT
{
    if (const auto ec = native_target(out, path))
        return ec;

    auto& params = std::get<rpc::object_t>(out.params.value());
    const auto found = params.find("address");
    if (found == params.end())
        return error::success;

    const auto address = std::get_if<rpc::string_t>(&found->second.value());
    if (is_null(address))
        return error::invalid_hash;

    chain::script script{};
    const auto& prefixes = system_settings().prefix;
    if (output_script(script, *address, prefixes.p2kh,
        prefixes.p2sh, prefixes.p2w))
        return error::invalid_hash;

    params.erase(found);
    params["hash"] = emplace_shared<const hash_digest>(script.hash());
    return error::success;
}

uint64_t protocol_native::to_subsidy(size_t height, bool bip42) const NOEXCEPT
{
    const auto& settings = system_settings();
    return chain::block::subsidy(height, settings.subsidy_interval_blocks,
        settings.initial_subsidy(), bip42);
}

using namespace system::json;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

void protocol_native::inject(value& out, std::optional<uint32_t> height,
    const database::header_link& link) const NOEXCEPT
{
    out.as_object().emplace("height", height.has_value() ? height.value() :
        archive().get_height(link).value);
}

size_t protocol_native::to_root(std::vector<size_t>& roots,
    size_t index) NOEXCEPT
{
    while (roots.at(index) != index)
        index = roots.at(index) = roots.at(roots.at(index));

    return index;
}

// A pruned block or tx is archived without witness, so these are unknown.
void protocol_native::erase_witness_sizes(
    system::json::object& object) NOEXCEPT
{
    object.erase("segregated");
    object.erase("maximal");
    object.erase("weight");
    object.erase("virtual");
}

std::vector<size_t> protocol_native::to_roots(
    const database::tx_links& txs) const NOEXCEPT
{
    const auto& query = archive();
    const auto count = txs.size();
    std::unordered_map<hash_digest, size_t> positions{};
    positions.reserve(count);
    for (size_t index{}; index < count; ++index)
        positions.emplace(query.get_tx_key(txs.at(index)), index);

    std::vector<size_t> roots(count);
    std::iota(roots.begin(), roots.end(), zero);
    for (size_t index{}; index < count; ++index)
    {
        for (const auto& point: query.to_points(txs.at(index)))
        {
            const auto parent = positions.find(query.get_point_hash(point));
            if (parent == positions.end())
                continue;

            const auto child = to_root(roots, index);
            roots.at(child) = to_root(roots, parent->second);
        }
    }

    return roots;
}

// The details of each tx, with its cluster: the label, in order of first
// appearance, of its component under spends of other txs of the set.
bool protocol_native::to_tx_details(tx_details& out,
    const database::tx_links& txs, std::vector<size_t>&& roots) const NOEXCEPT
{
    const auto& query = archive();
    const auto count = txs.size();
    out.clear();
    out.reserve(count);
    size_t clusters{};
    std::vector<size_t> labels(count, max_size_t);
    for (size_t index{}; index < count; ++index)
    {
        uint64_t value{}, spend{};
        size_t nominal{}, maximal{};
        const auto& link = txs.at(index);
        const auto coinbase = query.is_coinbase(link);
        if (!query.get_tx_sizes(nominal, maximal, link) ||
            !query.get_tx_value(value, link) ||
            !query.get_tx_spend(spend, link) ||
            (!coinbase && is_subtract_overflow(value, spend)))
            return false;

        // Zero maximal marks a pruned tx, whose witness is not archived.
        if (query.is_pruned_tx(link))
            maximal = zero;

        auto& label = labels.at(to_root(roots, index));
        if (label == max_size_t)
            label = clusters++;

        out.push_back(tx_detail
        {
            possible_narrow_cast<uint32_t>(nominal),
            possible_narrow_cast<uint32_t>(maximal),
            value,
            spend,
            floored_subtract(value, spend),
            possible_narrow_cast<uint32_t>(label),
            0u
        });
    }

    return true;
}

// Data is the fixed width fields of each tx, text is that in base16, and json
// adds what follows from the sizes. The time is included where timed.
void protocol_native::send_tx_details(const tx_details& details,
    uint8_t media, bool timed) NOEXCEPT
{
    if (media == json)
    {
        system::json::array out{};
        out.reserve(details.size());
        for (const auto& tx: details)
        {
            const auto nominal = size_t{ tx.nominal };
            const auto maximal = size_t{ tx.maximal };
            system::json::object object
            {
                { "segregated", maximal != nominal },
                { "nominal", nominal },
                { "maximal", maximal },
                { "weight", chain::weighted_size(nominal, maximal) },
                { "virtual", chain::virtual_size(nominal, maximal) },
                { "value", tx.value },
                { "spend", tx.spend },
                { "fee", tx.fee },
                { "cluster", tx.cluster }
            };

            if (is_zero(maximal))
                erase_witness_sizes(object);

            if (timed)
                object.emplace("time", tx.time);

            out.emplace_back(std::move(object));
        }

        send_json(std::move(out));
        return;
    }

    if (media != data && media != text)
    {
        send_not_acceptable();
        return;
    }

    data_chunk out{};
    write::bytes::data sink{ out };
    for (const auto& tx: details)
    {
        sink.write_4_bytes_little_endian(tx.nominal);
        sink.write_4_bytes_little_endian(tx.maximal);
        sink.write_8_bytes_little_endian(tx.value);
        sink.write_8_bytes_little_endian(tx.spend);
        sink.write_8_bytes_little_endian(tx.fee);
        sink.write_4_bytes_little_endian(tx.cluster);
        if (timed)
            sink.write_4_bytes_little_endian(tx.time);
    }

    sink.flush();
    if (media == data)
        send_chunk(std::move(out));
    else
        send_text(encode_base16(out));
}

bool protocol_native::to_pruned_input(system::json::value& out,
    const database::ins_link& link) const NOEXCEPT
{
    const auto& query = archive();
    uint32_t sequence{};
    if (!query.get_input_sequence(sequence, link))
        return false;

    out = system::json::object
    {
        { "point", value_from(query.get_point(link)) },
        { "sequence", sequence }
    };

    return true;
}

bool protocol_native::to_pruned_inputs(system::json::array& out,
    const database::tx_link& link) const NOEXCEPT
{
    const auto points = archive().to_points(link);
    if (points.empty())
        return false;

    out.clear();
    out.reserve(points.size());
    for (const auto& point: points)
        if (!to_pruned_input(out.emplace_back(), point))
            return false;

    return true;
}

chain::header::cptr protocol_native::get_top(bool candidate,
    size_t& height) const NOEXCEPT
{
    const auto& query = archive();
    height = candidate ? query.get_top_candidate() : query.get_top_confirmed();
    return query.get_header(candidate ? query.to_candidate(height) :
        query.to_confirmed(height));
}

// The strong tops, confirmed then candidate, the candidate where distinct.
database::header_links protocol_native::to_strong_tops() const NOEXCEPT
{
    const auto& query = archive();
    const auto confirmed = query.to_confirmed(query.get_top_confirmed());
    const auto candidate = query.to_candidate(query.get_top_candidate());
    if (candidate == confirmed)
        return { confirmed.value };

    return { confirmed.value, candidate.value };
}

// A top is its checkpoint followed by its header.
data_chunk protocol_native::to_header_top(
    const database::header_link& link) const NOEXCEPT
{
    const auto& query = archive();
    size_t height{};
    const auto header = query.get_header(link);
    query.get_height(height, link);
    return splice(chain::checkpoint{ header->hash(), height }.to_data(),
        header->to_data());
}

value protocol_native::to_header_top_json(const database::header_link& link,
    const std::string_view& role) const NOEXCEPT
{
    const auto& query = archive();
    size_t height{};
    const auto header = query.get_header(link);
    query.get_height(height, link);
    auto model = value_from(chain::checkpoint{ header->hash(), height });
    auto& object = model.as_object();
    object.emplace("header", value_from(header));
    if (!role.empty())
        object.emplace("chain", std::string{ role });

    return model;
}

data_chunk protocol_native::to_top(bool candidate) const NOEXCEPT
{
    const auto& query = archive();
    return to_header_top(candidate ?
        query.to_candidate(query.get_top_candidate()) :
        query.to_confirmed(query.get_top_confirmed()));
}

value protocol_native::to_top_json(bool candidate) const NOEXCEPT
{
    const auto& query = archive();
    return candidate ?
        to_header_top_json(query.to_candidate(query.get_top_candidate()),
            "candidate") :
        to_header_top_json(query.to_confirmed(query.get_top_confirmed()),
            "confirmed");
}

data_chunk protocol_native::to_tops() const NOEXCEPT
{
    data_chunk out{};
    for (const auto link: to_strong_tops())
        extend(out, to_header_top(link));

    return out;
}

value protocol_native::to_tops_json() const NOEXCEPT
{
    const auto tops = to_strong_tops();
    system::json::array out{};
    out.reserve(tops.size());
    out.push_back(to_header_top_json(tops.front(), "confirmed"));
    if (is_one(tops.size()))
        return out;

    out.push_back(to_header_top_json(tops.back(), "candidate"));
    return out;
}

// The strong tops, then the tops of weak branches.
data_chunk protocol_native::to_headers_top() const NOEXCEPT
{
    auto out = to_tops();
    for (const auto link: archive().get_branch_tops())
        extend(out, to_header_top(link));

    return out;
}

value protocol_native::to_headers_top_json() const NOEXCEPT
{
    auto out = to_tops_json();
    auto& tops = out.as_array();
    for (const auto link: archive().get_branch_tops())
        tops.push_back(to_header_top_json(link, {}));

    return out;
}

BC_POP_WARNING()

database::header_link protocol_native::to_header(
    const std::optional<uint32_t>& height,
    const std::optional<hash_cptr>& hash, bool candidate) NOEXCEPT
{
    const auto& query = archive();

    if (hash.has_value())
        return query.to_header(*(hash.value()));

    if (!height.has_value())
        return {};

    return candidate ? query.to_candidate(height.value()) :
        query.to_confirmed(height.value());
}

// Use if deserialization is required.
#if defined(UNDEFINED)
using inpoints = database::inpoints;
using outpoints = database::outpoints;

DECLARE_JSON_TAG_INVOKE(BCS_INTERNAL, inpoints);
DECLARE_JSON_TAG_INVOKE(BCS_INTERNAL, outpoints);

DEFINE_JSON_TO_TAG(inpoints)
{
    inpoints out{};
    for (const auto& point: value.as_array())
        out.insert(value_to<inpoint>(point));

    return out;
}

DEFINE_JSON_TO_TAG(outpoints)
{
    outpoints out{};
    for (const auto& point: value.as_array())
        out.insert(value_to<outpoint>(point));

    return out;
}
#endif

} // namespace server
} // namespace libbitcoin
