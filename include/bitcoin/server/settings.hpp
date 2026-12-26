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
#ifndef LIBBITCOIN_SERVER_SETTINGS_HPP
#define LIBBITCOIN_SERVER_SETTINGS_HPP

#include <filesystem>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/interfaces.hpp>

#define BC_ELECTRUM_SERVER_NAME "Libbitcoin " LIBBITCOIN_SERVER_VERSION

namespace libbitcoin {
namespace log {

/// [log] settings.
class BCS_API settings
{
public:
    DEFAULT_COPY_MOVE_DESTRUCT(settings);

    settings() NOEXCEPT;
    settings(system::chain::selection context) NOEXCEPT;

    bool application;
    bool news;
    bool session;
    bool protocol;
    bool proxy;
    bool remote;
    bool fault;
    bool quitting;
    bool objects;
    bool verbose;

    bool console;
    bool events;
    bool thread_priority;
    uint32_t limit;
    system::config::path console_path;
    system::config::path events_path;

#if defined (HAVE_WINDOWS)
    system::config::path symbols_path{ "symbols" };
#endif

    virtual network::processing_priority thread_priority_() const NOEXCEPT;
    virtual std::filesystem::path log_file1() const NOEXCEPT;
    virtual std::filesystem::path log_file2() const NOEXCEPT;
    virtual std::filesystem::path events_file() const NOEXCEPT;
};

} // namespace log

namespace server {
namespace bitcoind
{
    /// Implemented interface versions, valued in bitcoind version encoding
    /// (10'000 major, 100 minor, patch).
    enum class version : uint32_t
    {
        /// Invalid version.
        v0_0 = 0,

        /// bitcoind v30.0 (minimum).
        v30_0 = 300000,

        /// bitcoind v31.0.
        v31_0 = 310000,

        /// bitcoind v32.0 (maximum).
        v32_0 = 320000
    };

    /// The implemented versions, ascending.
    inline constexpr std::array versions
    {
        version::v30_0,
        version::v31_0,
        version::v32_0
    };
    inline constexpr uint32_t minimum_version = to_value(versions.front());
    inline constexpr uint32_t maximum_version = to_value(versions.back());

    /// The greatest implemented version not exceeding value (v0_0 if none).
    constexpr version version_floor(uint32_t value) NOEXCEPT
    {
        auto floor = version::v0_0;
        for (const auto implemented: versions)
            if (to_value(implemented) <= value)
                floor = implemented;

        return floor;
    }
} // namespace bitcoind

namespace esplora
{
    /// Implemented interface versions (10'000 major, 100 minor, patch).
    enum class version : uint32_t
    {
        /// Invalid version.
        v0_0 = 0,

        /// esplora v2.10 (minimum).
        v2_10 = 21000,

        /// esplora v3.0 (maximum).
        v3_0 = 30000
    };

    /// The implemented versions, ascending.
    inline constexpr std::array versions
    {
        version::v2_10,
        version::v3_0
    };
    inline constexpr uint32_t minimum_version = to_value(versions.front());
    inline constexpr uint32_t maximum_version = to_value(versions.back());

    /// The greatest implemented version not exceeding value (v0_0 if none).
    constexpr version version_floor(uint32_t value) NOEXCEPT
    {
        auto floor = version::v0_0;
        for (const auto implemented: versions)
            if (to_value(implemented) <= value)
                floor = implemented;

        return floor;
    }
} // namespace esplora

// HACK: must cast writer to non-const.
using span_value = network::http::span_body::value_type;

/// The database::pool_outcome words of a balance.
struct balance_words
{
    static constexpr std::array<std::string_view, 3> words
    {
        "pessimistic", "optimistic", "expected"
    };
};

/// Serialization helper for database::pool_outcome of a balance.
using balance_outcome = system::config::token<database::pool_outcome,
    balance_words>;

/// [server] settings.
class BCS_API settings
{
public:
    /// Names of settings queried for explicit configuration.
    static constexpr auto milestone = "bitcoin.milestone";
    static constexpr auto bitcoin_network = "bitcoin.network";

    /// References to process embeded resources for html_server.
    struct BCS_API embedded_pages
    {
        DEFAULT_COPY_MOVE_DESTRUCT(embedded_pages);
        embedded_pages() = default;

