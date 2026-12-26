///////////////////////////////////////////////////////////////////////////////
// Copyright (c) 2014-2026 libbitcoin-server developers (see COPYING).
//
//        GENERATED SOURCE CODE, DO NOT EDIT EXCEPT EXPERIMENTALLY
//
///////////////////////////////////////////////////////////////////////////////
#ifndef LIBBITCOIN_SERVER_HPP
#define LIBBITCOIN_SERVER_HPP

/**
 * API Users: Include only this header. Direct use of other headers is fragile
 * and unsupported as header organization is subject to change.
 *
 * Maintainers: Do not include this header internal to this library.
 */

#include <bitcoin/node.hpp>
#include <bitcoin/server/configuration.hpp>
#include <bitcoin/server/define.hpp>
#include <bitcoin/server/have.hpp>
#include <bitcoin/server/parser.hpp>
#include <bitcoin/server/preprocessor.hpp>
#include <bitcoin/server/server_node.hpp>
#include <bitcoin/server/settings.hpp>
#include <bitcoin/server/version.hpp>
#include <bitcoin/server/channels/channel.hpp>
#include <bitcoin/server/channels/channel_accounting.hpp>
#include <bitcoin/server/channels/channel_admin.hpp>
#include <bitcoin/server/channels/channel_bitcoind.hpp>
#include <bitcoin/server/channels/channel_btcd.hpp>
#include <bitcoin/server/channels/channel_electrum.hpp>
#include <bitcoin/server/channels/channel_html.hpp>
#include <bitcoin/server/channels/channel_http.hpp>
#include <bitcoin/server/channels/channel_mining.hpp>
#include <bitcoin/server/channels/channel_rpc.hpp>
#include <bitcoin/server/channels/channel_statsd.hpp>
#include <bitcoin/server/channels/channel_stratum_sl.hpp>
#include <bitcoin/server/channels/channel_stratum_v1.hpp>
#include <bitcoin/server/channels/channel_stratum_v2.hpp>
#include <bitcoin/server/channels/channel_zmq.hpp>
#include <bitcoin/server/channels/channels.hpp>
#include <bitcoin/server/error/bitcoind_error_t.hpp>
#include <bitcoin/server/error/btcd_error_t.hpp>
#include <bitcoin/server/error/electrum_error_t.hpp>
#include <bitcoin/server/error/error.hpp>
#include <bitcoin/server/error/error_t.hpp>
#include <bitcoin/server/error/stratum_v1_error_t.hpp>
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
#include <bitcoin/server/interfaces/interfaces.hpp>
#include <bitcoin/server/interfaces/mempool_space.hpp>
#include <bitcoin/server/interfaces/native.hpp>
#include <bitcoin/server/interfaces/sparrow.hpp>
#include <bitcoin/server/interfaces/stratum_v1.hpp>
#include <bitcoin/server/interfaces/types.hpp>
#include <bitcoin/server/interfaces/zmq.hpp>
#include <bitcoin/server/parsers/admin_query.hpp>
#include <bitcoin/server/parsers/admin_target.hpp>
#include <bitcoin/server/parsers/bitcoind_query.hpp>
#include <bitcoin/server/parsers/bitcoind_scan.hpp>
#include <bitcoin/server/parsers/bitcoind_target.hpp>
#include <bitcoin/server/parsers/bitcoind_transaction.hpp>
#include <bitcoin/server/parsers/btcd_filter.hpp>
#include <bitcoin/server/parsers/electrum_request.hpp>
#include <bitcoin/server/parsers/esplora_target.hpp>
#include <bitcoin/server/parsers/mempool_space_target.hpp>
#include <bitcoin/server/parsers/native_query.hpp>
#include <bitcoin/server/parsers/native_target.hpp>
#include <bitcoin/server/parsers/parsers.hpp>
#include <bitcoin/server/protocols/protocol.hpp>
#include <bitcoin/server/protocols/protocol_accounting.hpp>
#include <bitcoin/server/protocols/protocol_admin.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind_blockchain.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind_control.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind_dispatch.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind_mining.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind_network.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind_notifications.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind_rest.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind_test.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind_transaction.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind_utility.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind_version.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind_wallet.hpp>
#include <bitcoin/server/protocols/protocol_btcd.hpp>
#include <bitcoin/server/protocols/protocol_btcd_blockchain.hpp>
#include <bitcoin/server/protocols/protocol_btcd_control.hpp>
#include <bitcoin/server/protocols/protocol_btcd_mining.hpp>
#include <bitcoin/server/protocols/protocol_btcd_network.hpp>
#include <bitcoin/server/protocols/protocol_btcd_subgroup.hpp>
#include <bitcoin/server/protocols/protocol_btcd_transaction.hpp>
#include <bitcoin/server/protocols/protocol_btcd_utility.hpp>
#include <bitcoin/server/protocols/protocol_electrum.hpp>
#include <bitcoin/server/protocols/protocol_electrum_version.hpp>
#include <bitcoin/server/protocols/protocol_esplora.hpp>
#include <bitcoin/server/protocols/protocol_html.hpp>
#include <bitcoin/server/protocols/protocol_http.hpp>
#include <bitcoin/server/protocols/protocol_mempool_space.hpp>
#include <bitcoin/server/protocols/protocol_mining.hpp>
#include <bitcoin/server/protocols/protocol_native.hpp>
#include <bitcoin/server/protocols/protocol_rpc.hpp>
#include <bitcoin/server/protocols/protocol_sl.hpp>
#include <bitcoin/server/protocols/protocol_sparrow.hpp>
#include <bitcoin/server/protocols/protocol_statsd.hpp>
#include <bitcoin/server/protocols/protocol_stratum_sl.hpp>
#include <bitcoin/server/protocols/protocol_stratum_v1.hpp>
#include <bitcoin/server/protocols/protocol_stratum_v1_handshake.hpp>
#include <bitcoin/server/protocols/protocol_stratum_v2.hpp>
#include <bitcoin/server/protocols/protocol_stratum_v2_setup.hpp>
#include <bitcoin/server/protocols/protocol_sv2.hpp>
#include <bitcoin/server/protocols/protocol_zmq.hpp>
#include <bitcoin/server/protocols/protocols.hpp>
#include <bitcoin/server/serializers/bitcoind_block_stats.hpp>
#include <bitcoin/server/serializers/bitcoind_coin.hpp>
#include <bitcoin/server/serializers/bitcoind_data.hpp>
#include <bitcoin/server/serializers/bitcoind_deployments.hpp>
#include <bitcoin/server/serializers/bitcoind_descriptor.hpp>
#include <bitcoin/server/serializers/bitcoind_json.hpp>
#include <bitcoin/server/serializers/bitcoind_psbt.hpp>
#include <bitcoin/server/serializers/btcd_json.hpp>
#include <bitcoin/server/serializers/native_account.hpp>
#include <bitcoin/server/serializers/serializers.hpp>
#include <bitcoin/server/sessions/session.hpp>
#include <bitcoin/server/sessions/session_handshake.hpp>
#include <bitcoin/server/sessions/session_server.hpp>
#include <bitcoin/server/sessions/session_udp.hpp>
#include <bitcoin/server/sessions/sessions.hpp>
#include <bitcoin/server/utilities/address.hpp>
#include <bitcoin/server/utilities/bitcoind_combine.hpp>
#include <bitcoin/server/utilities/bitcoind_update.hpp>
#include <bitcoin/server/utilities/chain.hpp>
#include <bitcoin/server/utilities/coinbase.hpp>
#include <bitcoin/server/utilities/electrum_version.hpp>
#include <bitcoin/server/utilities/faucet.hpp>
#include <bitcoin/server/utilities/merkle.hpp>
#include <bitcoin/server/utilities/mining_view.hpp>
#include <bitcoin/server/utilities/native_watcher.hpp>
#include <bitcoin/server/utilities/rig.hpp>
#include <bitcoin/server/utilities/statsd.hpp>
#include <bitcoin/server/utilities/stratum_v1.hpp>
#include <bitcoin/server/utilities/stratum_v2.hpp>
#include <bitcoin/server/utilities/template.hpp>
#include <bitcoin/server/utilities/utilities.hpp>

#endif
