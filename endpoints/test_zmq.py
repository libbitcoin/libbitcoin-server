"""
Tests for the libbitcoin-server zmq service.

The service is a ZMTP 3.1 publisher of the bitcoind notifications. One port
publishes every topic, a subscription is a topic prefix, and a notification
is three parts: the topic, the body and a 4 byte little-endian sequence,
which counts the notifications of the topic on the connection:

    hashblock   the hash of a block added to the confirmed chain
    rawblock    the block
    hashtx      the hash of a tx accepted to the pool, or of a (dis)connected
                block
    rawtx       the tx
    sequence    hash and label: C(onnected), D(isconnected) block, or
                A(ccepted) tx with an 8 byte little-endian pool sequence

Hashes are in display order. See the bitcoin repository, doc/zmq.md, and
rfc.zeromq.org/spec/23 (ZMTP 3.0) and 37 (ZMTP 3.1).

The tests speak ZMTP over a socket, so no zmq library is required. Pool
notifications need an open pool with tx arrivals. Block notifications need a
block, which the tests mine on the stratum local service of a regtest node,
and --run-slow waits for a real one. Tests skip where there is neither.

    [zmq]
    bind = 127.0.0.1:28332
    connections = 16

Run with:
    pytest test_zmq.py
    pytest test_zmq.py --zmq-port=28332 --bitcoind-rpc-port=8332
"""

from __future__ import annotations

import socket
import struct
import time

import pytest
import requests

from test_stratum_sl import Miner
from test_stratum_v1 import dsha256, native_top, read_varint

TOPICS = ("hashblock", "hashtx", "rawblock", "rawtx", "sequence")

_MORE, _LONG, _COMMAND = 0x01, 0x02, 0x04

# The documented default of [zmq] maximum_subscriptions.
_MAXIMUM_SUBSCRIPTIONS = 100

# Seconds without a notification that show none is sent.
_QUIET_SECONDS = 1.5


# ─── Client ──────────────────────────────────────────────────────────────────

class Closed(Exception):
    """The server closed the connection."""


def greeting(mechanism: bytes = b"NULL", major: int = 3, minor: int = 1,
        signature: bytes = b"\xff" + bytes(8) + b"\x7f") -> bytes:
    return signature + bytes([major, minor]) + mechanism.ljust(20, b"\0") + \
        bytes(32)


def frame(body: bytes, flags: int = 0) -> bytes:
    if len(body) > 255:
        return bytes([flags | _LONG]) + struct.pack(">Q", len(body)) + body
    return bytes([flags, len(body)]) + body


def command(name: bytes, content: bytes = b"") -> bytes:
    return frame(bytes([len(name)]) + name + content, _COMMAND)


def ready(socket_type: bytes = b"SUB", *properties: tuple) -> bytes:
    """The READY command of a peer with the socket type."""
    out = b""
    for name, value in (*properties, (b"Socket-Type", socket_type)):
        out += bytes([len(name)]) + name + struct.pack(">I", len(value)) + \
            value
    return command(b"READY", out)


