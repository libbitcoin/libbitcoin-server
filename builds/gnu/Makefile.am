###############################################################################
#  Copyright (c) 2014-2026 libbitcoin-server developers (see COPYING).
#
#         GENERATED SOURCE CODE, DO NOT EDIT EXCEPT EXPERIMENTALLY
#
###############################################################################

# Automake settings.
#==============================================================================
# Look for macros in the 'm4' subdirectory.
#------------------------------------------------------------------------------
ACLOCAL_AMFLAGS = -I m4

# Distribute data.
#==============================================================================
# files => ${pkgconfigdir}
#------------------------------------------------------------------------------
pkgconfig_DATA = \
    libbitcoin-server.pc

# files => ${docdir}
#------------------------------------------------------------------------------
doc_DATA = \
    AUTHORS \
    ../../COPYING \
    ChangeLog \
    INSTALL \
    NEWS \
    README

# files => ${bashcompletiondir}
#------------------------------------------------------------------------------
bashcompletiondir = ${datadir}/bash-completion/completions
dist_bashcompletion_DATA = \
    ${srcdir}/../../data/bs

# Libraries.
#==============================================================================
# Target library 'src/libbitcoin-server.la'
#------------------------------------------------------------------------------
lib_LTLIBRARIES = src/libbitcoin-server.la

src_libbitcoin_server_la_LIBS = src/libbitcoin-server.la

src_libbitcoin_server_la_CPPFLAGS = \
    -I${top_builddir}/include \
    -I${srcdir}/../../include \
    ${libbitcoin_node_BUILD_CPPFLAGS}

src_libbitcoin_server_la_LDFLAGS = \
    ${libbitcoin_node_LDFLAGS}

src_libbitcoin_server_la_LIBADD = \
    ${libbitcoin_node_LIBS}

