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
#include "stratum_sl_setup_fixture.hpp"

BC_AUTO_TEST_SUITE(stratum_sl_tests)

using namespace system;
using namespace network::messages::sl;

// The output repeated count times.
static data_chunk repeat(const data_chunk& output, size_t count)
{
    data_chunk out{};
    for (size_t index{}; index < count; ++index)
        out.insert(out.end(), output.begin(), output.end());

    return out;
}

// registration

BC_FIXTURE_TEST_CASE(stratum_sl__register__address__accepted_target_job, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    BC_REQUIRE(session.session);
    BC_REQUIRE(session.session->status == register_status::accepted);
    BC_REQUIRE_EQUAL(session.session->network_magic, 0xd9b4bef9u);
    BC_REQUIRE_EQUAL(session.session->session_extranonce.size(), 4u);
    BC_REQUIRE(!session.session->server_agent.empty());
    BC_REQUIRE(session.session->reject_reason.empty());
    BC_REQUIRE(session.target);
    BC_REQUIRE(session.job);
}

BC_FIXTURE_TEST_CASE(stratum_sl__register__job__closed_server_managed, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    BC_REQUIRE(session.job);
    const auto& job = *session.job;
    BC_REQUIRE_EQUAL(job.version_rolling_mask, 0x1fffe000u);
    BC_REQUIRE_EQUAL(job.script_sig_len, job.script_sig_head.size() + 8u);
    BC_REQUIRE(job.template_graffiti.empty());
    BC_REQUIRE(job.script_sig_tail.empty());
    BC_REQUIRE_EQUAL(job.template_vout_count, 1u);
    BC_REQUIRE_EQUAL(job.total_sats, 5000000000u);
    BC_REQUIRE_EQUAL(job.unallocated_sats, 0u);
    BC_REQUIRE_EQUAL(job.tx_count, 1u);
    BC_REQUIRE(job.merkle_path.empty());
    BC_REQUIRE_EQUAL(job.coinbase_weight_budget, 32u);
    BC_REQUIRE_EQUAL(job.graffiti_budget, 0u);
}

BC_FIXTURE_TEST_CASE(stratum_sl__register__target__initial_identifier, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    BC_REQUIRE(session.target);
    BC_REQUIRE_EQUAL(session.target->target_id, 1u);
}

BC_FIXTURE_TEST_CASE(stratum_sl__register__maximum_identity_long_agent__whole_worker_truncated_client, stratum_sl_ten_block_setup_fixture)
{
    register_request request{};
    request.user_identity = std::string(64, 'a');
    request.user_agent = std::string(200, 'b');
    const auto upgraded = upgrade();
    send_message(request);
    const auto response = receive_message<register_response>();
    const auto target = receive_message<set_target>();
    const auto job = receive_message<mining_job>();
    send_message(to_share({ response, target, job }, 0));
    const auto accepted = receive_message<share_response>();
    const auto rigs = mining_rigs();
    BC_REQUIRE(!upgraded);
    BC_REQUIRE(accepted);
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == register_status::accepted);
    BC_REQUIRE_EQUAL(rigs.size(), 1u);
    BC_REQUIRE_EQUAL(rigs.front().service, "stratum_sl");
    BC_REQUIRE_EQUAL(rigs.front().client, std::string(31, 'b'));
    BC_REQUIRE_EQUAL(rigs.front().workers.size(), 1u);
    BC_REQUIRE_EQUAL(rigs.front().workers.front(), std::string(64, 'a'));
}

BC_FIXTURE_TEST_CASE(stratum_sl__register__agent_split_character__whole_characters, stratum_sl_ten_block_setup_fixture)
{
    register_request request{};
    request.user_identity = "worker";
    request.user_agent = std::string(30, 'b') + "\xc3\xa9";
    const auto upgraded = upgrade();
    send_message(request);
    const auto response = receive_message<register_response>();
    const auto target = receive_message<set_target>();
    const auto job = receive_message<mining_job>();
    send_message(to_share({ response, target, job }, 0));
    const auto accepted = receive_message<share_response>();
    const auto rigs = mining_rigs();
    BC_REQUIRE(!upgraded);
    BC_REQUIRE(accepted);
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == register_status::accepted);
    BC_REQUIRE_EQUAL(rigs.size(), 1u);
    BC_REQUIRE_EQUAL(rigs.front().client, std::string(30, 'b'));
}