class Subscriber:
    """A connection to the publisher, received notifications retained."""

    def __init__(self, config: dict, handshake: bool = True):
        self.timeout = config["timeout"]
        try:
            self.sock = socket.create_connection(
                (config["host"], config["port"]), timeout=self.timeout)
        except OSError as exc:
            pytest.skip(f"Cannot connect to the zmq service: {exc}")
        self.buffer = b""
        self.received: list[tuple[str, bytes, int]] = []
        if handshake:
            self.handshake()

    def close(self):
        self.sock.close()

    def send(self, data: bytes):
        self.sock.sendall(data)

    def _fill(self, size: int, deadline: float):
        """Buffer the bytes, consuming none so that a timeout loses none."""
        while len(self.buffer) < size:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError()
            self.sock.settimeout(remaining)
            try:
                data = self.sock.recv(1 << 20)
            except socket.timeout:
                raise TimeoutError() from None
            except ConnectionError:
                raise Closed() from None
            if not data:
                raise Closed()
            self.buffer += data

    def greeting(self) -> bytes:
        self._fill(64, time.monotonic() + self.timeout)
        out, self.buffer = self.buffer[:64], self.buffer[64:]
        return out

    def _frame(self, at: int, deadline: float) -> tuple[int, bytes, int]:
        """The flags and body of the frame at the offset, and its end."""
        self._fill(at + 2, deadline)
        flags, size, start = self.buffer[at], self.buffer[at + 1], at + 2
        assert not flags & ~(_MORE | _LONG | _COMMAND), "reserved flags"
        if flags & _LONG:
            start = at + 9
            self._fill(start, deadline)
            size = int.from_bytes(self.buffer[at + 1:start], "big")
            assert size > 255, "long frame of a short body"
        self._fill(start + size, deadline)
        return flags, self.buffer[start:start + size], start + size

    def message(self, timeout: float | None = None) -> tuple[bool, list]:
        """The next message: whether a command, and its parts."""
        deadline = time.monotonic() + \
            (self.timeout if timeout is None else timeout)
        parts, at = [], 0
        while True:
            flags, body, at = self._frame(at, deadline)
            parts.append(body)
            if not flags & _MORE:
                self.buffer = self.buffer[at:]
                return bool(flags & _COMMAND), parts

    def handshake(self):
        self.send(greeting())
        self.greeting()
        self.send(ready())
        assert self.command()[0] == b"READY"

    def command(self) -> tuple[bytes, bytes]:
        """The name and content of the next command, retaining others."""
        while True:
            is_command, parts = self.message()
            if is_command:
                assert len(parts) == 1
                size = parts[0][0]
                return parts[0][1:1 + size], parts[0][1 + size:]
            self._retain(parts)

    def _retain(self, parts: list[bytes]):
        assert len(parts) == 3, parts
        assert len(parts[2]) == 4
        topic = parts[0].decode()
        assert topic in TOPICS
        self.received.append((topic, parts[1],
            int.from_bytes(parts[2], "little")))

    def subscribe(self, *prefixes: str):
        for prefix in prefixes:
            self.send(command(b"SUBSCRIBE", prefix.encode()))
        self.settle()

    def cancel(self, *prefixes: str):
        for prefix in prefixes:
            self.send(command(b"CANCEL", prefix.encode()))
        self.settle()

    def settle(self):
        """Commands are read in order, so those before a ping are done."""
        self.send(command(b"PING", b"\0\0settle"))
        assert self.command() == (b"PONG", b"settle")

    def drain(self, seconds: float):
        """Retain the notifications of the next seconds."""
        deadline = time.monotonic() + seconds
        while True:
            try:
                is_command, parts = self.message(
                    max(0.0, deadline - time.monotonic()))
            except TimeoutError:
                return
            assert not is_command, parts
            self._retain(parts)

    def wait(self, topic: str, count: int, timeout: float) -> bool:
        """Retain until the count of the topic, false if it is not met."""
        deadline = time.monotonic() + timeout
        while len(self.of(topic)) < count:
            try:
                is_command, parts = self.message(
                    max(0.0, deadline - time.monotonic()))
            except TimeoutError:
                return False
            assert not is_command, parts
            self._retain(parts)
        return True

    def of(self, topic: str) -> list[tuple[bytes, int]]:
        """The body and sequence of each retained notification."""
        return [(body, sequence) for name, body, sequence in self.received
                if name == topic]

    def topics(self) -> set[str]:
        return {name for name, _, _ in self.received}

    def closed(self) -> bool:
        """True once the server closes, false if it does not."""
        deadline = time.monotonic() + self.timeout
        try:
            while time.monotonic() < deadline:
                self.message(max(0.0, deadline - time.monotonic()))
        except Closed:
            return True
        except TimeoutError:
            pass
        return False


@pytest.fixture
def subscribers(zmq_config: dict):
    """Open connections, closed after the test."""
    out = []

    def opener(**kwargs) -> Subscriber:
        out.append(Subscriber(zmq_config, **kwargs))
        return out[-1]

    yield opener
    for item in out:
        item.close()


@pytest.fixture
def subscriber(subscribers) -> Subscriber:
    return subscribers()


@pytest.fixture
def stranger(subscribers) -> Subscriber:
    """A connection that has not sent its greeting."""
    return subscribers(handshake=False)


