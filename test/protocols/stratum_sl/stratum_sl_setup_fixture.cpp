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
#include "../../test.hpp"
#include "../../mocks/blocks.hpp"
#include "stratum_sl_setup_fixture.hpp"

using namespace system;
using namespace network::messages::sl;

// Bounds on waiting for a confirmation.
constexpr size_t confirmation_polls = 400;
constexpr auto confirmation_poll = std::chrono::milliseconds(50);

// A coinbase weight need within bounds.
constexpr uint32_t weight_need = 1000;

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)

stratum_sl_setup_fixture::stratum_sl_setup_fixture(
    const initializer& setup, const configurator& configure)
  : rpc_setup_fixture(setup, [configure](configuration& config) NOEXCEPT
        {
            auto& stratum = config.server.stratum_sl;
            stratum.binds = { { STRATUM_SL_ENDPOINT } };
            stratum.connections = 1;
            stratum.inactivity_minutes = 1;
            stratum.minimum_difficulty = stratum_sl_minimum_difficulty;
            stratum.share_interval_seconds = 0;
            stratum.payout_address = address(0x01);
            config.node.currency_window_minutes = 0;

            if (configure)
                configure(config);
        }, true, true)
{
    client_.connect(binding());
}

stratum_sl_setup_fixture::~stratum_sl_setup_fixture()
{
    client_.close();
}

BC_POP_WARNING()

std::string stratum_sl_setup_fixture::address(uint8_t fill,
    chain::selection network)
{
    const server::settings::wallet_settings wallet{ network };
    const chain::script script{ chain::script::to_pay_key_hash_pattern(
        short_hash{ fill }) };

    return server::to_address(script, wallet.p2kh_prefix, wallet.p2sh_prefix,
        wallet.witness_prefix);
}

// transport
// ----------------------------------------------------------------------------

network::code stratum_sl_setup_fixture::upgrade()
{
    return client_.upgrade();
}

void stratum_sl_setup_fixture::send(const data_chunk& stream)
{
    client_.write_binary(stream);
}

data_chunk stratum_sl_setup_fixture::receive()
{
    return client_.read_binary();
}

void stratum_sl_setup_fixture::send_tcp(const data_chunk& stream)
{
    network::code ec{};
    network::io::write(client_.stream(), network::io::buffer(stream.data(),
        stream.size()), ec);
}

data_chunk stratum_sl_setup_fixture::receive_tcp()
{
    network::code ec{};
    data_chunk stream(two * sizeof(uint32_t));
    const auto table = stream.size();
    network::io::read(client_.stream(), network::io::buffer(stream.data(),
        table), ec);

    size_t size{};
    if (ec || !capnp::message::stream_size(size, stream) || size < table)
        return {};

    stream.resize(size);
    network::io::read(client_.stream(), network::io::buffer(
        std::next(stream.data(), table), size - table), ec);
    return ec ? data_chunk{} : stream;
}

// registration
// ----------------------------------------------------------------------------

stratum_sl_setup_fixture::register_response::cptr
stratum_sl_setup_fixture::register_identity(const std::string& identity,
    uint64_t hash_rate)
{
    if (upgrade())
        return {};

    register_request request{};
    request.user_identity = identity;
    request.user_agent = "miner/1.0";
    request.nominal_hash_rate = hash_rate;
    send_message(request);
    return receive_message<register_response>();
}

stratum_sl_setup_fixture::started stratum_sl_setup_fixture::start()
{
    started out{};
    out.session = register_identity(address(0x01) + ".rig");
    if (!out.session)
        return out;

    out.target = receive_message<set_target>();
    out.job = receive_message<mining_job>();
    return out;
}

// shares
// ----------------------------------------------------------------------------

stratum_sl_setup_fixture::submit_share stratum_sl_setup_fixture::to_share(
    const started& session, uint32_t nonce, uint8_t share_id)
{
    submit_share out{};
    if (!session.session || !session.target || !session.job)
        return out;

    const auto& job = *session.job;
    const auto& prefix = session.session->session_extranonce;
    const auto rolled = is_zero(job.script_sig_len) ? 4u :
        job.script_sig_len - job.script_sig_head.size() - prefix.size();

    out.share_id = share_id;
    out.target_id = session.target->target_id;
    out.job_id = job.job_id;
    out.nonce = nonce;
    out.ntime = job.ntime;
    out.version = job.version;
    out.miner_extranonce = splice(prefix, data_chunk(rolled, 0x00));
    out.coinbase_weight_need = weight_need;
    return out;
}

data_chunk stratum_sl_setup_fixture::to_output(uint64_t value,
    const data_chunk& script)
{
    data_chunk out{};
    write::bytes::data sink{ out };
    sink.write_8_bytes_little_endian(value);
    sink.write_variable(script.size());
    sink.write_bytes(script);
    sink.flush();
    return out;
}

data_chunk stratum_sl_setup_fixture::to_payout(uint64_t value, uint8_t fill)
{
    const chain::script script{ chain::script::to_pay_key_hash_pattern(
        short_hash{ fill }) };

    return to_output(value, script.to_data(false));
}

// The script length is that of the job if closed, otherwise of its parts.
data_chunk stratum_sl_setup_fixture::to_coinbase(const mining_job& job,
    const submit_share& share)
{
    const auto& extranonce = share.miner_extranonce;
    const auto script = is_zero(job.script_sig_len) ?
        job.script_sig_head.size() + extranonce.size() +
            job.template_graffiti.size() + share.miner_graffiti.size() +
            job.script_sig_tail.size() : job.script_sig_len;

    data_chunk out{};
    write::bytes::data sink{ out };
    sink.write_4_bytes_little_endian(job.coinbase_version);
    sink.write_variable(one);
    sink.write_bytes(null_hash);
    sink.write_4_bytes_little_endian(max_uint32);
    sink.write_variable(script);
    sink.write_bytes(job.script_sig_head);
    sink.write_bytes(extranonce);
    sink.write_bytes(job.template_graffiti);
    sink.write_bytes(share.miner_graffiti);
    sink.write_bytes(job.script_sig_tail);
    sink.write_4_bytes_little_endian(job.coinbase_sequence);
    sink.write_variable(job.template_vout_count + share.miner_vout_count);
    sink.write_bytes(share.miner_vouts);
    sink.write_bytes(job.template_vouts);
    sink.write_4_bytes_little_endian(job.coinbase_lock_time);
    sink.flush();
    return out;
}

std::pair<uint32_t, hash_digest> stratum_sl_setup_fixture::mine(
    const started& session)
{
    return mine(session, to_share(session, 0));
}

std::pair<uint32_t, hash_digest> stratum_sl_setup_fixture::mine(
    const started& session, const submit_share& share)
{
    if (!session.job)
        return {};

    const auto& job = *session.job;
    const auto coinbase = to_coinbase(job, share);
    const auto root = server::coinbase_root(bitcoin_hash(coinbase),
        job.merkle_path);

    const auto target = chain::compact::expand(job.nbits);
    for (uint32_t nonce{}; nonce < max_uint32; ++nonce)
    {
        const chain::header header
        {
            job.version, job.prev_hash, root, job.ntime, job.nbits, nonce
        };

        const auto hash = header.hash();
        if (to_uintx(hash) <= target)
            return { nonce, hash };
    }

    return {};
}

bool stratum_sl_setup_fixture::confirmed(size_t height)
{
    for (size_t poll{}; poll < confirmation_polls; ++poll)
    {
        if (query_.get_top_confirmed() >= height)
            return true;

        std::this_thread::sleep_for(confirmation_poll);
    }

    return false;
}