BC_FIXTURE_TEST_CASE(stratum_sl__register__overlength_identity__rejected_dropped, stratum_sl_ten_block_setup_fixture)
{
    const auto response = register_identity(std::string(65, 'a'));
    const auto dropped = receive();
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == register_status::rejected);
    BC_REQUIRE_EQUAL(response->reject_reason, "invalid-identity");
    BC_REQUIRE(dropped.empty());
}

BC_FIXTURE_TEST_CASE(stratum_sl__register__configured_payout__accepted, stratum_sl_payout_setup_fixture)
{
    const auto response = register_identity("bogus");
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == register_status::accepted);
}

BC_FIXTURE_TEST_CASE(stratum_sl__register__address_identity__configured_payout, stratum_sl_payout_setup_fixture)
{
    const auto session = start();
    BC_REQUIRE(session.job);
    BC_REQUIRE_EQUAL(session.job->template_vout_count, 1u);
    BC_REQUIRE_EQUAL(session.job->template_vouts, to_payout(session.job->total_sats, 0x42));
}

BC_FIXTURE_TEST_CASE(stratum_sl__register__tcp__accepted_response, stratum_sl_ten_block_setup_fixture)
{
    register_request request{};
    request.user_identity = address(0x01);
    send_tcp(to_stream(request));
    const auto response = to_message<register_response>(receive_tcp());
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == register_status::accepted);
}

BC_FIXTURE_TEST_CASE(stratum_sl__register__timeout__dropped, stratum_sl_authorize_timeout_setup_fixture)
{
    BC_REQUIRE(!upgrade());
    BC_REQUIRE(receive().empty());
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__before_registration__invalid_session_dropped, stratum_sl_ten_block_setup_fixture)
{
    submit_share share{};
    share.share_id = 3;
    share.job_id = 42;
    const auto upgraded = upgrade();
    send_message(share);
    const auto response = receive_message<share_response>();
    const auto dropped = receive();
    BC_REQUIRE(!upgraded);
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == share_status::rejected);
    BC_REQUIRE_EQUAL(response->share_id, 3u);
    BC_REQUIRE_EQUAL(response->job_id, 42u);
    BC_REQUIRE_EQUAL(response->reason, "invalid-session");
    BC_REQUIRE(dropped.empty());
}

// shares

