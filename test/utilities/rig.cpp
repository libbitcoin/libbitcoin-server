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
#include "../test.hpp"

BC_AUTO_TEST_SUITE(rig_tests)

using namespace system;
using job = server::rig::job;

// A job of the previous block hash, distinguished by its timestamp.
static job::cptr make_job(uint32_t timestamp,
    const hash_digest& previous={}) NOEXCEPT
{
    node::block_template value{};
    value.previous = previous;
    const auto held = to_shared(std::move(value));
    return to_shared(job{ .held = held, .timestamp = timestamp });
}

// Issue jobs of timestamps [first, first + count), unclean.
static void issue_jobs(server::rig& channel, uint32_t first,
    size_t count) NOEXCEPT
{
    for (size_t index{}; index < count; ++index)
        channel.issue(make_job(first + possible_narrow_cast<uint32_t>(index)),
            false);
}

static hash_digest hash_of(uint8_t value) NOEXCEPT
{
    hash_digest out{};
    out.front() = value;
    return out;
}

BC_AUTO_TEST_CASE(rig__construct__difficulty__expected)
{
    const server::rig channel{ 2.5 };
    BC_REQUIRE(channel.extranonce().empty());
    BC_REQUIRE(!channel.id());
    BC_REQUIRE(channel.workers().empty());
    BC_REQUIRE_EQUAL(channel.difficulty(), 2.5);
    BC_REQUIRE_EQUAL(channel.notified(), 0.0);
    BC_REQUIRE_EQUAL(channel.floor(), 0.0);
    BC_REQUIRE_EQUAL(channel.shares(), 0u);
    BC_REQUIRE(!channel.current());
    BC_REQUIRE(channel.payout().ops().empty());
}

BC_AUTO_TEST_CASE(rig__issue__sequential__identifiers_and_current)
{
    server::rig channel{ 1.0 };
    const auto first = channel.issue(make_job(10), false);
    const auto second = channel.issue(make_job(11), false);
    BC_REQUIRE_EQUAL(first, 0u);
    BC_REQUIRE_EQUAL(second, 1u);
    BC_REQUIRE_EQUAL(channel.current()->timestamp, 11u);
    BC_REQUIRE_EQUAL(channel.find(0)->timestamp, 10u);
    BC_REQUIRE_EQUAL(channel.find(1)->timestamp, 11u);
    BC_REQUIRE(!channel.find(2));
}

BC_AUTO_TEST_CASE(rig__issue__clean__prior_jobs_dropped)
{
    server::rig channel{ 1.0 };
    channel.issue(make_job(10), false);
    BC_REQUIRE_EQUAL(channel.issue(make_job(11), true), 1u);
    BC_REQUIRE(!channel.find(0));
    BC_REQUIRE_EQUAL(channel.find(1)->timestamp, 11u);
}

BC_AUTO_TEST_CASE(rig__issue__identifier_above_next__identifier_then_next)
{
    server::rig channel{ 1.0 };
    const auto first = channel.issue(make_job(10), false, 42);
    const auto second = channel.issue(make_job(11), false);
    BC_REQUIRE_EQUAL(first, 42u);
    BC_REQUIRE_EQUAL(second, 43u);
    BC_REQUIRE_EQUAL(channel.find(42)->timestamp, 10u);
    BC_REQUIRE(channel.issued(43));
    BC_REQUIRE(!channel.issued(44));
}

BC_AUTO_TEST_CASE(rig__replace__current__identifier_retained)
{
    server::rig channel{ 1.0 };
    issue_jobs(channel, 10, 2);
    channel.replace(make_job(12));
    const auto next = channel.issue(make_job(13), false);
    BC_REQUIRE_EQUAL(next, 2u);
    BC_REQUIRE_EQUAL(channel.find(0)->timestamp, 10u);
    BC_REQUIRE_EQUAL(channel.find(1)->timestamp, 12u);
}

BC_AUTO_TEST_CASE(rig__issue__above_maximum__oldest_dropped)
{
    server::rig channel{ 1.0 };
    issue_jobs(channel, 100, add1(server::rig::maximum_jobs));
    BC_REQUIRE(!channel.find(0));
    BC_REQUIRE_EQUAL(channel.find(1)->timestamp, 101u);
    BC_REQUIRE_EQUAL(channel.current()->timestamp, 116u);
}

