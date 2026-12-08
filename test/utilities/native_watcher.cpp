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
#include "../mocks/blocks.hpp"

using namespace system::wallet;

// Block 1 coinbase pays its key (p2pk).
#define BLOCK1_KEY "0496b538e853519c726a2c91e61ec11600ae1390813a627c66fb8be7947be63c52da7589379515d4e0a604f8141781e62294721166bf621e73a82cbf2342c858ee"
#define XPUB_A "xpub661MyMwAqRbcFWohJWt7PHsFEJfZAvw9ZxwQoDa4SoMgsDDM1T7WK3u9E4edkC4ugRnZ8E4xDZRpk8Rnts3Nbt97dPwT52CwBdDWroaZf8U"

struct native_watcher_setup_fixture
{
    DELETE_COPY_MOVE(native_watcher_setup_fixture);

    native_watcher_setup_fixture()
      : config_
        {
            system::chain::selection::mainnet,
            test::web_pages,
            test::web_pages
        },
        store_
        {
            [this]() NOEXCEPT -> const database::settings&
            {
                test::configure(config_);
                config_.database.path = TEST_DIRECTORY;
                return config_.database;
            }()
        },
        query_{ store_ }
    {
        try
        {
            BC_REQUIRE_MESSAGE(test::clear(test::directory), "native watcher setup");
            config_.database.interval_depth = 2;

            const auto ec = store_.create([](auto, auto) {});
            BC_REQUIRE_MESSAGE(!ec, ec.message());
            BC_REQUIRE_MESSAGE(test::setup_ten_block_store(query_), "native watcher initialize");
        }
        catch (...)
        {
            teardown();
            throw;
        }
    }

    ~native_watcher_setup_fixture()
    {
        teardown();
    }

    configuration config_;
    test::store_t store_;
    test::query_t query_;
    std::atomic_bool cancel_{};

private:
    void teardown()
    {
        const auto ec = store_.close([](auto, auto) {});
        BC_WARN_MESSAGE(!ec, ec.message());
        BC_WARN_MESSAGE(test::clear(test::directory), "native watcher cleanup");
    }
};

BC_FIXTURE_TEST_SUITE(native_watcher_tests, native_watcher_setup_fixture)

constexpr size_t limit = 100;

// scan_branch

BC_AUTO_TEST_CASE(native_watcher__scan_branch__used_key__used_script)
{
    server::watched_branch out{ descriptor("pk(" BLOCK1_KEY ")") };
    BC_REQUIRE(!server::scan_branch(out, query_, cancel_, limit));
    BC_REQUIRE_EQUAL(out.used.size(), 1u);
    BC_REQUIRE_EQUAL(out.used.front().index, 0u);
    BC_REQUIRE_EQUAL(out.keys.size(), 1u);
    BC_REQUIRE_EQUAL(out.next, 1u);
}

BC_AUTO_TEST_CASE(native_watcher__scan_branch__unused_ranged__gap_keys)
{
    server::watched_branch out{ descriptor("wpkh(" XPUB_A "/0/*)") };
    BC_REQUIRE(!server::scan_branch(out, query_, cancel_, limit, 5));
    BC_REQUIRE(out.used.empty());
    BC_REQUIRE_EQUAL(out.keys.size(), 5u);
    BC_REQUIRE_EQUAL(out.next, 0u);
    BC_REQUIRE_EQUAL(out.end, 5u);
}

BC_AUTO_TEST_CASE(native_watcher__scan_branch__advanced_next__extends_window)
{
    server::watched_branch out{ descriptor("wpkh(" XPUB_A "/0/*)") };
    BC_REQUIRE(!server::scan_branch(out, query_, cancel_, limit, 5));
    out.next = 10;
    BC_REQUIRE(!server::scan_branch(out, query_, cancel_, limit, 5));
    BC_REQUIRE_EQUAL(out.end, 15u);
    BC_REQUIRE_EQUAL(out.keys.size(), 15u);
    BC_REQUIRE_EQUAL(out.keys.at(descriptor("wpkh(" XPUB_A "/0/*)").scripts(12).front().hash()), 12u);
}

BC_AUTO_TEST_CASE(native_watcher__scan_branch__canceled__canceled)
{
    server::watched_branch out{ descriptor("pk(" BLOCK1_KEY ")") };
    cancel_ = true;
    BC_REQUIRE_EQUAL(server::scan_branch(out, query_, cancel_, limit), database::error::query_canceled);
}

// get_watched_links, get_watched_txs

