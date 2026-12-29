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
#include "test.hpp"

BC_AUTO_TEST_SUITE(configuration_tests)

BC_AUTO_TEST_CASE(configuration__construct1__none_context__expected)
{
    const settings::embedded_pages admin{};
    const settings::embedded_pages native{};
    const configuration instance(system::chain::selection::none, native, admin);

    BC_REQUIRE(instance.file.empty());
    BC_REQUIRE(!instance.help);
    BC_REQUIRE(!instance.hardware);
    BC_REQUIRE(!instance.settings);
    BC_REQUIRE(!instance.version);
    BC_REQUIRE(instance.net == system::chain::selection::none);
    BC_REQUIRE(!instance.make);
    BC_REQUIRE(!instance.backup);
    BC_REQUIRE(!instance.restore);
    BC_REQUIRE(!instance.transform);
    BC_REQUIRE(!instance.daemon);
    BC_REQUIRE(!instance.user);
    BC_REQUIRE(!instance.flags);
    BC_REQUIRE(!instance.information);
    BC_REQUIRE(!instance.buckets);
    BC_REQUIRE(!instance.collisions);
    BC_REQUIRE_EQUAL(instance.get, system::null_hash);
    BC_REQUIRE_EQUAL(instance.put, system::null_hash);

    // Just a sample of settings.
    BC_REQUIRE_EQUAL(instance.network.threads, 0u);
    BC_REQUIRE_EQUAL(instance.bitcoin.first_version, 1u);
    BC_REQUIRE_EQUAL(instance.log.application, network::levels::application_defined);
}

static const settings::embedded_pages pages{};

class accessor
  : public configuration
{
public:
    using configuration::configuration;

    code donate(const std::string& text) NOEXCEPT
    {
        server.wallet.donate_address_ = text;
        return initialize_wallet();
    }

    code faucet(const std::string& text) NOEXCEPT
    {
        server.wallet.faucet_private_key_ = text;
        return initialize_wallet();
    }
};

#define SP_SCAN "spscan1qpa55up5q9zn30790dw2pr7dpx0wn2ef9su2vcgn9jje5mwgvrukqyhxfs4kklqm4x58pywtcm2kzqrpxpj6mtt5rzpk2hyzgfhxclnekj2vrpm"
#define SP_ADDRESS "sp1qqgste7k9hx0qftg6qmwlkqtwuy6cycyavzmzj85c6qdfhjdpdjtdgqjuexzk6murw56suy3e0rd2cgqvycxttddwsvgxe2usfpxumr70xc9pkqwv"
#define WPKH_KEY "03a34b99f22c790c4e36b2b3c2c35a36db06226e41c692fc82b8b56ac1c540c5bd"

BC_AUTO_TEST_CASE(configuration__initialize_wallet__donate_address__address_account)
{
    accessor instance(system::chain::selection::mainnet, pages, pages);
    BC_REQUIRE(!instance.donate("1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa"));
    BC_REQUIRE_EQUAL(instance.server.wallet.donate_address.encoded(), "1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa");
    BC_REQUIRE_EQUAL(instance.server.wallet.donate_account.encoded(), "addr(1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa)");
}

BC_AUTO_TEST_CASE(configuration__initialize_wallet__donate_silent_address__address_no_account)
{
    accessor instance(system::chain::selection::mainnet, pages, pages);
    BC_REQUIRE(!instance.donate(SP_ADDRESS));
    BC_REQUIRE_EQUAL(instance.server.wallet.donate_address.encoded(), SP_ADDRESS);
    BC_REQUIRE(!instance.server.wallet.donate_account);
}

BC_AUTO_TEST_CASE(configuration__initialize_wallet__donate_silent_descriptor__silent_address_account)
{
    accessor instance(system::chain::selection::mainnet, pages, pages);
    BC_REQUIRE(!instance.donate("sp(" SP_SCAN ")"));
    BC_REQUIRE_EQUAL(instance.server.wallet.donate_address.encoded(), SP_ADDRESS);
    BC_REQUIRE_EQUAL(instance.server.wallet.donate_account.encoded(), "sp(" SP_SCAN ")");
}

BC_AUTO_TEST_CASE(configuration__initialize_wallet__donate_single_key_descriptor__address_account)
{
    accessor instance(system::chain::selection::mainnet, pages, pages);
    BC_REQUIRE(!instance.donate("wpkh(" WPKH_KEY ")"));
    BC_REQUIRE_EQUAL(instance.server.wallet.donate_address.encoded(), "bc1qngw83fg8dz0k749cg7k3emc7v98wy0c74dlrkd");
    BC_REQUIRE_EQUAL(instance.server.wallet.donate_account.encoded(), "wpkh(" WPKH_KEY ")");
}