        virtual span_value css() const NOEXCEPT;
        virtual span_value html() const NOEXCEPT;
        virtual span_value ecma() const NOEXCEPT;
        virtual span_value font() const NOEXCEPT;
        virtual span_value icon() const NOEXCEPT;

        /// At least the html page is required to load embedded site.
        virtual bool enabled() const NOEXCEPT;
    };

    /// Electrum is served over tcp/s (json-rpc downgrade), http/s and ws/s, so
    /// http settings apply only to http/ws transports.
    struct BCS_API electrum_server
      : public network::settings::websocket_server
    {
        using base = network::settings::websocket_server;
        using base::base;

        /// Maximum number of headers server will return in single request.
        /// Recommended to be a multiple of difficulty retarget period.
        uint32_t maximum_headers{ 10 * 2016 };

        /// Maximum number of address history entries upon one subscription, zero disables.
        uint32_t maximum_history{ 0 };

        /// Present each confirmable tx, conflicting txs together.
        bool conflicts{ false };

        /// Conflict outcome of balances, and of address sets if not conflicts.
        balance_outcome balance{ database::pool_outcome::expected };

        /// Maximum cumulative number of address subscriptions per channel.
        uint32_t maximum_subscriptions{ 1'000'000 };

        /// Interval between unrequested pings, zero disables (1.7, not http).
        uint32_t ping_interval_seconds{ 0 };

        /// Number of hex characters of data carried by an unrequested ping.
        uint32_t ping_size{ 0 };

        /// Minimum protocol version.
        system::config::version protocol_minimum{ 1, 4, 0, 0 };

        /// Maximum protocol version.
        system::config::version protocol_maximum{ 1, 7, 0, 0 };

        /// Seconds allowed for a required server.version, zero disables.
        uint32_t handshake_timeout_seconds{ 15 };

        /// Arbitrary name returned by server.version and server.features.
        std::string server_name{ BC_ELECTRUM_SERVER_NAME };

        /// Arbitrary string returned by server.banner.
        std::string banner_message{};

        /// Advertised self via server.features (limit one each per host).
        network::config::endpoints self_binds{};
        network::config::endpoints self_safes{};

        /// Advertised servers via server.peers.subscribe.
        network::config::endpoints more_binds{};
        network::config::endpoints more_safes{};
    };

    /// sparrow interface settings, independent of electrum. Sparrow adds no
    /// settings to electrum, but derives them as it serves that interface.
    struct BCS_API sparrow_server
      : public electrum_server
    {
        using base = electrum_server;
        using base::base;

        /// Maximum labels per silent payment subscription.
        uint32_t maximum_labels{ 100 };
    };

    /// Mining settings, common to the stratum services.
    struct BCS_API mining_server
      : public network::settings::websocket_server
    {
        using base = network::settings::websocket_server;
        using base::base;

        /// Validate the coinbase layout.
        code initialize_context() NOEXCEPT override;

        /// Parse the payout address under the prefixes, and its script.
        code initialize_payout(const system::wallet::context& prefix) NOEXCEPT;

        /// Bytes of coinbase extranonce, assigned and rolled.
        virtual size_t coinbase_extranonce_size() const NOEXCEPT = 0;

        /// The difficulty of a new channel, of the hash rate if automatic.
        double initial_difficulty(double hash_rate) const NOEXCEPT;

        /// Address paid by the coinbase, otherwise the worker name.
        std::string payout_address_{};

        /// The payout address (initialized).
        system::wallet::address payout_address{};

        /// The script paid by the payout address (initialized).
        system::chain::script payout{};

        /// Text carried by the coinbase input script.
        std::string coinbase_tag{};

        /// Share difficulty floor of a channel.
        double minimum_difficulty{ 1.0 };

        /// Share difficulty of a new channel, zero is automatic.
        double start_difficulty{ 0.0 };

        /// Target seconds between shares of a channel, zero fixes difficulty.
        uint32_t share_interval_seconds{ 10 };
    };