# ─── Tx ──────────────────────────────────────────────────────────────────────

def tx_at(data: bytes, start: int) -> tuple[bytes, int]:
    """The hash (display order) of the tx at the offset, and its end."""
    at = start + 4
    segregated = data[at:at + 2] == b"\0\1"
    at += 2 if segregated else 0
    body = at
    inputs, at = read_varint(data, at)
    for _ in range(inputs):
        size, at = read_varint(data, at + 36)
        at += size + 4
    outputs, at = read_varint(data, at)
    for _ in range(outputs):
        size, at = read_varint(data, at + 8)
        at += size
    end = at
    for _ in range(inputs if segregated else 0):
        items, at = read_varint(data, at)
        for _ in range(items):
            size, at = read_varint(data, at)
            at += size
    stripped = data[start:start + 4] + data[body:end] + data[at:at + 4]
    return dsha256(stripped)[::-1], at + 4


def tx_hash(data: bytes) -> bytes:
    """The hash of a whole tx."""
    hash, end = tx_at(data, 0)
    assert end == len(data), "trailing tx bytes"
    return hash


def block_txs(data: bytes) -> list[bytes]:
    """The hashes of the txs of a whole block."""
    count, at = read_varint(data, 80)
    out = []
    for _ in range(count):
        hash, at = tx_at(data, at)
        out.append(hash)
    assert at == len(data), "trailing block bytes"
    return out


def counted(items: list[tuple[bytes, int]]) -> bool:
    """The sequence of a topic is from zero, without a gap."""
    return [sequence for _, sequence in items] == list(range(len(items)))


# ─── Handshake ───────────────────────────────────────────────────────────────

def test_greeting(stranger: Subscriber):
    """The server sends its greeting first: 3.1, NULL, not as server."""
    data = stranger.greeting()
    assert data[0] == 0xff and data[9] & 1
    assert data[10:12] == b"\x03\x01"
    assert data[12:32].rstrip(b"\0") == b"NULL"
    assert data[32:] == bytes(32)


def test_ready_publisher(stranger: Subscriber):
    stranger.send(greeting())
    stranger.greeting()
    stranger.send(ready())
    assert stranger.command() == (b"READY",
        b"\x0bSocket-Type" + struct.pack(">I", 3) + b"PUB")


@pytest.mark.parametrize("minor", [0, 1, 2])
def test_greeting_minor_accepted(stranger: Subscriber, minor: int):
    stranger.send(greeting(minor=minor) + ready())
    stranger.greeting()
    assert stranger.command()[0] == b"READY"
    stranger.settle()


def test_handshake_in_fragments(stranger: Subscriber):
    for byte in greeting() + ready():
        stranger.send(bytes([byte]))
        time.sleep(0.001)
    stranger.greeting()
    assert stranger.command()[0] == b"READY"


def test_ready_xsub_accepted(stranger: Subscriber):
    stranger.send(greeting() + ready(b"XSUB"))
    stranger.greeting()
    assert stranger.command()[0] == b"READY"
    stranger.settle()


def test_ready_other_properties_ignored(stranger: Subscriber):
    stranger.send(greeting() + ready(b"SUB", (b"Identity", b"endpoint-test"),
        (b"X-Unknown", b"x" * 300)))
    stranger.greeting()
    assert stranger.command()[0] == b"READY"
    stranger.settle()


@pytest.mark.parametrize("data", [
    greeting(signature=b"GET / HTTP"),
    greeting(signature=b"\xff" + bytes(9)),
    greeting(major=2),
    greeting(mechanism=b"PLAIN"),
    greeting(mechanism=b"NULLX"),
], ids=["http", "signature", "version", "plain", "mechanism"])
def test_greeting_refused(stranger: Subscriber, data: bytes):
    stranger.send(data)
    stranger.greeting()
    assert stranger.closed()


def test_greeting_other_mechanism_error(stranger: Subscriber):
    """A CURVE peer of a clear binding is answered with an ERROR."""
    stranger.send(greeting(mechanism=b"CURVE"))
    stranger.greeting()
    assert stranger.command() == (b"ERROR", b"\x12mechanism mismatch")
    assert stranger.closed()