src_libbitcoin_server_la_SOURCES = \
    ${srcdir}/../../src/configuration.cpp \
    ${srcdir}/../../src/define.cpp \
    ${srcdir}/../../src/parser.cpp \
    ${srcdir}/../../src/server_node.cpp \
    ${srcdir}/../../src/settings.cpp \
    ${srcdir}/../../src/channels/channel_accounting.cpp \
    ${srcdir}/../../src/channels/channel_bitcoind.cpp \
    ${srcdir}/../../src/channels/channel_mining.cpp \
    ${srcdir}/../../src/error/bitcoind_error_t.cpp \
    ${srcdir}/../../src/error/btcd_error_t.cpp \
    ${srcdir}/../../src/error/electrum_error_t.cpp \
    ${srcdir}/../../src/error/error_t.cpp \
    ${srcdir}/../../src/error/stratum_v1_error_t.cpp \
    ${srcdir}/../../src/parsers/admin_query.cpp \
    ${srcdir}/../../src/parsers/admin_target.cpp \
    ${srcdir}/../../src/parsers/bitcoind_query.cpp \
    ${srcdir}/../../src/parsers/bitcoind_scan.cpp \
    ${srcdir}/../../src/parsers/bitcoind_target.cpp \
    ${srcdir}/../../src/parsers/bitcoind_transaction.cpp \
    ${srcdir}/../../src/parsers/btcd_filter.cpp \
    ${srcdir}/../../src/parsers/electrum_request.cpp \
    ${srcdir}/../../src/parsers/esplora_target.cpp \
    ${srcdir}/../../src/parsers/mempool_space_target.cpp \
    ${srcdir}/../../src/parsers/native_query.cpp \
    ${srcdir}/../../src/parsers/native_target.cpp \
    ${srcdir}/../../src/protocols/protocol.cpp \
    ${srcdir}/../../src/protocols/protocol_html.cpp \
    ${srcdir}/../../src/protocols/protocol_http.cpp \
    ${srcdir}/../../src/protocols/protocol_metrics.cpp \
    ${srcdir}/../../src/protocols/accounting/protocol_accounting.cpp \
    ${srcdir}/../../src/protocols/admin/protocol_admin.cpp \
    ${srcdir}/../../src/protocols/bitcoind/protocol_bitcoind.cpp \
    ${srcdir}/../../src/protocols/bitcoind/protocol_bitcoind_blockchain.cpp \
    ${srcdir}/../../src/protocols/bitcoind/protocol_bitcoind_control.cpp \
    ${srcdir}/../../src/protocols/bitcoind/protocol_bitcoind_dispatch.cpp \
    ${srcdir}/../../src/protocols/bitcoind/protocol_bitcoind_mining.cpp \
    ${srcdir}/../../src/protocols/bitcoind/protocol_bitcoind_network.cpp \
    ${srcdir}/../../src/protocols/bitcoind/protocol_bitcoind_notifications.cpp \
    ${srcdir}/../../src/protocols/bitcoind/protocol_bitcoind_rest.cpp \
    ${srcdir}/../../src/protocols/bitcoind/protocol_bitcoind_test.cpp \
    ${srcdir}/../../src/protocols/bitcoind/protocol_bitcoind_transaction.cpp \
    ${srcdir}/../../src/protocols/bitcoind/protocol_bitcoind_utility.cpp \
    ${srcdir}/../../src/protocols/bitcoind/protocol_bitcoind_version.cpp \
    ${srcdir}/../../src/protocols/bitcoind/protocol_bitcoind_wallet.cpp \
    ${srcdir}/../../src/protocols/bitcoind/protocol_bitcoind_wallet_watch.cpp \
    ${srcdir}/../../src/protocols/btcd/protocol_btcd.cpp \
    ${srcdir}/../../src/protocols/btcd/protocol_btcd_blockchain.cpp \
    ${srcdir}/../../src/protocols/btcd/protocol_btcd_control.cpp \
    ${srcdir}/../../src/protocols/btcd/protocol_btcd_filter.cpp \
    ${srcdir}/../../src/protocols/btcd/protocol_btcd_mining.cpp \
    ${srcdir}/../../src/protocols/btcd/protocol_btcd_network.cpp \
    ${srcdir}/../../src/protocols/btcd/protocol_btcd_transaction.cpp \
    ${srcdir}/../../src/protocols/btcd/protocol_btcd_utility.cpp \
    ${srcdir}/../../src/protocols/electrum/protocol_electrum.cpp \
    ${srcdir}/../../src/protocols/electrum/protocol_electrum_addresses.cpp \
    ${srcdir}/../../src/protocols/electrum/protocol_electrum_fees.cpp \
    ${srcdir}/../../src/protocols/electrum/protocol_electrum_headers.cpp \
    ${srcdir}/../../src/protocols/electrum/protocol_electrum_mempool.cpp \
    ${srcdir}/../../src/protocols/electrum/protocol_electrum_outpoints.cpp \
    ${srcdir}/../../src/protocols/electrum/protocol_electrum_scripthash.cpp \
    ${srcdir}/../../src/protocols/electrum/protocol_electrum_scriptpubkey.cpp \
    ${srcdir}/../../src/protocols/electrum/protocol_electrum_server.cpp \
    ${srcdir}/../../src/protocols/electrum/protocol_electrum_subscribe.cpp \
    ${srcdir}/../../src/protocols/electrum/protocol_electrum_transactions.cpp \
    ${srcdir}/../../src/protocols/electrum/protocol_electrum_version.cpp \
    ${srcdir}/../../src/protocols/esplora/protocol_esplora.cpp \
    ${srcdir}/../../src/protocols/esplora/protocol_esplora_address.cpp \
    ${srcdir}/../../src/protocols/esplora/protocol_esplora_block.cpp \
    ${srcdir}/../../src/protocols/esplora/protocol_esplora_mempool.cpp \
    ${srcdir}/../../src/protocols/esplora/protocol_esplora_transaction.cpp \
    ${srcdir}/../../src/protocols/mempool_space/protocol_mempool_space.cpp \
    ${srcdir}/../../src/protocols/native/protocol_native.cpp \
    ${srcdir}/../../src/protocols/native/protocol_native_account.cpp \
    ${srcdir}/../../src/protocols/native/protocol_native_address.cpp \
    ${srcdir}/../../src/protocols/native/protocol_native_block.cpp \
    ${srcdir}/../../src/protocols/native/protocol_native_configuration.cpp \
    ${srcdir}/../../src/protocols/native/protocol_native_faucet.cpp \
    ${srcdir}/../../src/protocols/native/protocol_native_input.cpp \
    ${srcdir}/../../src/protocols/native/protocol_native_output.cpp \
    ${srcdir}/../../src/protocols/native/protocol_native_tx.cpp \
    ${srcdir}/../../src/protocols/sparrow/protocol_sparrow.cpp \
    ${srcdir}/../../src/protocols/statsd/protocol_statsd.cpp \
    ${srcdir}/../../src/protocols/stratum_sl/protocol_stratum_sl.cpp \
    ${srcdir}/../../src/protocols/stratum_v1/protocol_stratum_v1.cpp \
    ${srcdir}/../../src/protocols/stratum_v1/protocol_stratum_v1_handshake.cpp \
    ${srcdir}/../../src/protocols/stratum_v2/protocol_stratum_v2.cpp \
    ${srcdir}/../../src/protocols/stratum_v2/protocol_stratum_v2_setup.cpp \
    ${srcdir}/../../src/protocols/zmq/protocol_zmq.cpp \
    ${srcdir}/../../src/serializers/bitcoind_block_stats.cpp \
    ${srcdir}/../../src/serializers/bitcoind_coin.cpp \
    ${srcdir}/../../src/serializers/bitcoind_deployments.cpp \
    ${srcdir}/../../src/serializers/bitcoind_descriptor.cpp \
    ${srcdir}/../../src/serializers/bitcoind_json.cpp \
    ${srcdir}/../../src/serializers/bitcoind_psbt.cpp \
    ${srcdir}/../../src/serializers/btcd_json.cpp \
    ${srcdir}/../../src/serializers/native_account.cpp \
    ${srcdir}/../../src/sessions/session.cpp \
    ${srcdir}/../../src/utilities/address.cpp \
    ${srcdir}/../../src/utilities/bitcoind_combine.cpp \
    ${srcdir}/../../src/utilities/bitcoind_update.cpp \
    ${srcdir}/../../src/utilities/chain.cpp \
    ${srcdir}/../../src/utilities/coinbase.cpp \
    ${srcdir}/../../src/utilities/electrum_version.cpp \
    ${srcdir}/../../src/utilities/faucet.cpp \
    ${srcdir}/../../src/utilities/merkle.cpp \
    ${srcdir}/../../src/utilities/mining_view.cpp \
    ${srcdir}/../../src/utilities/native_watcher.cpp \
    ${srcdir}/../../src/utilities/rig.cpp \
    ${srcdir}/../../src/utilities/statsd.cpp \
    ${srcdir}/../../src/utilities/stratum_v1.cpp \
    ${srcdir}/../../src/utilities/stratum_v2.cpp \
    ${srcdir}/../../src/utilities/template.cpp