BC_FIXTURE_TEST_CASE(stratum_sl__share__valid__accepted, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    send_message(to_share(session, 0, 7));
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == share_status::accepted);
    BC_REQUIRE_EQUAL(response->share_id, 7u);
    BC_REQUIRE_EQUAL(response->job_id, session.job->job_id);
    BC_REQUIRE(!response->block_found);
    BC_REQUIRE(response->reason.empty());
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__repeated__duplicate, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    send_message(to_share(session, 0));
    const auto first = receive_message<share_response>();
    send_message(to_share(session, 0));
    const auto second = receive_message<share_response>();
    BC_REQUIRE(first);
    BC_REQUIRE(first->status == share_status::accepted);
    BC_REQUIRE(second);
    BC_REQUIRE(second->status == share_status::rejected);
    BC_REQUIRE_EQUAL(second->reason, "duplicate");
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__valid__credited_to_worker, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    send_message(to_share(session, 0, 7));
    const auto response = receive_message<share_response>();
    const auto rigs = mining_rigs();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(rigs.size(), 1u);
    BC_REQUIRE_EQUAL(rigs.front().accepted, 1u);
    BC_REQUIRE_EQUAL(rigs.front().rejected, 0u);
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__unknown_job_then_valid__rejection_counted, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.job_id += 1;
    send_message(share);
    const auto rejected = receive_message<share_response>();
    send_message(to_share(session, 1));
    const auto accepted = receive_message<share_response>();
    const auto rigs = mining_rigs();
    BC_REQUIRE(rejected);
    BC_REQUIRE(accepted);
    BC_REQUIRE_EQUAL(rigs.front().accepted, 1u);
    BC_REQUIRE_EQUAL(rigs.front().rejected, 1u);
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__unknown_job__no_rig_row, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.job_id += 1;
    send_message(share);
    const auto response = receive_message<share_response>();
    const auto tally = pool_tally();
    const auto rigs = mining_rigs();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(tally.rigs, 0u);
    BC_REQUIRE_EQUAL(tally.rejected, 0u);
    BC_REQUIRE(rigs.empty());
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__unknown_job__stale, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.job_id += 1;
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == share_status::stale);
    BC_REQUIRE_EQUAL(response->reason, "stale-job");
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__before_job_time__time_too_old_retained, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    auto early = to_share(session, 0);
    early.ntime -= 1;
    send_message(early);
    const auto rejected = receive_message<share_response>();
    send_message(to_share(session, 1));
    const auto accepted = receive_message<share_response>();
    BC_REQUIRE(rejected);
    BC_REQUIRE(rejected->status == share_status::rejected);
    BC_REQUIRE_EQUAL(rejected->reason, "time-too-old");
    BC_REQUIRE(accepted);
    BC_REQUIRE(accepted->status == share_status::accepted);
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__beyond_time_limit__time_too_new_retained, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    auto late = to_share(session, 0);
    late.ntime += 86400;
    send_message(late);
    const auto rejected = receive_message<share_response>();
    send_message(to_share(session, 1));
    const auto accepted = receive_message<share_response>();
    BC_REQUIRE(rejected);
    BC_REQUIRE(rejected->status == share_status::rejected);
    BC_REQUIRE_EQUAL(rejected->reason, "time-too-new");
    BC_REQUIRE(accepted);
    BC_REQUIRE(accepted->status == share_status::accepted);
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__unknown_target__stale, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.target_id = 9;
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == share_status::stale);
    BC_REQUIRE_EQUAL(response->reason, "stale-target");
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__decayed__target_identified, stratum_sl_decay_setup_fixture)
{
    const auto session = start();
    const auto target = receive_message<set_target>();
    BC_REQUIRE(session.target);
    BC_REQUIRE(target);
    BC_REQUIRE_EQUAL(target->target_id, 2u);
    BC_REQUIRE(target->target != session.target->target);
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__decayed__no_job, stratum_sl_decay_setup_fixture)
{
    const auto session = start();
    const auto target = receive_message<set_target>();
    const started decayed{ session.session, target, session.job };
    send_message(to_share(decayed, 0));
    const auto next = receive_message<share_response>();
    BC_REQUIRE(target);
    BC_REQUIRE(next);
    BC_REQUIRE(next->status == share_status::accepted);
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__superseded_target__stale, stratum_sl_decay_setup_fixture)
{
    const auto session = start();
    const auto target = receive_message<set_target>();
    const started decayed{ session.session, target, session.job };
    send_message(to_share(decayed, 0));
    const auto current = receive_message<share_response>();
    auto prior = to_share(decayed, 1);
    prior.target_id = 1;
    send_message(prior);
    const auto superseded = receive_message<share_response>();
    BC_REQUIRE(current);
    BC_REQUIRE(current->status == share_status::accepted);
    BC_REQUIRE(superseded);
    BC_REQUIRE(superseded->status == share_status::stale);
    BC_REQUIRE_EQUAL(superseded->reason, "stale-target");
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__low_difficulty__rejected, stratum_sl_difficult_setup_fixture)
{
    const auto session = start();
    send_message(to_share(session, 0));
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == share_status::rejected);
    BC_REQUIRE_EQUAL(response->reason, "low-difficulty");
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__other_prefix__rejected_dropped, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_extranonce.front() ^= 0xff;
    send_message(share);
    const auto response = receive_message<share_response>();
    const auto dropped = receive();
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == share_status::rejected);
    BC_REQUIRE_EQUAL(response->reason, "invalid-extranonce-prefix");
    BC_REQUIRE(dropped.empty());
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__extranonce_size__rejected_dropped, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_extranonce.push_back(0x00);
    send_message(share);
    const auto response = receive_message<share_response>();
    const auto dropped = receive();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "invalid-scriptsig-length");
    BC_REQUIRE(dropped.empty());
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__graffiti__rejected_dropped, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_graffiti = base16_chunk("61");
    send_message(share);
    const auto response = receive_message<share_response>();
    const auto dropped = receive();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "graffiti-budget-exceeded");
    BC_REQUIRE(dropped.empty());
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__miner_vouts__rejected_dropped, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_vout_count = 1;
    share.miner_vouts = base16_chunk("00000000000000000151");
    send_message(share);
    const auto response = receive_message<share_response>();
    const auto dropped = receive();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "coinbase-weight-exceeded");
    BC_REQUIRE(dropped.empty());
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__uncounted_vouts__rejected_dropped, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_vouts = base16_chunk("00000000000000000151");
    send_message(share);
    const auto response = receive_message<share_response>();
    const auto dropped = receive();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "unexpected-miner-vouts");
    BC_REQUIRE(dropped.empty());
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__version_outside_mask__rejected_dropped, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.version ^= 0x00000001u;
    send_message(share);
    const auto response = receive_message<share_response>();
    const auto dropped = receive();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "invalid-version-mask");
    BC_REQUIRE(dropped.empty());
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__zero_weight_need__dropped, stratum_sl_ten_block_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.coinbase_weight_need = 0;
    send_message(share);
    BC_REQUIRE(receive().empty());
}

