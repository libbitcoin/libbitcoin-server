#!/usr/bin/env python3
"""
Performance suite for the libbitcoin-server client interfaces.

Measures a fixed set of queries on every interface against a running node,
so that two runs (two binaries, two configurations) can be compared and their
performance changes disclosed.

    python3 perf.py run --label bs-68e77b8f --out base.json [options]
    python3 perf.py run --label bs-c3f22156 --out new.json  [options]
    python3 perf.py compare base.json new.json

The queries address fixed historical mainnet data (blocks, transactions and
addresses of known size), so their results do not change between runs. The
few queries whose answer follows the top or the tx pool are marked volatile
and are reported but not judged.

Two phases:

latency     each query alone, on one persistent connection per interface,
            in interleaved rounds (round robin over all queries), so drift
            of the host spreads over all queries instead of a few.
throughput  per interface, concurrent clients cycle its light and medium
            queries for a fixed time: requests per second and latency.

With --bs-pid (the suite runs on the node's host) each query also records the
node's CPU time per request, from /proc, less the idle rate measured first.

compare reports, per query, the change of the median and a Mann-Whitney U
test of the two sample sets. A change is reported only when it exceeds the
threshold (relative and absolute) and is significant. CPU per request is
shown for information only: the node's background work makes it noisy.
"""

import argparse
import base64
import hashlib
import http.client
import json
import math
import os
import platform
import random
import socket
import statistics
import sys
import threading
import time
from dataclasses import dataclass, field
from typing import Callable, Dict, List, Optional

from utils import ReferenceData

LARGE_HEIGHT = 900000
LARGE_POSITION = 1000
SMALL_ADDRESS = "1Q2TWHE3GMdB6BZKafqwxXtWAWgFt5Jvm3"
MEDIUM_ADDRESS = ReferenceData.EXAMPLE_ADDRESS
HEAVY_ADDRESS = "1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa"
TIER_SHARE = {"light": 1.0, "medium": 1.0, "heavy": 0.2}
COLD_RANGE = (600000, 890000)
COLD_QUERIES = ("native/block_raw_cold", "esplora/block_raw_cold",
                "bitcoind_rest/block_bin_cold", "bitcoind_rpc/getblock_0_cold",
                "btcd/getblock_raw_cold")
TICKS = os.sysconf("SC_CLK_TCK") if hasattr(os, "sysconf") else 100


# ─── Addresses ───────────────────────────────────────────────────────────────

_B58 = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz"


def p2pkh_script(address: str) -> bytes:
    number = 0
    for char in address:
        number = number * 58 + _B58.index(char)
    raw = number.to_bytes(25, "big")
    if hashlib.sha256(hashlib.sha256(raw[:21]).digest()).digest()[:4] != \
            raw[21:]:
        raise ValueError(f"bad checksum: {address}")
    return bytes.fromhex("76a914") + raw[1:21] + bytes.fromhex("88ac")


def script_hash(address: str) -> str:
    """Output script sha256 in display (reversed) order, as native and
    electrum take it."""
    return hashlib.sha256(p2pkh_script(address)).digest()[::-1].hex()


# ─── Clients ─────────────────────────────────────────────────────────────────

class ServerError(Exception):
    pass


class Http:
    """Keep-alive HTTP/1.1 client of one interface (http.client: requests
    adds about a millisecond per request, the size of the light queries)."""

    def __init__(self, base: str, timeout: float, auth=None,
                 accept: Optional[str] = None):
        host, port = base.split("//", 1)[1].rsplit(":", 1)
        self.target = (host, int(port), timeout)
        self.connection: Optional[http.client.HTTPConnection] = None
        self.headers = {}
        if auth:
            token = base64.b64encode(":".join(auth).encode()).decode()
            self.headers["Authorization"] = f"Basic {token}"
        if accept:
            self.headers["Accept"] = accept
        self._connect()

    def _connect(self):
        host, port, timeout = self.target
        self.connection = http.client.HTTPConnection(host, port,
                                                     timeout=timeout)
        self.connection.connect()
        self.connection.sock.setsockopt(socket.IPPROTO_TCP,
                                        socket.TCP_NODELAY, 1)

    def _request(self, method: str, path: str, body: bytes = None) -> bytes:
        headers = dict(self.headers)
        if body is not None:
            headers["Content-Type"] = "application/json"
        if self.connection is None:
            self._connect()
        try:
            self.connection.request(method, path, body=body, headers=headers)
            response = self.connection.getresponse()
            content = response.read()
        except Exception:
            self.close()
            raise
        if response.will_close:
            self.close()
        if response.status != 200:
            raise ServerError(f"HTTP {response.status}")
        return content

    def get(self, path: str) -> int:
        return len(self._request("GET", path))

    def json(self, path: str):
        return json.loads(self._request("GET", path))

    def text(self, path: str) -> str:
        return self._request("GET", path).decode().strip()

    def rpc(self, method: str, params: list) -> int:
        body = self._request("POST", "/", json.dumps(
            {"jsonrpc": "2.0", "id": 1, "method": method,
             "params": params}).encode())
        error = json.loads(body).get("error")
        if error:
            raise ServerError(str(error)[:120])
        return len(body)

    def close(self):
        if self.connection is not None:
            self.connection.close()
            self.connection = None


class LineRpc:
    """Newline delimited JSON-RPC over TCP (electrum, sparrow, stratum)."""

    def __init__(self, host: str, port: int, timeout: float):
        self.timeout = timeout
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.buffer = b""
        self.next_id = 1

    def _line(self, deadline: float) -> bytes:
        while b"\n" not in self.buffer:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError("no response")
            self.sock.settimeout(remaining)
            chunk = self.sock.recv(1 << 20)
            if not chunk:
                raise ConnectionError("closed by server")
            self.buffer += chunk
        line, self.buffer = self.buffer.split(b"\n", 1)
        return line

    def call(self, method: str, params: list, version: bool = True):
        request_id = self.next_id
        self.next_id += 1
        request = {"id": request_id, "method": method, "params": params}
        if version:
            request["jsonrpc"] = "2.0"
        self.sock.sendall(json.dumps(request).encode() + b"\n")
        deadline = time.monotonic() + self.timeout
        while True:
            line = self._line(deadline)
            message = json.loads(line)
            if message.get("id") == request_id:
                if message.get("error"):
                    raise ServerError(str(message["error"])[:120])
                return message.get("result"), len(line)

    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass


class Electrum(LineRpc):
    def __init__(self, host: str, port: int, timeout: float, protocol: str):
        super().__init__(host, port, timeout)
        self.call("server.version", ["bs-perf", protocol])

    def size(self, method: str, params: list) -> int:
        return self.call(method, params)[1]