@pytest.mark.parametrize("kind", [b"PUB", b"PULL", b"REQ", b"DEALER", b"sub",
                                  b""])
def test_ready_incompatible_error(stranger: Subscriber, kind: bytes):
    """Only a subscriber may connect to a publisher."""
    stranger.send(greeting() + ready(kind))
    stranger.greeting()
    assert stranger.command()[0] == b"READY"
    assert stranger.command() == (b"ERROR", b"\x18incompatible socket type")
    assert stranger.closed()


@pytest.mark.parametrize("data", [command(b"SUBSCRIBE", b"hashtx"),
                                  frame(b"\x01hashtx")],
                         ids=["command", "message"])
def test_subscribe_before_ready_error(stranger: Subscriber, data: bytes):
    stranger.send(greeting() + data)
    stranger.greeting()
    assert stranger.command()[0] == b"READY"
    assert stranger.command()[0] == b"ERROR"
    assert stranger.closed()


# ─── Commands ────────────────────────────────────────────────────────────────

@pytest.mark.parametrize("context", [b"", b"x", b"0123456789abcdef"])
def test_ping_answered_with_context(subscriber: Subscriber, context: bytes):
    subscriber.send(command(b"PING", b"\x00\x64" + context))
    assert subscriber.command() == (b"PONG", context)


def test_ping_long_frame(subscriber: Subscriber):
    """A context is of 16 bytes, so the rest is not returned."""
    subscriber.send(command(b"PING", b"\0\0" + b"c" * 300))
    assert subscriber.command() == (b"PONG", b"c" * 16)


def test_pings_answered_in_order(subscriber: Subscriber):
    contexts = [f"{index}".encode() for index in range(50)]
    subscriber.send(b"".join(command(b"PING", b"\0\0" + context)
        for context in contexts))
    assert [subscriber.command()[1] for _ in contexts] == contexts


@pytest.mark.parametrize("data", [
    command(b"PING", b"\0"),
    command(b"HELLO"),
    frame(b"", _COMMAND),
    frame(b"\x20SUB", _COMMAND),
    command(b"SUBSCRIBE", b"x")[:1].replace(b"\4", b"\5") +
        command(b"SUBSCRIBE", b"x")[1:],
    frame(b""),
    frame(b"\x02hashtx"),
    frame(b"\x01hash", _MORE) + frame(b"tx"),
], ids=["ping_ttl", "unknown", "empty_command", "name_size", "command_more",
        "empty", "message", "parts"])
def test_invalid_message_closed(subscriber: Subscriber, data: bytes):
    subscriber.send(data)
    assert subscriber.closed()


def test_oversized_frame_closed(subscriber: Subscriber):
    """The size is refused as read, before the body."""
    subscriber.send(bytes([_LONG]) + struct.pack(">Q", 1 << 40))
    assert subscriber.closed()


# ─── Subscriptions ───────────────────────────────────────────────────────────

def test_subscriptions_limited(subscriber: Subscriber):
    """One above the limit closes, as a refusal has no message."""
    subscriber.subscribe(*(f"none{index}"
        for index in range(_MAXIMUM_SUBSCRIPTIONS)))
    subscriber.send(command(b"SUBSCRIBE", b"another"))
    assert subscriber.closed()


def test_subscriptions_repeated_count_once(subscriber: Subscriber):
    subscriber.subscribe(*["none"] * (_MAXIMUM_SUBSCRIPTIONS + 1))


def test_subscriptions_canceled_not_counted(subscriber: Subscriber):
    for index in range(_MAXIMUM_SUBSCRIPTIONS + 10):
        subscriber.send(command(b"SUBSCRIBE", f"none{index}".encode()))
        subscriber.send(command(b"CANCEL", f"none{index}".encode()))
    subscriber.settle()


def test_cancel_not_subscribed_ignored(subscriber: Subscriber):
    subscriber.cancel("hashtx", "")


# ─── Notifications listed ────────────────────────────────────────────────────