// jobs

BC_FIXTURE_TEST_CASE(stratum_sl__job__pooled_transaction__branch, stratum_sl_broadcast_setup_fixture)
{
    const auto ec = submit(test::tx1c);
    const auto session = start();
    BC_REQUIRE(!ec);
    BC_REQUIRE(session.job);
    BC_REQUIRE_EQUAL(session.job->tx_count, 2u);
    BC_REQUIRE_EQUAL(session.job->merkle_path.size(), 1u);
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__unknown_target_mined_block__found_confirmed, stratum_sl_regtest_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.target_id = 9;
    const auto mined = mine(session, share);
    share.nonce = mined.first;
    listen(node::events::block_organized);
    send_message(share);
    const auto response = receive_message<share_response>();
    const auto top = confirmed();
    const auto hash = query_.get_top_confirmed_hash();
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == share_status::accepted);
    BC_REQUIRE(response->block_found);
    BC_REQUIRE_EQUAL(top, 1u);
    BC_REQUIRE_EQUAL(hash, mined.second);
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__superseded_tip__stale_prevhash, stratum_sl_regtest_setup_fixture)
{
    const auto session = start();
    const auto mined = mine(session);
    listen(node::events::block_organized);
    send_message(to_share(session, mined.first, 9));
    const auto found = receive_message<share_response>();
    const auto top = confirmed();
    const auto job = receive_message<mining_job>();
    send_message(to_share(session, add1(mined.first)));
    const auto stale = receive_message<share_response>();
    BC_REQUIRE(found);
    BC_REQUIRE(found->block_found);
    BC_REQUIRE_EQUAL(top, 1u);
    BC_REQUIRE(job);
    BC_REQUIRE(job->prev_hash != session.job->prev_hash);
    BC_REQUIRE(stale);
    BC_REQUIRE(stale->status == share_status::stale);
    BC_REQUIRE_EQUAL(stale->reason, "stale-prevhash");
}

BC_FIXTURE_TEST_CASE(stratum_sl__job__miners_of_same_template__same_job, stratum_sl_two_miner_setup_fixture)
{
    const auto session = start();
    const auto other = start_other();
    BC_REQUIRE(session.job);
    BC_REQUIRE(other);
    BC_REQUIRE_EQUAL(to_stream(*other), to_stream(*session.job));
}