BC_AUTO_TEST_CASE(rig__accept__distinct__counted)
{
    server::rig channel{ 1.0 };
    const auto first = channel.accept(hash_of(1));
    const auto second = channel.accept(hash_of(2));
    BC_REQUIRE(first);
    BC_REQUIRE(second);
    BC_REQUIRE_EQUAL(channel.shares(), 2u);
}

BC_AUTO_TEST_CASE(rig__accept__repeated__false_not_counted)
{
    server::rig channel{ 1.0 };
    const auto first = channel.accept(hash_of(1));
    const auto second = channel.accept(hash_of(1));
    BC_REQUIRE(first);
    BC_REQUIRE(!second);
    BC_REQUIRE_EQUAL(channel.shares(), 1u);
}

BC_AUTO_TEST_CASE(rig__accept__repeated_across_reissue__false)
{
    server::rig channel{ 1.0 };
    channel.issue(make_job(10), false);
    const auto first = channel.accept(hash_of(1));
    channel.issue(make_job(10), false);
    const auto second = channel.accept(hash_of(1));
    BC_REQUIRE(first);
    BC_REQUIRE(!second);
}

BC_AUTO_TEST_CASE(rig__accept__repeated_after_clean__true)
{
    server::rig channel{ 1.0 };
    channel.issue(make_job(10), false);
    const auto first = channel.accept(hash_of(1));
    channel.issue(make_job(11), true);
    const auto second = channel.accept(hash_of(1));
    BC_REQUIRE(first);
    BC_REQUIRE(second);
    BC_REQUIRE_EQUAL(channel.shares(), 2u);
}

BC_AUTO_TEST_CASE(rig__reset_window__shares_cleared)
{
    server::rig channel{ 1.0 };
    const auto accepted = channel.accept(hash_of(1));
    channel.reset_window();
    BC_REQUIRE(accepted);
    BC_REQUIRE_EQUAL(channel.shares(), 0u);
}

BC_AUTO_TEST_CASE(rig__set_difficulty__set__expected)
{
    server::rig channel{ 1.0 };
    channel.set_difficulty(4.0);
    channel.set_notified(2.0);
    BC_REQUIRE_EQUAL(channel.difficulty(), 4.0);
    BC_REQUIRE_EQUAL(channel.notified(), 2.0);
}

BC_AUTO_TEST_CASE(rig__set_payout__miner__expected)
{
    server::rig channel{ 1.0 };
    const chain::script payout{ chain::script::to_pay_key_hash_pattern(short_hash{ 0x42 }) };
    channel.set_payout(payout, server::rig::party::miner);
    BC_REQUIRE(channel.payout() == payout);
    BC_REQUIRE(channel.payee() == server::rig::party::miner);
}

BC_AUTO_TEST_CASE(rig__set_floor__set__expected)
{
    server::rig channel{ 1.0 };
    channel.set_floor(4.0);
    BC_REQUIRE_EQUAL(channel.floor(), 4.0);
    BC_REQUIRE_EQUAL(channel.difficulty(), 1.0);
}

BC_AUTO_TEST_CASE(rig__issued__none__false)
{
    const server::rig channel{ 1.0 };
    BC_REQUIRE(!channel.issued(0));
}

BC_AUTO_TEST_CASE(rig__issued__dropped_by_clean__true)
{
    server::rig channel{ 1.0 };
    channel.issue(make_job(10), false);
    channel.issue(make_job(11), true);
    BC_REQUIRE(!channel.find(0));
    BC_REQUIRE(channel.issued(0));
    BC_REQUIRE(channel.issued(1));
    BC_REQUIRE(!channel.issued(2));
}

BC_AUTO_TEST_CASE(rig__superseded__later_previous__prior_true)
{
    server::rig channel{ 1.0 };
    channel.issue(make_job(10, hash_of(1)), false);
    channel.issue(make_job(11, hash_of(1)), false);
    channel.issue(make_job(12, hash_of(2)), true);
    BC_REQUIRE(channel.superseded(0));
    BC_REQUIRE(channel.superseded(1));
    BC_REQUIRE(!channel.superseded(2));
}