nodist_src_libbitcoin_server_la_SOURCES = \
    src/version.cpp

src/version.cpp: FORCE
	@${MKDIR_P} src
	@commit=`git -C ${srcdir} rev-parse HEAD 2>/dev/null || echo unknown`; \
	height=`git -C ${srcdir} rev-list --count HEAD 2>/dev/null || echo 0`; \
	if git -C ${srcdir} status --porcelain 2>/dev/null | grep -q . ; then dirty=1; else dirty=0; fi; \
	sed -e "s|[@]LIBBITCOIN_VERSION_MAJOR[@]|${LIBBITCOIN_VERSION_MAJOR}|g" \
	    -e "s|[@]LIBBITCOIN_VERSION_MINOR[@]|${LIBBITCOIN_VERSION_MINOR}|g" \
	    -e "s|[@]LIBBITCOIN_VERSION_PATCH[@]|$$height|g" \
	    -e "s|[@]GIT_COMMIT_HASH[@]|$$commit|g" \
	    -e "s|[@]GIT_DIRTY[@]|$$dirty|g" \
	    ${srcdir}/../../src/version.cpp.in > $@.tmp; \
	if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv -f $@.tmp $@; fi

FORCE:

include_bitcoindir = \
    ${includedir}/bitcoin

include_bitcoin_HEADERS = \
    ${srcdir}/../../include/bitcoin/server.hpp