BC_FIXTURE_TEST_CASE(stratum_sl__job__miner_of_later_template__same_job, stratum_sl_two_miner_setup_fixture)
{
    const auto session = start();
    const auto mined = mine(session);
    listen(node::events::block_organized);
    send_message(to_share(session, mined.first, 9));
    const auto found = receive_message<share_response>();
    const auto top = confirmed();
    const auto job = receive_message<mining_job>();
    const auto other = start_other();
    BC_REQUIRE(found);
    BC_REQUIRE(found->block_found);
    BC_REQUIRE_EQUAL(top, 1u);
    BC_REQUIRE(session.job);
    BC_REQUIRE(job);
    BC_REQUIRE(other);
    BC_REQUIRE_GT(job->job_id, session.job->job_id);
    BC_REQUIRE_EQUAL(to_stream(*other), to_stream(*job));
}

BC_FIXTURE_TEST_CASE(stratum_sl__job__signed__identifier_of_rig, stratum_sl_signed_setup_fixture)
{
    const auto session = start();
    BC_REQUIRE(session.job);
    BC_REQUIRE_EQUAL(session.job->job_id, 0u);
}

BC_FIXTURE_TEST_CASE(stratum_sl__share__mined_block__found_confirmed, stratum_sl_regtest_setup_fixture)
{
    const auto session = start();
    const auto mined = mine(session);
    listen(node::events::block_organized);
    send_message(to_share(session, mined.first, 9));
    const auto response = receive_message<share_response>();
    const auto top = confirmed();
    const auto hash = query_.get_top_confirmed_hash();
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == share_status::accepted);
    BC_REQUIRE(response->block_found);
    BC_REQUIRE_EQUAL(top, 1u);
    BC_REQUIRE_EQUAL(hash, mined.second);
}

// open (graffiti)

BC_FIXTURE_TEST_CASE(stratum_sl__graffiti__extranonce_over_sixteen__rejected_dropped, stratum_sl_graffiti_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_extranonce = splice(session.session->session_extranonce, data_chunk(13, 0x00));
    send_message(share);
    const auto response = receive_message<share_response>();
    const auto dropped = receive();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "invalid-extranonce-prefix");
    BC_REQUIRE(dropped.empty());
}

BC_FIXTURE_TEST_CASE(stratum_sl__graffiti__job__open_shielded_head, stratum_sl_graffiti_setup_fixture)
{
    const auto session = start();
    BC_REQUIRE(session.job);
    const auto& job = *session.job;
    BC_REQUIRE_EQUAL(job.script_sig_len, 0u);
    BC_REQUIRE_EQUAL(job.graffiti_budget, 8u);
    BC_REQUIRE_EQUAL(data_chunk(std::prev(job.script_sig_head.end(), 2), job.script_sig_head.end()), base16_chunk("4cff"));
    BC_REQUIRE_EQUAL(job.unallocated_sats, 0u);
    BC_REQUIRE_EQUAL(job.template_vout_count, 1u);
    BC_REQUIRE(job.coinbase_weight_budget > 0u);
}

BC_FIXTURE_TEST_CASE(stratum_sl__graffiti__share_with_graffiti__accepted, stratum_sl_graffiti_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_graffiti = base16_chunk("616263");
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == share_status::accepted);
}

BC_FIXTURE_TEST_CASE(stratum_sl__graffiti__share_wider_extranonce__accepted, stratum_sl_graffiti_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_extranonce = splice(share.miner_extranonce, base16_chunk("00000000"));
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == share_status::accepted);
}

BC_FIXTURE_TEST_CASE(stratum_sl__graffiti__graffiti_over_budget__rejected_dropped, stratum_sl_graffiti_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_graffiti = base16_chunk("616263646566676869");
    send_message(share);
    const auto response = receive_message<share_response>();
    const auto dropped = receive();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "graffiti-budget-exceeded");
    BC_REQUIRE(dropped.empty());
}