def test_getzmqnotifications_lists_topics(zmq_config: dict,
        bitcoind_rpc_config: dict):
    """bitcoind lists each topic at each publisher address."""
    try:
        response = requests.post(bitcoind_rpc_config["url"], json={
            "jsonrpc": "1.0", "id": 1, "method": "getzmqnotifications",
            "params": []}, auth=bitcoind_rpc_config["auth"], timeout=10)
    except requests.RequestException as exc:
        pytest.skip(f"needs the bitcoind interface: {exc}")
    if response.status_code == 401:
        pytest.skip("needs the bitcoind credential, see --bitcoind-auth")
    listed = [item for item in response.json()["result"]
              if item["address"].endswith(f":{zmq_config['port']}")]
    assert {item["type"] for item in listed} == \
        {f"pub{topic}" for topic in TOPICS}
    assert all(item["address"].startswith("tcp://") for item in listed)


# ─── Pool notifications ──────────────────────────────────────────────────────

@pytest.fixture(scope="module")
def arrivals(zmq_config: dict):
    """The notifications of some tx arrivals, on one connection."""
    subscriber = Subscriber(zmq_config)
    try:
        subscriber.subscribe("")
        if not subscriber.wait("rawtx", 10, zmq_config["subscription_timeout"]):
            pytest.skip("needs tx arrivals (an open pool)")
        subscriber.drain(_QUIET_SECONDS)
    finally:
        subscriber.close()
    if subscriber.of("hashblock"):
        pytest.skip("a block arrived")
    return subscriber


def test_arrival_topics(arrivals: Subscriber):
    """A tx arrival is of each tx topic."""
    assert arrivals.topics() == {"hashtx", "rawtx", "sequence"}


def test_arrival_sequences(arrivals: Subscriber):
    """Each topic is counted, from zero for the connection."""
    for topic in arrivals.topics():
        assert counted(arrivals.of(topic)), topic


def test_arrival_hashtx_is_of_rawtx(arrivals: Subscriber):
    """The tx hash is in display order, and without witness."""
    hashes = {body for body, _ in arrivals.of("hashtx")}
    first = [tx_hash(body) for body, _ in arrivals.of("rawtx")][:10]
    assert set(first) <= hashes


def test_arrival_sequence_accepted(arrivals: Subscriber):
    """Hash, label and the count of pool notifications."""
    bodies = [body for body, _ in arrivals.of("sequence")]
    assert {len(body) for body in bodies} == {41}
    assert {body[32:33] for body in bodies} == {b"A"}
    counts = [int.from_bytes(body[33:], "little") for body in bodies]
    assert counts == list(range(counts[0], counts[0] + len(counts)))
    assert [body[:32] for body in bodies] == \
        [body for body, _ in arrivals.of("hashtx")]


def test_arrival_tx_known(arrivals: Subscriber, native_config: dict):
    """A published tx is served by its hash, as published."""
    raw, _ = arrivals.of("rawtx")[0]
    try:
        response = requests.get(f"{native_config['base_url']}/tx/"
            f"{tx_hash(raw).hex()}?format=data&witness=true", timeout=10)
    except requests.RequestException as exc:
        pytest.skip(f"needs the native interface: {exc}")
    assert response.status_code == 200
    assert response.content == raw


def test_arrival_only_to_subscription(subscribers, zmq_config: dict):
    """A connection receives the topics that its prefixes match."""
    cases = {"hash": {"hashtx"}, "rawt": {"rawtx"}, "hashtx2": set(),
             "HASHTX": set(), "s": {"sequence"}}
    open_to = {}
    for prefix in cases:
        open_to[prefix] = subscribers()
        open_to[prefix].subscribe(prefix)
    unsubscribed = subscribers()
    if not open_to["hash"].wait("hashtx", 3,
            zmq_config["subscription_timeout"]):
        pytest.skip("needs tx arrivals (an open pool)")
    for item in open_to.values():
        item.drain(_QUIET_SECONDS)
    unsubscribed.settle()
    blocks = {"hashblock", "rawblock"}
    assert {prefix: item.topics() - blocks
        for prefix, item in open_to.items()} == cases
    assert unsubscribed.received == []