class Btcd:
    """btcd websocket JSON-RPC 1.0, authenticated.

    A minimal RFC 6455 client: websocket-client reassembles a fragmented
    message about thirty times slower than the server sends it (900 ms
    against 28 ms for a 3.8 MB block), which would hide the server's time.
    """

    def __init__(self, host: str, port: int, timeout: float, auth):
        self.timeout = timeout
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        key = base64.b64encode(os.urandom(16)).decode()
        self.sock.sendall(
            f"GET / HTTP/1.1\r\nHost: {host}:{port}\r\n"
            "Upgrade: websocket\r\nConnection: Upgrade\r\n"
            f"Sec-WebSocket-Key: {key}\r\n"
            "Sec-WebSocket-Version: 13\r\n\r\n".encode())
        self.buffer = b""
        while b"\r\n\r\n" not in self.buffer:
            self._fill()
        head, self.buffer = self.buffer.split(b"\r\n\r\n", 1)
        if b" 101 " not in head.split(b"\r\n", 1)[0]:
            raise ServerError(head.split(b"\r\n", 1)[0].decode()[:120])
        self.next_id = 1
        if auth:
            self.call("authenticate", list(auth))

    def _fill(self):
        chunk = self.sock.recv(1 << 22)
        if not chunk:
            raise ConnectionError("closed by server")
        self.buffer += chunk

    def _need(self, size: int):
        while len(self.buffer) < size:
            self._fill()

    def _send(self, payload: bytes):
        mask = os.urandom(4)
        size = len(payload)
        if size < 126:
            head = bytes([0x81, 0x80 | size])
        elif size < 65536:
            head = bytes([0x81, 0x80 | 126]) + size.to_bytes(2, "big")
        else:
            head = bytes([0x81, 0x80 | 127]) + size.to_bytes(8, "big")
        key = (mask * (size // 4 + 1))[:size]
        masked = (int.from_bytes(payload, "big") ^
                  int.from_bytes(key, "big")).to_bytes(size, "big")
        self.sock.sendall(head + mask + masked)

    def _message(self) -> bytes:
        parts = []
        while True:
            self._need(2)
            first, length = self.buffer[0], self.buffer[1] & 0x7f
            offset = 2
            if length == 126:
                self._need(4)
                length = int.from_bytes(self.buffer[2:4], "big")
                offset = 4
            elif length == 127:
                self._need(10)
                length = int.from_bytes(self.buffer[2:10], "big")
                offset = 10
            self._need(offset + length)
            payload = self.buffer[offset:offset + length]
            self.buffer = self.buffer[offset + length:]
            opcode = first & 0x0f
            if opcode == 0x8:
                raise ConnectionError("closed by server")
            if opcode in (0x9, 0xa):
                continue
            parts.append(payload)
            if first & 0x80:
                return b"".join(parts)

    def call(self, method: str, params: list) -> int:
        request_id = self.next_id
        self.next_id += 1
        self._send(json.dumps({"jsonrpc": "1.0", "id": request_id,
                               "method": method, "params": params}).encode())
        while True:
            text = self._message()
            message = json.loads(text)
            if message.get("id") == request_id:
                if message.get("error"):
                    raise ServerError(str(message["error"])[:120])
                return len(text)

    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass


# ─── Queries ─────────────────────────────────────────────────────────────────

@dataclass
class Query:
    service: str
    name: str
    tier: str
    run: Callable[[object], int]
    volatile: bool = False

    @property
    def key(self) -> str:
        return f"{self.service}/{self.name}"


@dataclass
class Fixed:
    """Reference values resolved from the node before the measurement."""
    large_hash: str = ""
    large_tx: str = ""
    utxo_tx: str = ""
    utxo_index: int = 0
    # Per cold query, the blocks it reads: (height, hash), each read once.
    cold: Dict[str, list] = field(default_factory=dict)


def queries(fixed: Fixed) -> List[Query]:
    big = LARGE_HEIGHT
    big_hash = fixed.large_hash
    big_tx = fixed.large_tx
    segwit_tx = ReferenceData.SEGWIT_TX_HASH_P2WPKH
    first_tx = ReferenceData.FIRST_TX_HASH
    known_hash = ReferenceData.KNOWN_BLOCK_HASH
    small_n, medium_n, heavy_n = (script_hash(a) for a in
        (SMALL_ADDRESS, MEDIUM_ADDRESS, HEAVY_ADDRESS))
    small_e, medium_e, heavy_e = small_n, medium_n, heavy_n
    items: List[Query] = []

    def add(service, name, tier, run, volatile=False):
        items.append(Query(service, name, tier, run, volatile))

    # native
    def native(name, tier, path, volatile=False, fmt="json"):
        separator = "&" if "?" in path else "?"
        add("native", name, tier,
            lambda c, p=f"{path}{separator}format={fmt}": c.get(p), volatile)

    native("top", "light", "/v1/top", volatile=True)
    native("block_header_by_hash", "light",
           f"/v1/block/hash/{known_hash}/header")
    native("block_header_context", "light",
           f"/v1/block/confirmed/{big}/header/context")
    native("block_filter", "light",
           f"/v1/block/hash/{known_hash}/filter/0")
    native("block_txs_hashes", "medium", f"/v1/block/confirmed/{big}/txs")
    native("block_details", "medium", f"/v1/block/confirmed/{big}/details")
    native("block_raw", "medium", f"/v1/block/confirmed/{big}", fmt="data")
    native("block_json", "heavy", f"/v1/block/confirmed/{big}")
    native("block_txs_details", "heavy",
           f"/v1/block/confirmed/{big}/txs/details")
    native("tx", "light", f"/v1/tx/{big_tx}")
    native("tx_details", "light", f"/v1/tx/{big_tx}/details")
    native("tx_header", "light", f"/v1/tx/{segwit_tx}/header")
    native("tx_by_position", "light",
           f"/v1/block/confirmed/{big}/tx/{LARGE_POSITION}")
    native("input_witness", "light", f"/v1/input/{segwit_tx}/0/witness")
    native("output_spenders", "light", f"/v1/output/{first_tx}/0/spenders")
    native("address_small_balance", "light",
           f"/v1/address/{small_n}/balance")
    native("address_medium_balance", "medium",
           f"/v1/address/{medium_n}/balance")
    native("address_medium", "medium", f"/v1/address/{medium_n}")
    native("address_heavy_balance", "heavy",
           f"/v1/address/{heavy_n}/balance")

    # esplora
    def esplora(name, tier, path, volatile=False):
        add("esplora", name, tier, lambda c, p=path: c.get(p), volatile)

    esplora("tip_height", "light", "/blocks/tip/height", volatile=True)
    esplora("block_height", "light", f"/block-height/{big}")
    esplora("block", "light", f"/block/{big_hash}")
    esplora("block_header", "light", f"/block/{big_hash}/header")
    esplora("block_status", "light", f"/block/{big_hash}/status")
    esplora("block_txids", "medium", f"/block/{big_hash}/txids")
    esplora("block_txs_page", "medium", f"/block/{big_hash}/txs/0")
    esplora("block_raw", "medium", f"/block/{big_hash}/raw")
    esplora("tx", "light", f"/tx/{big_tx}")
    esplora("tx_hex", "light", f"/tx/{big_tx}/hex")
    esplora("tx_status", "light", f"/tx/{big_tx}/status")
    esplora("tx_outspends", "light", f"/tx/{first_tx}/outspends")
    esplora("tx_merkle_proof", "medium", f"/tx/{big_tx}/merkle-proof")
    esplora("address_small", "light", f"/address/{SMALL_ADDRESS}")
    esplora("address_medium", "medium", f"/address/{MEDIUM_ADDRESS}")
    esplora("address_medium_txs", "medium",
            f"/address/{MEDIUM_ADDRESS}/txs/chain")
    esplora("address_medium_utxo", "medium",
            f"/address/{MEDIUM_ADDRESS}/utxo")
    esplora("address_heavy", "heavy", f"/address/{HEAVY_ADDRESS}")
    esplora("fee_estimates", "light", "/fee-estimates", volatile=True)
    esplora("mempool", "light", "/mempool", volatile=True)

    # bitcoind JSON-RPC
    def rpc(name, tier, method, params, volatile=False):
        add("bitcoind_rpc", name, tier,
            lambda c, m=method, p=params: c.rpc(m, p), volatile)

    rpc("getblockcount", "light", "getblockcount", [], volatile=True)
    rpc("getbestblockhash", "light", "getbestblockhash", [], volatile=True)
    rpc("getblockchaininfo", "light", "getblockchaininfo", [], volatile=True)
    rpc("getblockhash", "light", "getblockhash", [big])
    rpc("getblockheader", "light", "getblockheader", [big_hash, True])
    rpc("getblock_0", "medium", "getblock", [big_hash, 0])
    rpc("getblock_1", "medium", "getblock", [big_hash, 1])
    rpc("getblock_2", "heavy", "getblock", [big_hash, 2])
    rpc("getblockstats", "medium", "getblockstats", [big])
    rpc("getblockfilter", "light", "getblockfilter", [big_hash, "basic"])
    rpc("getrawtransaction", "light", "getrawtransaction", [big_tx, False])
    rpc("getrawtransaction_verbose", "light", "getrawtransaction",
        [big_tx, True])
    rpc("gettxout", "light", "gettxout", [fixed.utxo_tx, fixed.utxo_index])
    rpc("getdifficulty", "light", "getdifficulty", [], volatile=True)

    # bitcoind REST
    def rest(name, tier, path):
        add("bitcoind_rest", name, tier, lambda c, p=path: c.get(p))

    rest("chaininfo", "light", "/rest/chaininfo.json")
    rest("blockhashbyheight", "light", f"/rest/blockhashbyheight/{big}.json")
    rest("headers_2000", "medium", f"/rest/headers/2000/{big_hash}.bin")
    rest("block_bin", "medium", f"/rest/block/{big_hash}.bin")
    rest("block_notxdetails", "medium",
         f"/rest/block/notxdetails/{big_hash}.json")
    rest("block_json", "heavy", f"/rest/block/{big_hash}.json")
    rest("blockfilter", "light", f"/rest/blockfilter/basic/{big_hash}.bin")
    rest("spenttxouts", "heavy", f"/rest/spenttxouts/{big_hash}.json")
    rest("tx", "light", f"/rest/tx/{big_tx}.json")

    # btcd websocket
    def btcd(name, tier, method, params, volatile=False):
        add("btcd", name, tier,
            lambda c, m=method, p=params: c.call(m, p), volatile)

    btcd("getblockcount", "light", "getblockcount", [], volatile=True)
    btcd("getbestblock", "light", "getbestblock", [], volatile=True)
    btcd("getblockhash", "light", "getblockhash", [big])
    btcd("getblockheader", "light", "getblockheader", [big_hash, True])
    btcd("getblock_raw", "medium", "getblock", [big_hash, False])
    btcd("getblock_verbose", "medium", "getblock", [big_hash, True])
    btcd("getrawtransaction", "light", "getrawtransaction", [big_tx, 0])
    btcd("getrawtransaction_verbose", "light", "getrawtransaction",
         [big_tx, 1])

    # electrum and sparrow (sparrow serves the electrum methods too)
    for service in ("electrum", "sparrow"):
        def ecall(name, tier, method, params, volatile=False, s=service):
            add(s, name, tier,
                lambda c, m=method, p=params: c.size(m, p), volatile)

        ecall("server.ping", "light", "server.ping", [])
        ecall("block.header", "light", "blockchain.block.header", [big])
        ecall("block.header_proof", "light", "blockchain.block.header",
              [big - 100, big])
        ecall("block.headers_2016", "medium", "blockchain.block.headers",
              [big - 2016, 2016])
        ecall("transaction.get", "light", "blockchain.transaction.get",
              [big_tx])
        ecall("transaction.get_verbose", "light",
              "blockchain.transaction.get", [big_tx, True])
        ecall("transaction.get_merkle", "medium",
              "blockchain.transaction.get_merkle", [big_tx, big])
        ecall("transaction.id_from_pos", "medium",
              "blockchain.transaction.id_from_pos",
              [big, LARGE_POSITION, True])
        ecall("scripthash.balance_small", "light",
              "blockchain.scripthash.get_balance", [small_e])
        ecall("scripthash.balance_medium", "medium",
              "blockchain.scripthash.get_balance", [medium_e])
        ecall("scripthash.history_medium", "medium",
              "blockchain.scripthash.get_history", [medium_e])
        ecall("scripthash.listunspent_medium", "medium",
              "blockchain.scripthash.listunspent", [medium_e])
        ecall("scripthash.balance_heavy", "heavy",
              "blockchain.scripthash.get_balance", [heavy_e])
        ecall("scripthash.history_heavy", "heavy",
              "blockchain.scripthash.get_history", [heavy_e])
        ecall("estimatefee", "light", "blockchain.estimatefee", [6],
              volatile=True)
        ecall("fee_histogram", "light", "mempool.get_fee_histogram", [],
              volatile=True)

    # cold: every sample reads a different random historical block, which
    # the page cache is unlikely to hold; samples are in ms per MB.
    def cold(key, run):
        service, name = key.split("/", 1)
        targets = iter(fixed.cold.get(key, []))
        add(service, name, "cold",
            lambda c, t=targets, f=run: f(c, next(t)[1]))

    cold("native/block_raw_cold",
         lambda c, h: c.get(f"/v1/block/hash/{h}?format=data"))
    cold("esplora/block_raw_cold", lambda c, h: c.get(f"/block/{h}/raw"))
    cold("bitcoind_rest/block_bin_cold",
         lambda c, h: c.get(f"/rest/block/{h}.bin"))
    cold("bitcoind_rpc/getblock_0_cold", lambda c, h: c.rpc("getblock", [h, 0]))
    cold("btcd/getblock_raw_cold", lambda c, h: c.call("getblock", [h, False]))

    # admin
    add("admin", "metrics", "light", lambda c: c.get("/v1/metrics"),
        volatile=True)

    # stratum v1: a miner's session opening, one connection per sample
    add("stratum_v1", "connect_subscribe_authorize", "light",
        lambda c: c.open(), volatile=True)

    return items


class StratumOpener:
    """Times a miner's opening: connect, mining.subscribe, mining.authorize."""

    def __init__(self, host, port, timeout, worker, password):
        self.target = (host, port, timeout)
        self.worker = worker
        self.password = password

    def open(self) -> int:
        client = LineRpc(*self.target)
        try:
            _, first = client.call("mining.subscribe", ["bs-perf/1.0"],
                                   version=False)
            result, second = client.call("mining.authorize",
                                         [self.worker, self.password],
                                         version=False)
            if result is not True:
                raise ServerError(f"authorize: {result}")
            return first + second
        finally:
            client.close()

    def close(self):
        pass


# ─── Targets ─────────────────────────────────────────────────────────────────

def read_credentials(path: Optional[str]) -> Dict[str, tuple]:
    """credential = user:password per [section] of a bs configuration."""
    found: Dict[str, tuple] = {}
    if not path:
        return found
    section = None
    with open(path) as config:
        for raw in config:
            line = raw.split("#", 1)[0].strip()
            if line.startswith("[") and line.endswith("]"):
                section = line[1:-1].strip()
            elif "=" in line and section:
                name, value = (part.strip() for part in line.split("=", 1))
                if name == "credential" and ":" in value:
                    found[section] = tuple(value.split(":", 1))
    return found


def factories(args) -> Dict[str, Callable[[], object]]:
    credentials = read_credentials(args.config)
    bitcoind = credentials.get("bitcoind") or (
        (args.bitcoind_username, args.bitcoind_password or "")
        if args.bitcoind_username else None)
    btcd = credentials.get("btcd") or (
        (args.btcd_username, args.btcd_password or "")
        if args.btcd_username else None)
    t = args.timeout
    return {
        "native": lambda: Http(
            f"http://{args.native_host}:{args.native_port}", t),
        "esplora": lambda: Http(
            f"http://{args.esplora_host}:{args.esplora_port}", t),
        "bitcoind_rpc": lambda: Http(
            f"http://{args.bitcoind_rpc_host}:{args.bitcoind_rpc_port}", t,
            auth=bitcoind),
        "bitcoind_rest": lambda: Http(
            f"http://{args.bitcoind_rest_host}:{args.bitcoind_rest_port}", t,
            auth=bitcoind),
        "btcd": lambda: Btcd(args.btcd_host, int(args.btcd_port), t, btcd),
        "electrum": lambda: Electrum(args.electrum_host,
            int(args.electrum_port), t, args.electrum_protocol),
        "sparrow": lambda: Electrum(args.sparrow_host,
            int(args.sparrow_port), t, args.electrum_protocol),
        "admin": lambda: Http(
            f"http://{args.admin_host}:{args.admin_port}", t,
            accept="text/plain"),
        "stratum_v1": lambda: StratumOpener(args.stratum_v1_host,
            int(args.stratum_v1_port), t, args.stratum_v1_worker,
            args.stratum_v1_password),
    }


def resolve(args) -> Fixed:
    """Reads the fixed reference values from the node (not timed)."""
    native = Http(f"http://{args.native_host}:{args.native_port}",
                  args.timeout)
    esplora = Http(f"http://{args.esplora_host}:{args.esplora_port}",
                   args.timeout)
    fixed = Fixed()
    header = native.json(f"/v1/block/confirmed/{LARGE_HEIGHT}/header"
                         "?format=json")
    header = header[0] if isinstance(header, list) else header
    fixed.large_hash = header["hash"]
    fixed.large_tx = esplora.text(
        f"/block/{fixed.large_hash}/txid/{LARGE_POSITION}")
    utxo = esplora.json(f"/address/{MEDIUM_ADDRESS}/utxo")
    utxo = min(utxo, key=lambda u: (u["status"]["block_height"], u["txid"],
                                    u["vout"]))
    fixed.utxo_tx, fixed.utxo_index = utxo["txid"], utxo["vout"]

    # Header lookups only touch the header table, not the block bodies.
    wanted = [k for k in COLD_QUERIES if k.split("/", 1)[0] in args.cold_services]
    heights = random.Random(args.seed).sample(range(*COLD_RANGE),
                                              args.cold * len(wanted))
    for index, key in enumerate(wanted):
        targets = []
        for height in heights[index * args.cold:(index + 1) * args.cold]:
            header = native.json(f"/v1/block/confirmed/{height}/header"
                                 "?format=json")
            header = header[0] if isinstance(header, list) else header
            targets.append((height, header["hash"]))
        fixed.cold[key] = targets
    native.close()
    esplora.close()
    return fixed


# ─── Node CPU ────────────────────────────────────────────────────────────────

def store_residency(path: Optional[str]) -> Optional[dict]:
    """Bytes of the store in the page cache (fincore), before the run."""
    if not path:
        return None
    import glob
    import subprocess
    files = sorted(glob.glob(os.path.join(path, "*.data")) +
                   glob.glob(os.path.join(path, "*.head")))
    if not files:
        return None
    try:
        output = subprocess.run(["fincore", "--bytes", "--noheadings",
                                 "--raw", "-o", "RES,SIZE"] + files,
                                capture_output=True, text=True,
                                check=True).stdout
    except (OSError, subprocess.CalledProcessError):
        return None
    resident = size = 0
    for line in output.splitlines():
        fields = line.split()
        if len(fields) == 2:
            resident += int(fields[0])
            size += int(fields[1])
    return {"resident": resident, "size": size}


class NodeCpu:
    def __init__(self, pid: Optional[int]):
        self.pid = pid
        self.idle_rate = 0.0

    def seconds(self) -> Optional[float]:
        if not self.pid:
            return None
        with open(f"/proc/{self.pid}/stat") as stat:
            fields = stat.read().rsplit(")", 1)[1].split()
        return (int(fields[11]) + int(fields[12])) / TICKS

    def rss_mb(self) -> Optional[float]:
        if not self.pid:
            return None
        with open(f"/proc/{self.pid}/status") as status:
            for line in status:
                if line.startswith("VmRSS:"):
                    return int(line.split()[1]) / 1024
        return None

    def calibrate(self, span: float):
        if not self.pid:
            return
        start, wall = self.seconds(), time.monotonic()
        time.sleep(span)
        self.idle_rate = (self.seconds() - start) / (time.monotonic() - wall)


# ─── Statistics ──────────────────────────────────────────────────────────────

def percentile(sorted_values: List[float], share: float) -> float:
    if not sorted_values:
        return float("nan")
    rank = share * (len(sorted_values) - 1)
    low = math.floor(rank)
    high = min(low + 1, len(sorted_values) - 1)
    return sorted_values[low] + (sorted_values[high] - sorted_values[low]) * \
        (rank - low)


def summary(samples: List[float]) -> dict:
    ordered = sorted(samples)
    return {
        "n": len(ordered),
        "min": ordered[0] if ordered else None,
        "p50": percentile(ordered, 0.5),
        "p90": percentile(ordered, 0.9),
        "p99": percentile(ordered, 0.99),
        "max": ordered[-1] if ordered else None,
        "mean": statistics.fmean(ordered) if ordered else None,
    }


def mann_whitney(a: List[float], b: List[float]) -> float:
    """Two-sided p-value, normal approximation with tie correction."""
    n1, n2 = len(a), len(b)
    if n1 < 3 or n2 < 3:
        return 1.0
    pooled = sorted([(v, 0) for v in a] + [(v, 1) for v in b])
    ranks = [0.0] * len(pooled)
    ties = 0.0
    i = 0
    while i < len(pooled):
        j = i
        while j + 1 < len(pooled) and pooled[j + 1][0] == pooled[i][0]:
            j += 1
        for k in range(i, j + 1):
            ranks[k] = (i + j) / 2 + 1
        count = j - i + 1
        ties += count ** 3 - count
        i = j + 1
    r1 = sum(r for r, (_, group) in zip(ranks, pooled) if group == 0)
    u = r1 - n1 * (n1 + 1) / 2
    n = n1 + n2
    sigma = math.sqrt(n1 * n2 / 12 * ((n + 1) - ties / (n * (n - 1))))
    if sigma == 0:
        return 1.0
    z = (abs(u - n1 * n2 / 2) - 0.5) / sigma
    return math.erfc(max(z, 0) / math.sqrt(2))


# ─── Run ─────────────────────────────────────────────────────────────────────

@dataclass
class Record:
    query: Query
    samples: List[float] = field(default_factory=list)
    bytes: int = 0
    errors: int = 0
    first_error: str = ""
    cpu: float = 0.0
    wall: float = 0.0
    first: Optional[float] = None
    sizes: List[int] = field(default_factory=list)
    raw: List[float] = field(default_factory=list)


def measure(record: Record, client, count: int, cpu: NodeCpu):
    start_cpu = cpu.seconds()
    start_wall = time.monotonic()
    for _ in range(count):
        begin = time.perf_counter()
        try:
            record.bytes = record.query.run(client)
        except Exception as error:
            record.errors += 1
            record.first_error = record.first_error or \
                f"{type(error).__name__}: {error}"[:160]
            raise
        record.samples.append((time.perf_counter() - begin) * 1000)
    if start_cpu is not None:
        wall = time.monotonic() - start_wall
        record.cpu += cpu.seconds() - start_cpu - cpu.idle_rate * wall
        record.wall += wall


def latency_phase(args, catalog: List[Query], cpu: NodeCpu) -> Dict[str, Record]:
    makers = factories(args)
    clients: Dict[str, object] = {}
    records = {q.key: Record(q) for q in catalog}
    dead: set = set()

    def client_of(service):
        if service not in clients:
            clients[service] = makers[service]()
        return clients[service]

    def reconnect(service):
        old = clients.pop(service, None)
        if old is not None:
            old.close()

    # Warm-up: every query once per warm-up round; failing queries are
    # reported and left out of the measurement. The first request of each
    # query is timed on its own: it is the only one that may read the store
    # from disk (cold) rather than from the page cache.
    warm = [q for q in catalog if q.tier != "cold"]
    for _ in range(max(1, args.warmup)):
        for query in warm:
            if query.key in dead:
                continue
            try:
                client = client_of(query.service)
                begin = time.perf_counter()
                query.run(client)
                if records[query.key].first is None:
                    records[query.key].first = \
                        (time.perf_counter() - begin) * 1000
            except Exception as error:
                dead.add(query.key)
                records[query.key].errors += 1
                records[query.key].first_error = \
                    f"{type(error).__name__}: {error}"[:160]
                reconnect(query.service)

    for index in range(args.rounds):
        for query in warm:
            if query.key in dead:
                continue
            share = max(1, round(args.iterations * TIER_SHARE[query.tier]
                                 / args.rounds))
            try:
                measure(records[query.key], client_of(query.service), share,
                        cpu)
            except Exception:
                reconnect(query.service)
        print(f"  round {index + 1}/{args.rounds} done", file=sys.stderr,
              flush=True)

    # Cold reads, interleaved across services; each sample a fresh block.
    cold = [q for q in catalog if q.tier == "cold"]
    for _ in range(args.cold):
        for query in cold:
            if query.key in dead:
                continue
            record = records[query.key]
            try:
                client = client_of(query.service)
                begin = time.perf_counter()
                size = query.run(client)
                elapsed = (time.perf_counter() - begin) * 1000
            except Exception as error:
                dead.add(query.key)
                record.errors += 1
                record.first_error = f"{type(error).__name__}: {error}"[:160]
                reconnect(query.service)
                continue
            record.bytes = size
            record.sizes.append(size)
            record.raw.append(elapsed)
            record.samples.append(elapsed / (size / 1e6))
    if cold:
        print("  cold reads done", file=sys.stderr, flush=True)

    for client in clients.values():
        client.close()
    return records


def throughput_phase(args, catalog: List[Query], cpu: NodeCpu,
                     dead: set) -> Dict[str, dict]:
    makers = factories(args)
    results: Dict[str, dict] = {}
    services = [s for s in dict.fromkeys(q.service for q in catalog)
                if s not in ("stratum_v1", "admin")]
    for service in services:
        mix = [q for q in catalog if q.service == service
               and q.tier == "light" and q.key not in dead]
        if not mix:
            continue
        stop = threading.Event()
        lock = threading.Lock()
        latencies: List[float] = []
        failures = [0, ""]

        def worker(offset: int):
            local: List[float] = []
            try:
                client = makers[service]()
            except Exception as error:
                with lock:
                    failures[0] += 1
                    failures[1] = failures[1] or str(error)[:160]
                return
            position = offset
            while not stop.is_set():
                query = mix[position % len(mix)]
                position += 1
                begin = time.perf_counter()
                try:
                    query.run(client)
                    local.append((time.perf_counter() - begin) * 1000)
                except Exception as error:
                    with lock:
                        failures[0] += 1
                        failures[1] = failures[1] or \
                            f"{query.name}: {error}"[:160]
                    client.close()
                    try:
                        client = makers[service]()
                    except Exception:
                        return
            client.close()
            with lock:
                latencies.extend(local)

        threads = [threading.Thread(target=worker, args=(i,))
                   for i in range(args.concurrency)]
        start_cpu = cpu.seconds()
        start = time.monotonic()
        for thread in threads:
            thread.start()
        time.sleep(args.duration)
        stop.set()
        for thread in threads:
            thread.join(args.timeout + 5)
        wall = time.monotonic() - start
        entry = {"requests": len(latencies), "seconds": wall,
                 "rate": len(latencies) / wall, "errors": failures[0],
                 "first_error": failures[1],
                 "latency": summary(latencies) if latencies else None,
                 "queries": [q.name for q in mix]}
        if start_cpu is not None and latencies:
            used = cpu.seconds() - start_cpu - cpu.idle_rate * wall
            entry["cpu_ms_per_request"] = used * 1000 / len(latencies)
        results[service] = entry
        print(f"  {service}: {entry['rate']:.0f} req/s, "
              f"{entry['errors']} errors", file=sys.stderr, flush=True)
    return results


def top_height(args) -> Optional[int]:
    try:
        native = Http(f"http://{args.native_host}:{args.native_port}",
                      args.timeout)
        top = native.json("/v1/top?format=json")
        native.close()
        top = top[0] if isinstance(top, list) else top
        return top["height"]
    except Exception:
        return None


def command_run(args) -> int:
    if args.seed is None:
        args.seed = int(time.time())
    args.cold_services = set(args.services.split(",")) if args.services \
        else {"native", "esplora", "bitcoind_rest", "bitcoind_rpc", "btcd"}
    catalog = queries(resolve(args))
    if args.services:
        wanted = set(args.services.split(","))
        catalog = [q for q in catalog if q.service in wanted]
    if args.tiers:
        wanted = set(args.tiers.split(","))
        catalog = [q for q in catalog if q.tier in wanted]

    cpu = NodeCpu(args.bs_pid)
    print(f"calibrating idle node CPU ({args.idle}s)", file=sys.stderr)
    cpu.calibrate(args.idle)
    meta = {
        "label": args.label,
        "started": time.strftime("%Y-%m-%dT%H:%M:%S%z"),
        "host": platform.node(),
        "top_start": top_height(args),
        "rss_mb_start": cpu.rss_mb(),
        "store_cache_start": store_residency(args.store),
        "idle_cpu_share": cpu.idle_rate,
        "settings": {k: getattr(args, k) for k in
                     ("iterations", "rounds", "warmup", "concurrency",
                      "duration", "tiers", "services")},
        "cold": {"seed": args.seed, "per_query": args.cold,
                 "range": list(COLD_RANGE)},
        "reference": {"large_height": LARGE_HEIGHT,
                      "large_position": LARGE_POSITION,
                      "addresses": [SMALL_ADDRESS, MEDIUM_ADDRESS,
                                    HEAVY_ADDRESS]},
    }

    print(f"latency: {len(catalog)} queries", file=sys.stderr)
    records = latency_phase(args, catalog, cpu)
    dead = {k for k, r in records.items() if not r.samples}

    throughput = {}
    if args.duration > 0 and args.concurrency > 0:
        print(f"throughput: {args.concurrency} clients x {args.duration}s "
              "per service", file=sys.stderr)
        throughput = throughput_phase(args, catalog, cpu, dead)

    meta["top_end"] = top_height(args)
    meta["rss_mb_end"] = cpu.rss_mb()
    meta["finished"] = time.strftime("%Y-%m-%dT%H:%M:%S%z")

    latency = {}
    for key, record in records.items():
        entry = {"service": record.query.service, "tier": record.query.tier,
                 "volatile": record.query.volatile, "bytes": record.bytes,
                 "errors": record.errors, "first_error": record.first_error,
                 "first_ms": record.first,
                 "cold": record.query.tier == "cold",
                 "unit": "ms/MB" if record.query.tier == "cold" else "ms",
                 "raw_ms": [round(v, 3) for v in record.raw],
                 "sizes": record.sizes,
                 "samples_ms": [round(s, 4) for s in record.samples]}
        if record.samples:
            entry.update(summary(record.samples))
            # /proc counts in clock ticks (10 ms): shorter spans are noise.
            if args.bs_pid and record.wall >= 1.0:
                entry["cpu_ms_per_request"] = \
                    record.cpu * 1000 / len(record.samples)
        latency[key] = entry

    result = {"meta": meta, "latency": latency, "throughput": throughput}
    with open(args.out, "w") as out:
        json.dump(result, out, indent=1)
    print_run(result)
    print(f"\nwritten: {args.out}")
    return 0


# ─── Report ──────────────────────────────────────────────────────────────────

def fmt(value, digits=2) -> str:
    if value is None or (isinstance(value, float) and math.isnan(value)):
        return "-"
    return f"{value:.{digits}f}"


def print_run(result: dict):
    meta = result["meta"]
    print(f"# {meta['label']}  {meta['host']}  {meta['started']}  "
          f"top {meta['top_start']}..{meta['top_end']}")
    print()
    print(f"{'query':52} {'tier':6} {'n':>4} {'p50 ms':>9} {'p90 ms':>9} "
          f"{'max ms':>9} {'cpu ms':>8} {'bytes':>9}")
    for key, entry in result["latency"].items():
        if not entry["samples_ms"]:
            print(f"{key:52} {entry['tier']:6} FAILED {entry['first_error']}")
            continue
        mark = "~" if entry["volatile"] else "*" if entry.get("cold") \
            else " "
        print(f"{key + mark:52} {entry['tier']:6} {entry['n']:>4} "
              f"{fmt(entry['p50']):>9} {fmt(entry['p90']):>9} "
              f"{fmt(entry['max']):>9} "
              f"{fmt(entry.get('cpu_ms_per_request')):>8} "
              f"{entry['bytes']:>9}")
    if result["throughput"]:
        print()
        print(f"{'service':14} {'req/s':>8} {'p50 ms':>8} {'p99 ms':>8} "
              f"{'cpu ms':>8} {'errors':>6}")
        for service, entry in result["throughput"].items():
            latency = entry["latency"] or {}
            print(f"{service:14} {entry['rate']:>8.0f} "
                  f"{fmt(latency.get('p50')):>8} "
                  f"{fmt(latency.get('p99')):>8} "
                  f"{fmt(entry.get('cpu_ms_per_request'), 3):>8} "
                  f"{entry['errors']:>6}")
    print("\n~ volatile: follows the top or the tx pool, not judged by compare"
          "\n* cold: each sample a different random block, in ms per MB")


def judge(bases: List[dict], news: List[dict], threshold: float,
          min_delta: float, alpha: float):
    """Change of the new runs over the base runs, its p-value, the verdict.

    Runs of one build differ by more than the samples within a run do, so a
    change is reported only when every new run's median lies beyond every
    base run's median, the median of the run medians moves by more than the
    threshold (relative and absolute), and the pooled samples differ at
    alpha. With one run per side the first condition always holds: two runs
    per build are needed to see the host's run to run noise.
    """
    base_medians = [e["p50"] for e in bases]
    new_medians = [e["p50"] for e in news]
    base = statistics.median(base_medians)
    new = statistics.median(new_medians)
    ratio = new / base - 1
    p = mann_whitney([v for e in bases for v in e["samples_ms"]],
                     [v for e in news for v in e["samples_ms"]])
    beyond = min(new_medians) > max(base_medians) if ratio > 0 else \
        max(new_medians) < min(base_medians)
    verdict = ""
    if bases[0]["volatile"]:
        verdict = "volatile"
    elif beyond and abs(ratio) > threshold and p < alpha and \
            abs(new - base) >= min_delta:
        verdict = "SLOWER" if ratio > 0 else "faster"
    return ratio, p, verdict


def load_runs(paths: List[str]) -> List[dict]:
    runs = []
    for path in paths:
        with open(path) as file:
            runs.append(json.load(file))
    return runs


def side_label(runs: List[dict]) -> str:
    labels = list(dict.fromkeys(run["meta"]["label"] for run in runs))
    return "+".join(labels) + (f" ({len(runs)} runs)" if len(runs) > 1
                               else "")


def command_compare(args) -> int:
    if args.files:
        if len(args.files) != 2 or args.base or args.new:
            print("compare takes BASE NEW, or --base ... --new ...",
                  file=sys.stderr)
            return 2
        args.base, args.new = [args.files[0]], [args.files[1]]
    if not args.base or not args.new:
        print("compare needs base and new runs", file=sys.stderr)
        return 2
    bases, news = load_runs(args.base), load_runs(args.new)
    threshold, alpha = args.threshold, args.alpha
    print(f"# {side_label(bases)} -> {side_label(news)}  "
          f"(threshold {threshold:.0%} and {args.min_delta} ms, "
          f"alpha {alpha})")
    if len(bases) < 2 or len(news) < 2:
        print("# one run per side: run to run noise of the host is not "
              "excluded")
    print()
    print(f"{'query':52} {'base p50':>9} {'new p50':>9} {'change':>8} "
          f"{'p':>8} {'cpu chg':>8}  verdict")
    regressions = 0
    changes = []
    keys = list(dict.fromkeys(k for run in bases + news
                              for k in run["latency"]))
    for key in sorted(keys):
        a = [run["latency"].get(key) for run in bases]
        b = [run["latency"].get(key) for run in news]
        if not all(a) or not all(b):
            print(f"{key:52} not in every run")
            continue
        failed = [e for e in a + b if not e["samples_ms"]]
        if failed:
            side = "new" if any(not e["samples_ms"] for e in b) else "base"
            print(f"{key:52} failed in {side}: {failed[0]['first_error']}")
            regressions += side == "new"
            continue
        ratio, p, verdict = judge(a, b, threshold, args.min_delta, alpha)
        cpu = [[e.get("cpu_ms_per_request") for e in side] for side in (a, b)]
        cpu_change = None
        if all(cpu[0]) and all(cpu[1]) and min(cpu[0]) > 0.05:
            cpu_change = statistics.median(cpu[1]) / \
                statistics.median(cpu[0]) - 1
        if verdict in ("SLOWER", "faster"):
            regressions += verdict == "SLOWER"
            changes.append((key, ratio))
        # Line protocols echo the request id, so sizes vary by a few bytes;
        # cold reads read different blocks per run.
        if not a[0]["volatile"] and not a[0].get("cold") and \
                abs(a[0]["bytes"] - b[0]["bytes"]) > \
                max(8, a[0]["bytes"] // 100):
            verdict += f" bytes {a[0]['bytes']}->{b[0]['bytes']}"
        unit = "/MB" if a[0].get("cold") else ""
        print(f"{key + unit:52} "
              f"{fmt(statistics.median(e['p50'] for e in a)):>9} "
              f"{fmt(statistics.median(e['p50'] for e in b)):>9} "
              f"{ratio:>+8.1%} {p:>8.1e} "
              f"{(f'{cpu_change:+.0%}' if cpu_change is not None else '-'):>8}"
              f"  {verdict}")

    services = list(dict.fromkeys(s for run in bases + news
                                  for s in run.get("throughput", {})))
    if services:
        print()
        print(f"{'service':14} {'base req/s':>10} {'new req/s':>10} "
              f"{'change':>8} {'base p99':>9} {'new p99':>9}  verdict")
        for service in services:
            a = [run.get("throughput", {}).get(service) for run in bases]
            b = [run.get("throughput", {}).get(service) for run in news]
            if not all(a) or not all(b):
                print(f"{service:14} not in every run")
                continue
            rates = [[e["rate"] for e in side] for side in (a, b)]
            change = statistics.median(rates[1]) / \
                statistics.median(rates[0]) - 1
            beyond = max(rates[1]) < min(rates[0]) if change < 0 else \
                min(rates[1]) > max(rates[0])
            verdict = ""
            if beyond and abs(change) > threshold:
                verdict = "lower" if change < 0 else "higher"
                regressions += change < 0
            errors = [sum(e["errors"] for e in side) for side in (a, b)]
            if errors[1] > errors[0]:
                verdict += f" errors {errors[0]}->{errors[1]}"
            p99 = [statistics.median((e["latency"] or {}).get("p99") or 0
                                     for e in side) for side in (a, b)]
            print(f"{service:14} {statistics.median(rates[0]):>10.0f} "
                  f"{statistics.median(rates[1]):>10.0f} {change:>+8.1%} "
                  f"{fmt(p99[0]):>9} {fmt(p99[1]):>9}  {verdict}")

    print()
    print(f"{len(changes)} latency changes beyond threshold, "
          f"{regressions} regressions")
    return 1 if args.fail_on_regression and regressions else 0


def command_report(args) -> int:
    runs = []
    for path in args.runs:
        with open(path) as file:
            runs.append(json.load(file))

    def run_meta(run: dict) -> dict:
        meta = run["meta"]
        cache = meta.get("store_cache_start")
        return {"label": meta["label"], "started": meta["started"],
                "host": meta["host"],
                "top": [meta.get("top_start"), meta.get("top_end")],
                "cache": cache["resident"] / cache["size"]
                if cache and cache["size"] else None,
                "rss": meta.get("rss_mb_start"),
                "settings": meta.get("settings", {})}

    def cell(entry: Optional[dict]) -> Optional[dict]:
        if not entry:
            return None
        if not entry["samples_ms"]:
            return {"error": entry["first_error"]}
        ordered = sorted(entry["samples_ms"])
        extra = {}
        if entry.get("cold") and entry.get("raw_ms"):
            extra = {"raw": statistics.median(entry["raw_ms"]),
                     "mb": statistics.median(entry["sizes"]) / 1e6}
        return {**extra, "p10": percentile(ordered, 0.1), "p50": entry["p50"],
                "p90": entry["p90"], "first": entry.get("first_ms"),
                "n": entry["n"], "bytes": entry["bytes"],
                "cpu": entry.get("cpu_ms_per_request")}

    # Consecutive runs with the same label are one build; each build is
    # compared with the build before it, on the last row of the build.
    groups: List[List[int]] = []
    for index, run in enumerate(runs):
        if groups and runs[groups[-1][-1]]["meta"]["label"] == \
                run["meta"]["label"]:
            groups[-1].append(index)
        else:
            groups.append([index])

    keys = list(dict.fromkeys(k for run in runs for k in run["latency"]))
    services: Dict[str, list] = {}
    for key in keys:
        entries = [run["latency"].get(key) for run in runs]
        sample = next(e for e in entries if e)
        changes: List[Optional[dict]] = [None] * len(runs)
        for before, after in zip(groups, groups[1:]):
            a = [entries[i] for i in before]
            b = [entries[i] for i in after]
            if all(e and e["samples_ms"] for e in a + b):
                ratio, p, verdict = judge(a, b, args.threshold,
                                          args.min_delta, args.alpha)
                changes[after[-1]] = {"ratio": ratio, "p": p,
                                      "verdict": verdict,
                                      "runs": [len(a), len(b)]}
        services.setdefault(sample["service"], []).append({
            "key": key, "name": key.split("/", 1)[1],
            "tier": sample["tier"], "volatile": sample["volatile"],
            "cold": sample.get("cold", False),
            "runs": [cell(e) for e in entries], "changes": changes})

    throughput = []
    for service in dict.fromkeys(s for run in runs
                                 for s in run.get("throughput", {})):
        entries = [run.get("throughput", {}).get(service) for run in runs]
        changes = [None] * len(runs)
        for before, after in zip(groups, groups[1:]):
            a = [entries[i]["rate"] for i in before if entries[i]]
            b = [entries[i]["rate"] for i in after if entries[i]]
            if a and b:
                changes[after[-1]] = statistics.median(b) / \
                    statistics.median(a) - 1
        throughput.append({"service": service, "changes": changes,
            "runs": [{"rate": e["rate"], "errors": e["errors"],
                      "p50": (e["latency"] or {}).get("p50"),
                      "p99": (e["latency"] or {}).get("p99"),
                      "cpu": e.get("cpu_ms_per_request")} if e else None
                     for e in entries]})

    data = {"runs": [run_meta(run) for run in runs],
            "groups": groups,
            "services": [{"name": n, "queries": q}
                         for n, q in services.items()],
            "throughput": throughput,
            "rule": {"threshold": args.threshold, "min_delta": args.min_delta,
                     "alpha": args.alpha}}
    page = REPORT_TEMPLATE.replace(
        "/*DATA*/null", json.dumps(data, separators=(",", ":"))
        .replace("</", "<\\/"))
    with open(args.out, "w") as out:
        out.write(page)
    print(f"written: {args.out}")
    return 0


REPORT_TEMPLATE = r"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>bs performance</title>
<meta name="claude:viewport-fit-sides" content="cover">
<style>
:root {
  color-scheme: light;
  --page: #f9f9f7; --surface: #fcfcfb;
  --ink: #0b0b0b; --ink-2: #52514e; --muted: #898781;
  --grid: #e1e0d9; --axis: #c3c2b7; --border: rgba(11,11,11,0.10);
  --s1: #2a78d6; --s2: #eb6834;
  --good: #006300; --critical: #d03b3b;
}
@media (prefers-color-scheme: dark) {
  :root:not([data-theme="light"]) {
    color-scheme: dark;
    --page: #0d0d0d; --surface: #1a1a19;
    --ink: #f0efec; --ink-2: #c3c2b7; --muted: #898781;
    --grid: #2c2c2a; --axis: #383835; --border: rgba(255,255,255,0.10);
    --s1: #3987e5; --s2: #d95926;
    --good: #0ca30c; --critical: #e66767;
  }
}
:root[data-theme="dark"] {
  color-scheme: dark;
  --page: #0d0d0d; --surface: #1a1a19;
  --ink: #f0efec; --ink-2: #c3c2b7; --muted: #898781;
  --grid: #2c2c2a; --axis: #383835; --border: rgba(255,255,255,0.10);
  --s1: #3987e5; --s2: #d95926;
  --good: #0ca30c; --critical: #e66767;
}
* { box-sizing: border-box; }
body { margin: 0; background: var(--page); color: var(--ink);
  font: 14px/1.45 system-ui, -apple-system, "Segoe UI", sans-serif; }
main { max-width: 1100px; margin: 0 auto; padding-block: 24px 64px;
  padding-left: max(16px, env(safe-area-inset-left, 0px));
  padding-right: max(16px, env(safe-area-inset-right, 0px)); }
h1 { font-size: 22px; margin: 0 0 4px; }
h2 { font-size: 16px; margin: 0; }
p.lede { color: var(--ink-2); margin: 0 0 16px; max-width: 70ch; }
.card { background: var(--surface); border: 1px solid var(--border);
  border-radius: 10px; padding: 16px; margin: 16px 0; }
table { border-collapse: collapse; width: 100%; font-variant-numeric: tabular-nums; }
th, td { text-align: left; padding: 4px 8px; border-bottom: 1px solid var(--grid);
  white-space: nowrap; }
th { color: var(--ink-2); font-weight: 600; }
td.num, th.num { text-align: right; }
.scroll { overflow-x: auto; }
.legend { display: flex; flex-wrap: wrap; gap: 16px; color: var(--ink-2);
  font-size: 13px; margin: 8px 0 0; }
.legend svg { vertical-align: -2px; margin-right: 6px; }
.head { display: flex; justify-content: space-between; align-items: baseline;
  gap: 12px; flex-wrap: wrap; }
.row { display: grid; grid-template-columns: minmax(140px, 240px) 1fr 132px;
  align-items: center; gap: 8px; border-top: 1px solid var(--grid); }
.row.axis { border-top: 0; position: sticky; top: env(safe-area-inset-top, 0px); background: var(--surface);
  z-index: 1; }
.name { font-size: 13px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.tier { color: var(--muted); font-size: 11px; margin-left: 6px; }
.chg { font-size: 12px; font-variant-numeric: tabular-nums; color: var(--ink-2); }
.chg div { height: 14px; line-height: 14px; white-space: nowrap; }
.slower { color: var(--critical); font-weight: 600; }
.faster { color: var(--good); font-weight: 600; }
.weak { font-weight: 400; opacity: .75; }
.plot { width: 100%; min-width: 0; }
.plot svg { display: block; width: 100%; }
.tip { position: fixed; pointer-events: none; background: var(--surface);
  color: var(--ink); border: 1px solid var(--border); border-radius: 8px;
  padding: 8px 10px; font-size: 12px; box-shadow: 0 4px 16px rgba(0,0,0,.15);
  display: none; z-index: 10; max-width: 320px; }
.tip b { font-weight: 600; }
.tip .k { color: var(--ink-2); }
details summary { cursor: pointer; color: var(--ink-2); margin-top: 8px; }
@media (max-width: 640px) {
  .row { grid-template-columns: 1fr 92px; }
  .row .name { grid-column: 1 / -1; padding-top: 6px; }
  .row.axis .name { display: none; }
}
</style>
</head>
<body>
<main>
<h1>bs performance</h1>
<p class="lede" id="lede"></p>
<div class="card"><h2>Runs</h2><div class="scroll"><table id="runs"></table></div>
<div class="legend" id="legend"></div></div>
<div id="services"></div>
<div class="card" id="throughput"></div>
</main>
<div class="tip" id="tip"></div>
<script>
const DATA = /*DATA*/null;
const runs = DATA.runs, multi = runs.length > 1;
const fmt = v => v == null ? "–" : v >= 100 ? v.toFixed(0) : v >= 10 ? v.toFixed(1) : v.toFixed(2);
const pct = v => (v > 0 ? "+" : "") + (v * 100).toFixed(1) + "%";
const esc = s => String(s).replace(/[&<>"]/g, c => ({"&":"&amp;","<":"&lt;",">":"&gt;",'"':"&quot;"}[c]));
const NS = "http://www.w3.org/2000/svg";
const ROW = 14, PAD = 3;

document.getElementById("lede").textContent =
  "Latency of fixed queries per interface (log scale, milliseconds), reads of uncached blocks, and throughput per service. " +
  (multi ? "Rows within a query are the runs in order. Consecutive runs with one label are one build; the change column compares each build with the build before, on its last row. " : "") +
  "A change is flagged when every run of the build lies beyond every run of the build before, the median moves more than " +
  (DATA.rule.threshold * 100) + "% and " + DATA.rule.min_delta + " ms, at p < " + DATA.rule.alpha +
  " (Mann-Whitney). A verdict with a question mark compares a single run: it can be noise.";

// runs table
{
  const t = document.getElementById("runs");
  const build = []; DATA.groups.forEach((g, b) => g.forEach(i => build[i] = b + 1));
  t.innerHTML = "<tr><th>#</th><th>build</th><th>label</th><th>started</th><th>host</th><th>top</th>" +
    "<th class=num>store cached</th><th class=num>node RSS</th></tr>" +
    runs.map((r, i) => `<tr><td>${i + 1}</td><td>${build[i]}</td><td>${esc(r.label)}</td><td>${esc(r.started)}</td>` +
      `<td>${esc(r.host)}</td><td>${r.top[0] ?? "–"}${r.top[1] !== r.top[0] ? "–" + r.top[1] : ""}</td>` +
      `<td class=num>${r.cache == null ? "–" : (r.cache * 100).toFixed(1) + "%"}</td>` +
      `<td class=num>${r.rss == null ? "–" : (r.rss / 1024).toFixed(1) + " GB"}</td></tr>`).join("");
  document.getElementById("legend").innerHTML =
    `<span><svg width="34" height="10"><line x1="2" x2="32" y1="5" y2="5" stroke="var(--s1)" stroke-width="2" stroke-linecap="round" opacity=".45"/><circle cx="17" cy="5" r="4" fill="var(--s1)"/></svg>following requests: median, bar p10–p90</span>` +
    `<span><svg width="12" height="12"><path d="M6 1 L11 6 L6 11 L1 6 Z" fill="var(--surface)" stroke="var(--s2)" stroke-width="2"/></svg>first request of the run (cold if the store was not cached)</span>` +
    `<span>~ follows the top or the tx pool, not judged</span>`;
}

// log scales: one shared by the cached queries, one for the cold reads
function scaleOf(queries) {
  let lo = Infinity, hi = 0;
  for (const q of queries) for (const c of q.runs) {
    if (!c || c.error) continue;
    for (const v of [c.p10, c.p90, c.first]) if (v > 0) { lo = Math.min(lo, v); hi = Math.max(hi, v); }
  }
  if (!(hi > 0)) { lo = 1; hi = 10; }
  const L0 = Math.floor(Math.log10(lo)), L1 = Math.max(Math.ceil(Math.log10(hi)), L0 + 1);
  const ticks = []; for (let e = L0; e <= L1; e++) ticks.push(Math.pow(10, e));
  return {L0, L1, ticks};
}
const allQueries = DATA.services.flatMap(s => s.queries);
const warmScale = scaleOf(allQueries.filter(q => !q.cold));
const coldScale = scaleOf(allQueries.filter(q => q.cold));
const tickLabel = (v, unit) => unit === "ms/MB" ? v + " ms/MB" : v >= 1000 ? v / 1000 + " s" : v + " ms";

function el(name, attrs, parent) {
  const n = document.createElementNS(NS, name);
  for (const k in attrs) n.setAttribute(k, attrs[k]);
  if (parent) parent.appendChild(n);
  return n;
}

const tip = document.getElementById("tip");
function showTip(ev, html) {
  tip.innerHTML = html; tip.style.display = "block";
  const w = tip.offsetWidth, h = tip.offsetHeight;
  let x = ev.clientX + 14, y = ev.clientY + 14;
  if (x + w > innerWidth - 8) x = ev.clientX - w - 14;
  if (y + h > innerHeight - 8) y = ev.clientY - h - 14;
  tip.style.left = Math.max(8, x) + "px"; tip.style.top = Math.max(8, y) + "px";
}
const hideTip = () => tip.style.display = "none";

const plots = [];
function drawAxis(div, sc, unit) {
  const {L0, L1, ticks} = sc;
  const w = div.clientWidth, svg = el("svg", {height: 22, viewBox: `0 0 ${w} 22`});
  const x = v => 6 + (Math.log10(v) - L0) / (L1 - L0) * (w - 12);
  for (const t of ticks) {
    const tx = x(t);
    const label = el("text", {x: tx, y: 14, "text-anchor": t === ticks[0] ? "start" : t === ticks[ticks.length - 1] ? "end" : "middle",
      fill: "var(--muted)", "font-size": 11}, svg);
    label.textContent = tickLabel(t, unit);
  }
  div.replaceChildren(svg);
}
function drawPlot(div, q) {
  const {L0, L1, ticks} = q.cold ? coldScale : warmScale;
  const unit = q.cold ? "ms/MB" : "ms";
  const w = div.clientWidth, n = runs.length, h = n * ROW + 2 * PAD;
  const svg = el("svg", {height: h, viewBox: `0 0 ${w} ${h}`});
  const x = v => 6 + (Math.log10(v) - L0) / (L1 - L0) * (w - 12);
  for (const t of ticks) el("line", {x1: x(t), x2: x(t), y1: 0, y2: h, stroke: "var(--grid)", "stroke-width": 1}, svg);
  q.runs.forEach((c, i) => {
    const y = PAD + i * ROW + ROW / 2;
    if (multi) { const t = el("text", {x: 0, y: y + 3.5, fill: "var(--muted)", "font-size": 9}, svg); t.textContent = i + 1; }
    if (!c) return;
    if (c.error) {
      const t = el("text", {x: 12, y: y + 4, fill: "var(--critical)", "font-size": 11}, svg);
      t.textContent = "failed: " + c.error; return;
    }
    el("line", {x1: x(c.p10), x2: x(c.p90), y1: y, y2: y, stroke: "var(--s1)", "stroke-width": 2,
      "stroke-linecap": "round", opacity: .45}, svg);
    el("circle", {cx: x(c.p50), cy: y, r: 4, fill: "var(--s1)", stroke: "var(--surface)", "stroke-width": 1.5}, svg);
    if (c.first > 0) {
      const fx = x(c.first);
      el("path", {d: `M${fx} ${y - 5} L${fx + 5} ${y} L${fx} ${y + 5} L${fx - 5} ${y} Z`, fill: "var(--surface)",
        stroke: "var(--s2)", "stroke-width": 2}, svg);
    }
    const hit = el("rect", {x: 0, y: y - ROW / 2, width: w, height: ROW, fill: "transparent"}, svg);
    const ch = q.changes[i];
    const html = `<b>${esc(q.key)}</b>${multi ? " · run " + (i + 1) + " " + esc(runs[i].label) : ""}<br>` +
      `<span class=k>median</span> ${fmt(c.p50)} ${unit} <span class=k>p10–p90</span> ${fmt(c.p10)}–${fmt(c.p90)} ${unit}<br>` +
      (q.cold ? `<span class=k>per block</span> ${fmt(c.raw)} ms for a median ${fmt(c.mb)} MB<br>` +
        `<span class=k>samples</span> ${c.n} blocks, each read once` :
        `<span class=k>first request</span> ${fmt(c.first)} ms<br>` +
        `<span class=k>samples</span> ${c.n} · ${c.bytes.toLocaleString()} bytes`) +
      (c.cpu != null ? `<br><span class=k>node CPU</span> ${fmt(c.cpu)} ms/request` : "") +
      (ch ? `<br><span class=k>vs build before</span> ${pct(ch.ratio)} (${ch.runs[0]}→${ch.runs[1]} runs, p ${ch.p.toExponential(1)})${ch.verdict ? " " + ch.verdict : ""}` : "");
    hit.addEventListener("mousemove", ev => showTip(ev, html));
    hit.addEventListener("mouseleave", hideTip);
  });
  div.replaceChildren(svg);
}
function changeCell(q) {
  return q.changes.map((ch, i) => {
    if (!multi) return "";
    if (!ch) return "<div>&nbsp;</div>";
    const v = ch.verdict;
    // One run on a side cannot exclude the host's run to run noise.
    const weak = Math.min(...ch.runs) < 2;
    const tag = weak ? ' title="one run on a side: may be run to run noise"' : "";
    if (v === "SLOWER") return `<div class="slower${weak ? " weak" : ""}"${tag}>▲ ${pct(ch.ratio)} slower${weak ? "?" : ""}</div>`;
    if (v === "faster") return `<div class="faster${weak ? " weak" : ""}"${tag}>▼ ${pct(ch.ratio)} faster${weak ? "?" : ""}</div>`;
    return `<div>${pct(ch.ratio)}${v === "volatile" ? " ~" : ""}</div>`;
  }).join("");
}

const host = document.getElementById("services");
function section(title, queries, scale, unit, note) {
  const card = document.createElement("section"); card.className = "card";
  const flagged = queries.filter(q => q.changes.some(c => c && (c.verdict === "SLOWER" || c.verdict === "faster"))).length;
  card.innerHTML = `<div class=head><h2>${esc(title)}</h2><span class=chg>${note ? esc(note) + " · " : ""}${queries.length} queries` +
    (DATA.groups.length > 1 ? ` · ${flagged} changed` : "") + `</span></div>`;
  const axis = document.createElement("div"); axis.className = "row axis";
  axis.innerHTML = `<div class=name></div><div class=plot></div><div class=chg>${DATA.groups.length > 1 ? "vs build before" : ""}</div>`;
  card.appendChild(axis); plots.push([axis.querySelector(".plot"), {axis: scale, unit}]);
  for (const q of queries) {
    const row = document.createElement("div"); row.className = "row";
    const label = q.cold ? `${esc(q.key.split("/")[0])} ${esc(q.name.replace(/_cold$/, ""))}` : esc(q.name);
    row.innerHTML = `<div class=name title="${esc(q.key)}">${label}${q.volatile ? " ~" : ""}<span class=tier>${q.cold ? "" : q.tier}</span></div>` +
      `<div class=plot></div><div class=chg style="padding:${PAD}px 0">${changeCell(q)}</div>`;
    card.appendChild(row); plots.push([row.querySelector(".plot"), q]);
  }
  const det = document.createElement("details");
  const head = q => q.cold ? ["median " + unit, "ms per block"] : ["median ms", "first ms"];
  const pair = (q, c) => !c || c.error ? ["–", "–"] : q.cold ? [fmt(c.p50), fmt(c.raw)] : [fmt(c.p50), fmt(c.first)];
  det.innerHTML = `<summary>Table</summary><div class=scroll><table><tr><th>query</th>` +
    runs.map((r, i) => head(queries[0]).map(h => `<th class=num>${multi ? i + 1 + " " : ""}${h}</th>`).join("")).join("") +
    `</tr>` + queries.map(q => `<tr><td>${esc(q.key)}</td>` + q.runs.map(c =>
      pair(q, c).map(v => `<td class=num>${v}</td>`).join("")).join("") + `</tr>`).join("") + `</table></div>`;
  card.appendChild(det);
  host.appendChild(card);
}
for (const s of DATA.services) {
  const warm = s.queries.filter(q => !q.cold);
  if (warm.length) section(s.name, warm, warmScale, "ms");
}
const coldQueries = allQueries.filter(q => q.cold);
if (coldQueries.length)
  section("Cold reads", coldQueries, coldScale, "ms/MB",
    "each sample a different random block, time per MB");

// throughput
{
  const card = document.getElementById("throughput");
  if (!DATA.throughput.length) card.remove();
  else {
    let max = 0;
    for (const t of DATA.throughput) for (const r of t.runs) if (r) max = Math.max(max, r.rate);
    card.innerHTML = `<div class=head><h2>Throughput</h2><span class=chg>requests per second, ` +
      `${runs[0].settings.concurrency ?? "?"} clients cycling the light queries</span></div>`;
    for (const t of DATA.throughput) {
      const row = document.createElement("div"); row.className = "row";
      row.innerHTML = `<div class=name>${esc(t.service)}</div><div class=plot></div><div class=chg style="padding:${PAD}px 0">` +
        t.changes.map((c, i) => !multi ? "" : c == null ? "<div>&nbsp;</div>" :
          Math.abs(c) > DATA.rule.threshold ? `<div class=${c < 0 ? "slower" : "faster"}>${c < 0 ? "▼" : "▲"} ${pct(c)}</div>` :
          `<div>${pct(c)}</div>`).join("") + `</div>`;
      card.appendChild(row);
      plots.push([row.querySelector(".plot"), {bars: t, max}]);
    }
  }
}
function drawBars(div, spec) {
  const w = div.clientWidth, n = runs.length, h = n * ROW + 2 * PAD;
  const svg = el("svg", {height: h, viewBox: `0 0 ${w} ${h}`});
  const room = w - 56;
  spec.bars.runs.forEach((r, i) => {
    const y = PAD + i * ROW;
    if (multi) { const t = el("text", {x: 0, y: y + ROW / 2 + 3.5, fill: "var(--muted)", "font-size": 9}, svg); t.textContent = i + 1; }
    if (!r) return;
    const bw = Math.max(2, r.rate / spec.max * room);
    el("rect", {x: 10, y: y + 2, width: bw, height: ROW - 4, rx: 2, fill: "var(--s1)"}, svg);
    const t = el("text", {x: 10 + bw + 4, y: y + ROW / 2 + 4, fill: "var(--ink-2)", "font-size": 11}, svg);
    t.textContent = Math.round(r.rate).toLocaleString();
    const hit = el("rect", {x: 0, y, width: w, height: ROW, fill: "transparent"}, svg);
    const html = `<b>${esc(spec.bars.service)}</b>${multi ? " · run " + (i + 1) + " " + esc(runs[i].label) : ""}<br>` +
      `<span class=k>rate</span> ${r.rate.toFixed(0)} req/s<br><span class=k>latency</span> p50 ${fmt(r.p50)} ms · p99 ${fmt(r.p99)} ms<br>` +
      `<span class=k>errors</span> ${r.errors}` + (r.cpu != null ? `<br><span class=k>node CPU</span> ${r.cpu.toFixed(3)} ms/request` : "");
    hit.addEventListener("mousemove", ev => showTip(ev, html));
    hit.addEventListener("mouseleave", hideTip);
  });
  div.replaceChildren(svg);
}
function drawAll() {
  for (const [div, q] of plots) {
    if (q.axis) drawAxis(div, q.axis, q.unit);
    else if (q.bars) drawBars(div, q);
    else drawPlot(div, q);
  }
}
drawAll();
let pending; addEventListener("resize", () => { clearTimeout(pending); pending = setTimeout(drawAll, 100); });
</script>
</body>
</html>
"""


# ─── Command line ────────────────────────────────────────────────────────────

def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[1],
        formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)

    run = commands.add_parser("run", help="measure a running node")
    run.add_argument("--label", required=True,
                     help="name of the measured build, e.g. bs-68e77b8f")
    run.add_argument("--out", required=True, help="result file (.json)")
    run.add_argument("--iterations", type=int, default=60,
                     help="samples per light/medium query (heavy: 1/5)")
    run.add_argument("--rounds", type=int, default=3,
                     help="interleaved rounds the samples are split into")
    run.add_argument("--warmup", type=int, default=2,
                     help="unmeasured passes over all queries first")
    run.add_argument("--concurrency", type=int, default=8,
                     help="clients per service in the throughput phase")
    run.add_argument("--duration", type=float, default=20,
                     help="seconds per service in the throughput phase "
                          "(0 skips the phase)")
    run.add_argument("--idle", type=float, default=10,
                     help="seconds to measure the idle node CPU rate")
    run.add_argument("--services", default="",
                     help="comma separated subset of services")
    run.add_argument("--tiers", default="",
                     help="comma separated subset of light,medium,heavy")
    run.add_argument("--bs-pid", type=int, default=None,
                     help="node process id on this host (CPU and RSS)")
    run.add_argument("--cold", type=int, default=20,
                     help="cold samples per cold query: each reads a "
                          "different random block (0 skips them)")
    run.add_argument("--seed", type=int, default=None,
                     help="seed of the cold block choice (default: time)")
    run.add_argument("--store", default=None,
                     help="node store directory: record how much of it is "
                          "in the page cache at the start")
    run.add_argument("--config", default=None,
                     help="bs configuration to read [bitcoind] and [btcd] "
                          "credentials from")
    run.add_argument("--timeout", type=float, default=60)
    for name, port in (("native", 8181), ("esplora", 3000), ("admin", 8080),
                       ("bitcoind-rpc", 8332), ("bitcoind-rest", 8332),
                       ("btcd", 8334), ("electrum", 50001),
                       ("sparrow", 50003), ("stratum-v1", 8880)):
        run.add_argument(f"--{name}-host", default="localhost")
        run.add_argument(f"--{name}-port", default=str(port))
    run.add_argument("--bitcoind-username", default=None)
    run.add_argument("--bitcoind-password", default=None)
    run.add_argument("--btcd-username", default=None)
    run.add_argument("--btcd-password", default=None)
    run.add_argument("--electrum-protocol", default="1.4")
    run.add_argument("--stratum-v1-worker", default="worker")
    run.add_argument("--stratum-v1-password", default="")

    compare = commands.add_parser("compare",
        help="compare result files: BASE NEW, or --base ... --new ...")
    compare.add_argument("files", nargs="*", help="BASE NEW")
    compare.add_argument("--base", nargs="+", default=None,
                         help="runs of the base build")
    compare.add_argument("--new", nargs="+", default=None,
                         help="runs of the new build")
    compare.add_argument("--threshold", type=float, default=0.10,
                         help="smallest reported change of the median")
    compare.add_argument("--min-delta", type=float, default=0.1,
                         help="smallest reported change of the median, ms")
    compare.add_argument("--alpha", type=float, default=0.001,
                         help="significance level of the Mann-Whitney test")
    compare.add_argument("--fail-on-regression", action="store_true",
                         help="exit 1 when anything got slower")

    report = commands.add_parser("report",
        help="draw runs, in order, as one HTML page")
    report.add_argument("runs", nargs="+",
        help="result files, oldest first; consecutive runs with the same "
             "label are one build")
    report.add_argument("-o", "--out", default="perf.html")
    report.add_argument("--threshold", type=float, default=0.10)
    report.add_argument("--min-delta", type=float, default=0.1)
    report.add_argument("--alpha", type=float, default=0.001)

    args = parser.parse_args()
    if args.command == "run":
        return command_run(args)
    if args.command == "report":
        return command_report(args)
    return command_compare(args)


if __name__ == "__main__":
    sys.exit(main())