BC_FIXTURE_TEST_CASE(stratum_sl__graffiti__null_data_output__accepted, stratum_sl_graffiti_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_vout_count = 1;
    share.miner_vouts = to_output(0, base16_chunk("6a"));
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == share_status::accepted);
}

BC_FIXTURE_TEST_CASE(stratum_sl__graffiti__push_only_null_data_output__accepted, stratum_sl_graffiti_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_vout_count = 1;
    share.miner_vouts = to_output(0, base16_chunk("6a0161"));
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == share_status::accepted);
}

BC_FIXTURE_TEST_CASE(stratum_sl__graffiti__non_push_null_data_output__malformed_script, stratum_sl_graffiti_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_vout_count = 1;
    share.miner_vouts = to_output(0, base16_chunk("6aac"));
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "malformed-payout-script");
}

BC_FIXTURE_TEST_CASE(stratum_sl__graffiti__truncated_push_output__malformed_script, stratum_sl_graffiti_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_vout_count = 1;
    share.miner_vouts = to_output(0, base16_chunk("4c0501"));
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "malformed-payout-script");
}

BC_FIXTURE_TEST_CASE(stratum_sl__graffiti__non_minimal_script_size__malformed_script, stratum_sl_graffiti_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_vout_count = 1;
    share.miner_vouts = base16_chunk("0000000000000000fd01006a");
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "malformed-payout-script");
}

BC_FIXTURE_TEST_CASE(stratum_sl__graffiti__valued_output__reward_overclaim, stratum_sl_graffiti_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_vout_count = 1;
    share.miner_vouts = to_payout(1000, 0x07);
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "reward-overclaim");
}

// open (miner outputs)

BC_FIXTURE_TEST_CASE(stratum_sl__miner__job__reward_unallocated, stratum_sl_miner_setup_fixture)
{
    const auto session = start();
    BC_REQUIRE(session.job);
    const auto& job = *session.job;
    BC_REQUIRE_EQUAL(job.script_sig_len, 0u);
    BC_REQUIRE_EQUAL(job.unallocated_sats, job.total_sats);
    BC_REQUIRE_EQUAL(job.template_vout_count, 0u);
    BC_REQUIRE(job.template_vouts.empty());
    BC_REQUIRE_EQUAL(job.graffiti_budget, 0u);
}

BC_FIXTURE_TEST_CASE(stratum_sl__miner__register_any_identity__accepted, stratum_sl_miner_setup_fixture)
{
    const auto response = register_identity("bogus");
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == register_status::accepted);
}

BC_FIXTURE_TEST_CASE(stratum_sl__miner__share_allocating_reward__accepted, stratum_sl_miner_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_vout_count = 1;
    share.miner_vouts = to_payout(5000000000, 0x07);
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == share_status::accepted);
}

BC_FIXTURE_TEST_CASE(stratum_sl__miner__share_without_outputs__unallocated_funds, stratum_sl_miner_setup_fixture)
{
    const auto session = start();
    send_message(to_share(session, 0));
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "unallocated-funds-prohibited");
}

BC_FIXTURE_TEST_CASE(stratum_sl__miner__share_underclaim__unallocated_funds, stratum_sl_miner_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_vout_count = 1;
    share.miner_vouts = to_payout(4999999999, 0x07);
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "unallocated-funds-prohibited");
}

BC_FIXTURE_TEST_CASE(stratum_sl__miner__share_overclaim__reward_overclaim, stratum_sl_miner_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_vout_count = 1;
    share.miner_vouts = to_payout(5000000001, 0x07);
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "reward-overclaim");
}

BC_FIXTURE_TEST_CASE(stratum_sl__miner__share_dust_output__dust_output, stratum_sl_miner_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_vout_count = 2;
    share.miner_vouts = splice(to_payout(1, 0x07), to_payout(4999999999, 0x08));
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "dust-output");
}

BC_FIXTURE_TEST_CASE(stratum_sl__miner__share_empty_script__script0_prohibited, stratum_sl_miner_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_vout_count = 1;
    share.miner_vouts = to_output(5000000000, {});
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "script0-prohibited");
}