BC_AUTO_TEST_CASE(configuration__initialize_wallet__donate_ranged_descriptor__invalid_configuration)
{
    accessor instance(system::chain::selection::mainnet, pages, pages);
    BC_REQUIRE_EQUAL(instance.donate("wpkh(xpub6DJ2dNUysrn5Vt36jH2KLBT2i1auw1tTSSomg8PhqNiUtx8QX2SvC9nrHu81fT41fvDUnhMjEzQgXnQjKEu3oaqMSzhSrHMxyyoEAmUHQbY/0/*)"), network::error::invalid_configuration);
}

BC_AUTO_TEST_CASE(configuration__initialize_wallet__donate_unaddressable_descriptor__invalid_configuration)
{
    accessor instance(system::chain::selection::mainnet, pages, pages);
    BC_REQUIRE_EQUAL(instance.donate("pk(" WPKH_KEY ")"), network::error::invalid_configuration);
}

BC_AUTO_TEST_CASE(configuration__initialize_wallet__no_faucet_key__no_faucet)
{
    accessor instance(system::chain::selection::mainnet, pages, pages);
    BC_REQUIRE(!instance.faucet({}));
    BC_REQUIRE(!instance.server.wallet.faucet_address);
    BC_REQUIRE_EQUAL(instance.server.wallet.faucet_private_key, system::null_hash);
}

BC_AUTO_TEST_CASE(configuration__initialize_wallet__faucet_key__key_and_address)
{
    accessor instance(system::chain::selection::mainnet, pages, pages);
    BC_REQUIRE(!instance.faucet("KwDiBf89QgGbjEhKnhXJuH7LrciVrZi3qYjgd9M7rFU73sVHnoWn"));
    BC_REQUIRE_EQUAL(instance.server.wallet.faucet_private_key, system::base16_array("0000000000000000000000000000000000000000000000000000000000000001"));
    BC_REQUIRE_EQUAL(instance.server.wallet.faucet_address.encoded(), "bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kv8f3t4");
}

BC_AUTO_TEST_CASE(configuration__initialize_wallet__faucet_key_removed__no_faucet)
{
    accessor instance(system::chain::selection::mainnet, pages, pages);
    BC_REQUIRE(!instance.faucet("KwDiBf89QgGbjEhKnhXJuH7LrciVrZi3qYjgd9M7rFU73sVHnoWn"));
    BC_REQUIRE(!instance.faucet({}));
    BC_REQUIRE(!instance.server.wallet.faucet_address);
}

BC_AUTO_TEST_CASE(configuration__initialize_wallet__faucet_uncompressed_key__invalid_configuration)
{
    accessor instance(system::chain::selection::mainnet, pages, pages);
    BC_REQUIRE_EQUAL(instance.faucet("5HpHagT65TZzG1PH3CSu63k8DbpvD8s5ip4nEB3kEsreAnchuDf"), network::error::invalid_configuration);
}

BC_AUTO_TEST_CASE(configuration__initialize_wallet__faucet_other_network_key__invalid_configuration)
{
    accessor instance(system::chain::selection::mainnet, pages, pages);
    BC_REQUIRE_EQUAL(instance.faucet("cMahea7zqjxrtgAbB7LSGbcQUr1uX1ojuat9jZodMN87JcbXMTcA"), network::error::invalid_configuration);
}

BC_AUTO_TEST_CASE(configuration__initialize_wallet__faucet_zero_amount__invalid_configuration)
{
    accessor instance(system::chain::selection::mainnet, pages, pages);
    instance.server.wallet.faucet_amount = 0;
    BC_REQUIRE_EQUAL(instance.faucet("KwDiBf89QgGbjEhKnhXJuH7LrciVrZi3qYjgd9M7rFU73sVHnoWn"), network::error::invalid_configuration);
}

BC_AUTO_TEST_CASE(configuration__initialize_wallet__faucet_negative_fee_rate__invalid_configuration)
{
    accessor instance(system::chain::selection::mainnet, pages, pages);
    instance.server.wallet.faucet_fee_rate = -1.0;
    BC_REQUIRE_EQUAL(instance.faucet("KwDiBf89QgGbjEhKnhXJuH7LrciVrZi3qYjgd9M7rFU73sVHnoWn"), network::error::invalid_configuration);
}

BC_AUTO_TEST_CASE(configuration__initialize_wallet__faucet_zero_amount_without_key__success)
{
    accessor instance(system::chain::selection::mainnet, pages, pages);
    instance.server.wallet.faucet_amount = 0;
    BC_REQUIRE(!instance.faucet({}));
}

BC_AUTO_TEST_CASE(configuration__initialize_wallet__faucet_invalid_key__invalid_configuration)
{
    accessor instance(system::chain::selection::mainnet, pages, pages);
    BC_REQUIRE_EQUAL(instance.faucet("invalid"), network::error::invalid_configuration);
}

BC_AUTO_TEST_SUITE_END()