include_bitcoin_serverdir = \
    ${includedir}/bitcoin/server

include_bitcoin_server_HEADERS = \
    ${srcdir}/../../include/bitcoin/server/configuration.hpp \
    ${srcdir}/../../include/bitcoin/server/define.hpp \
    ${srcdir}/../../include/bitcoin/server/have.hpp \
    ${srcdir}/../../include/bitcoin/server/parser.hpp \
    ${srcdir}/../../include/bitcoin/server/preprocessor.hpp \
    ${srcdir}/../../include/bitcoin/server/server_node.hpp \
    ${srcdir}/../../include/bitcoin/server/settings.hpp \
    include/bitcoin/server/version.hpp

include_bitcoin_server_channelsdir = \
    ${includedir}/bitcoin/server/channels

include_bitcoin_server_channels_HEADERS = \
    ${srcdir}/../../include/bitcoin/server/channels/channel.hpp \
    ${srcdir}/../../include/bitcoin/server/channels/channel_accounting.hpp \
    ${srcdir}/../../include/bitcoin/server/channels/channel_admin.hpp \
    ${srcdir}/../../include/bitcoin/server/channels/channel_bitcoind.hpp \
    ${srcdir}/../../include/bitcoin/server/channels/channel_btcd.hpp \
    ${srcdir}/../../include/bitcoin/server/channels/channel_electrum.hpp \
    ${srcdir}/../../include/bitcoin/server/channels/channel_html.hpp \
    ${srcdir}/../../include/bitcoin/server/channels/channel_http.hpp \
    ${srcdir}/../../include/bitcoin/server/channels/channel_mining.hpp \
    ${srcdir}/../../include/bitcoin/server/channels/channel_rpc.hpp \
    ${srcdir}/../../include/bitcoin/server/channels/channel_statsd.hpp \
    ${srcdir}/../../include/bitcoin/server/channels/channel_stratum_sl.hpp \
    ${srcdir}/../../include/bitcoin/server/channels/channel_stratum_v1.hpp \
    ${srcdir}/../../include/bitcoin/server/channels/channel_stratum_v2.hpp \
    ${srcdir}/../../include/bitcoin/server/channels/channel_zmq.hpp \
    ${srcdir}/../../include/bitcoin/server/channels/channels.hpp

include_bitcoin_server_errordir = \
    ${includedir}/bitcoin/server/error

include_bitcoin_server_error_HEADERS = \
    ${srcdir}/../../include/bitcoin/server/error/bitcoind_error_t.hpp \
    ${srcdir}/../../include/bitcoin/server/error/btcd_error_t.hpp \
    ${srcdir}/../../include/bitcoin/server/error/electrum_error_t.hpp \
    ${srcdir}/../../include/bitcoin/server/error/error.hpp \
    ${srcdir}/../../include/bitcoin/server/error/error_t.hpp \
    ${srcdir}/../../include/bitcoin/server/error/stratum_v1_error_t.hpp

include_bitcoin_server_impl_protocolsdir = \
    ${includedir}/bitcoin/server/impl/protocols

include_bitcoin_server_impl_protocols_HEADERS = \
    ${srcdir}/../../include/bitcoin/server/impl/protocols/protocol_mining.ipp \
    ${srcdir}/../../include/bitcoin/server/impl/protocols/protocol_native.ipp

include_bitcoin_server_interfacesdir = \
    ${includedir}/bitcoin/server/interfaces