BC_FIXTURE_TEST_CASE(stratum_sl__miner__share_truncated_output__malformed, stratum_sl_miner_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_vout_count = 1;
    share.miner_vouts = to_payout(5000000000, 0x07);
    share.miner_vouts.pop_back();
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "malformed-payout-output");
}

BC_FIXTURE_TEST_CASE(stratum_sl__miner__share_trailing_bytes__size_mismatch, stratum_sl_miner_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_vout_count = 1;
    share.miner_vouts = splice(to_payout(5000000000, 0x07), base16_chunk("00"));
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "payout-output-size-mismatch");
}

BC_FIXTURE_TEST_CASE(stratum_sl__miner__share_heavy_outputs__weight_exceeded, stratum_sl_miner_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_vout_count = 20;
    share.miner_vouts = repeat(to_payout(250000000, 0x07), 20);
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "coinbase-weight-exceeded");
}

BC_FIXTURE_TEST_CASE(stratum_sl__miner__share_multisig_outputs__sigops_exceeded, stratum_sl_miner_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0);
    share.miner_vout_count = 6;
    share.miner_vouts = splice(repeat(to_output(833333333, base16_chunk("ae")), 5), to_output(833333335, base16_chunk("ae")));
    send_message(share);
    const auto response = receive_message<share_response>();
    BC_REQUIRE(response);
    BC_REQUIRE_EQUAL(response->reason, "coinbase-sigops-exceeded");
}

BC_FIXTURE_TEST_CASE(stratum_sl__open__mined_block__miner_paid_confirmed, stratum_sl_open_regtest_setup_fixture)
{
    const auto session = start();
    auto share = to_share(session, 0, 3);
    share.miner_graffiti = base16_chunk("616263");
    share.miner_vout_count = 1;
    share.miner_vouts = to_payout(session.job->unallocated_sats, 0x09);
    const auto mined = mine(session, share);
    share.nonce = mined.first;
    listen(node::events::block_organized);
    send_message(share);
    const auto response = receive_message<share_response>();
    const auto top = confirmed();
    const auto hash = query_.get_top_confirmed_hash();
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == share_status::accepted);
    BC_REQUIRE(response->block_found);
    BC_REQUIRE_EQUAL(top, 1u);
    BC_REQUIRE_EQUAL(hash, mined.second);
}

BC_FIXTURE_TEST_CASE(stratum_sl__open__coinbase_tag__template_graffiti_confirmed, stratum_sl_tagged_open_regtest_setup_fixture)
{
    const auto session = start();
    BC_REQUIRE(session.job);
    const auto& job = *session.job;
    BC_REQUIRE_EQUAL(job.script_sig_head, coinbase_head(job.height));
    BC_REQUIRE_EQUAL(job.template_graffiti, to_chunk("/pool/"));

    auto share = to_share(session, 0, 3);
    share.miner_graffiti = to_chunk("/miner/");
    share.miner_vout_count = 1;
    share.miner_vouts = to_payout(job.unallocated_sats, 0x09);
    const auto mined = mine(session, share);
    share.nonce = mined.first;
    listen(node::events::block_organized);
    send_message(share);
    const auto response = receive_message<share_response>();
    const auto top = confirmed();
    const auto hash = query_.get_top_confirmed_hash();
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == share_status::accepted);
    BC_REQUIRE(response->block_found);
    BC_REQUIRE_EQUAL(top, 1u);
    BC_REQUIRE_EQUAL(hash, mined.second);
}

BC_FIXTURE_TEST_CASE(stratum_sl__register__not_current__rejected_dropped, stratum_sl_not_current_setup_fixture)
{
    const auto response = register_identity(address(0x01));
    const auto dropped = receive();
    BC_REQUIRE(response);
    BC_REQUIRE(response->status == register_status::rejected);
    BC_REQUIRE_EQUAL(response->reject_reason, "not-current");
    BC_REQUIRE(dropped.empty());
}

BC_AUTO_TEST_SUITE_END()