    /// Stratum v1 is served over tcp/s (json-rpc downgrade), http/s and ws/s,
    /// so http settings apply only to http/ws transports.
    struct BCS_API stratum_v1_server
      : public mining_server
    {
        using base = mining_server;
        using base::base;

        /// Bytes of coinbase extranonce assigned to a channel at most.
        static constexpr size_t maximum_extranonce1 = 8;

        /// Validate the extranonce sizes.
        code initialize_context() NOEXCEPT override;

        /// Bytes of coinbase extranonce, assigned and rolled.
        size_t coinbase_extranonce_size() const NOEXCEPT override;

        /// Bytes of coinbase extranonce assigned to each channel.
        uint8_t extranonce1_size{ 4 };

        /// Bytes of coinbase extranonce rolled by the miner.
        uint8_t extranonce2_size{ 4 };
    };

    /// Stratum v2 is served over ws or tcp (binary frames), secured binds by
    /// tls and/or noise (detected).
    struct BCS_API stratum_v2_server
      : public mining_server
    {
        using base = mining_server;
        using base::base;

        /// Bytes of coinbase extranonce, assigned and rolled, at most.
        static constexpr size_t maximum_extranonce = 16;

        /// Validate the extranonce sizes and initialize the noise context.
        code initialize_context() NOEXCEPT override;

        /// Initialize the noise context (invalid_configuration if malformed).
        code initialize_noise() NOEXCEPT;

        /// The secured bindings are served by tls (certificate or key path).
        bool tls_secured() const NOEXCEPT override;

        /// True if safes and either tls or noise is configured.
        bool secure() const NOEXCEPT override;

        /// The tls and/or noise context (initialized).
        network::settings::transport secure_context() const NOEXCEPT override;

        /// Bytes of coinbase extranonce, assigned and rolled.
        size_t coinbase_extranonce_size() const NOEXCEPT override;

        /// Bytes of coinbase extranonce assigned to each channel.
        uint8_t extranonce_prefix_size{ 8 };

        /// Bytes of coinbase extranonce rolled by an extended channel miner.
        uint8_t extranonce_size{ 8 };

        /// Mining channels open on a connection.
        uint32_t maximum_channels{ 1024 };

        /// Noise static secret key, with which the server is known.
        system::config::base58check noise_secret{};

        /// Noise authority secret key, with which certificates are issued.
        system::config::base58check noise_authority{};

        /// Noise authority public key, with which the certificate is verified.
        system::config::base58check noise_authority_key{};

        /// Noise certificate, pre-issued by the authority.
        system::config::base58check noise_certificate{};

        /// Days either side of issue that an issued certificate is valid.
        uint16_t noise_validity_days{ 1 };

        /// Noise responder context (initialized if static secret configured).
        std::unique_ptr<const network::noise::context> noise{};
    };

    /// Stratum local is served over tcp/s (length prefixed capnp) and ws/s
    /// (capnp binary frames).
    struct BCS_API stratum_sl_server
      : public mining_server
    {
        using base = mining_server;
        using base::base;

        /// Bytes of a session extranonce, and of a share extranonce.
        static constexpr size_t maximum_session_extranonce = 8;
        static constexpr size_t maximum_share_extranonce = 16;

        /// Validate the extranonce sizes, the open coinbase script size and
        /// the payout address of a server managed payout.
        code initialize_context() NOEXCEPT override;

        /// Bytes of coinbase extranonce, assigned and rolled.
        size_t coinbase_extranonce_size() const NOEXCEPT override;

        /// The miner may add graffiti or outputs to the coinbase.
        bool open() const NOEXCEPT;

        /// Jobs are signed, assigning all of the extranonce to the session.
        bool signed_jobs{};

        /// Bytes of coinbase extranonce assigned to each session.
        uint8_t extranonce_prefix_size{ 4 };

        /// Bytes of coinbase extranonce rolled by the miner.
        uint8_t extranonce_size{ 4 };

        /// Bytes of graffiti the miner may add to the coinbase input script.
        uint8_t graffiti_budget{ 0 };

        /// Outputs the miner may add to the coinbase, allocating the reward
        /// (zero is a server managed payout).
        uint8_t miner_outputs{ 0 };
    };