include_bitcoin_server_interfaces_HEADERS = \
    ${srcdir}/../../include/bitcoin/server/interfaces/admin.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/bitcoind_blockchain.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/bitcoind_control.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/bitcoind_mining.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/bitcoind_network.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/bitcoind_notifications.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/bitcoind_rest.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/bitcoind_test.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/bitcoind_transaction.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/bitcoind_utility.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/bitcoind_wallet.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/btcd.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/electrum.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/esplora.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/interfaces.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/mempool_space.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/native.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/sparrow.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/stratum_v1.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/types.hpp \
    ${srcdir}/../../include/bitcoin/server/interfaces/zmq.hpp

include_bitcoin_server_parsersdir = \
    ${includedir}/bitcoin/server/parsers

include_bitcoin_server_parsers_HEADERS = \
    ${srcdir}/../../include/bitcoin/server/parsers/admin_query.hpp \
    ${srcdir}/../../include/bitcoin/server/parsers/admin_target.hpp \
    ${srcdir}/../../include/bitcoin/server/parsers/bitcoind_query.hpp \
    ${srcdir}/../../include/bitcoin/server/parsers/bitcoind_scan.hpp \
    ${srcdir}/../../include/bitcoin/server/parsers/bitcoind_target.hpp \
    ${srcdir}/../../include/bitcoin/server/parsers/bitcoind_transaction.hpp \
    ${srcdir}/../../include/bitcoin/server/parsers/btcd_filter.hpp \
    ${srcdir}/../../include/bitcoin/server/parsers/electrum_request.hpp \
    ${srcdir}/../../include/bitcoin/server/parsers/esplora_target.hpp \
    ${srcdir}/../../include/bitcoin/server/parsers/mempool_space_target.hpp \
    ${srcdir}/../../include/bitcoin/server/parsers/native_query.hpp \
    ${srcdir}/../../include/bitcoin/server/parsers/native_target.hpp \
    ${srcdir}/../../include/bitcoin/server/parsers/parsers.hpp

include_bitcoin_server_protocolsdir = \
    ${includedir}/bitcoin/server/protocols

include_bitcoin_server_protocols_HEADERS = \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_accounting.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_admin.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_bitcoind.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_bitcoind_blockchain.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_bitcoind_control.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_bitcoind_dispatch.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_bitcoind_mining.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_bitcoind_network.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_bitcoind_notifications.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_bitcoind_rest.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_bitcoind_test.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_bitcoind_transaction.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_bitcoind_utility.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_bitcoind_version.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_bitcoind_wallet.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_btcd.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_btcd_blockchain.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_btcd_control.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_btcd_mining.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_btcd_network.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_btcd_subgroup.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_btcd_transaction.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_btcd_utility.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_electrum.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_electrum_version.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_esplora.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_html.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_http.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_mempool_space.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_mining.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_native.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_rpc.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_sl.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_sparrow.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_statsd.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_stratum_sl.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_stratum_v1.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_stratum_v1_handshake.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_stratum_v2.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_stratum_v2_setup.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_sv2.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocol_zmq.hpp \
    ${srcdir}/../../include/bitcoin/server/protocols/protocols.hpp

include_bitcoin_server_serializersdir = \
    ${includedir}/bitcoin/server/serializers

include_bitcoin_server_serializers_HEADERS = \
    ${srcdir}/../../include/bitcoin/server/serializers/bitcoind_block_stats.hpp \
    ${srcdir}/../../include/bitcoin/server/serializers/bitcoind_coin.hpp \
    ${srcdir}/../../include/bitcoin/server/serializers/bitcoind_data.hpp \
    ${srcdir}/../../include/bitcoin/server/serializers/bitcoind_deployments.hpp \
    ${srcdir}/../../include/bitcoin/server/serializers/bitcoind_descriptor.hpp \
    ${srcdir}/../../include/bitcoin/server/serializers/bitcoind_json.hpp \
    ${srcdir}/../../include/bitcoin/server/serializers/bitcoind_psbt.hpp \
    ${srcdir}/../../include/bitcoin/server/serializers/btcd_json.hpp \
    ${srcdir}/../../include/bitcoin/server/serializers/native_account.hpp \
    ${srcdir}/../../include/bitcoin/server/serializers/serializers.hpp

