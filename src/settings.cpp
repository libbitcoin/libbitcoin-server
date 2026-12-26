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
#include <bitcoin/server/settings.hpp>

#include <filesystem>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

using namespace bc::system;
using namespace bc::network;

namespace libbitcoin {

// log
// ----------------------------------------------------------------------------

namespace log {

// Log states default to network compiled states or explicit false.
settings::settings() NOEXCEPT
  : application{ levels::application_defined },
    news{ levels::news_defined },
    session{ levels::session_defined },
    protocol{ false /*levels::protocol_defined*/ },
    proxy{ false /*levels::proxy_defined*/ },
    remote{ levels::remote_defined },
    fault{ levels::fault_defined },
    quitting{ false /*levels::quitting_defined*/ },
    objects{ false /*levels::objects_defined*/ },
    verbose{ false /*levels::verbose_defined*/ },
    console{ true },
    events{ true },
    thread_priority{ false },
    limit{ 1'000'000_u32 }
{
}

settings::settings(chain::selection) NOEXCEPT
  : settings()
{
}

processing_priority settings::thread_priority_() const NOEXCEPT
{
    // medium is "normal" (os default).
    return thread_priority ? processing_priority::medium :
        processing_priority::low;
}

std::filesystem::path settings::log_file1() const NOEXCEPT
{
    BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
    return console_path / "console_new.log";
    BC_POP_WARNING()
}

std::filesystem::path settings::log_file2() const NOEXCEPT
{
    BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
    return console_path / "console_old.log";
    BC_POP_WARNING()
}

std::filesystem::path settings::events_file() const NOEXCEPT
{
    BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
    return events_path / "events.log";
    BC_POP_WARNING()
}

} // namespace log

// server
// ----------------------------------------------------------------------------

namespace server {

using namespace system::wallet;

// The accounting service has no site.
static const settings::embedded_pages no_pages{};

// settings::settings
settings::settings(system::chain::selection context,
    const embedded_pages& native_pages,
    const embedded_pages& admin_pages) NOEXCEPT
  : network(context),
    accounting("accounting", no_pages),
    admin("admin", admin_pages),
    native("native", native_pages)
{
    // Admin and native are enabled by default, for the local machine only.
    admin.connections = 100;
    admin.binds.emplace_back(system::ip::ipv4::loopback(), 0_u16);
    native.connections = 100;
    native.binds.emplace_back(system::ip::ipv4::loopback(), 0_u16);
    native.advertise.emplace_back("localhost", 0_u16);

    // Admin may accumulate a large amount of log backlog.
    admin.maximum_backlog = 1024 * network::megabyte;

    // Admin sessions are held open for monitoring, so they do not expire.
    admin.inactivity_minutes = 0;
    admin.expiration_minutes = 0;

    // Accounting sessions are held open for the feed, so they do not expire.
    accounting.inactivity_minutes = 0;
    accounting.expiration_minutes = 0;

    // The largest btcd notification is a filtered block.
    btcd.maximum_backlog = 20 * network::megabyte;

    // btcd reports json-rpc errors in the response body only.
    btcd.error_status = false;

    // Raw block publications drop beyond the bound, eight blocks deep.
    zmq.maximum_backlog = 32 * network::megabyte;

    // Subscribers send nothing after subscribing, so publishers do not expire.
    zmq.inactivity_minutes = 0;
    zmq.expiration_minutes = 0;

    // Miners hold channels open, so they do not expire.
    stratum_v1.expiration_minutes = 0;
    stratum_v2.expiration_minutes = 0;
    stratum_sl.expiration_minutes = 0;

    // Stratum local frames are bounded (capnp stream of a message).
    stratum_sl.maximum_request = network::megabyte;

    // A submitted block is base16 encoded within a json envelope.
    constexpr auto encoded = 2 * network::max_payload + 4 * network::kilobyte;
    bitcoind.maximum_request = encoded;
    btcd.maximum_request = encoded;

    // A broadcast transaction package is base16 encoded within a json envelope.
    electrum.maximum_request = encoded;
    sparrow.maximum_request = encoded;
    esplora.maximum_request = encoded;
    mempool_space.maximum_request = encoded;
}

// The service contexts are read from configured files, once, at startup.
code settings::initialize(const system::wallet::context& prefix) NOEXCEPT
{
    // Service ports are offset by chain.
    const auto port = [this](uint16_t base) NOEXCEPT
    {
        switch (network)
        {
            case system::chain::selection::testnet3:
                return possible_narrow_cast<uint16_t>(base + 10000_u32);
            case system::chain::selection::regtest:
                return possible_narrow_cast<uint16_t>(base + 20000_u32);
            case system::chain::selection::signet:
                return possible_narrow_cast<uint16_t>(base + 30000_u32);
            case system::chain::selection::testnet4:
                return possible_narrow_cast<uint16_t>(base + 40000_u32);
            case system::chain::selection::testnet5:
                return possible_narrow_cast<uint16_t>(base + 50000_u32);
            default:
                return base;
        }
    };

    admin.bind_port = port(8080);
    admin.safe_port = port(8043);
    native.bind_port = port(8180);
    native.safe_port = port(8143);
    bitcoind.bind_port = port(8280);
    bitcoind.safe_port = port(8243);
    zmq.bind_port = port(8380);
    zmq.safe_port = port(8343);
    btcd.bind_port = port(8480);
    btcd.safe_port = port(8443);
    electrum.bind_port = port(8580);
    electrum.safe_port = port(8543);
    sparrow.bind_port = port(8680);
    sparrow.safe_port = port(8643);
    esplora.bind_port = port(8780);
    esplora.safe_port = port(8743);
    stratum_v1.bind_port = port(8880);
    stratum_v1.safe_port = port(8843);
    stratum_v2.bind_port = port(8980);
    stratum_v2.safe_port = port(8943);
    stratum_sl.bind_port = port(9080);
    stratum_sl.safe_port = port(9043);
    accounting.bind_port = port(9180);
    accounting.safe_port = port(9143);
    mempool_space.bind_port = port(9280);
    mempool_space.safe_port = port(9243);

    // Service bindings without a port take the service's default port.
    admin.default_ports();
    native.default_ports();
    bitcoind.default_ports();
    zmq.default_ports();
    btcd.default_ports();
    electrum.default_ports();
    sparrow.default_ports();
    esplora.default_ports();
    mempool_space.default_ports();
    stratum_v1.default_ports();
    stratum_v2.default_ports();
    stratum_sl.default_ports();
    accounting.default_ports();

    admin.default_buffers();
    native.default_buffers();
    bitcoind.default_buffers();
    zmq.default_buffers();
    btcd.default_buffers();
    electrum.default_buffers();
    sparrow.default_buffers();
    esplora.default_buffers();
    mempool_space.default_buffers();
    stratum_v1.default_buffers();
    stratum_v2.default_buffers();
    stratum_sl.default_buffers();
    accounting.default_buffers();

    // Stratum local assigns all of the extranonce to a session when jobs are
    // signed.
    stratum_sl.signed_jobs = !signet.keys_.empty();

    const auto payout = [&](mining_server& service) NOEXCEPT
    {
        const auto ec = service.initialize_payout(prefix);
        if (ec)
            failure = service.name;

        return ec;
    };

    if (const auto ec = payout(stratum_v1)) return ec;
    if (const auto ec = payout(stratum_v2)) return ec;
    if (const auto ec = payout(stratum_sl)) return ec;

    const auto initialize = [this](auto& service) NOEXCEPT
    {
        const auto ec = service.initialize_context();
        if (ec)
            failure = service.name;

        return ec;
    };

    if (const auto ec = initialize(admin)) return ec;
    if (const auto ec = initialize(native)) return ec;
    if (const auto ec = initialize(bitcoind)) return ec;
    if (const auto ec = initialize(btcd)) return ec;
    if (const auto ec = initialize(electrum)) return ec;
    if (const auto ec = initialize(sparrow)) return ec;
    if (const auto ec = initialize(esplora)) return ec;
    if (const auto ec = initialize(mempool_space)) return ec;
    if (const auto ec = initialize(stratum_v1)) return ec;
    if (const auto ec = initialize(stratum_v2)) return ec;
    if (const auto ec = initialize(stratum_sl)) return ec;
    if (const auto ec = initialize(accounting)) return ec;
    return initialize(zmq);
}

// settings::statsd_server
network::steady_clock::duration
settings::statsd_server::interval() const NOEXCEPT
{
    return network::seconds(interval_seconds);
}

// settings::signet_settings
// The challenge must be p2pk or bare multisig, each key of it, and enough
// keys to satisfy it.
code settings::signet_settings::initialize(const system::chain::script& challenge,
    uint16_t versions) NOEXCEPT
{
    using namespace system;
    keys.clear();
    if (keys_.empty())
        return error::success;

    uint32_t required{ 1 };
    const auto& ops = challenge.ops();
    const auto multisig = chain::script::is_pay_multisig_pattern(ops);
    if (multisig && !ops.front().as_unsigned32(required))
        return network::error::invalid_configuration;

    if (!multisig && !chain::script::is_pay_public_key_pattern(ops))
        return network::error::invalid_configuration;

    std::vector<std::pair<size_t, ec_secret>> ordered{};
    for (const auto& key: keys_)
    {
        const wallet::ec_private secret{ key, versions };
        if (!secret)
            return network::error::invalid_configuration;

        const auto point = secret.to_public().encoded();
        const auto it = std::find_if(ops.begin(), ops.end(),
            [&](const chain::operation& op) NOEXCEPT
            {
                return encode_base16(op.data()) == point;
            });

        const auto position = sign_cast<size_t>(std::distance(ops.begin(), it));
        const auto duplicate = std::any_of(ordered.begin(), ordered.end(),
            [&](const auto& item) NOEXCEPT
            {
                return item.first == position;
            });

        if (it == ops.end() || duplicate)
            return network::error::invalid_configuration;

        ordered.emplace_back(position, secret.secret());
    }

    if (ordered.size() < required)
        return network::error::invalid_configuration;

    std::sort(ordered.begin(), ordered.end(),
        [](const auto& left, const auto& right) NOEXCEPT
        {
            return left.first < right.first;
        });

    for (const auto& item: ordered)
        keys.push_back(item.second);

    return error::success;
}

// settings::embedded_pages
span_value settings::embedded_pages::css()  const NOEXCEPT { return {}; }
span_value settings::embedded_pages::html() const NOEXCEPT { return {}; }
span_value settings::embedded_pages::ecma() const NOEXCEPT { return {}; }
span_value settings::embedded_pages::font() const NOEXCEPT { return {}; }
span_value settings::embedded_pages::icon() const NOEXCEPT { return {}; }
bool settings::embedded_pages::enabled() const NOEXCEPT
{
    return !html().empty();
}

// settings::html_server
settings::html_server::html_server(const std::string_view& logging_name,
    const embedded_pages& embedded) NOEXCEPT
  : network::settings::websocket_server(logging_name),
    pages(embedded)
{
}

// A weak tag, as each page may be sent in any content coding.
code settings::html_server::initialize_context() NOEXCEPT
{
    if (const auto ec = base::initialize_context())
        return ec;

    const auto tag = [](const span_value& page) NOEXCEPT -> std::string
    {
        if (page.empty())
            return {};

        const auto hash = accumulator<sha256>::hash(page.size(), page.data());
        return "W/\"" + encode_base16(hash) + "\"";
    };

    tags_ =
    {
        tag(pages.css()),
        tag(pages.html()),
        tag(pages.ecma()),
        tag(pages.font()),
        tag(pages.icon())
    };

    return network::error::success;
}

const settings::html_server::page_tags&
settings::html_server::tags() const NOEXCEPT
{
    return tags_;
}

// settings::bitcoind_server
code settings::bitcoind_server::initialize_context() NOEXCEPT
{
    using namespace bitcoind;
    if (const auto ec = base::initialize_context())
        return ec;

    // Range bounded by implemented versions,
    // maximum floors to implemented version within range.
    if (protocol_minimum < minimum_version ||
        protocol_maximum > maximum_version ||
        to_value(version_floor(protocol_maximum)) < protocol_minimum)
        return network::error::invalid_configuration;

    if (enable_utxo)
    {
        inactivity_minutes = 0;
        expiration_minutes = 0;
    }

    return network::error::success;
}

// Tag and extranonce are each a single push within the coinbase script.
code settings::mining_server::initialize_payout(
    const system::wallet::context& prefix) NOEXCEPT
{
    payout_address = {};
    payout = {};
    if (payout_address_.empty())
        return network::error::success;

    payout_address = system::wallet::address{ payout_address_ };
    if (!payout_address.matches(prefix) || payout_address.is_silent())
        return network::error::invalid_configuration;

    payout = payout_address.output_script(prefix);
    return payout.serialized_size(false) > max_address_script ?
        network::error::invalid_configuration : network::error::success;
}

code settings::mining_server::initialize_context() NOEXCEPT
{
    using namespace system::chain;
    if (const auto ec = base::initialize_context())
        return ec;

    const auto restricted = [](const auto& credential) NOEXCEPT
    {
        return !credential.methods().empty();
    };

    const auto extranonce = coinbase_extranonce_size();
    const auto script = coinbase_script_size(coinbase_tag.size(), extranonce);
    if (std::ranges::any_of(credentials, restricted) ||
        coinbase_tag.size() > max_direct_push ||
        extranonce > max_direct_push || script > max_coinbase_size ||
        !(minimum_difficulty > 0.0) || !(start_difficulty >= 0.0) ||
        std::isinf(minimum_difficulty) || std::isinf(start_difficulty))
        return network::error::invalid_configuration;

    return network::error::success;
}

double settings::mining_server::initial_difficulty(
    double hash_rate) const NOEXCEPT
{
    const auto start = start_difficulty > 0.0 ? start_difficulty :
        to_rate_difficulty(hash_rate, share_interval_seconds);

    return std::max(minimum_difficulty, start);
}

code settings::stratum_v1_server::initialize_context() NOEXCEPT
{
    if (const auto ec = base::initialize_context())
        return ec;

    if (extranonce1_size < sizeof(uint32_t) ||
        extranonce1_size > maximum_extranonce1 || is_zero(extranonce2_size))
        return network::error::invalid_configuration;

    return network::error::success;
}

size_t settings::stratum_v1_server::coinbase_extranonce_size() const NOEXCEPT
{
    return add<size_t>(extranonce1_size, extranonce2_size);
}

// The prefix of a standard channel is the whole extranonce, a B0_32 field.
code settings::stratum_v2_server::initialize_context() NOEXCEPT
{
    if (const auto ec = base::initialize_context())
        return ec;

    if (extranonce_prefix_size < sizeof(uint64_t) ||
        is_zero(extranonce_size) || is_zero(maximum_channels) ||
        coinbase_extranonce_size() > maximum_extranonce)
        return network::error::invalid_configuration;

    return initialize_noise();
}

static bool is_authorized(const network::noise::context& instance,
    const system::ec_xonly& authority) NOEXCEPT
{
    using namespace network::noise;
    const auto now = network::unix_time();
    system::ec_xonly key{};
    certificate::data proof{};
    return certificate::to_xonly(key, instance.static_secret()) &&
        instance.issue(proof, now) &&
        certificate::verify(proof, key, authority, now);
}

// Noise requires a static secret and exactly one of authority or certificate.
code settings::stratum_v2_server::initialize_noise() NOEXCEPT
{
    using namespace system;
    using namespace network;
    constexpr uint32_t seconds_per_day = 86400;
    const data_chunk& secret = noise_secret;
    const data_chunk& authority = noise_authority;
    const data_chunk& authority_key = noise_authority_key;
    const data_chunk& issued = noise_certificate;
    const auto authorized = !authority.empty();
    const auto certified = !issued.empty();
    const auto verified = !authority_key.empty();
    if (secret.empty())
        return authorized || certified || verified ||
            (!safes.empty() && !tls_secured()) ?
            network::error::invalid_configuration : network::error::success;

    if (noise)
        return network::error::operation_failed;

    ec_xonly verifier{};
    if (secret.size() != ec_secret_size || authorized == certified ||
        (authorized && authority.size() != ec_secret_size) ||
        (certified && issued.size() != noise::cipher::certificate_size) ||
        (verified && !noise::certificate::to_authority(verifier, authority_key)))
        return network::error::invalid_configuration;

    const auto key = data_slice{ secret }.to_array<ec_secret_size>();
    if (authorized)
        noise = to_unique<noise::context>(key,
            data_slice{ authority }.to_array<ec_secret_size>(),
            ceilinged_multiply<uint32_t>(noise_validity_days, seconds_per_day));
    else
        noise = to_unique<noise::context>(key,
            data_slice{ issued }.to_array<noise::cipher::certificate_size>());

    if (!noise->valid() || (verified && !is_authorized(*noise, verifier)))
    {
        noise.reset();
        return network::error::invalid_configuration;
    }

    return network::error::success;
}

bool settings::stratum_v2_server::tls_secured() const NOEXCEPT
{
    return !cert_path.empty() || !key_path.empty();
}

bool settings::stratum_v2_server::secure() const NOEXCEPT
{
    return network::settings::tls_server::secure() ||
        (!safes.empty() && noise);
}

network::settings::transport
settings::stratum_v2_server::secure_context() const NOEXCEPT
{
    const auto tls = network::settings::tls_server::secure();
    if (tls && noise)
    {
        return network::settings::tls_noise
        {
            std::cref(*context), std::cref(*noise)
        };
    }

    if (tls)
        return network::settings::tls_server::secure_context();

    BC_ASSERT(noise);
    return std::cref(*noise);
}

size_t settings::stratum_v2_server::coinbase_extranonce_size() const NOEXCEPT
{
    return add<size_t>(extranonce_prefix_size, extranonce_size);
}

code settings::stratum_sl_server::initialize_context() NOEXCEPT
{
    if (const auto ec = base::initialize_context())
        return ec;

    const auto extranonce = coinbase_extranonce_size();
    const auto session = signed_jobs ? extranonce : extranonce_prefix_size;
    if (extranonce_prefix_size < sizeof(uint32_t) || is_zero(extranonce_size) ||
        session > maximum_session_extranonce ||
        extranonce > maximum_share_extranonce)
        return network::error::invalid_configuration;

    // The open coinbase script fits its consensus limit and the output count
    // (with the payout and commitment) is a one byte varint.
    const auto script = coinbase_head_size +
        coinbase_extranonce_size() + coinbase_tag.size() + graffiti_budget;
    if (open() && (script > system::chain::max_coinbase_size ||
        add<size_t>(miner_outputs, two) >= varint_two_bytes))
        return network::error::invalid_configuration;

    // A server managed payout pays the payout address.
    return enabled() && is_zero(miner_outputs) && !payout_address ?
        network::error::invalid_configuration : network::error::success;
}

size_t settings::stratum_sl_server::coinbase_extranonce_size() const NOEXCEPT
{
    return add<size_t>(extranonce_prefix_size, extranonce_size);
}

bool settings::stratum_sl_server::open() const NOEXCEPT
{
    return !is_zero(graffiti_budget) || !is_zero(miner_outputs);
}


code settings::esplora_server::initialize_context() NOEXCEPT
{
    using namespace server::esplora;
    if (const auto ec = base::initialize_context())
        return ec;

    // The version floors to an implemented version.
    if (protocol_version < minimum_version ||
        protocol_version > maximum_version)
        return network::error::invalid_configuration;

    return network::error::success;
}

} // namespace server

// ----------------------------------------------------------------------------

} // namespace libbitcoin
