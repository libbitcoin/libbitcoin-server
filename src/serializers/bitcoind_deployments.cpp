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
#include <bitcoin/server/serializers/bitcoind_deployments.hpp>

#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

using namespace system;
using namespace system::chain;
using namespace network::rpc;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

// Activation reported as bitcoind's "buried" type, which assumes depth.
// bitcoind reports it active from one block below activation height (rules
// enforced for block that follows).
static void push_buried(object_t& out, const node::query& query,
    const std::string& name, bool enabled, uint32_t flag,
    size_t height) NOEXCEPT
{
    if (!enabled)
        return;

    size_t activation{};
    if (!query.get_activation(activation, flag))
    {
        out.emplace(name, object_t
        {
            { "type", std::string{ "buried" } },
            { "active", false }
        });

        return;
    }

    out.emplace(name, object_t
    {
        { "type", std::string{ "buried" } },
        { "active", add1(height) >= activation },
        { "height", to64(activation) }
    });
}

static std::string to_status(chain_state::deployment_state state) NOEXCEPT
{
    using state_t = chain_state::deployment_state;
    switch (state)
    {
        case state_t::started: return "started";
        case state_t::locked_in: return "locked_in";
        case state_t::active: return "active";
        case state_t::failed: return "failed";
        case state_t::defined:
        default: return "defined";
    }
}

// Deployment reported as bitcoind's "bip9" type. Its configured rules activate
// together, so the lowest is its activation. A deployment that is always
// active is not signaled, which bitcoind reports as a start time of -1, and
// one that is otherwise not signaled is never active, reported as -2 (failed).
static void push_bip9(object_t& out, const node::query& query,
    const system::settings& settings, const chain_state& state,
    const std::string& name, size_t index,
    const chain_state::deployment& deployment, uint32_t bit,
    size_t height) NOEXCEPT
{
    using state_t = chain_state::deployment_state;
    const auto configured = chain_state::configured_flags(settings.forks);
    const auto rules = bit_and(deployment.flags, configured);
    if (is_zero(rules))
        return;

    const auto always = deployment.start == chain_state::deployment::always_active;
    const auto never = !always && (is_zero(deployment.threshold) ||
        is_zero(settings.bip9_activation_period));

    auto status = state.signal_state(index);
    auto start = int64_t{ deployment.start };
    if (always)
    {
        status = state_t::active;
        start = -1;
    }
    else if (never)
    {
        status = state_t::failed;
        start = -2;
    }

    const auto signaling = status == state_t::started ||
        status == state_t::locked_in;

    object_t bip9{};
    if (signaling)
        bip9.emplace("bit", to64(right_zeros(bit)));

    bip9.emplace("start_time", start);
    bip9.emplace("timeout", uint64_t{ deployment.timeout });
    bip9.emplace("min_activation_height", to64(deployment.activation_height));
    bip9.emplace("status", to_status(status));

    size_t activation{};
    const auto rule = bit_right<uint32_t>(right_zeros(rules));
    const auto activated = query.get_activation(activation, rule);
    object_t item
    {
        { "type", std::string{ "bip9" } },
        { "active", activated && add1(height) >= activation }
    };

    if (activated)
        item.emplace("height", to64(activation));

    item.emplace("bip9", std::move(bip9));
    out.emplace(name, std::move(item));
}

// Taproot excluded, as bitcoind froze it and no longer reports it here (btcd
// reports it under getblockchaininfo's bip9_softforks, which lnd reads).
object_t deployment_info(const node::query& query,
    const system::settings& settings, const database::header_link& link,
    size_t height) NOEXCEPT
{
    const auto& forks = settings.forks;
    object_t deployments{};
    push_buried(deployments, query, "bip34", forks.bip34,
        chain::flags::bip34_rule, height);
    push_buried(deployments, query, "bip66", forks.bip66,
        chain::flags::bip66_rule, height);
    push_buried(deployments, query, "bip65", forks.bip65,
        chain::flags::bip65_rule, height);

    const auto state = query.get_confirmed_chain_state(settings, link, height);
    if (state)
    {
        push_bip9(deployments, query, settings, *state, "csv", 0,
            settings.bip9_bit0_deployment, settings.bip9_version_bit0, height);
        push_bip9(deployments, query, settings, *state, "segwit", 1,
            settings.bip9_bit1_deployment, settings.bip9_version_bit1, height);
        push_bip9(deployments, query, settings, *state, "consensuscleanup", 3,
            settings.bip9_bit3_deployment, settings.bip9_version_bit3, height);
        push_bip9(deployments, query, settings, *state, "panic", 4,
            settings.bip9_bit4_deployment, settings.bip9_version_bit4, height);
    }

    return object_t
    {
        { "hash", encode_hash(query.get_header_key(link)) },
        { "height", to64(height) },
        { "deployments", std::move(deployments) }
    };
}

BC_POP_WARNING()

} // namespace server
} // namespace libbitcoin