BC_AUTO_TEST_CASE(rig__issued__below_first_identifier__false)
{
    server::rig channel{ 1.0 };
    channel.issue(make_job(10), false, 42);
    channel.issue(make_job(11), false, 44);
    BC_REQUIRE(!channel.issued(0));
    BC_REQUIRE(!channel.issued(41));
    BC_REQUIRE(channel.issued(42));
    BC_REQUIRE(channel.issued(43));
    BC_REQUIRE(channel.issued(44));
    BC_REQUIRE(!channel.issued(45));
}

BC_AUTO_TEST_CASE(rig__superseded__identifier_above_next__below_identifier_true)
{
    server::rig channel{ 1.0 };
    channel.issue(make_job(10, hash_of(1)), false, 2);
    channel.issue(make_job(11, hash_of(2)), true, 6);
    BC_REQUIRE(channel.superseded(2));
    BC_REQUIRE(channel.superseded(5));
    BC_REQUIRE(!channel.superseded(6));
}

BC_AUTO_TEST_CASE(rig__superseded__same_previous__false)
{
    server::rig channel{ 1.0 };
    channel.issue(make_job(10, hash_of(1)), false);
    channel.issue(make_job(11, hash_of(1)), true);
    BC_REQUIRE(!channel.superseded(0));
    BC_REQUIRE(!channel.superseded(1));
}

BC_AUTO_TEST_CASE(rig__set_id__id__expected)
{
    server::rig channel{ 1.0 };
    channel.set_id(42);
    BC_REQUIRE_EQUAL(channel.id().value(), 42u);
}

BC_AUTO_TEST_CASE(rig__set_identity__registration__identity_and_extranonce)
{
    server::rig channel{ 1.0 };
    channel.set_identity({ database::table::rig::service::stratum_v2, database::table::rig::transport::noise, {}, "client", base16_chunk("2a000000"), 42, 0 });
    BC_REQUIRE(channel.identity().service == database::table::rig::service::stratum_v2);
    BC_REQUIRE(channel.identity().transport == database::table::rig::transport::noise);
    BC_REQUIRE_EQUAL(channel.identity().client, "client");
    BC_REQUIRE_EQUAL(channel.identity().connected, 42u);
    BC_REQUIRE_EQUAL(channel.extranonce(), base16_chunk("2a000000"));
}

BC_AUTO_TEST_CASE(rig__reject__twice__identity_rejected_two)
{
    server::rig channel{ 1.0 };
    channel.reject();
    channel.reject();
    BC_REQUIRE_EQUAL(channel.identity().rejected, 2u);
}

BC_AUTO_TEST_CASE(rig__to_extranonce__channel_of_size__low_bytes_little_endian)
{
    BC_REQUIRE_EQUAL(server::rig::to_extranonce(0x0102030405060708, 4), base16_chunk("08070605"));
    BC_REQUIRE_EQUAL(server::rig::to_extranonce(0x0102030405060708, 8), base16_chunk("0807060504030201"));
}

BC_AUTO_TEST_CASE(rig__to_extranonce__size_above_channel__zero_padded)
{
    BC_REQUIRE_EQUAL(server::rig::to_extranonce(0x0102030405060708, 10), base16_chunk("08070605040302010000"));
}

BC_AUTO_TEST_CASE(rig__to_extranonce__channel_and_rig__rig_identifier_last)
{
    BC_REQUIRE_EQUAL(server::rig::to_extranonce(0x0102030405060708, 0x0a0b0c0d, 8), base16_chunk("080706050d0c0b0a"));
    BC_REQUIRE_EQUAL(server::rig::to_extranonce(0x0102030405060708, 0x0a0b0c0d, 16), base16_chunk("0807060504030201000000000d0c0b0a"));
}

BC_AUTO_TEST_CASE(rig__to_extranonce__rigs_of_channel__distinct)
{
    BC_REQUIRE(server::rig::to_extranonce(7, 1, 8) != server::rig::to_extranonce(7, 2, 8));
    BC_REQUIRE(server::rig::to_extranonce(7, 1, 8) != server::rig::to_extranonce(8, 1, 8));
}

