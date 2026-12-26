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
#ifndef LIBBITCOIN_SERVER_INTERFACES_HPP
#define LIBBITCOIN_SERVER_INTERFACES_HPP

#include <bitcoin/server/interfaces/admin.hpp>
#include <bitcoin/server/interfaces/bitcoind_blockchain.hpp>
#include <bitcoin/server/interfaces/bitcoind_control.hpp>
#include <bitcoin/server/interfaces/bitcoind_mining.hpp>
#include <bitcoin/server/interfaces/bitcoind_network.hpp>
#include <bitcoin/server/interfaces/bitcoind_notifications.hpp>
#include <bitcoin/server/interfaces/bitcoind_rest.hpp>
#include <bitcoin/server/interfaces/bitcoind_test.hpp>
#include <bitcoin/server/interfaces/bitcoind_transaction.hpp>
#include <bitcoin/server/interfaces/bitcoind_utility.hpp>
#include <bitcoin/server/interfaces/bitcoind_wallet.hpp>
#include <bitcoin/server/interfaces/btcd.hpp>
#include <bitcoin/server/interfaces/electrum.hpp>
#include <bitcoin/server/interfaces/esplora.hpp>
#include <bitcoin/server/interfaces/mempool_space.hpp>
#include <bitcoin/server/interfaces/native.hpp>
#include <bitcoin/server/interfaces/sparrow.hpp>
#include <bitcoin/server/interfaces/stratum_v1.hpp>
#include <bitcoin/server/interfaces/types.hpp>
#include <bitcoin/server/interfaces/zmq.hpp>

namespace libbitcoin {
namespace server {
namespace interface {
    
using admin                  = publish<admin_methods>;
using bitcoind_blockchain    = publish<bitcoind_blockchain_methods>;
using bitcoind_control       = publish<bitcoind_control_methods>;
using bitcoind_handshake     = publish<bitcoind_handshake_methods>;
using bitcoind_mining        = publish<bitcoind_mining_methods>;
using bitcoind_network       = publish<bitcoind_network_methods>;
using bitcoind_notifications = publish<bitcoind_notifications_methods>;
using bitcoind_rest          = publish<bitcoind_rest_methods>;
using bitcoind_test          = publish<bitcoind_test_methods>;
using bitcoind_transaction   = publish<bitcoind_transaction_methods>;
using bitcoind_utility       = publish<bitcoind_utility_methods>;
using bitcoind_wallet        = publish<bitcoind_wallet_methods>;
using btcd                   = publish<btcd_methods>;
using electrum               = publish<electrum_methods>;
using electrum_handshake     = publish<electrum_handshake_methods>;
using esplora                = publish<esplora_methods>;
using mempool_space          = publish<mempool_space_methods>;
using native                 = publish<native_methods>;
using sparrow                = publish<sparrow_methods>;
using stratum_v1             = publish<stratum_v1_methods>;
using stratum_v1_handshake   = publish<stratum_v1_handshake_methods>;
using zmq                    = publish<zmq_methods>;

} // namespace interface
} // namespace server
} // namespace libbitcoin

#endif