def test_arrival_canceled(subscribers, zmq_config: dict):
    """Cancel ends a topic, unless another prefix still matches it."""
    witness, canceled, matched = subscribers(), subscribers(), subscribers()
    for item in (witness, canceled, matched):
        item.subscribe("hashtx")
    matched.subscribe("hash")
    canceled.cancel("hashtx")
    matched.cancel("hashtx")
    canceled.received.clear()
    before = len(matched.received)
    start = len(witness.received)
    if not witness.wait("hashtx", start + 3,
            zmq_config["subscription_timeout"]):
        pytest.skip("needs tx arrivals (an open pool)")
    canceled.settle()
    assert canceled.received == []
    assert matched.wait("hashtx", before + 1, _QUIET_SECONDS)


def test_arrival_message_dialect(subscriber: Subscriber, zmq_config: dict):
    """A 3.0 peer subscribes by message: one byte and the prefix."""
    subscriber.send(frame(b"\x01hashtx"))
    if not subscriber.wait("hashtx", 1, zmq_config["subscription_timeout"]):
        pytest.skip("needs tx arrivals (an open pool)")
    subscriber.send(frame(b"\x00hashtx"))
    subscriber.settle()
    subscriber.received.clear()
    subscriber.drain(_QUIET_SECONDS)
    assert subscriber.received == []


# ─── Block notifications (regtest) ───────────────────────────────────────────

@pytest.fixture
def miner(stratum_sl_config: dict):
    """A stratum local miner, its blocks trivial (regtest)."""
    out = Miner(stratum_sl_config)
    try:
        out.register()
        yield out
    finally:
        out.close()


def test_block_each_topic(subscriber: Subscriber, miner: Miner):
    """A block is published to each topic, and is the one that was mined."""
    subscriber.subscribe("")
    share = miner.solve()
    coinbase = dsha256(miner.coinbase(share))[::-1]
    hash = bytes.fromhex(miner.mine())
    for topic in TOPICS:
        assert subscriber.wait(topic, 1, subscriber.timeout), topic
    subscriber.drain(_QUIET_SECONDS)
    assert subscriber.of("hashblock") == [(hash, 0)]
    assert subscriber.of("sequence") == [(hash + b"C", 0)]
    assert subscriber.of("hashtx") == [(coinbase, 0)]

    (block, sequence), = subscriber.of("rawblock")
    assert sequence == 0
    assert dsha256(block[:80])[::-1] == hash
    assert block_txs(block) == [coinbase]
    (tx, sequence), = subscriber.of("rawtx")
    assert sequence == 0
    assert tx == block[81:]


def test_block_sequences(subscriber: Subscriber, miner: Miner):
    """Blocks are published in order and counted."""
    subscriber.subscribe("hashblock", "sequence")
    hashes = [bytes.fromhex(miner.mine(rolled=index)) for index in range(3)]
    assert subscriber.wait("hashblock", 3, subscriber.timeout)
    assert subscriber.wait("sequence", 3, subscriber.timeout)
    assert subscriber.of("hashblock") == list(zip(hashes, range(3)))
    assert subscriber.of("sequence") == \
        [(hash + b"C", index) for index, hash in enumerate(hashes)]


def test_block_sequence_is_of_connection(subscribers, miner: Miner):
    """A later subscriber counts from zero."""
    first = subscribers()
    first.subscribe("hashblock")
    miner.mine()
    assert first.wait("hashblock", 1, first.timeout)
    second = subscribers()
    second.subscribe("hashblock")
    hash = bytes.fromhex(miner.mine())
    assert first.wait("hashblock", 2, first.timeout)
    assert second.wait("hashblock", 1, second.timeout)
    assert first.of("hashblock")[1] == (hash, 1)
    assert second.of("hashblock") == [(hash, 0)]


def test_block_canceled_not_counted(subscriber: Subscriber, miner: Miner):
    """No gap is shown for what was not subscribed."""
    subscriber.subscribe("hashblock")
    first = bytes.fromhex(miner.mine())
    assert subscriber.wait("hashblock", 1, subscriber.timeout)
    subscriber.cancel("hashblock")
    miner.mine()
    subscriber.drain(_QUIET_SECONDS)
    subscriber.subscribe("hashblock")
    third = bytes.fromhex(miner.mine())
    assert subscriber.wait("hashblock", 2, subscriber.timeout)
    assert subscriber.of("hashblock") == [(first, 0), (third, 1)]