BC_AUTO_TEST_CASE(rig__get_worker__added__link_terminal_until_set)
{
    server::rig channel{ 1.0 };
    channel.add_worker("name", { "label" });
    BC_REQUIRE(!channel.get_worker("name").id);
    channel.get_worker("name").id = 42;
    BC_REQUIRE_EQUAL(channel.workers().at("name").id.value(), 42u);
}

BC_AUTO_TEST_CASE(rig__add_worker__new__worker)
{
    server::rig channel{ 1.0 };
    BC_REQUIRE(channel.add_worker("name", { "label" }));
    BC_REQUIRE(channel.is_worker("name"));
    BC_REQUIRE_EQUAL(channel.workers().size(), 1u);
    BC_REQUIRE_EQUAL(channel.workers().at("name").label, "label");
}

BC_AUTO_TEST_CASE(rig__add_worker__existing__false_unchanged)
{
    server::rig channel{ 1.0 };
    BC_REQUIRE(channel.add_worker("name", { "first" }));
    BC_REQUIRE(!channel.add_worker("name", { "second" }));
    BC_REQUIRE_EQUAL(channel.workers().at("name").label, "first");
}

BC_AUTO_TEST_CASE(rig__is_worker__unknown_name__false)
{
    const server::rig channel{ 1.0 };
    BC_REQUIRE(!channel.is_worker("name"));
}

BC_AUTO_TEST_CASE(rig__to_worker__key_hash_script__script_hash_and_label)
{
    const chain::script script{ chain::script::to_pay_key_hash_pattern(short_hash{ 0x01 }) };
    const auto worker = server::rig::to_worker("account.label", script);
    BC_REQUIRE_EQUAL(worker.payout, script.hash());
    BC_REQUIRE_EQUAL(worker.label, "label");
}

BC_AUTO_TEST_CASE(rig__to_worker__script_hash_script_no_dot__script_hash_and_empty_label)
{
    const chain::script script{ chain::script::to_pay_script_hash_pattern(short_hash{ 0x02 }) };
    const auto worker = server::rig::to_worker("account", script);
    BC_REQUIRE_EQUAL(worker.payout, script.hash());
    BC_REQUIRE(worker.label.empty());
}

BC_AUTO_TEST_CASE(rig__to_worker__witness_script_hash_script__script_hash)
{
    const chain::script script{ chain::script::to_pay_witness_script_hash_pattern(hash_digest{ 0x04 }) };
    const auto worker = server::rig::to_worker("account.label", script);
    BC_REQUIRE_EQUAL(worker.payout, script.hash());
    BC_REQUIRE_EQUAL(worker.label, "label");
}

BC_AUTO_TEST_CASE(rig__to_worker__no_script__null_payout_and_whole_name)
{
    const auto worker = server::rig::to_worker("account.label", {});
    BC_REQUIRE_EQUAL(worker.payout, null_hash);
    BC_REQUIRE_EQUAL(worker.label, "account.label");
}

BC_AUTO_TEST_CASE(rig__truncate__various__whole_characters)
{
    BC_REQUIRE_EQUAL(server::rig::truncate("abc", 8u), "abc");
    BC_REQUIRE_EQUAL(server::rig::truncate("abc", 2u), "ab");
    BC_REQUIRE_EQUAL(server::rig::truncate("ab\xc3\xa9", 4u), "ab\xc3\xa9");
    BC_REQUIRE_EQUAL(server::rig::truncate("ab\xc3\xa9", 3u), "ab");
    BC_REQUIRE_EQUAL(server::rig::truncate("\xf0\x9f\x98\x80", 3u), "");
}

BC_AUTO_TEST_CASE(rig__first_worker__no_workers__empty)
{
    const server::rig rig{ 1.0 };
    BC_REQUIRE(rig.first_worker().empty());
}

BC_AUTO_TEST_CASE(rig__first_worker__two__first_by_name)
{
    server::rig rig{ 1.0 };
    rig.add_worker("second", {});
    rig.add_worker("first", {});
    BC_REQUIRE_EQUAL(rig.first_worker(), "first");
}

BC_AUTO_TEST_CASE(rig__to_worker__long_name__truncated)
{
    const auto worker = server::rig::to_worker(std::string(100, 'x'), {});
    BC_REQUIRE_EQUAL(worker.label.size(), database::schema::worker::name);
}

BC_AUTO_TEST_SUITE_END()