    struct BCS_API esplora_server
      : public network::settings::websocket_server
    {
        using base = network::settings::websocket_server;
        using base::base;

        /// Interface version (10000 major, 100 minor, patch).
        uint32_t protocol_version{ server::esplora::maximum_version };

        /// Validate the interface version and initialize the context.
        code initialize_context() NOEXCEPT override;

        /// Maximum number of address history entries upon one index walk, zero disables.
        uint32_t maximum_history{ 0 };

        /// Present each confirmable tx, conflicting txs together.
        bool conflicts{ false };

        /// Conflict outcome of balances, and of address sets if not conflicts.
        balance_outcome balance{ database::pool_outcome::expected };
    };

    /// mempool.space interface settings, independent of esplora. The
    /// mempool.space api adds no settings to esplora, but derives them as it
    /// serves that interface.
    struct BCS_API mempool_space_server
      : public esplora_server
    {
        using base = esplora_server;
        using base::base;
    };

    /// html (http/s) document server settings (has directory/default).
    /// For web servers that expose a local file system directory.
    struct BCS_API html_server
      : public network::settings::websocket_server
    {
        using base = network::settings::websocket_server;

        /// Weak entity tags of the embedded pages, empty where none.
        struct page_tags
        {
            std::string css{};
            std::string html{};
            std::string ecma{};
            std::string font{};
            std::string icon{};
        };

        // tls_server and embedded_pages reference preclude copy.
        DELETE_COPY(html_server);

        html_server(const std::string_view& logging_name,
            const embedded_pages& embedded) NOEXCEPT;

        /// Initialize the context and tag the embedded pages.
        code initialize_context() NOEXCEPT override;

        /// Weak entity tags of the embedded pages (initialized).
        virtual const page_tags& tags() const NOEXCEPT;

        /// Embeded single page with html, css, js, favicon resource.
        /// Reference to caller's resource (retained instance).
        const embedded_pages& pages;

        /// Set false to disable http->websocket http upgrade processing.
        bool websocket{ true };

        /// Directory to serve.
        system::config::path path{};

        /// Default page for default URL (recommended).
        std::string default_{ "index.html" };

    private:
        page_tags tags_{};
    };

    /// Donation and admin wallet accounts.
    struct BCS_API wallet_settings
    {
        /// Donation payment address or single address descriptor of the node.
        std::string donate_address_{};

        /// The donation payment address (initialized).
        system::wallet::address donate_address{};

        /// The donation account descriptor, if watchable (initialized).
        system::wallet::descriptor donate_account{};

        /// Donation name of the node.
        std::string donate_name{};

        /// Donation message of the node.
        std::string donate_message{};

        /// Account descriptors of the admin wallet.
        std::vector<std::string> accounts_{};

        /// The account descriptors (initialized).
        std::vector<system::wallet::descriptor> accounts{};

        /// Key (wif) that spends the faucet address, empty disables the faucet.
        std::string faucet_private_key_{};

        /// The faucet key (initialized).
        system::ec_secret faucet_private_key{};

        /// The faucet payment address, paid by its change (initialized).
        system::wallet::address faucet_address{};

        /// Satoshis paid by a faucet claim.
        uint64_t faucet_amount{ 100'000 };

        /// Fee rate of a faucet payment (satoshis per virtual byte).
        double faucet_fee_rate{ 1.0 };

        /// Minutes between faucet claims of a client or address, zero disables.
        uint32_t faucet_cooldown_minutes{ 10 };

        /// Satoshis paid by the faucet within a day at most, zero is unlimited.
        uint64_t faucet_daily_limit{ 10'000'000 };
    };

    /// Signet block signing by the mining services.
    struct BCS_API signet_settings
    {
        /// Decode the keys, in the order of their public keys in the challenge.
        code initialize(const system::chain::script& challenge,
            uint16_t versions) NOEXCEPT;

        /// Keys (wif) that sign signet block solutions.
        std::vector<std::string> keys_{};

        /// The keys, in the order of the challenge (initialized).
        system::ec_secrets keys{};
    };

