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
#include <bitcoin/server/protocols/protocol_btcd.hpp>

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/interfaces.hpp>
#include <bitcoin/server/serializers/serializers.hpp>

namespace libbitcoin {
namespace server {

#define CLASS protocol_btcd

// protocol_bitcoind declares 'using post = network::http::method::post',
// which shadows network::protocol::post<Derived>. Qualify explicitly.
#define POST_BTCD(method, ...) \
    this->network::protocol::template post<CLASS>(&CLASS::method, __VA_ARGS__)

using namespace system;
using namespace network;
using namespace network::rpc;
using namespace std::placeholders;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
BC_PUSH_WARNING(SMART_PTR_NOT_NEEDED)
BC_PUSH_WARNING(NO_VALUE_OR_CONST_REF_SHARED_PTR)

// Handlers (getters).
// ----------------------------------------------------------------------------

void protocol_btcd::handle_estimate_fee(const code& ec,
    btcd_interface::estimate_fee, double numblocks) NOEXCEPT
{
    if (stopped(ec))
        return;

    size_t target{};
    if (!to_integer(target, numblocks) || is_zero(target) ||
        target > node::maximum_estimate_horizon)
    {
        send_error(error::btcd::invalid_params);
        return;
    }

    // The estimator targets the next block as zero.
    estimate(sub1(target), node::estimate_mode::basic,
        BIND(handle_estimate, _1, _2, gate()));
}

void protocol_btcd::handle_estimate(const code& ec, uint64_t fee,
    const gate_t::ptr& gate) NOEXCEPT
{
    POST_BTCD(complete_estimate, ec, fee, gate);
}

void protocol_btcd::complete_estimate(const code& ec, uint64_t fee,
    const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (stopped())
        return;

    const auto unavailable =
        ec == node::error::estimate_false ||
        ec == node::error::estimate_disabled ||
        ec == node::error::estimate_premature;

    // btcd reports estimate unavailability as an error (-1).
    if (unavailable)
    {
        send_error(error::btcd::misc_error);
        return;
    }

    if (ec)
    {
        // node::error::estimates_failed, implies store fault.
        send_error(error::btcd::internal_error);
        return;
    }

    // Satoshis to bitcoin (each per virtual kilobyte).
    constexpr double fee_scale = 100'000'000.0;
    send_result(fee / fee_scale);
}

// Required by btcwallet during wallet chain-sync bootstrap.
void protocol_btcd::handle_get_best_block(const code& ec,
    btcd_interface::get_best_block) NOEXCEPT
{
    if (stopped(ec))
        return;

    const auto& query = archive();
    send_result(object_t
    {
        { "hash", encode_hash(query.get_top_confirmed_hash()) },
        { "height", to64(query.get_top_confirmed()) }
    });
}

// Overrides bitcoind method (btcd is attached first, so it claims request).
// Required, an unsubscribed method drops request.
void protocol_btcd::handle_get_block_chain_info(const code& ec,
    btcd_interface::get_block_chain_info) NOEXCEPT
{
    if (stopped(ec))
        return;

    object_t out{};
    if (!chain_info(out, archive(), system_settings(),
        node_settings().limited_blocks, get_pruned_height(),
        is_current_chain(true)))
    {
        send_error(error::btcd::internal_error);
        return;
    }

    send_result(std::move(out));
}

void protocol_btcd::handle_get_cfilter(const code& ec,
    btcd_interface::get_cfilter, const std::string& hash,
    double filtertype) NOEXCEPT
{
    if (stopped(ec))
        return;

    hash_digest key{};
    if (!decode_hash(key, hash))
    {
        send_error(error::btcd::deserialization_error);
        return;
    }

    uint8_t type{};
    const auto& query = archive();
    if (!to_integer(type, filtertype) || !is_zero(type) ||
        !query.filter_enabled())
    {
        send_error(error::btcd::invalid_address_or_key);
        return;
    }

    // btcd answers an unknown block with an empty filter.
    data_chunk filter{};
    const auto link = query.to_header(key);
    if (!link.is_terminal() && !query.get_filter_body(filter, link))
    {
        send_error(error::btcd::invalid_address_or_key);
        return;
    }

    send_result(encode_base16(filter));
}

void protocol_btcd::handle_get_cfilter_header(const code& ec,
    btcd_interface::get_cfilter_header, const std::string& hash,
    double filtertype) NOEXCEPT
{
    if (stopped(ec))
        return;

    hash_digest key{};
    if (!decode_hash(key, hash))
    {
        send_error(error::btcd::deserialization_error);
        return;
    }

    uint8_t type{};
    hash_digest head{};
    const auto& query = archive();
    if (!to_integer(type, filtertype) || !is_zero(type) ||
        !query.filter_enabled() ||
        !query.get_filter_head(head, query.to_header(key)))
    {
        send_error(error::btcd::invalid_address_or_key);
        return;
    }

    send_result(encode_hash(head));
}

// p2p magic (checked once by btcwallet/lnd to confirm network).
void protocol_btcd::handle_get_current_net(const code& ec,
    btcd_interface::get_current_net) NOEXCEPT
{
    if (stopped(ec))
        return;

    send_result(network_settings().identifier);
}

void protocol_btcd::handle_get_difficulty(const code& ec,
    btcd_interface::get_difficulty) NOEXCEPT
{
    if (stopped(ec))
        return;

    const auto& query = archive();
    const auto header = query.get_header(query.to_top_confirmed());
    if (!header)
    {
        send_error(error::btcd::internal_error);
        return;
    }

    const auto limit = system_settings().proof_of_work_limit;
    send_result(btcd::difficulty(header->bits(), limit));
}

void protocol_btcd::handle_get_headers(const code& ec,
    btcd_interface::get_headers, const array_t& blocklocators,
    const std::string& hashstop) NOEXCEPT
{
    if (stopped(ec))
        return;

    hashes locator{};
    hash_digest hash{};
    for (const auto& item: blocklocators)
    {
        if (!std::holds_alternative<string_t>(item.value()) ||
            !decode_hash(hash, std::get<string_t>(item.value())))
        {
            send_error(error::btcd::deserialization_error);
            return;
        }

        locator.push_back(hash);
    }

    auto stop = null_hash;
    if (!hashstop.empty() && !decode_hash(stop, hashstop))
    {
        send_error(error::btcd::deserialization_error);
        return;
    }
    
    constexpr auto max = messages::peer::max_get_headers;
    const auto headers = archive().get_headers(locator, stop, max);

    array_t out{};
    out.reserve(headers.size());
    for (const auto& header: headers)
        out.emplace_back(encode_base16(header->to_data()));

    send_result(std::move(out));
}

void protocol_btcd::handle_get_info(const code& ec,
    btcd_interface::get_info) NOEXCEPT
{
    if (stopped(ec))
        return;

    size_t top{};
    const auto& query = archive();
    const auto link = query.to_top_confirmed();
    const auto header = query.get_header(link);
    if (!header || !query.get_height(top, link))
    {
        send_error(error::btcd::internal_error);
        return;
    }

    const auto version = btcd::to_number(
        btcd::presented(interface_version()).btcd);

    const auto& outbound = network_settings().outbound;
    const auto proxy = outbound.proxied() ? outbound.socks.to_string() :
        std::string{};

    const auto& settings = system_settings();
    const auto limit = settings.proof_of_work_limit;
    send_result(object_t
    {
        { "version", version },
        { "protocolversion", network_settings().protocol_maximum },
        { "blocks", to64(top) },
        { "timeoffset", 0 },
        { "connections", to64(channel_count()) },
        { "proxy", proxy },
        { "difficulty", btcd::difficulty(header->bits(), limit) },
        { "testnet", btcd::is_testnet(settings) },
        { "relayfee", node_settings().pool.minimum_fee_rate },
        { "errors", std::string{} }
    });
}

void protocol_btcd::handle_get_net_totals(const code& ec,
    btcd_interface::get_net_totals) NOEXCEPT
{
    if (stopped(ec))
        return;

    capture_totals(BIND(do_send_net_totals, _1, _2, _3, gate()));
}

void protocol_btcd::do_send_net_totals(const code& ec, uint64_t sent,
    uint64_t received, const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
    {
        send_error(error::btcd::internal_error);
        return;
    }

    send_result(object_t
    {
        { "totalbytesrecv", received },
        { "totalbytessent", sent },
        { "timemillis", possible_wide_cast<int64_t>(zulu_time()) * 1'000 }
    });
}

// A numeric target is a channel identifier, otherwise it is an endpoint.
void protocol_btcd::handle_node(const code& ec, btcd_interface::node,
    const std::string& subcmd, const std::string& target,
    const std::string& connectsubcmd) NOEXCEPT
{
    if (stopped(ec))
        return;

    uint64_t identifier{};
    const auto numeric = deserialize(identifier, target);

    // The endpoint parse throws on malformed input.
    try
    {
        if (subcmd == "connect")
        {
            // btcd connects temporarily (the default) or permanently.
            if (connectsubcmd != "temp" && connectsubcmd != "perm" &&
                !connectsubcmd.empty())
            {
                send_error(error::btcd::invalid_parameter);
                return;
            }

            if (connectsubcmd == "perm")
                connect(network::config::endpoint{ target });
            else
                connect(network::config::endpoint{ target }, to_once());

            send_result(null_t{});
            return;
        }

        if (subcmd != "remove" && subcmd != "disconnect")
        {
            send_error(error::btcd::invalid_parameter);
            return;
        }

        // Remove ends the reconnect cycle, disconnect allows reconnection.
        const auto drop = (subcmd == "remove");
        const auto reason = drop ? network::error::channel_dropped :
            network::error::channel_stopped;

        using endpoint = network::config::endpoint;
        const auto channel_id = numeric ? identifier : zero;
        const auto peer = numeric ? endpoint{} : endpoint{ target };
        const auto complete = emplace_shared<terminator::race>(
            BIND(handle_stopped, _1, gate()));

        BROADCAST(terminator, to_shared<terminator>(complete, reason,
            channel_id, peer));
    }
    catch (const std::exception&)
    {
        send_error(error::btcd::invalid_parameter);
    }
}

void protocol_btcd::handle_stopped(const code& ec,
    const gate_t::ptr& gate) NOEXCEPT
{
    if (stopped())
        return;

    POST_BTCD(do_send_stopped, ec, gate);
}

void protocol_btcd::do_send_stopped(const code& ec,
    const gate_t::ptr&) NOEXCEPT
{
    BC_ASSERT(stranded());

    if (ec)
        send_error_message(error::btcd::invalid_parameter, "peer not found");
    else
        send_result(null_t{});
}

void protocol_btcd::handle_generate(const code& ec,
    btcd_interface::generate, double) NOEXCEPT
{
    if (stopped(ec))
        return;

    send_error_message(error::btcd::internal_error, "No CPU miner");
}

void protocol_btcd::handle_get_generate(const code& ec,
    btcd_interface::get_generate) NOEXCEPT
{
    if (stopped(ec))
        return;

    send_result(false);
}

void protocol_btcd::handle_get_hashes_per_sec(const code& ec,
    btcd_interface::get_hashes_per_sec) NOEXCEPT
{
    if (stopped(ec))
        return;

    send_result(0);
}

void protocol_btcd::handle_set_generate(const code& ec,
    btcd_interface::set_generate, bool generate, double genproclimit) NOEXCEPT
{
    if (stopped(ec))
        return;

    if (!generate || is_zero(genproclimit))
    {
        send_result(null_t{});
        return;
    }

    send_error_message(error::btcd::internal_error, "No CPU miner");
}

void protocol_btcd::handle_version(const code& ec,
    btcd_interface::version) NOEXCEPT
{
    if (stopped(ec))
        return;

    const auto& api = btcd::presented(interface_version()).api;

    send_result(object_t
    {
        { "btcdjsonrpcapi", object_t
            {
                { "versionstring", btcd::to_string(api) },
                { "major", api.major },
                { "minor", api.minor },
                { "patch", api.patch },
                { "prerelease", std::string{} },
                { "buildmetadata", std::string{} }
            } }
    });
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