include_bitcoin_server_sessionsdir = \
    ${includedir}/bitcoin/server/sessions

include_bitcoin_server_sessions_HEADERS = \
    ${srcdir}/../../include/bitcoin/server/sessions/session.hpp \
    ${srcdir}/../../include/bitcoin/server/sessions/session_handshake.hpp \
    ${srcdir}/../../include/bitcoin/server/sessions/session_server.hpp \
    ${srcdir}/../../include/bitcoin/server/sessions/session_udp.hpp \
    ${srcdir}/../../include/bitcoin/server/sessions/sessions.hpp

include_bitcoin_server_utilitiesdir = \
    ${includedir}/bitcoin/server/utilities

include_bitcoin_server_utilities_HEADERS = \
    ${srcdir}/../../include/bitcoin/server/utilities/address.hpp \
    ${srcdir}/../../include/bitcoin/server/utilities/bitcoind_combine.hpp \
    ${srcdir}/../../include/bitcoin/server/utilities/bitcoind_update.hpp \
    ${srcdir}/../../include/bitcoin/server/utilities/chain.hpp \
    ${srcdir}/../../include/bitcoin/server/utilities/coinbase.hpp \
    ${srcdir}/../../include/bitcoin/server/utilities/electrum_version.hpp \
    ${srcdir}/../../include/bitcoin/server/utilities/faucet.hpp \
    ${srcdir}/../../include/bitcoin/server/utilities/merkle.hpp \
    ${srcdir}/../../include/bitcoin/server/utilities/mining_view.hpp \
    ${srcdir}/../../include/bitcoin/server/utilities/native_watcher.hpp \
    ${srcdir}/../../include/bitcoin/server/utilities/rig.hpp \
    ${srcdir}/../../include/bitcoin/server/utilities/statsd.hpp \
    ${srcdir}/../../include/bitcoin/server/utilities/stratum_v1.hpp \
    ${srcdir}/../../include/bitcoin/server/utilities/stratum_v2.hpp \
    ${srcdir}/../../include/bitcoin/server/utilities/template.hpp \
    ${srcdir}/../../include/bitcoin/server/utilities/utilities.hpp

# Tests.
#==============================================================================
# Target test 'test/libbitcoin-server-test'
#------------------------------------------------------------------------------
if WITH_TESTS

check_PROGRAMS = test/libbitcoin-server-test

test_libbitcoin_server_test_CPPFLAGS = \
    ${src_libbitcoin_server_la_CPPFLAGS}

test_libbitcoin_server_test_LDFLAGS = \
    ${mingw_program_LDFLAGS} \
    ${src_libbitcoin_server_la_LDFLAGS}

test_libbitcoin_server_test_LDADD = \
    ${src_libbitcoin_server_la_LIBS} \
    ${src_libbitcoin_server_la_LIBADD}