def _candidate(previous: bytes, height: int, ntime: int, salt: int) -> bytes:
    """
    A block of only a coinbase, mined to the regtest limit. The coinbase is
    locked to the prior height and not final (bip54).
    """
    number = height.to_bytes((height.bit_length() + 8) // 8, "little")
    push = bytes([0x50 + height]) if height <= 16 else \
        bytes([len(number)]) + number
    script = push + b"\x08" + struct.pack("<Q", salt)
    coinbase = struct.pack("<IB", 2, 1) + bytes(32) + b"\xff" * 4 + \
        bytes([len(script)]) + script + b"\xfe" + b"\xff" * 3 + b"\x01" + \
        struct.pack("<Q", 0) + b"\x01\x51" + struct.pack("<I", height - 1)
    head = struct.pack("<I", 0x20000000) + previous + dsha256(coinbase) + \
        struct.pack("<II", ntime, 0x207fffff)
    for nonce in range(1 << 16):
        header = head + struct.pack("<I", nonce)
        if int.from_bytes(dsha256(header), "little") <= 0x7fffff << 232:
            return header + b"\x01" + coinbase
    pytest.fail("no nonce")


def test_block_reorganized(subscriber: Subscriber, miner: Miner,
        bitcoind_rpc_config: dict, native_config: dict):
    """
    A replaced block is disconnected before its replacement is connected. A
    submitted block is prioritized, so the first replaces one of equal work.
    Only connected blocks are of the block topics.
    """
    parent, height = miner.job["previous"], miner.job["height"]
    replaced = bytes.fromhex(miner.mine())
    subscriber.subscribe("hashblock", "rawblock", "sequence")

    blocks, previous = [], parent
    for index in range(2):
        block = _candidate(previous, height + index,
            miner.job["ntime"] + index, time.time_ns())
        blocks.append(block)
        previous = dsha256(block[:80])
        try:
            response = requests.post(bitcoind_rpc_config["url"], json={
                "jsonrpc": "1.0", "id": 1, "method": "submitblock",
                "params": [block.hex()]}, auth=bitcoind_rpc_config["auth"],
                timeout=10)
        except requests.RequestException as exc:
            pytest.skip(f"needs the bitcoind interface: {exc}")
        assert response.json()["result"] is None, response.text

    hashes = [dsha256(block[:80])[::-1] for block in blocks]
    assert subscriber.wait("sequence", 3, subscriber.timeout)
    subscriber.drain(_QUIET_SECONDS)
    assert native_top(native_config)["hash"] == hashes[1].hex()
    assert subscriber.of("sequence") == [(replaced + b"D", 0),
        (hashes[0] + b"C", 1), (hashes[1] + b"C", 2)]
    assert subscriber.of("hashblock") == [(hashes[0], 0), (hashes[1], 1)]
    assert subscriber.of("rawblock") == [(blocks[0], 0), (blocks[1], 1)]


# ─── Block notifications (slow) ──────────────────────────────────────────────

@pytest.mark.slow
def test_next_block(subscriber: Subscriber, zmq_config: dict,
        native_config: dict):
    """A real block: its hash is the top, its txs are each published."""
    subscriber.subscribe("")
    if not subscriber.wait("hashblock", 1, zmq_config["subscription_timeout"]):
        pytest.skip("no block within --subscription-timeout")
    assert subscriber.wait("rawblock", 1, subscriber.timeout)
    subscriber.drain(_QUIET_SECONDS * 2)
    hash = subscriber.of("hashblock")[0][0]
    raw = subscriber.of("rawblock")[0][0]
    assert dsha256(raw[:80])[::-1] == hash
    assert (hash + b"C") in [body for body, _ in subscriber.of("sequence")]
    for topic in subscriber.topics():
        assert counted(subscriber.of(topic)), topic

    txs = set(block_txs(raw))
    assert txs <= {body for body, _ in subscriber.of("hashtx")}
    assert txs <= {tx_hash(body) for body, _ in subscriber.of("rawtx")}
    if len(subscriber.of("hashblock")) == 1:
        assert native_top(native_config)["hash"] == hash.hex()