    /// Native interface settings (html server with address queries).
    struct BCS_API native_server
      : public html_server
    {
        using base = html_server;
        using base::base;

        /// Maximum number of address history entries upon one index walk, zero disables.
        uint32_t maximum_history{ 0 };

        /// Maximum cumulative number of address subscriptions per channel.
        uint32_t maximum_subscriptions{ 1'000'000 };

        /// Maximum account gap limit.
        uint32_t maximum_gap{ 1'000 };
    };

    struct BCS_API bitcoind_server
      : public network::settings::http_server
    {
        using base = network::settings::http_server;
        using base::base;

        /// Minimum interface version (bitcoind version encoding).
        uint32_t protocol_minimum{ server::bitcoind::minimum_version };

        /// Maximum interface version (bitcoind version encoding).
        uint32_t protocol_maximum{ server::bitcoind::maximum_version };

        /// Validate the interface versions and initialize the context.
        code initialize_context() NOEXCEPT override;

        /// Report an unbatched json-rpc v1 error in the http status.
        bool error_status{ true };

        /// Enable utxo set queries, which disables connection timeouts.
        bool enable_utxo{ false };

        /// Maximum number of address history entries upon one index walk, zero disables.
        uint32_t maximum_history{ 0 };

        /// Present each confirmable tx, conflicting txs together.
        bool conflicts{ false };

        /// Conflict outcome of balances, and of address sets if not conflicts.
        balance_outcome balance{ database::pool_outcome::expected };
    };

    struct BCS_API btcd_server
      : public bitcoind_server
    {
        using base = bitcoind_server;
        using base::base;

        /// Maximum cumulative number of loadtxfilter watches per channel.
        uint32_t maximum_filters{ 1'000'000 };
    };

    struct BCS_API zmq_server
      : public network::settings::zmtp_server
    {
        using base = network::settings::zmtp_server;
        using base::base;

        /// Maximum cumulative number of topic subscriptions per channel.
        uint32_t maximum_subscriptions{ 100 };
    };

    struct BCS_API statsd_server
      : public network::settings::udp_server
    {
        using base = network::settings::udp_server;
        using base::base;

        /// Seconds between sends, at least the metrics collection cycle.
        uint16_t interval_seconds{ 60 };

        /// Segment prepended to each metric name, none if empty.
        std::string prefix{};

        /// Helpers.
        virtual network::steady_clock::duration interval() const NOEXCEPT;
    };

    // html_server precludes copy.
    DELETE_COPY(settings);

    settings(system::chain::selection context, const embedded_pages& native,
        const embedded_pages& admin) NOEXCEPT;

    /// Derive service ports and initialize contexts (const thereafter).
    virtual code initialize(const system::wallet::context& prefix) NOEXCEPT;

    /// The network of the service ports.
    system::chain::selection network{};

    /// The base of the network-named directory.
    system::config::path path{};

    /// The name of the service that failed to initialize, if any.
    std::string failure{};

    /// address encoding (coin/network identity)
    wallet_settings wallet;

    /// signet block signing (stratum)
    signet_settings signet{};

    /// accounting feed of the mining pool events (ws/s, no requests)
    html_server accounting;

    /// admin web interface, isolated (http/s, stateless html)
    server::settings::native_server admin;

    /// RESTful block explorer (http/s, stateless html/websocket)
    server::settings::native_server native;

    /// bitcoind compat interface (http/s, stateless json-rpc v1/v2)
    bitcoind_server bitcoind{ "bitcoind" };

    /// btcd compat interface (http/s + websocket, json-rpc-v2 [no positional])
    btcd_server btcd{ "btcd" };

    /// electrum compat interface (tcp/s, json-rpc-v2)
    electrum_server electrum{ "electrum" };

    /// sparrow interface (electrum plus block stats and silent payments)
    sparrow_server sparrow{ "sparrow" };

    /// esplora compat interface (http/s + websocket, RESTful json)
    esplora_server esplora{ "esplora" };

    /// mempool.space compat interface (esplora plus mempool.space api)
    mempool_space_server mempool_space{ "mempool_space" };

    /// stratum v1 compat interface (tcp/s, json-rpc-v1, auth handshake)
    stratum_v1_server stratum_v1{ "stratum_v1" };

    /// stratum v2 interface (ws/s, binary)
    stratum_v2_server stratum_v2{ "stratum_v2" };
    stratum_sl_server stratum_sl{ "stratum_sl" };

    /// zmq notifications, bitcoind compatible (tcp, native zmtp publisher)
    zmq_server zmq{ "zmq" };

    /// statsd metrics pushed to clients (udp, plain statsd lines)
    statsd_server statsd{ "statsd" };
};

} // namespace server
} // namespace libbitcoin

#endif