test_libbitcoin_server_test_SOURCES = \
    ${srcdir}/../../test/configuration.cpp \
    ${srcdir}/../../test/error.cpp \
    ${srcdir}/../../test/main.cpp \
    ${srcdir}/../../test/parser.cpp \
    ${srcdir}/../../test/settings.cpp \
    ${srcdir}/../../test/test.cpp \
    ${srcdir}/../../test/interfaces/bitcoind.cpp \
    ${srcdir}/../../test/interfaces/btcd.cpp \
    ${srcdir}/../../test/mocks/blocks.cpp \
    ${srcdir}/../../test/parsers/admin_query.cpp \
    ${srcdir}/../../test/parsers/admin_target.cpp \
    ${srcdir}/../../test/parsers/bitcoind_query.cpp \
    ${srcdir}/../../test/parsers/bitcoind_target.cpp \
    ${srcdir}/../../test/parsers/esplora_target.cpp \
    ${srcdir}/../../test/parsers/mempool_space_target.cpp \
    ${srcdir}/../../test/parsers/native_query.cpp \
    ${srcdir}/../../test/parsers/native_target.cpp \
    ${srcdir}/../../test/protocols/admin/admin_diagnostics.cpp \
    ${srcdir}/../../test/protocols/admin/admin_setup_fixture.cpp \
    ${srcdir}/../../test/protocols/bitcoind/bitcoind_rest.cpp \
    ${srcdir}/../../test/protocols/bitcoind/bitcoind_rpc.cpp \
    ${srcdir}/../../test/protocols/bitcoind/bitcoind_setup_fixture.cpp \
    ${srcdir}/../../test/protocols/bitcoind/bitcoind_wallet.cpp \
    ${srcdir}/../../test/protocols/btcd/btcd_rpc.cpp \
    ${srcdir}/../../test/protocols/btcd/btcd_setup_fixture.cpp \
    ${srcdir}/../../test/protocols/electrum/electrum_addresses.cpp \
    ${srcdir}/../../test/protocols/electrum/electrum_disabled.cpp \
    ${srcdir}/../../test/protocols/electrum/electrum_fees.cpp \
    ${srcdir}/../../test/protocols/electrum/electrum_headers.cpp \
    ${srcdir}/../../test/protocols/electrum/electrum_mempool.cpp \
    ${srcdir}/../../test/protocols/electrum/electrum_outpoints.cpp \
    ${srcdir}/../../test/protocols/electrum/electrum_scripthash.cpp \
    ${srcdir}/../../test/protocols/electrum/electrum_scriptpubkey.cpp \
    ${srcdir}/../../test/protocols/electrum/electrum_server.cpp \
    ${srcdir}/../../test/protocols/electrum/electrum_setup_fixture.cpp \
    ${srcdir}/../../test/protocols/electrum/electrum_subscribe.cpp \
    ${srcdir}/../../test/protocols/electrum/electrum_transactions.cpp \
    ${srcdir}/../../test/protocols/electrum/electrum_transports.cpp \
    ${srcdir}/../../test/protocols/electrum/electrum_version.cpp \
    ${srcdir}/../../test/protocols/esplora/esplora_address.cpp \
    ${srcdir}/../../test/protocols/esplora/esplora_block.cpp \
    ${srcdir}/../../test/protocols/esplora/esplora_mempool.cpp \
    ${srcdir}/../../test/protocols/esplora/esplora_setup_fixture.cpp \
    ${srcdir}/../../test/protocols/esplora/esplora_transaction.cpp \
    ${srcdir}/../../test/protocols/esplora/esplora_websocket.cpp \
    ${srcdir}/../../test/protocols/fixture/rpc_client.cpp \
    ${srcdir}/../../test/protocols/fixture/rpc_setup_fixture.cpp \
    ${srcdir}/../../test/protocols/mempool_space/mempool_space.cpp \
    ${srcdir}/../../test/protocols/native/native_account.cpp \
    ${srcdir}/../../test/protocols/native/native_address.cpp \
    ${srcdir}/../../test/protocols/native/native_block.cpp \
    ${srcdir}/../../test/protocols/native/native_configuration.cpp \
    ${srcdir}/../../test/protocols/native/native_faucet.cpp \
    ${srcdir}/../../test/protocols/native/native_input.cpp \
    ${srcdir}/../../test/protocols/native/native_output.cpp \
    ${srcdir}/../../test/protocols/native/native_setup_fixture.cpp \
    ${srcdir}/../../test/protocols/native/native_tx.cpp \
    ${srcdir}/../../test/protocols/sparrow/sparrow.cpp \
    ${srcdir}/../../test/protocols/statsd/statsd.cpp \
    ${srcdir}/../../test/protocols/stratum_sl/stratum_sl.cpp \
    ${srcdir}/../../test/protocols/stratum_sl/stratum_sl_setup_fixture.cpp \
    ${srcdir}/../../test/protocols/stratum_v1/stratum_v1.cpp \
    ${srcdir}/../../test/protocols/stratum_v1/stratum_v1_setup_fixture.cpp \
    ${srcdir}/../../test/protocols/stratum_v2/stratum_v2.cpp \
    ${srcdir}/../../test/protocols/stratum_v2/stratum_v2_setup_fixture.cpp \
    ${srcdir}/../../test/protocols/zmq/zmq.cpp \
    ${srcdir}/../../test/protocols/zmq/zmq_setup_fixture.cpp \
    ${srcdir}/../../test/serializers/bitcoind_block_stats.cpp \
    ${srcdir}/../../test/serializers/bitcoind_descriptor.cpp \
    ${srcdir}/../../test/serializers/bitcoind_json.cpp \
    ${srcdir}/../../test/utilities/coinbase.cpp \
    ${srcdir}/../../test/utilities/electrum_version.cpp \
    ${srcdir}/../../test/utilities/faucet.cpp \
    ${srcdir}/../../test/utilities/merkle.cpp \
    ${srcdir}/../../test/utilities/mining_view.cpp \
    ${srcdir}/../../test/utilities/native_watcher.cpp \
    ${srcdir}/../../test/utilities/rig.cpp \
    ${srcdir}/../../test/utilities/statsd.cpp \
    ${srcdir}/../../test/utilities/stratum_v1.cpp \
    ${srcdir}/../../test/utilities/stratum_v2.cpp \
    ${srcdir}/../../test/utilities/template.cpp