BC_AUTO_TEST_CASE(native_watcher__get_watched_links__used_key__coinbase_tx)
{
    server::watched_account out{};
    database::tx_links links{};
    out.branches.push_back({ descriptor("pk(" BLOCK1_KEY ")") });
    BC_REQUIRE(!server::scan_branch(out.branches.front(), query_, cancel_, limit));
    BC_REQUIRE(!server::get_watched_links(links, query_, cancel_, out, limit));
    BC_REQUIRE_EQUAL(links.size(), 1u);
    BC_REQUIRE(links.front() == query_.to_tx(test::block1.transactions_ptr()->front()->hash(false)));
}

BC_AUTO_TEST_CASE(native_watcher__get_watched_txs__used_key__coinbase_tx)
{
    server::watched_account out{};
    std::vector<server::watched_tx> txs{};
    out.branches.push_back({ descriptor("pk(" BLOCK1_KEY ")") });
    BC_REQUIRE(!server::scan_branch(out.branches.front(), query_, cancel_, limit));
    BC_REQUIRE(!server::get_watched_txs(txs, query_, cancel_, out, limit));
    BC_REQUIRE_EQUAL(txs.size(), 1u);
    const auto& tx = txs.front();
    BC_REQUIRE(tx.hash == test::block1.transactions_ptr()->front()->hash(false));
    BC_REQUIRE_EQUAL(tx.height.value(), 1u);
    BC_REQUIRE_EQUAL(tx.position, 0u);
    BC_REQUIRE_EQUAL(tx.time, test::block1.header().timestamp());
    BC_REQUIRE(tx.coinbase);
    BC_REQUIRE_EQUAL(tx.outputs.size(), 1u);
    BC_REQUIRE_EQUAL(tx.outputs.front().index, 0u);
    BC_REQUIRE_EQUAL(tx.outputs.front().value, 5'000'000'000u);
    BC_REQUIRE(tx.outputs.front().key == out.branches.front().used.front().key);
    BC_REQUIRE(tx.inputs.empty());
}

BC_AUTO_TEST_CASE(native_watcher__get_watched_txs__links__scanned_outputs)
{
    server::watched_account out{};
    std::vector<server::watched_tx> txs{};
    out.branches.push_back({ descriptor("pk(" BLOCK1_KEY ")") });
    BC_REQUIRE(!server::scan_branch(out.branches.front(), query_, cancel_, limit));
    const database::tx_links links{ query_.to_tx(test::block2.transactions_ptr()->front()->hash(false)), query_.to_tx(test::block1.transactions_ptr()->front()->hash(false)) };
    BC_REQUIRE(!server::get_watched_txs(txs, query_, cancel_, out, links));
    BC_REQUIRE_EQUAL(txs.size(), 2u);
    BC_REQUIRE(txs.front().hash == test::block2.transactions_ptr()->front()->hash(false));
    BC_REQUIRE_EQUAL(txs.front().height.value(), 2u);
    BC_REQUIRE(txs.front().outputs.empty());
    BC_REQUIRE(txs.front().inputs.empty());
    BC_REQUIRE(txs.back().hash == test::block1.transactions_ptr()->front()->hash(false));
    BC_REQUIRE_EQUAL(txs.back().height.value(), 1u);
    BC_REQUIRE_EQUAL(txs.back().time, test::block1.header().timestamp());
    BC_REQUIRE(txs.back().coinbase);
    BC_REQUIRE_EQUAL(txs.back().outputs.size(), 1u);
    BC_REQUIRE_EQUAL(txs.back().outputs.front().value, 5'000'000'000u);
    BC_REQUIRE(txs.back().outputs.front().key == out.branches.front().used.front().key);
    BC_REQUIRE(txs.back().inputs.empty());
}

BC_AUTO_TEST_CASE(native_watcher__get_watched_txs__links_canceled__canceled)
{
    server::watched_account out{};
    std::vector<server::watched_tx> txs{};
    const database::tx_links links{ query_.to_tx(test::block1.transactions_ptr()->front()->hash(false)) };
    cancel_ = true;
    BC_REQUIRE_EQUAL(server::get_watched_txs(txs, query_, cancel_, out, links), database::error::query_canceled);
}

BC_AUTO_TEST_CASE(native_watcher__get_watched_links__unused__empty)
{
    server::watched_account out{};
    database::tx_links links{};
    out.branches.push_back({ descriptor("wpkh(" XPUB_A "/0/*)") });
    BC_REQUIRE(!server::scan_branch(out.branches.front(), query_, cancel_, limit));
    BC_REQUIRE(!server::get_watched_links(links, query_, cancel_, out, limit));
    BC_REQUIRE(links.empty());
}

BC_AUTO_TEST_SUITE_END()
