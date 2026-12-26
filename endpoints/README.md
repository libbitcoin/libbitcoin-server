# libbitcoin-server Endpoint Tests

Integration tests for the client-server interfaces of libbitcoin-server
(`bs`), run with pytest against a running server.

## Overview

| Interface | Protocol | Test file | Tests |
|-----------|----------|-----------|------:|
| **Smoke** (any network) | HTTP pages, heights, node log | `test_smoke.py` | 10 |
| **Native REST** | HTTP + JSON | `test_native.py` | 87 |
| **Esplora REST** | HTTP + JSON, websocket | `test_esplora.py` | 49 |
| **mempool.space** | HTTP + JSON | `test_mempool_space.py` | 22 |
| **bitcoind REST** | HTTP + JSON/hex/binary | `test_bitcoind_rest.py` | 15 |
| **bitcoind RPC** | HTTP + JSON-RPC | `test_bitcoind_rpc.py` | 38 |
| **btcd** | websocket/HTTP + JSON-RPC 1.0 | `test_btcd_rpc.py` | 43 |
| **Electrum** | TCP + JSON-RPC 2.0 | `test_electrum.py` | 34 |
| **Electrum subscriptions** | TCP + notifications | `test_electrum_subscriptions.py` | 2 |
| **Sparrow** | TCP + JSON-RPC 2.0 | `test_sparrow.py` | 13 |
| **Transports** | TCP downgrade, HTTP POST, websocket | `test_transports.py` | 6 |
| **TLS** (secure bindings) | TLS 1.3, raw ClientHello, `openssl s_client` | `test_tls.py` | 15 |
| **Web pages** (explorer, dashboard) | headless Chromium | `test_web_native.py`, `test_web_admin.py` | 43 |
| **Stratum v1** | TCP/HTTP/websocket + JSON-RPC 1.0 | `test_stratum_v1.py` | 45 |
| **Robustness** (all services) | raw TCP/HTTP/websocket, misbehaving clients | `test_robustness_*.py`, `test_longrun.py` | 147 |
| **Stratum v2** | websocket or Noise tcp + binary frames | `test_stratum_v2.py` | 72 |
| **Stratum v2 Noise** (no server) | fixed-key handshake and transport vectors | `test_sv2_noise.py` | 13 |
| **Statsd** (metrics push) | UDP datagrams of statsd lines | `test_statsd.py` | 14 |
| **Accounting** (mining feed) | WebSocket push of mining pool events | `test_accounting.py` | 29 |
| **Stratum local** | TCP/websocket + Cap'n Proto | `test_stratum_sl.py` | 61 |
| **ZMQ** (bitcoind notifications) | ZMTP 3.1 publisher | `test_zmq.py` | 34 |
| **Admin** (node state and feeds) | HTTP + JSON/text, websocket | `test_admin.py` | 40 |
| **Faucet** (native claims) | HTTP + JSON, bitcoind wallet JSON-RPC | `test_faucet.py` | 19 |

Test counts are test functions; parametrized cases run more (about 2,200 in
all).

## Prerequisites

### 1. Python dependencies

```bash
pip install pytest requests websocket-client

# Web page tests only, which skip without it
pip install playwright
playwright install chromium
```

### 2. A running server

Start `bs` with the endpoints under test bound. See
[configuration.md](../docs/configuration.md) and `bs --settings` for all
settings. A service is off unless it has a `bind` and a nonzero `connections`.

```ini
[native]
bind = 127.0.0.1:8181
connections = 32

[esplora]
bind = 127.0.0.1:3000
connections = 32

[mempool_space]
bind = 127.0.0.1:9280
connections = 32

[bitcoind]
bind = 127.0.0.1:8332
connections = 32
enable_utxo = true          # gettxoutsetinfo, scantxoutset
# credential = user:password

[btcd]
bind = 127.0.0.1:8334
connections = 32
# credential = user:password

[electrum]
bind = 127.0.0.1:50001
connections = 32

[sparrow]
bind = 127.0.0.1:50003
connections = 32

[admin]
bind = 127.0.0.1:8080
connections = 32

[stratum_v1]
bind = 127.0.0.1:8880
connections = 32

[stratum_v2]
bind = 127.0.0.1:8980
connections = 32
```

### 3. Chain data