TESTS = test_runner.sh

endif WITH_TESTS

# Installed Binaries.
#==============================================================================
# Target binary 'console/bs'
#------------------------------------------------------------------------------
if WITH_CONSOLE

bin_PROGRAMS = console/bs

console_bs_CPPFLAGS = \
    -I${top_builddir}/console \
    -I${srcdir}/../../console \
    ${src_libbitcoin_server_la_CPPFLAGS}

console_bs_LDFLAGS = \
    ${mingw_program_LDFLAGS} \
    ${mingw_wmain_LDFLAGS} \
    ${src_libbitcoin_server_la_LDFLAGS}

console_bs_LDADD = \
    ${src_libbitcoin_server_la_LIBS} \
    ${src_libbitcoin_server_la_LIBADD}

console_bs_SOURCES = \
    ${srcdir}/../../console/baseline.cpp \
    ${srcdir}/../../console/executor.cpp \
    ${srcdir}/../../console/executor_commands.cpp \
    ${srcdir}/../../console/executor_daemon.cpp \
    ${srcdir}/../../console/executor_dumps.cpp \
    ${srcdir}/../../console/executor_events.cpp \
    ${srcdir}/../../console/executor_logging.cpp \
    ${srcdir}/../../console/executor_options.cpp \
    ${srcdir}/../../console/executor_runner.cpp \
    ${srcdir}/../../console/executor_scans.cpp \
    ${srcdir}/../../console/executor_signals.cpp \
    ${srcdir}/../../console/executor_store.cpp \
    ${srcdir}/../../console/executor_test_reader.cpp \
    ${srcdir}/../../console/executor_test_writer.cpp \
    ${srcdir}/../../console/executor_warnings.cpp \
    ${srcdir}/../../console/executor_window.cpp \
    ${srcdir}/../../console/main.cpp \
    ${srcdir}/../../console/stack_trace.cpp \
    ${srcdir}/../../console/embedded/admin_css.cpp \
    ${srcdir}/../../console/embedded/admin_ecma.cpp \
    ${srcdir}/../../console/embedded/admin_html.cpp \
    ${srcdir}/../../console/embedded/font.cpp \
    ${srcdir}/../../console/embedded/icon.cpp \
    ${srcdir}/../../console/embedded/native_css.cpp \
    ${srcdir}/../../console/embedded/native_ecma.cpp \
    ${srcdir}/../../console/embedded/native_html.cpp

target_console = console/bs

console: ${target_console}

endif WITH_CONSOLE