The reference data (`utils.ReferenceData`) is mainnet. Tests that need a
height, a current node or an open pool are marked and skip themselves when
the node does not meet the need (see [Markers](#markers)):

- **height 9,000**: basic block and transaction tests
- **height 481,824**: SegWit tests (first block enforcing SegWit)
- **current** (not in initial block download): address activity, pool tests

`test_smoke.py`, `test_web_*.py`, `test_stratum_v1.py` and
`test_stratum_v2.py` work on any network. The stratum share and block tests
need regtest (see [test_stratum_v1.py](#test_stratum_v1py--stratum-v1) and
[test_stratum_v2.py](#test_stratum_v2py--stratum-v2)).

## Quick start

```bash
cd endpoints

# Everything at the default localhost ports
pytest

# One interface
pytest test_native.py
pytest test_bitcoind_rpc.py --bitcoind-auth --bitcoind-cookie=/path/to/.cookie
pytest test_btcd_rpc.py --btcd-username=user --btcd-password=pass
pytest test_electrum.py
pytest test_stratum_v1.py --stratum-v1-worker=<address>
pytest test_stratum_v2.py --stratum-v2-user=<address>

# Verbose, short tracebacks, skip and xfail reasons
pytest -v --tb=short -rsx test_native.py
```

## Options

All options have localhost defaults.

| Option | Default | Use |
|--------|---------|-----|
| `--native-host`, `--native-port` | localhost, 8181 | native REST |
| `--esplora-host`, `--esplora-port` | localhost, 3000 | Esplora REST |
| `--mempool-space-host`, `--mempool-space-port` | localhost, 9280 | mempool.space |
| `--admin-host`, `--admin-port` | localhost, 8080 | admin pages |
| `--web-channel` | none | an installed browser for the web page tests, e.g. `chrome` (default: playwright's chromium) |
| `--bitcoind-rpc-host`, `--bitcoind-rpc-port` | localhost, 8332 | bitcoind JSON-RPC |
| `--bitcoind-rest-host`, `--bitcoind-rest-port` | localhost, 8332 | bitcoind REST |
| `--bitcoind-auth` | off | send the credential of `--bitcoind-cookie` (bitcoind RPC, REST and smoke suites) |
| `--bitcoind-cookie` | /mnt/core/.cookie | file holding `user:password` |
| `--bitcoind-username`, `--bitcoind-password` | none | the bitcoind credential for the robustness suites |
| `--btcd-host`, `--btcd-port` | localhost, 8334 | btcd |
| `--btcd-username`, `--btcd-password` | none | the btcd credential (basic authorization and ws `authenticate`); without it the credential tests skip |
| `--electrum-host`, `--electrum-port` | localhost, 50001 | Electrum |
| `--electrum-protocol` | 1.4:1.6 | versions offered in `server.version` (`min:max` or one version) |
| `--sparrow-host`, `--sparrow-port` | localhost, 50003 | Sparrow |
| `--stratum-v1-host`, `--stratum-v1-port` | localhost, 8880 | Stratum v1 |
| `--stratum-v1-worker` | worker | the worker name: an address (`<address>[.<rig>]`) unless the server configures `payout_address` |
| `--stratum-v1-password` | none | the stratum credential password, when `[stratum_v1] credential` is configured (its user is the worker account) |
| `--stratum-v2-host`, `--stratum-v2-port` | localhost, 8980 | Stratum v2 (websocket) |
| `--stratum-v2-user` | worker | the user identity: an address (`<address>[.<rig>]`) unless the server configures `payout_address` |
| `--stratum-v2-password` | none | the stratum credential password, when `[stratum_v2] credential` is configured (its user is the identity account) |
| `--stratum-v2-transport` | ws | `ws` (a `[stratum_v2] bind`) or `noise` (tcp to a `[stratum_v2] safe` with Noise configured) |
| `--stratum-v2-authority` | none | the Noise authority public key (base58check) the server certificate must verify against |
| `--statsd-host`, `--statsd-port` | localhost, none | where to listen for statsd datagrams, the `[statsd] client` endpoint; without the port the statsd tests skip |
| `--statsd-prefix` | none | the configured `[statsd] prefix` |
| `--statsd-timeout` | 150 | seconds to wait for a statsd round, above `[statsd] interval_seconds` |
| `--accounting-host`, `--accounting-port` | localhost, 9180 | the `[accounting]` feed |
| `--stratum-sl-host`, `--stratum-sl-port` | localhost, 3338 | stratum local |
| `--zmq-host`, `--zmq-port` | localhost, 28332 | the `[zmq]` publisher |
| `--faucet-wallet` | none | URL of a bitcoind wallet (JSON-RPC, regtest) that is a peer of the server: funds the faucet and confirms its payments |
| `--tls-services` | none | secure bindings for `test_tls.py`, `<service>@<host>:<port>` comma separated |
| `--tls-auth-service` | none | a secure binding with `cert_auth`, `<service>@<host>:<port>` |
| `--tls-ca` | none | certificates (.PEM) the server certificates must verify against (default: unverified) |
| `--tls-client-cert`, `--tls-client-key` | none | a client certificate in the `cert_auth` directory, and its key |
| `--tls-openssl` | openssl | the `openssl` executable for the `s_client` tests |
| `--timeout` | 30 | request timeout in seconds |
| `--subscription-timeout` | 60 | seconds to wait for a notification |
| `--scan-timeout` | 1800 | seconds for whole-set scans (`gettxoutsetinfo`, `scantxoutset`) |
| `--run-slow` | off | include tests marked `slow` (they wait on a real event) |
| `--log` | none | node log (e.g. `console.log`) the smoke suite checks for faults since startup |
| `--robust-services` | native,electrum,btcd | services the robustness suites attack and check |
| `--robust-connections` | 32 | the `connections` limit configured on those services |
| `--bs-pid` | none | server process id on this host: enables the process and CPU checks |
| `--no-spin-check` | off | skip the pegged-thread check (while the node syncs) |
| `--run-shutdown` | off | run the `test_longrun.py` test that stops the server |

### Credentials

`--bitcoind-auth` reads the bitcoind credential from a file. A configured
`[bitcoind] credential = user:password` works the same way when the file
holds `user:password`. The robustness suites take it separately, as
`--bitcoind-username` and `--bitcoind-password`. A server with a bitcoind
credential therefore needs both:

```bash
echo "user:password" > bitcoind.cookie
pytest --bitcoind-auth --bitcoind-cookie=bitcoind.cookie \
  --bitcoind-username=user --bitcoind-password=password ...
```

Without them the bitcoind requests get `401 Unauthorized`, and every
robustness case errors in its survival check.

## Markers

| Marker | Effect |
|--------|--------|
| `slow` | skipped unless `--run-slow` (waits on a real block or timer) |
| `requires_height(h)` | skipped unless the native top is at least `h` |
| `requires_current` | skipped while bitcoind `getblockchaininfo` reports initial block download |
| `requires_pool` | skipped unless native `/v1/fees` answers (the pool is open) |

```bash
pytest -m "not slow"
pytest --run-slow test_btcd_rpc.py --subscription-timeout=120
```

## Test files

### test_smoke.py — Smoke

For any running server on any network: the native and admin pages and their
assets are served (and revalidated), a malformed native request is refused,
the native heights are ordered, Esplora and bitcoind agree with native on the
height, and with `--log` the node log shows no fault since startup.

```bash
pytest test_smoke.py --native-port=8181 --admin-port=8080 --log=console.log
```

### test_native.py — Native REST

The `/v1/` REST interface: configuration, tops, blocks (by hash and height,
headers, header context, details, txs, txs details, tx by position, scripts),
block filters, transactions (header, details, inputs, outputs, scripts,
witness, spenders), addresses (all, confirmed, unconfirmed, balance), accounts
of output descriptors (all, confirmed, unconfirmed, balance, checksum, gap,
json against the fixed layout, rejected requests, subscribe and stop over
websocket), block templates, and errors (unknown hash, invalid height,
unsupported format).

```bash
pytest test_native.py -k "block"
NATIVE_DEBUG=1 pytest test_native.py -s -k top
```

### test_esplora.py — Esplora REST

The Esplora (Blockstream explorer) API: tip, blocks, block txs and txids,
transactions (hex, raw, status, outspends, merkle proofs), broadcast and
package broadcast errors, addresses and script hashes (txs, paging, pool,
utxo), the pool (`/mempool`, `/mempool/txids`, `/mempool/recent`), fee
estimates, invalid targets, and the websocket interface.

```bash
pytest test_esplora.py --esplora-port=3000
```

### test_mempool_space.py — mempool.space

The mempool.space service, on its own binding: the Esplora interface plus
`/v1/fees/recommended` and `/v1/difficulty-adjustment`, every target with or
without a leading `/api`. Spot checks Esplora dispatch and that the Esplora
service accepts neither `/api` nor the `/v1` methods, checks the fields,
units and bounds of both methods, and compares the difficulty adjustment with
the native `/v1/retarget`. The fee cases need an open pool
(`requires_pool`). The suite skips when no mempool.space service is bound.

```bash
pytest test_mempool_space.py --mempool-space-port=9280 --esplora-port=3000
```

### test_web_*.py — Web pages

The native site (explorer) and the admin site (dashboard) in headless
Chromium. What a page shows is compared with the API of the same server, so
the tests work on any network. Each test has its own browser context, and
also fails if a page throws, logs an error, gets a server error (other than
501 and 503, how a closed pool is reported) or contacts another host.
Nothing is mined, broadcast or changed on the node.

- **Native:** every page opens from its address, header links and back, theme,
  phone width, top block, block list, block and transaction values, stepping
  between blocks, configuration, search (height, block hash, txid, outpoint,
  address, no match), fees, template and pool, saved bookmarks, the web miner
  idle until started, and a new block on the open page (slow)
- **Admin:** every view opens from its address and survives a reload, phone
  width, websocket connection, top height, explorer link, the log and event
  subscriptions sent for levels, pause and resume, mining feed, metrics, theme

Raise `--timeout` over a slow link.

```bash
pytest test_web_native.py test_web_admin.py
pytest test_web_native.py test_web_admin.py --native-host=node --admin-host=node --timeout=60
```

### test_bitcoind_rest.py — bitcoind REST

The bitcoind REST endpoints under `/rest/`: chaininfo, block,
block/notxdetails, spenttxouts, blockhashbyheight, headers, blockpart and the
basic filters, as `.json`, `.hex` and `.bin`. A non-200 status degrades to
xfail. With a bitcoind credential, pass `--bitcoind-auth`.

### test_bitcoind_rpc.py — bitcoind RPC

bitcoind JSON-RPC. `bs` implements 81 methods. The wallet and test groups,
and 15 other methods (such as `pruneblockchain`, `setban`, `stop`), are
answered with an error. The suite covers 22 of the 81:

| Group | Tested | Methods not yet tested |
|-------|-------:|------------------------|
| Blockchain | 14/33 | `getchainstates`, `getchaintips`, `getdeploymentinfo`, `getdescriptoractivity`, `getdifficulty`, `getmempoolancestors`, `getmempooldescendants`, `getmempoolentry`, `getmempoolinfo`, `getrawmempool`, `gettxoutproof`, `gettxspendingprevout`, `importmempool`, `preciousblock`, `scanblocks`, `verifytxoutproof`, `waitforblock`, `waitforblockheight`, `waitfornewblock` |
| Mining | 5/5 | — |
| Raw transactions | 2/15 | `analyzepsbt`, `combinepsbt`, `combinerawtransaction`, `converttopsbt`, `createpsbt`, `createrawtransaction`, `decodepsbt`, `decoderawtransaction`, `finalizepsbt`, `joinpsbts`, `submitpackage`, `testmempoolaccept`, `utxoupdatepsbt` |
| Network | 1/12 | `addnode`, `disconnectnode`, `exportasmap`, `getaddednodeinfo`, `getaddrmaninfo`, `getconnectioncount`, `getnettotals`, `getnodeaddresses`, `getpeerinfo`, `ping`, `setnetworkactive` |
| Utility | 0/8 | `createmultisig`, `decodescript`, `deriveaddresses`, `estimatesmartfee`, `getdescriptorinfo`, `getindexinfo`, `validateaddress`, `verifymessage` |
| Control | 0/6 | `getmemoryinfo`, `getopenrpcinfo`, `getrpcinfo`, `help`, `logging`, `uptime` |
| ZMQ, version | 0/2 | `getzmqnotifications`, `negotiateversion` |

Tested:
- **Blockchain:** `getbestblockhash`, `getblock`, `getblockchaininfo`,
  `getblockcount`, `getblockfilter`, `getblockhash`, `getblockheader`,
  `getblockstats`, `getchaintxstats`, `gettxout`, `gettxoutsetinfo`,
  `savemempool`, `scantxoutset`, `verifychain`, and `pruneblockchain` (an
  error)
- **Mining:** `getmininginfo` (top and next block work), `getnetworkhashps`
  (default window, genesis, invalid window), `getblocktemplate` (BIP145
  segwit rule and template mode required, BIP22 fields, BIP141 commitment,
  transaction dependencies), `submitblock` (duplicate, undecodable, invalid
  with a reject reason), `submitheader` (known, unknown parent,
  undecodable), and `getprioritisedtransactions`/`prioritisetransaction`
  (`-33`). On regtest a block is built from the template, mined and
  submitted, and becomes the top; another is submitted on a kept connection
  and the admin mining snapshot shows it as the one share of that
  connection's rig, a duplicate changing nothing.
- **Raw transactions:** `getrawtransaction` (raw, verbose, coinbase, SegWit,
  unknown), `sendrawtransaction` (invalid hex, malformed, and with
  `BITCOIND_ALLOW_BROADCAST=1` a known transaction)
- **Network:** `getnetworkinfo`

A valid error response to `send_rpc` degrades to xfail. Error paths use
`raw_rpc` and assert the code.

`gettxoutsetinfo`, `scantxoutset` and `verifychain` scan the whole set and
take minutes on mainnet (`--scan-timeout`). `gettxoutsetinfo` occupies the
shared thread pool while it runs, so do not run it beside other long tests.

```bash
pytest test_bitcoind_rpc.py --bitcoind-auth --bitcoind-cookie=/path/to/.cookie
BITCOIND_DEBUG=1 pytest test_bitcoind_rpc.py -s -k getblock
```

### test_btcd_rpc.py — btcd

The btcd-compatible endpoint: JSON-RPC 1.0 over a persistent websocket (the
session and notification methods) and over HTTP POST (the methods shared with
bitcoind).

- **Session:** `authenticate` (no credential, credential match, mismatch),
  `session`, `getcurrentnet`
- **Notifications:** `notifyblocks`/`stopnotifyblocks`, a real
  `blockconnected` notification (slow), `notifynewtransactions`,
  `notifyreceived`, `notifyspent` and their `stop*` methods, valid and
  invalid addresses and outpoints
- **Filters:** `loadtxfilter`, `rescanblocks`, `filteredblockconnected`
- **`rescan`:** unknown begin block rejected, empty address and outpoint
  lists finish at once with `rescanfinished`, a spent outpoint reports
  `redeemingtx` before `rescanfinished` and the response
- **Methods:** `getdifficulty`, `getinfo` (also over HTTP POST),
  `getnettotals`, `getnetworkhashps`, `createrawtransaction`/
  `decoderawtransaction`, `decodescript`, `validateaddress`, `help`, `stop`
  (not implemented), bitcoind methods over both transports on one websocket
- **Envelope:** the id is echoed, and an unknown method is an error that
  keeps the connection

```bash
pytest test_btcd_rpc.py --btcd-username=user --btcd-password=pass
BTCD_DEBUG=1 pytest test_btcd_rpc.py -s -k session

# blockconnected waits for a real block; trigger one instead (regtest)
BTCD_TRIGGER_BLOCK="bitcoin-cli generatetoaddress 1 <address>" \
  pytest test_btcd_rpc.py --run-slow -k blockconnected
```

### test_electrum.py — Electrum

The Electrum protocol over TCP, asserting the specified behavior. The suite
uses one connection, sends `server.version` first (the
protocol requires it), uses a new id per request, and sets notifications
aside.

| Category | Tests | Methods |
|----------|------:|---------|
| Server | 7 | `server.version`, `server.banner`, `server.features`, `server.ping`, `server.add_peer`, `server.donation_address`, `server.peers.subscribe` |
| Block header | 3 | `blockchain.block.header` (with and without `cp_height`) |
| Block headers | 9 | `blockchain.block.headers` (with and without `cp_height`, edge cases) |
| Headers subscribe | 1 | `blockchain.headers.subscribe` |
| Fees | 2 | `blockchain.estimatefee`, `blockchain.relayfee` |
| Script hash | 6 | `blockchain.scripthash.get_balance`, `.get_history`, `.get_mempool`, `.listunspent`, `.subscribe`, `.unsubscribe` |
| Transactions | 5 | `blockchain.transaction.broadcast`, `.get` (raw and verbose), `.get_merkle`, `.id_from_pos` |
| Pool | 1 | `mempool.get_fee_histogram` |

```bash
pytest test_electrum.py --electrum-protocol=1.6
pytest test_electrum.py --electrum-host=electrum.example --electrum-port=50001
ELECTRUM_DEBUG=1 pytest test_electrum.py -s -k block_header
```

See [Electrum protocol versions](#electrum-protocol-versions) for the
version-dependent assertions.

### test_electrum_subscriptions.py — Electrum notifications

Each test opens its own connection, subscribes, and waits up to
`--subscription-timeout` for a real notification: a new block
(`blockchain.headers.subscribe`) and a script hash status change
(`blockchain.scripthash.subscribe`).

```bash
pytest test_electrum_subscriptions.py --subscription-timeout=900
ELECTRUM_TRIGGER_HEADERS="bitcoin-cli generatetoaddress 1 <address>" \
  pytest test_electrum_subscriptions.py
```

`ELECTRUM_TRIGGER_SCRIPTHASH` triggers the script hash event the same way.

### test_sparrow.py — Sparrow

The Sparrow service, on its own binding: the Electrum interface plus
`blockchain.block.stats` and `blockchain.silentpayments.subscribe`/
`unsubscribe`, and the `silent_payments` field of `server.features`, which
the plain Electrum service omits. `blockchain.block.stats` is a stub, and its
two tests are xfail until it is bound to the store. The suite skips when no
Sparrow service is bound.

### test_transports.py — Transports

Each JSON-RPC service is served on one channel over three transports: raw
TCP (a JSON request downgrades the connection from HTTP), HTTP POST, and
websocket. These tests reach bitcoind and btcd over TCP, and Electrum over
HTTP POST and websocket. A raw TCP request carries no HTTP authorization, so
the downgrade tests skip where a credential is configured.

### test_tls.py — TLS

A service accepts TLS on its `safe` bindings, TLS 1.3 only. These tests reach
each binding in `--tls-services` (any of native, esplora, admin, bitcoind,
btcd, electrum, sparrow) with three clients:

- **Python `ssl`**: a TLS 1.3 handshake carries the service request and its
  answer; a client limited to TLS 1.2 gets no session; the certificate
  verifies against `--tls-ca` and not against another anchor; a request sent
  in the clear is not answered.
- **Raw ClientHello**: group selection by server preference (X25519MLKEM768,
  X25519, P-256, P-384), the server key share size, HelloRetryRequest for a
  mutual group without a share, cipher suite selection, and the alert for
  each malformed or unsupported offer: hybrid share sizes, an ML-KEM
  encapsulation key coefficient not below q (FIPS 203), all-zero X25519
  halves, off-curve and compressed P-256 points, a hello without TLS 1.3, no
  mutual group, suite or ECDSA signature scheme, no key share, a duplicate
  extension, nonzero compression.
- **`openssl s_client`**: a handshake on each group, answered;
  X25519MLKEM768 needs OpenSSL 3.5 or later and skips on older versions.

With `--tls-auth-service` (a binding with `cert_auth`, not also listed in
`--tls-services`), a client without a certificate and one with a certificate
outside the `cert_auth` directory are refused, and `--tls-client-cert` is
answered. The tests make throwaway certificates with `openssl`.

```ini
[electrum]
safe = 127.0.0.1:50002
connections = 32
cert_path = /path/to/cert.pem    # ECDSA P-256 or P-384
key_path = /path/to/key.pem

[sparrow]
safe = 127.0.0.1:50004
connections = 32
cert_path = /path/to/cert.pem
key_path = /path/to/key.pem
cert_auth = /path/to/clients     # trusted client certificates (*.PEM)
```

```bash
openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes \
  -keyout key.pem -out cert.pem -days 365 -subj /CN=localhost

pytest test_tls.py --tls-services=electrum@localhost:50002 --tls-ca=cert.pem \
  --tls-auth-service=sparrow@localhost:50004 \
  --tls-client-cert=clients/client.pem --tls-client-key=client.key
```

Without `--tls-services` and `--tls-auth-service` the tests skip.

### test_stratum_v1.py — Stratum v1

The mining interface: JSON-RPC 1.0 replies (no `jsonrpc` member) with
positional errors `[code, message, data]`.

- **`mining.subscribe`:** result shape, a distinct extranonce1 per
  connection, the parameters miners send (session id, host, port, nulls),
  HTTP POST, and a websocket that is notified jobs like TCP
- **`mining.authorize`:** invalid address, null password, a `.rig` suffix,
  a second worker paying elsewhere rejected, and with a credential: wrong
  password rejected, `mining.submit` refused before it (`107`), and HTTP
  basic authorization
- **`mining.configure`:** version rolling (BIP310) masks granted within
  `1fffe000`, other extensions declined
- **Unserved methods:** `mining.get_transactions` and `mining.multi_version`
  answer `20`, `mining.extranonce.subscribe` is acknowledged
- **Jobs:** field formats, `mining.set_difficulty` before the first
  `mining.notify`, the previous hash is the confirmed top, and the coinbase:
  BIP34 height, extranonce push, BIP54 sequence and locktime, payout to the
  worker address, BIP141 commitment
- **Difficulty:** `mining.suggest_difficulty` re-notifies the job at the new
  difficulty, floored at the minimum, `mining.suggest_target`, and decay
  without shares (slow, about 40 s)
- **`mining.submit`:** not subscribed (`25`), not authorized and another
  worker (`24`), unknown job (`21`), malformed fields and timestamps the
  header rejects (`20`), version bits outside the mask (`20`), low difficulty
  (`23`), a valid share answered once (`22`), and a mined block that becomes
  the top, followed by a clean job

The share and block tests build the coinbase, merkle root and header from the
job as a miner does, and search nonces in python, so they run only where the
targets are reachable: a small `minimum_difficulty` for shares, and regtest
for blocks (otherwise they skip). Without a stratum service the suite skips.

A regtest node for the full suite (`bs -n regtest`, one-time `-m` to make the
store):

```ini
[outbound]
connections = 0
host_pool_capacity = 0

[node]
currency_window_minutes = 0   # serve while not current

[native]
bind = 127.0.0.1:19181
connections = 16

[stratum_v1]
bind = 127.0.0.1:18880
connections = 16
minimum_difficulty = 0.00001  # shares reachable in python
maximum_channels = 4          # too-many-channels reachable
coinbase_tag = /libbitcoin-test/
# payout_address = bcrt1q...  # any worker name is then authorized
# credential = miner:secret   # then --stratum-v1-worker=miner.rig1 --stratum-v1-password=secret
```

```bash
bs -n regtest -c regtest.cfg -m
bs -n regtest -c regtest.cfg -a
pytest test_stratum_v1.py --run-slow --stratum-v1-port=18880 \
  --native-port=19181 \
  --stratum-v1-worker=bcrt1qyg3zyg3zyg3zyg3zyg3zyg3zyg3zyg3zs4w3j0
```

Each run mines blocks on the regtest chain.

### test_stratum_v2.py — Stratum v2

The mining protocol over websocket, one binary frame to each message (no
Noise). The suite carries its own frame codec.

- **SetupConnection:** version 2 within the offered range, the standard jobs
  and version rolling flags accepted, work selection and other protocols
  refused (and the connection dropped), mining before setup dropped, and a
  GET without upgrade refused
- **Framing:** a repeated SetupConnection, an unknown message type, a missing
  or misplaced channel bit, a frame length beyond or short of its websocket
  message, a truncated payload, trailing payload bytes, a text message and a
  frame beyond the maximum request (each dropped), and a message of an
  extension not negotiated (discarded, the connection retained)
- **OpenExtendedMiningChannel:** result fields, a future first job followed
  by its previous block (the confirmed top), the coinbase layout ending the
  input script in the extranonce, distinct channels and prefixes on one
  connection, an invalid user, a zero maximum target, a minimum extranonce
  above the server's, a target at or below the maximum target, an identity
  with a worker suffix, the coinbase rules (bip34 height, payout to the
  identity, bip141 commitment, bip54 sequence and locktime), the job version
  (bip9, no rolled bits), any identity with a configured payout address, and
  `too-many-channels` beyond `maximum_channels` (skipped above 64)
- **OpenStandardMiningChannel:** result fields, a future first job with its
  merkle root followed by its previous block, and that root computed from the
  extended job of the same template with the standard extranonce prefix
- **SubmitShares:** unknown channel and job, a standard share on an extended
  channel, a wrong extranonce size, version bits outside `1fffe000` and an
  invalid timestamp (each dropped), low difficulty, a valid share answered
  once (`duplicate-share`), and a mined block that becomes the top, followed
  by its previous block, a share of the prior job then `stale-share`; errors
  echo channel and sequence, version bits rolled within the mask and a later
  ntime are shares, a futuristic timestamp is dropped, `new_shares_sum` is the
  share difficulty, a refreshed job retains its prior job, a job evicted by
  16 later jobs is `stale-share`, and a block mined on one connection moves
  another connection to the new previous block
- **UpdateChannel and CloseChannel:** unknown channel, zero maximum target,
  a lower maximum target sets the target and sends the job again, a nominal
  hash rate sets the target (skipped with `start_difficulty`), a closed
  channel refuses shares and updates, closing an unknown channel is ignored,
  and closing one channel retains the others
- **Credentials:** a wrong password and a missing credential refuse the
  upgrade
- **Resources:** with `--bs-pid`, 2,000 connections closed before
  SetupConnection (over tcp and after the websocket upgrade) leave no memory
  behind (RssAnon)

A refreshed job (a new target) carries a later time than the job it
refreshes. Share searches skip where the expected tries exceed 1/16 of the
search budget, so a reachable search misses with probability e^-16.

The share and block tests run where the targets are reachable, as for
stratum v1. A regtest node adds to the stratum v1 configuration above:

```ini
[stratum_v2]
bind = 127.0.0.1:18980
connections = 16
minimum_difficulty = 0.00001  # shares reachable in python
maximum_channels = 4          # too-many-channels reachable
# payout_address = bcrt1q...  # any user identity then opens a channel
# credential = miner:secret   # then --stratum-v2-user=miner.rig1 --stratum-v2-password=secret
```

```bash
pytest test_stratum_v2.py --stratum-v2-port=18980 --native-port=19181 \
  --stratum-v2-user=bcrt1qyg3zyg3zyg3zyg3zyg3zyg3zyg3zyg3zs4w3j0
```

The same suite runs over Noise tcp against a secured bind, as an SRI miner
connects. Generate the keys with bx (`noise-new`, `noise-public`) and add:

```ini
[stratum_v2]
safe = 127.0.0.1:18943
noise_secret = <base58check secret>
noise_authority = <base58check authority secret>  # or noise_certificate
```

```bash
pytest test_stratum_v2.py --stratum-v2-transport=noise --stratum-v2-port=18943 \
  --native-port=19181 --stratum-v2-authority=<authority public key> \
  --stratum-v2-user=bcrt1qyg3zyg3zyg3zyg3zyg3zyg3zyg3zyg3zs4w3j0
```

### test_statsd.py — Statsd

With `[statsd]` configured the server pushes its metrics to each client
endpoint as statsd lines in UDP datagrams, one round per collected snapshot.
These tests listen on that endpoint for two rounds and read the admin metrics
after each: datagrams are packed to at most 1,432 bytes, every line is a
gauge or a counter under the configured prefix, the gauges sent are the
gauges of `/v1/metrics` at the same values, a negative gauge is set from
zero, counters are the increases between the two rounds, and histogram
buckets are not sent.

The suite skips unless `--statsd-port` is given, and takes two send
intervals (two minutes at the defaults). It must run where the configured
client endpoint is reachable, and nothing else may listen there.

```ini
[metrics]
enable = true
# diagnostics_seconds = 5   # the snapshot interval, a shorter one for tests

[statsd]
client = 127.0.0.1:8125
# interval_seconds = 5
# prefix = node1
```

```bash
pytest test_statsd.py --statsd-port=8125 --admin-port=8080
pytest test_statsd.py --statsd-port=8125 --statsd-prefix=node1
```

### test_accounting.py — Accounting

With `[accounting]` configured the server pushes the events of its mining
pool over websocket: `registered`, `deregistered`, `accepted`, `rejected` and
`found`, each one text frame `{"notify":"mining","data":{<event>:{...}}}`.
These tests open the feed, then mine on the stratum v1 service as a rig of
their own and compare the events with what the rig did: a rig registers on
its first accepted share and carries its earlier rejections, each accepted
share is the one submitted (worker, hash, height, target, difficulty), each
rejection has its reason and the rig's running count, a second worker does
not register the rig again and has no event for a share rejected before its
first accepted one, and the rig deregisters with the reason its
connection stopped (also when dropped for an invalid share time). The service
itself answers a request without upgrade with 426, takes no request on the
feed, sends no snapshot to a feed opened later, and sends each open feed the
same events.

A share must be found by hashing in python, so the suite skips unless the
stratum v1 minimum difficulty is small. What a share is depends on the
network, so the suite covers both where it runs on both:

| Block target | Share | Its resubmission |
|---|---|---|
| not reachable (mainnet, testnet) | `accepted` | rejected as `duplicate` |
| reachable (regtest) | `found`, the block confirmed | rejected as `stale`, its job replaced |

On regtest each run extends the chain by three blocks.

```ini
[accounting]
bind = 127.0.0.1:9180
connections = 10

[stratum_v1]
minimum_difficulty = 0.001
```

```bash
pytest test_accounting.py --accounting-port=9180 --stratum-v1-port=8880
pytest test_accounting.py --accounting-port=19180 --stratum-v1-port=18880 \
  --native-port=19181 --stratum-v1-worker=bcrt1qyg3zyg3zyg3zyg3zyg3zyg3zyg3zyg3zs4w3j0
```

### test_stratum_sl.py — Stratum local

Stratum local is a binary protocol of one miner per connection, each message a
single segment Cap'n Proto stream. The client is in the test file, and is
checked against the vectors of the
[specification](https://github.com/mutatrum/stratum-local) without a server.

- **Registration:** the response, target and job order, identity bounds,
  unique session extranonces, over TCP and websocket
- **Framing:** fragmented and coalesced messages, invalid segment tables
- **Job:** builds on the confirmed top, and its coinbase (height, reward,
  witness commitment, script size), merkle path and budgets
- **Shares answered:** low difficulty, stale job and target, time bounds
- **Shares dropped:** version mask, extranonce prefix, graffiti, outputs
- **Open coinbase:** reward split, dust, malformed outputs, weight and sigops
- **Blocks:** a mined block is the confirmed top, has the coinbase that the
  miner built, replaces the job of each miner, and is in the admin snapshot

Any network serves for all but the blocks, which need regtest. The coinbase is
either closed or open, so cover both by running against a node of each.

Expected failures, each a difference from the specification: a share before
registration closes the connection without its `invalid-session` response, and
job identifiers are of the session, not of the server.

```ini
[stratum_sl]
bind = 127.0.0.1:19038
connections = 16
minimum_difficulty = 0.00000001
payout_address = bcrt1q...   # closed
# graffiti_budget = 20       # open, with miner_outputs instead of the address
# miner_outputs = 2
```

```bash
pytest test_stratum_sl.py --stratum-sl-port=19038 --native-port=19081 \
  --admin-port=19080
```

### test_zmq.py — ZMQ

The bitcoind notifications (`hashblock`, `rawblock`, `hashtx`, `rawtx`,
`sequence`) of one ZMTP publisher. The tests speak ZMTP over a socket, so they
need no zmq library, and can send what one would not.

- **Handshake:** greeting, versions, mechanisms, socket types, ERROR reasons
- **Commands:** PING contexts, invalid commands and messages
- **Subscriptions:** prefixes, both dialects, cancel, the limit
- **Pool:** topics, sequences and bodies of tx arrivals (needs an open pool)
- **Blocks:** each topic of a mined block, and a reorganization through
  `submitblock` (regtest), or a real block (`--run-slow`)
- `getzmqnotifications` lists the publisher (needs the bitcoind credential)

```bash
pytest test_zmq.py --zmq-port=28332
pytest test_zmq.py --run-slow --subscription-timeout=3600 -k next_block
pytest test_zmq.py --zmq-port=19033 --stratum-sl-port=19038 \
  --native-port=19081 --bitcoind-rpc-port=19032
```

### test_admin.py — Admin

What the admin service adds to the native interface: the mining snapshot and
feed, metrics, and the log and event subscriptions. Covers targets and their
error reasons, media, filters (the previous mask, levels, per connection),
pushes and their stop, and the metrics as Prometheus text and as json (names,
histogram buckets, agreement of the two, counters that follow a block).

Expected failures, over websocket on the admin and native services: a bad
query value (as `?format=bogus`) is answered and the websocket then closed,
where a bad target keeps it, and the answer to a bad target names an empty
target.

Metrics tests need `[metrics] enable = true` and wait for snapshots, so a
small `diagnostics_seconds` shortens them. Mining tests need regtest with
stratum local.

```bash
pytest test_admin.py --admin-port=8080
pytest test_admin.py --admin-port=19080 --native-port=19081 \
  --stratum-sl-port=19038
```

### test_faucet.py — Faucet

With `[wallet] faucet_private_key` configured the native interface pays
claims from the unspent outputs of the key's address: `GET /v1/faucet` is its
balance and `POST /v1/faucet/<address>` pays the address and answers the hash
of the payment. The tests read the limits from `/v1/configuration` and the
funds from `/v1/faucet`, and expect each claim to be paid or refused as they
imply, so they run against any faucet, and skip without one.

- **Balance:** fields, the spendable amount as text and data
- **Invalid claims:** an invalid address and one of another network are 400
- **Claims:** a payment spends only outputs of the faucet, pays the amount
  and returns the change; refusals are `faucet_unfunded` (503),
  `faucet_cooldown` and `faucet_exhausted` (429) and count nothing
- **Concurrent claims:** no output is spent by two payments, and the amount
  paid within the day is that of the paid claims
- **Sequential claims:** each is paid while the payments before it are
  unconfirmed, from their change where no other output is left

A cooldown limits the one client the tests are to one paid claim, so the
concurrent and sequential payments need `faucet_cooldown_minutes = 0`, and
the cooldown tests a value above it. The limits are held in memory: a claim
paid by an earlier run counts until the server restarts.

With `--faucet-wallet`, a bitcoind wallet on regtest whose node is a peer of
the server, the tests also deposit to the faucet and mine: confirmed deposits
are spendable, a coinbase is immature, an unconfirmed deposit is reported and
not spent, and each payment is in the tx pool of bitcoind and in its next
block. Each run then extends the chain by three blocks.

```ini
[wallet]
faucet_private_key = cMahea7zqjxrtgAbB7LSGbcQUr1uX1ojuat9jZodMN87JcbXMTcA
faucet_cooldown_minutes = 0
faucet_daily_limit = 0
```

```bash
pytest test_faucet.py --native-port=8181
pytest test_faucet.py --native-port=18181 \
  --faucet-wallet=http://user:password@localhost:18443/wallet/name
```

### test_robustness_*.py — Misbehaving clients

These suites act as broken, slow or hostile clients against the
libbitcoin-network HTTP/websocket layer and the JSON-RPC streaming above it.
They do not check answers to valid requests. They check that misbehavior
stays contained.

| File | Layer |
|------|-------|
| `test_robustness_http.py` | HTTP framing and limits, on every HTTP service |
| `test_robustness_ws.py` | RFC 6455 frames, fragmentation, control frames, on every HTTP service |
| `test_robustness_native.py` | native targets, queries, large responses, websocket subscriptions |
| `test_robustness_esplora.py` | Esplora targets, broadcast bodies, large responses, websocket targets |
| `test_robustness_admin.py` | admin log and event subscriptions: hostile targets and filters, unread pushes |
| `test_robustness_electrum.py` | newline-delimited JSON-RPC (Electrum, Sparrow): malformed JSON, envelopes, handshake, volume |
| `test_robustness_bitcoind.py` | bitcoind JSON-RPC over HTTP/TCP, edge parameters, authorization, REST targets |
| `test_robustness_btcd.py` | authorization abuse, JSON-RPC 1.0 over websocket/HTTP, filters, notifications |
| `test_longrun.py` | heavy requests: cancellation, isolation, shutdown (`--bs-pid`, same host) |
| `robustness.py` | raw socket/HTTP/websocket client, canaries, server-side checks |

Each case passes only if the bad connection gets an error or a close within
5 s (unless the input is legitimately incomplete). The autouse `contained`
fixture then checks after every case:

- every service in `--robust-services` still answers a fresh, valid request
  (Electrum and Sparrow over TCP, btcd over websocket, the others over
  HTTP). A service that is not listed is skipped;
- no server-side socket on a service port is left in ESTABLISHED or
  CLOSE_WAIT (released connection slots). This check runs only on the same
  host;
- with `--bs-pid`, the process is alive and no thread stays pegged over two
  3 s windows. `--no-spin-check` turns the CPU check off.

Two cases check more than containment:

- `test_connect_and_close_releases_memory` (with `--bs-pid`): 300
  connections closed before a first request (before the protocol handshake)
  leave less than 64 MB behind (RssAnon, allocator reuse moves it in steps
  of a request buffer).
- `test_upgrade_host_and_origin_as_plain`: a websocket upgrade with an
  opaque or foreign origin, or a foreign or empty host, is refused where the
  same plain request is refused, and upgraded otherwise. A `host` and
  `origin` configured on a service (`origin = allowed.example:80`) exercise
  the refusals; the robustness hosts must then name a configured host (for
  example `--bitcoind-rpc-host=127.0.0.1`).

```bash
pytest test_robustness_*.py --btcd-username=robust --btcd-password=robust \
  --bs-pid=$(pidof bs) --robust-connections=32

pytest test_robustness_*.py test_longrun.py \
  --robust-services=native,esplora,admin,electrum,sparrow,bitcoind,btcd \
  --esplora-port=3000 --admin-port=8080 --sparrow-port=50003 \
  --btcd-username=robust --btcd-password=robust \
  --bitcoind-username=user --bitcoind-password=password \
  --bs-pid=$(pidof bs)
```

The full robustness run takes about 1 h 45 min. `test_longrun.py` runs
whole-set scans that occupy the server for minutes.

### perf.py — Performance

Not a pytest suite: a measurement of about 110 queries over native, Esplora,
bitcoind RPC and REST, btcd, Electrum, Sparrow, admin and stratum v1, to
disclose the performance change between two builds or configurations of a
mainnet node.

Most queries address historical data that does not change (block 900,000,
its transaction 1,000, the first SegWit block, and addresses with about 2,
230 and 68,000 transactions), in three tiers: `light`, `medium` and `heavy`
(a fifth of the samples). These are read again and again, so after their
first request they come from the page cache; the first request of each query
is recorded on its own. The `cold` tier reads raw blocks over five
interfaces, every sample a different random block of heights 600,000 to
890,000 (about 1–2 MB each, so the fixed cost of a request does not
dominate), so that each read is likely to come from disk; it is reported in
milliseconds per MB.

```bash
# on the node's host, twice per build, with the same options and label
python3 perf.py run --label bs-<old> --out old-1.json --bs-pid <pid> \
  --config /path/to/bs.cfg --store /path/to/store --esplora-port=3002 ...
python3 perf.py run --label bs-<old> --out old-2.json ...
# switch the node to the new build, then
python3 perf.py run --label bs-<new> --out new-1.json ...
python3 perf.py run --label bs-<new> --out new-2.json ...

python3 perf.py compare --base old-1.json old-2.json --new new-1.json new-2.json
python3 perf.py report old-1.json old-2.json new-1.json new-2.json -o perf.html
```

The host and port options are those of the pytest suites above. `--config`
reads the `[bitcoind]` and `[btcd]` credentials from the node's
configuration. `--bs-pid` adds the node's CPU time per request (from
`/proc`, less the idle rate measured first) and its resident memory.
`--store` records how much of the store is in the page cache at the start
(`fincore`).

| Phase | What it measures |
|---|---|
| latency | every query alone on one keep-alive connection per service, `--iterations` samples (default 60) in `--rounds` interleaved rounds after `--warmup` passes; the first warm-up request of each query is kept as its first request |
| cold | `--cold` blocks (default 20) per cold query, interleaved across services, from a `--seed` (default: the time) |
| throughput | per service, `--concurrency` clients (default 8) cycle its light queries for `--duration` seconds (default 20): requests per second, latency, CPU per request |

The runs of one build differ from each other by more than the samples within
a run do (by up to 20%, on brunella, for some queries), so `compare` takes
several runs per side. A query is marked `SLOWER` or `faster` only when the
median of the run medians moves by more than `--threshold` (default 10%) and
`--min-delta` (default 0.1 ms), every new run's median lies beyond every base
run's median, and the pooled samples differ at `--alpha` (default 0.001,
Mann-Whitney). With two runs per side, three same-build splittings of four
runs flagged at most one of 82 queries. `compare BASE NEW` with one run per
side works too, but then the noise between runs is not excluded. The CPU
change is shown, not judged: the node's background work makes it noisy.
Queries marked `~` follow the top or the tx pool and are not judged.
`--fail-on-regression` exits 1 when a query got slower, failed, or a
service's throughput dropped.

`report` draws the runs, oldest first, as one HTML page: per query, the
median with the 10th to 90th percentile of the following requests and the
first request of each run, on a shared log scale, the cold reads on their
own scale, and throughput per service. Consecutive runs with the same label
are one build, and each build is compared with the one before it by the rule
above.

A run takes about 5 minutes. Run every build on the same host, with the node
current and otherwise idle, and compare two runs of one build first to see
the noise of the host.

---|---|
| latency | every query alone on one keep-alive connection per service, `--iterations` samples (default 60) in `--rounds` interleaved rounds after `--warmup` passes |
| throughput | per service, `--concurrency` clients (default 8) cycle its light queries for `--duration` seconds (default 20): requests per second, latency, CPU per request |

`compare` reports the change of each query's median, the Mann-Whitney
p-value of the two sample sets, and the change of CPU per request. A query
is marked `SLOWER` or `faster` only when the change exceeds `--threshold`
(default 10%) and `--min-delta` (default 0.1 ms) at `--alpha` (default
0.001). The CPU change is shown, not judged: the node's background work
makes it noisy. Queries marked `~` follow the top
or the tx pool and are not judged. `--fail-on-regression` exits 1 when a
query got slower, failed, or a service's throughput dropped.

A run takes about 5 minutes (longer while the store is not in the page
cache: the first pass reads large blocks from disk). Run both builds on the same host, with the node
current and otherwise idle, one after the other; compare two runs of the same
build first to see the noise of the host.

---

## Electrum protocol versions

The suite adjusts its assertions to the version negotiated by
`server.version`.

| Method / behavior | v1.0 | v1.1 | v1.2 | v1.3 | v1.4 | v1.4.2 | v1.6 |
|---|:---:|:---:|:---:|:---:|:---:|:---:|:---:|
| **Server** | | | | | | | |
| `server.version` | ✅ | ✅ | ✅ | ✅ | ✅ ¹ | ✅ ¹ | ✅ ¹ |
| `server.banner` | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| `server.features` | — | — | ✅ | ✅ | ✅ | ✅ | ✅ |
| `server.ping` | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| `server.add_peer` | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| `server.donation_address` | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| `server.peers.subscribe` | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| **Block header** | | | | | | | |
| `blockchain.block.header` | — ² | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| `blockchain.block.header` with `cp_height` | — | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| → response keys `header`, `branch`, `root` | — | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| **Block headers** | | | | | | | |
| `blockchain.block.headers` | — | — | ✅ | ✅ | ✅ | ✅ | ✅ |
| → response key `hex` (concatenated) | — | — | ✅ | ✅ | ✅ | ✅ | — ³ |
| → response key `headers` (array) | — | — | — | — | — | — | ✅ ³ |
| `blockchain.block.headers` with `cp_height` | — | — | ✅ | ✅ | ✅ | ✅ | ✅ |
| **Headers subscribe** | | | | | | | |
| `blockchain.headers.subscribe` | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| → deserialized `{block_height, version, …}` | ✅ | ✅ | ✅ | — | — | — | — |
| → raw `{height, hex}` | — | — | — | ✅ | ✅ | ✅ | ✅ |
| **Fees** | | | | | | | |
| `blockchain.estimatefee` | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| `blockchain.relayfee` | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✗ ⁴ |
| **Script hash** | | | | | | | |
| `blockchain.scripthash.get_balance` | — ⁵ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| `blockchain.scripthash.get_history` | — ⁵ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| `blockchain.scripthash.get_mempool` | — ⁵ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| `blockchain.scripthash.listunspent` | — ⁵ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| `blockchain.scripthash.subscribe` | — ⁵ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| `blockchain.scripthash.unsubscribe` | — | — | — | — | ✅ | ✅ | ✅ |
| **Transactions** | | | | | | | |
| `blockchain.transaction.broadcast` | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| `blockchain.transaction.get` (raw) | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| `blockchain.transaction.get` (verbose) | — | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| `blockchain.transaction.get_merkle` | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| `blockchain.transaction.id_from_pos` | — | — | — | — | ✅ | ✅ | ✅ |
| **Pool** | | | | | | | |
| `mempool.get_fee_histogram` | — | — | ✅ | ✅ | ✅ | ✅ | ✅ |

✅ available · — not yet introduced · ✗ removed

¹ Since v1.4, `server.version` must be the first message. The module
fixture sends it before any test.
² v1.0 named it `blockchain.block.get_header`.
³ v1.6 replaced the concatenated `hex` with the `headers` array. The suite
accepts whichever key is present.
⁴ `blockchain.relayfee` was removed in v1.6 (use `server.features`
`fee_rate`). From 1.6 the suite expects any error (`bs` answers
`wrong_version`).
⁵ v1.0 used `blockchain.address.*`.

| Test | Condition | Expected |
|------|-----------|----------|
| `test_blockchain_headers_subscribe` | `< 1.3` | `block_height` and deserialized fields |
| `test_blockchain_headers_subscribe` | `>= 1.3` | `height` and 160-character `hex` |
| `test_blockchain_relayfee` | `< 1.6` | a positive float (BTC/kB) |
| `test_blockchain_relayfee` | `>= 1.6` | an error |
| `test_blockchain_block_headers*` | `< 1.6` | `hex` of `count × 160` characters |
| `test_blockchain_block_headers*` | `>= 1.6` | `headers`, each 160 characters |

### Known xfails

Expected outcomes against `bs`, listed so they are not taken for regressions:

| Test | `bs` answers | Reason |
|------|--------------|--------|
| `test_electrum.py::test_server_add_peer` | `method_not_found` | peer management is not served |
| `test_electrum.py::test_blockchain_block_headers_count_zero` | `bad_request` | `bs` refuses a count of zero, which the protocol does not prohibit |
| `test_electrum.py::test_blockchain_block_headers_cp_target_overflow` | `bad_request` | by design: the test sends a `cp_height` below the target |
| `test_electrum.py::test_blockchain_transaction_broadcast` | `daemon_error` | by design: the test broadcasts a 10 byte payload |
| `test_sparrow.py::test_block_stats_*` (2) | `method_not_found` | `blockchain.block.stats` is a stub |
| `test_btcd_rpc.py::test_authenticate_with_configured_credentials` | `107 unauthorized` | the test repeats `authenticate` on a connection the fixture authenticated, and `bs` refuses a repeated `authenticate` |

With `--bitcoind-auth` and a mainnet node at the top, the functional suites
(all but robustness and stratum) give no other xfail.

---

## Troubleshooting

**Connection refused.** The service is not bound or has `connections = 0`.
Check `bs --settings`.

**401 Unauthorized.** The service has a credential. See
[Credentials](#credentials).

**Timeouts.** Raise `--timeout`. Whole-set scans have their own
`--scan-timeout`.

**Cascading Electrum skips.** The suite's reader survives a timeout, so a
run of skips means the server closed the connection. Check the server log.
An unknown method is answered `-32601 method_not_found` and does not close
the connection.

**Skips against public servers.** Some servers (electrs in particular) do not
answer every method. The test skips.

**`ModuleNotFoundError: No module named 'utils'`.** Run pytest from the
`endpoints/` directory.

### Debug output

| Variable | Test file | Output |
|----------|-----------|--------|
| `ELECTRUM_DEBUG=1` | `test_electrum.py` | each JSON-RPC request and response, with elapsed time |
| `NATIVE_DEBUG=1` | `test_native.py` | each GET and its JSON response, with elapsed time |
| `BITCOIND_DEBUG=1` | `test_bitcoind_rpc.py` | each JSON-RPC request and response, with elapsed time |
| `BTCD_DEBUG=1` | `test_btcd_rpc.py` | each websocket request and response |
| `BTCD_TRIGGER_BLOCK` | `test_btcd_rpc.py` | command run to produce a block for `blockconnected` |
| `ELECTRUM_TRIGGER_HEADERS`, `ELECTRUM_TRIGGER_SCRIPTHASH` | `test_electrum_subscriptions.py` | command run to produce the event |

Use `-s` with a debug variable so pytest does not capture the output.

---

## Writing new tests

### Electrum

Electrum tests share one connection. Use `send_rpc()`: it skips on
connection errors, xfails on server errors, and discards stale responses.

```python
def test_new_electrum_method():
    result = send_rpc("some.method", [param1, param2])
    assert isinstance(result, dict)
    assert "expected_field" in result
```

For a version-dependent assertion, compare `negotiated_version`. For a method
that must be rejected, call `_rpc_raw()` and expect `ValueError`.

### Native REST

```python
def test_new_endpoint(native_config):
    data = get_json(native_config["base_url"], "new/endpoint")
    assert isinstance(data, dict)
    assert "expected_field" in data
```

### Fixtures

| Fixture | Scope | Provides |
|---------|-------|----------|
| `native_config` | session | `host`, `port`, `base_url` |
| `esplora_config` | session | Esplora host, port, base URL |
| `admin_config` | session | admin host and port |
| `bitcoind_rpc_config`, `bitcoind_rest_config` | session | URL, `auth`, timeout |
| `btcd_config` | session | host, port, credential |
| `electrum_config`, `sparrow_config` | session | host, port, protocol range, timeouts |
| `stratum_v1_config` | session | `host`, `port`, `worker`, `password`, `timeout` |
| `faucet_config` | session | `wallet` (the `--faucet-wallet` URL), `timeout` |
| `robust_env` | session | services, process and limits for the robustness suites |
| `node_log` | session | the `--log` path |

### Guidelines

1. Assert the behavior the specification requires, not only what `bs`
   returns today. A failing test is how a gap is found.
2. Use xfail for server errors that are correct by design, and skip for
   missing prerequisites (a service not bound, a height not reached).
3. Mark tests that need chain data with `requires_height`,
   `requires_current` or `requires_pool`, and tests that wait on real events
   with `slow`.
4. Use the shared data in `utils.ReferenceData`.

## Reference data

`utils.ReferenceData` (mainnet):

| Constant | Value | Description |
|----------|-------|-------------|
| `GENESIS_HEIGHT` | 0 | genesis height |
| `GENESIS_HASH` | `000000000019d668…` | genesis hash |
| `KNOWN_HEIGHT` | 9000 | test block height |
| `KNOWN_BLOCK_HASH` | `00000000415c7a0f…` | block 9000 |
| `KNOWN_TX_HASH` | `a5f71a0b4ccda01f…` | coinbase of block 9000 |
| `FIRST_TX_BLOCK_HEIGHT` | 170 | first block with a transfer |
| `EXAMPLE_SCRIPTHASH` | `6e8c6c7183154cae…` | script hash with confirmed activity |
| `SEGWIT_HEIGHT` | 481824 | first block enforcing SegWit |
| `SEGWIT_BLOCK_HASH` | `0000000000000000001c…` | block 481824 |
| `SEGWIT_TX_HASH_P2WPKH` | `dfcec48bb8491856…` | first native P2WPKH spend |
| `SEGWIT_TX_HASH_P2WPKH2` | `f91d0a8a78462bc5…` | second P2WPKH spend in block 481824 |
| `SEGWIT_TX_HASH_P2WSH` | `461e8a4aa0a0e75c…` | P2WSH output in block 481824 |

## Resources

- [pytest documentation](https://docs.pytest.org/)
- [libbitcoin-server configuration](../docs/configuration.md)
- [bitcoind RPC reference](https://developer.bitcoin.org/reference/rpc/)
- [bitcoind REST interface](https://github.com/bitcoin/bitcoin/blob/master/doc/REST-interface.md)
- [btcd JSON-RPC API](https://github.com/btcsuite/btcd/blob/master/docs/json_rpc_api.md)
- [Esplora HTTP API](https://github.com/Blockstream/esplora/blob/master/API.md)
- [Electrum protocol](https://electrum-protocol.readthedocs.io/)
- [Stratum v1 (Braiins)](https://braiins.com/stratum-v1/docs), [BIP310](https://github.com/bitcoin/bips/blob/master/bip-0310.mediawiki)

## License

These tests are part of libbitcoin-server and are licensed under the GNU
Affero General Public License v3.0.
