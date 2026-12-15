"""
Tests for the libbitcoin-server stratum local service.

Stratum local is a binary mining protocol for one miner per connection: each
message is one single segment Cap'n Proto stream, over TCP or as a binary
websocket message. The miner registers, is answered with its session
extranonce, its target and a job, and submits shares of the job:

    RegisterRequest  ->
                     <-  RegisterResponse, SetTarget, MiningJob
    SubmitShare      ->
                     <-  ShareResponse

The encoding, bounds and reasons are those of the draft specification:
github.com/mutatrum/stratum-local spec/bip-stratum-local.md

A share that is late or short of its target is answered and the connection
kept, one that cannot be valid is answered and the connection dropped.

The coinbase is closed (the server's, the miner rolls its extranonce) or open
(graffiti_budget, miner_outputs: the miner adds graffiti, or the outputs that
allocate the reward). The tests read which it is from the job.

These tests build the coinbase, merkle root and header from the job as a
miner does. Accepted shares need a target that is reachable by hashing in
python, so they run on regtest, where each share is a block, and skip
elsewhere. The rest runs on any network:

    [stratum_sl]
    bind = 127.0.0.1:3338
    connections = 16
    minimum_difficulty = 0.00000001
    payout_address = bcrt1q...          # closed
    # graffiti_budget = 20              # open
    # miner_outputs = 2                 # open, without payout_address

Run with:
    pytest test_stratum_sl.py
    pytest test_stratum_sl.py --stratum-sl-port=3338 --native-port=8181
"""

from __future__ import annotations

import secrets
import socket
import struct
import time

import pytest
import requests
import websocket

from test_stratum_v1 import (dsha256, expand, native_top, parse_coinbase,
                             script_height, tries)

# StratumMessage union discriminants.
REGISTER_REQUEST = 0
REGISTER_RESPONSE = 1
MINING_JOB = 2
SUBMIT_SHARE = 3
SHARE_RESPONSE = 4
SET_TARGET = 5

# RegisterResponse and ShareResponse status.
ACCEPTED, STALE, REJECTED = 0, 1, 2

# General purpose version bits (bip320).
ROLLING_MASK = 0x1fffe000

_MAXIMUM_IDENTITY = 64
_MAXIMUM_EXTRANONCE = 16
_MAXIMUM_WEIGHT = 4_000_000
_TIMESTAMP_LIMIT = 2 * 60 * 60

# Hashes a share may take on average (seconds in python).
_SOLVABLE_TRIES = 1 << 20

# Seconds without a message that show none is sent.
_QUIET_SECONDS = 1.0

# An anyone can spend witness program (p2wsh of no known script).
_OUTPUT_SCRIPT = b"\x00\x20" + bytes(range(32))


# ─── Cap'n Proto ─────────────────────────────────────────────────────────────

def _pad(data: bytes) -> bytes:
    return data + bytes(-len(data) % 8)


def encode(identifier: int, data: bytes, *pointers: bytes) -> bytes:
    """
    The stream of a message: the union (its discriminant and one struct) and
    the struct of data words and byte lists, a null pointer when empty.
    """
    words, lists = [], b""
    for index, value in enumerate(pointers):
        offset = len(pointers) - index - 1 + len(lists) // 8
        words.append(1 | offset << 2 | (2 | len(value) << 3) << 32
            if value else 0)
        lists += _pad(value)

    data = _pad(data)
    body = struct.pack("<QQQ", (1 | 1 << 16) << 32, identifier,
        (len(data) // 8 | len(pointers) << 16) << 32) + data
    body += struct.pack(f"<{len(words)}Q", *words) + lists
    return struct.pack("<II", 0, len(body) // 8) + body


def text(value: str) -> bytes:
    """A text list, null terminated, empty as a null pointer."""
    return value.encode() + b"\0" if value else b""


def _struct(body: bytes, at: int) -> tuple[bytes, list[bytes]]:
    """The data and byte lists of the struct the pointer at the word is to."""
    pointer = struct.unpack_from("<Q", body, at * 8)[0]
    assert pointer & 3 == 0, "not a struct pointer"
    start = at + 1 + (pointer >> 2 & 0x3fffffff)
    words, count = pointer >> 32 & 0xffff, pointer >> 48
    lists = []
    for index in range(start + words, start + words + count):
        value = struct.unpack_from("<Q", body, index * 8)[0]
        if not value:
            lists.append(b"")
            continue
        assert value & 3 == 1 and value >> 32 & 7 == 2, "not a byte list"
        first = (index + 1 + (value >> 2 & 0x3fffffff)) * 8
        size = value >> 35
        assert first + size <= len(body), "list exceeds the message"
        lists.append(body[first:first + size])
    return body[start * 8:(start + words) * 8], lists


def decode(stream: bytes) -> tuple[int, dict]:
    """The discriminant and fields of a message sent by the server."""
    segments, size = struct.unpack_from("<II", stream)
    assert segments == 0, "more than one segment"
    body = stream[8:]
    assert len(body) == size * 8
    root = struct.unpack_from("<Q", body)[0]
    start = 1 + (root >> 2 & 0x3fffffff)
    identifier = struct.unpack_from("<H", body, start * 8)[0]
    data, lists = _struct(body, start + (root >> 32 & 0xffff))
    return identifier, _DECODERS[identifier](data, lists)


def _text(data: bytes) -> str:
    assert not data or data[-1] == 0, "text is not terminated"
    return data[:-1].decode()


def _register_response(data: bytes, lists: list[bytes]) -> dict:
    status, _, magic = struct.unpack_from("<HHI", data)
    return {"status": status, "magic": magic, "identity": _text(lists[0]),
            "agent": _text(lists[1]), "extranonce": lists[2],
            "reason": _text(lists[3])}


def _mining_job(data: bytes, lists: list[bytes]) -> dict:
    names = ("job_id", "rolling_mask", "coinbase_version", "sequence",
             "lock_time", "vout_count", "tx_count", "version", "ntime",
             "nbits", "height", "total_sats", "unallocated_sats",
             "weight_budget", "graffiti_budget", "script_sig_len")
    out = dict(zip(names, struct.unpack_from("<5I2H4I2QI2B", data)))
    path = lists[4]
    assert len(path) % 32 == 0
    out.update(head=lists[0], graffiti=lists[1], tail=lists[2],
               vouts=lists[3], previous=lists[5],
               path=[path[i:i + 32] for i in range(0, len(path), 32)])
    return out


def _share_response(data: bytes, lists: list[bytes]) -> dict:
    share_id, found, status, job_id = struct.unpack_from("<BBHI", data)
    return {"share_id": share_id, "job_id": job_id, "status": status,
            "found": bool(found & 1), "reason": _text(lists[0])}


def _set_target(data: bytes, lists: list[bytes]) -> dict:
    assert len(lists[0]) == 32
    return {"target": int.from_bytes(lists[0], "little"),
            "target_id": data[0]}


_DECODERS = {REGISTER_RESPONSE: _register_response, MINING_JOB: _mining_job,
             SHARE_RESPONSE: _share_response, SET_TARGET: _set_target}


def register_request(identity: str, agent: str, rate: int) -> bytes:
    return encode(REGISTER_REQUEST, struct.pack("<Q", rate), text(identity),
        text(agent))


def submit_share(share: dict) -> bytes:
    data = struct.pack("<BBH5I", share["share_id"], share["target_id"],
        share["vout_count"], share["job_id"], share["nonce"], share["ntime"],
        share["version"], share["weight_need"])
    return encode(SUBMIT_SHARE, data, share["extranonce"], share["graffiti"],
        share["vouts"])


# ─── Client ──────────────────────────────────────────────────────────────────

class Closed(Exception):
    """The server closed the connection."""


class TcpTransport:
    """Messages framed by their segment table."""

    def __init__(self, config: dict):
        self.sock = socket.create_connection(
            (config["host"], config["port"]), timeout=config["timeout"])
        self.buffer = b""

    def close(self):
        self.sock.close()

    def send(self, data: bytes):
        self.sock.sendall(data)

    def _fill(self, size: int):
        while len(self.buffer) < size:
            try:
                data = self.sock.recv(65536)
            except socket.timeout:
                raise TimeoutError() from None
            except ConnectionError:
                raise Closed() from None
            if not data:
                raise Closed()
            self.buffer += data

    def receive(self, timeout: float) -> bytes:
        self.sock.settimeout(timeout)
        self._fill(8)
        segments, words = struct.unpack_from("<II", self.buffer)
        assert segments == 0, "more than one segment"
        size = 8 + words * 8
        self._fill(size)
        out, self.buffer = self.buffer[:size], self.buffer[size:]
        return out


class WsTransport:
    """Each message one binary websocket message."""

    def __init__(self, config: dict):
        self.socket = websocket.create_connection(
            f"ws://{config['host']}:{config['port']}/",
            timeout=config["timeout"])

    def close(self):
        self.socket.close()

    def send(self, data: bytes):
        self.socket.send_binary(data)

    def receive(self, timeout: float) -> bytes:
        self.socket.settimeout(timeout)
        try:
            data = self.socket.recv()
        except websocket.WebSocketTimeoutException:
            raise TimeoutError() from None
        except (websocket.WebSocketConnectionClosedException,
                ConnectionError):
            raise Closed() from None
        if not data:
            raise Closed()
        assert isinstance(data, bytes), "not a binary message"
        return data


class Miner:
    """A stratum local connection, the job and target the last received."""

    def __init__(self, config: dict, transport=TcpTransport):
        self.timeout = config["timeout"]
        try:
            self.transport = transport(config)
        except (OSError, websocket.WebSocketException) as exc:
            pytest.skip(f"Cannot connect to the stratum local service: {exc}")
        self.session: dict | None = None
        self.target: dict | None = None
        self.job: dict | None = None
        self.order: list[int] = []

    def close(self):
        self.transport.close()

    def send(self, data: bytes):
        self.transport.send(data)

    def receive(self, timeout: float | None = None) -> tuple[int, dict]:
        """The next message, a job or target also becoming the current."""
        identifier, fields = decode(self.transport.receive(
            timeout or self.timeout))
        self.order.append(identifier)
        if identifier == SET_TARGET:
            self.target = fields
        elif identifier == MINING_JOB:
            self.job = fields
        return identifier, fields

    def wait(self, kind: int, timeout: float | None = None) -> dict:
        """The next message of the kind, passing jobs and targets."""
        deadline = time.monotonic() + (timeout or self.timeout)
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError()
            identifier, fields = self.receive(remaining)
            if identifier == kind:
                return fields
            assert identifier in (SET_TARGET, MINING_JOB), \
                f"unexpected message {identifier}: {fields}"

    def closed(self) -> bool:
        """True once the server closes, false if it does not."""
        deadline = time.monotonic() + self.timeout
        try:
            while time.monotonic() < deadline:
                self.receive(deadline - time.monotonic())
        except Closed:
            return True
        except (TimeoutError, ValueError):
            pass
        return False

    def register(self, identity: str = "test", rate: int = 1) -> dict:
        """Register, returning the response once the first job is received."""
        self.send(register_request(identity, "endpoint-test/1", rate))
        self.session = self.wait(REGISTER_RESPONSE)
        if self.session["status"] == ACCEPTED:
            self.wait(MINING_JOB)
        return self.session

    # Job.

    @property
    def open(self) -> bool:
        """The miner may add to the coinbase."""
        return not self.job["script_sig_len"]

    @property
    def managed(self) -> bool:
        """The miner allocates the reward."""
        return self.open and not self.job["vouts"].startswith(
            struct.pack("<Q", self.job["total_sats"]))

    def extranonce(self, rolled: int = 0) -> bytes:
        """A whole extranonce, the session's and the miner's."""
        prefix = self.session["extranonce"]
        size = 4 if self.open else self.job["script_sig_len"] - \
            len(self.job["head"]) - len(prefix)
        return prefix + rolled.to_bytes(size, "little")

    def share(self, rolled: int = 0, **fields) -> dict:
        """A share of the current job, valid but for its work."""
        vouts, count = b"", 0
        if self.job["unallocated_sats"]:
            vouts, count = output(self.job["unallocated_sats"]), 1
        out = {"share_id": 1, "target_id": self.target["target_id"],
               "job_id": self.job["job_id"], "nonce": 0,
               "ntime": self.job["ntime"], "version": self.job["version"],
               "extranonce": self.extranonce(rolled), "graffiti": b"",
               "vout_count": count, "vouts": vouts, "weight_need": 1000}
        out.update(fields)
        return out

    def coinbase(self, share: dict) -> bytes:
        """The coinbase of the share, without witness."""
        job = self.job
        script = job["head"] + share["extranonce"] + job["graffiti"] + \
            share["graffiti"] + job["tail"]
        return struct.pack("<IB", job["coinbase_version"], 1) + bytes(32) + \
            b"\xff\xff\xff\xff" + bytes([len(script)]) + script + \
            struct.pack("<I", job["sequence"]) + \
            bytes([job["vout_count"] + share["vout_count"]]) + \
            share["vouts"] + job["vouts"] + struct.pack("<I", job["lock_time"])

    def header(self, share: dict) -> bytes:
        root = dsha256(self.coinbase(share))
        for hash in self.job["path"]:
            root = dsha256(root + hash)
        return struct.pack("<I", share["version"]) + self.job["previous"] + \
            root + struct.pack("<III", share["ntime"], self.job["nbits"],
                share["nonce"])

    def work(self, share: dict) -> int:
        return int.from_bytes(dsha256(self.header(share)), "little")

    # Shares.

    def submit(self, share: dict) -> dict:
        """Submit the share and return its response."""
        self.send(submit_share(share))
        return self.wait(SHARE_RESPONSE)

    def short(self, **fields) -> dict:
        """A share whose hash meets neither its target nor the block's."""
        limit = max(self.target["target"], expand(self.job["nbits"]))
        share = self.share(**fields)
        for nonce in range(1000):
            share["nonce"] = nonce
            if self.work(share) > limit:
                return share
        pytest.fail("no hash above the target")

    def solve(self, **fields) -> dict:
        """A share whose hash meets its target, skipping if unreachable."""
        if tries(self.target["target"]) > _SOLVABLE_TRIES:
            pytest.skip("the share target is not reachable in python, lower "
                        "[stratum_sl] minimum_difficulty (regtest)")
        share = self.share(**fields)
        while self.work(share) > self.target["target"]:
            share["nonce"] += 1
        return share

    def mine(self, **fields) -> str:
        """Find a block, returning its hash once its successor job is sent."""
        if tries(expand(self.job["nbits"])) > _SOLVABLE_TRIES:
            pytest.skip("the block target is not reachable in python "
                        "(needs regtest)")
        share = self.solve(**fields)
        while self.work(share) > expand(self.job["nbits"]):
            share["nonce"] += 1
        hash = dsha256(self.header(share))
        response = self.submit(share)
        assert (response["status"], response["reason"]) == (ACCEPTED, "")
        assert response["found"]
        while self.job["previous"] != hash:
            self.wait(MINING_JOB)
        return hash[::-1].hex()


def output(value: int, script: bytes = _OUTPUT_SCRIPT) -> bytes:
    """A serialized output."""
    return struct.pack("<Q", value) + bytes([len(script)]) + script


@pytest.fixture
def connection(stratum_sl_config: dict):
    """A connection that has not registered."""
    out = Miner(stratum_sl_config)
    yield out
    out.close()


@pytest.fixture
def miner(connection: Miner) -> Miner:
    """A registered connection with its first job."""
    connection.register()
    assert connection.session["status"] == ACCEPTED
    return connection


# ─── Encoding (no server) ────────────────────────────────────────────────────
# github.com/mutatrum/stratum-local spec/bip-stratum-local/test-vectors.md

_REGISTER_REQUEST = bytes.fromhex(
    "0000000009000000000000000100010000000000000000000000000001000200"
    "0088526a740000000500000032000000050000006a0000006178653031000000"
    "42697461786520556c74726100000000")
_REGISTER_RESPONSE = bytes.fromhex(
    "000000000b000000000000000100010001000000000000000000000001000400"
    "00000000f9beb4d90d0000003a0000000d000000320000000d00000022000000"
    "0000000000000000706f6f6c3031000072656164790000000102030400000000")
_MINING_JOB = bytes.fromhex(
    "0000000024000000000000000100010002000000000000000000000008000600"
    "65000000e0ffff1f02000000ffffffff00000000010004000000002000f15365"
    "978a051740d10c00a04f9b1500000000a04f9b1500000000401f000020000000"
    "150000003a000000000000000000000000000000000000000d0000007a010000"
    "21000000020200003d000000020100000320a107534cff000000000000000000"
    "266a24aa21a9ed00000000000000000000000000000000000000000000000000"
    "0000000000000000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
    "aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
    "bbbbbbbbbbbbbbbbab948491071265ad552351d0ad625745668da54b01720100"
    "0000000000000000")
_SUBMIT_SHARE = bytes.fromhex(
    "0000000010000000000000000100010003000000000000000000000003000300"
    "5400010065000000795634120af1536500200020840200000900000042000000"
    "090000002a000000090000001201000001020304000002016178653031000000"
    "a04f9b15000000001976a9141111111111111111111111111111111111111111"
    "88ac000000000000")
_SHARE_RESPONSE = bytes.fromhex(
    "0000000005000000000000000100010004000000000000000000000001000100"
    "54000000650000000000000000000000")
_TARGET = bytes.fromhex(
    "0000000009000000000000000100010005000000000000000000000001000100"
    "0700000000000000010000000201000000000000000000000000000000000000"
    "00000000000000000000000000000100")


def test_vector_register_request():
    assert register_request("axe01", "Bitaxe Ultra", 500_000_000_000) == \
        _REGISTER_REQUEST


def test_vector_submit_share():
    output = struct.pack("<Q", 362500000) + bytes.fromhex(
        "1976a914111111111111111111111111111111111111111188ac")
    assert submit_share({"share_id": 0x54, "target_id": 0, "vout_count": 1,
        "job_id": 101, "nonce": 0x12345679, "ntime": 0x6553f10a,
        "version": 0x20002000, "weight_need": 0x284,
        "extranonce": bytes.fromhex("0102030400000201"),
        "graffiti": b"axe01", "vouts": output}) == _SUBMIT_SHARE


def test_vector_register_response():
    assert decode(_REGISTER_RESPONSE) == (REGISTER_RESPONSE, {
        "status": ACCEPTED, "magic": 0xd9b4bef9, "identity": "pool01",
        "agent": "ready", "extranonce": b"\1\2\3\4",
        "reason": ""})


def test_vector_mining_job():
    identifier, job = decode(_MINING_JOB)
    assert identifier == MINING_JOB
    assert job["job_id"] == 101
    assert job["rolling_mask"] == 0x1fffffe0
    assert job["nbits"] == 0x17058a97
    assert job["height"] == 840000
    assert job["total_sats"] == job["unallocated_sats"] == 362500000
    assert job["head"] == bytes.fromhex("0320a107534cff")
    assert job["path"] == [b"\xaa" * 32, b"\xbb" * 32]
    assert len(job["previous"]) == 32


def test_vector_share_response():
    assert decode(_SHARE_RESPONSE) == (SHARE_RESPONSE, {"share_id": 0x54,
        "job_id": 101, "status": ACCEPTED, "found": False, "reason": ""})


def test_vector_set_target():
    assert decode(_TARGET) == (SET_TARGET, {"target_id": 7,
        "target": 1 << 240})


# ─── Registration ────────────────────────────────────────────────────────────

def test_register_accepted(miner: Miner):
    session = miner.session
    assert session["reason"] == ""
    assert session["agent"].startswith("/libbitcoin:")
    assert session["magic"]
    assert 4 <= len(session["extranonce"]) <= 8


def test_register_response_order(miner: Miner):
    """The response is first, then the target precedes the job it is for."""
    assert miner.order == [REGISTER_RESPONSE, SET_TARGET, MINING_JOB]


def test_register_session_extranonce_is_unique(miner: Miner,
        stratum_sl_config: dict):
    other = Miner(stratum_sl_config)
    try:
        other.register()
        assert other.session["extranonce"] != miner.session["extranonce"]
        assert other.session["magic"] == miner.session["magic"]
    finally:
        other.close()


def test_register_empty_identity_accepted(connection: Miner):
    assert connection.register("")["status"] == ACCEPTED


def test_register_maximum_identity_accepted(connection: Miner):
    assert connection.register("x" * _MAXIMUM_IDENTITY)["status"] == ACCEPTED


def test_register_long_identity_rejected(connection: Miner):
    response = connection.register("x" * (_MAXIMUM_IDENTITY + 1))
    assert response["status"] == REJECTED
    assert response["reason"] == "invalid-identity"
    assert response["extranonce"] == b""
    assert connection.closed()


def test_register_again_closed(miner: Miner):
    """A connection is of one miner."""
    miner.send(register_request("again", "endpoint-test/1", 1))
    assert miner.closed()


def test_register_rate_does_not_ease_target(miner: Miner,
        stratum_sl_config: dict):
    """A faster miner has no easier target than a slower one."""
    other = Miner(stratum_sl_config)
    try:
        other.register(rate=10 ** 15)
        assert other.target["target"] <= miner.target["target"]
    finally:
        other.close()


def test_register_over_websocket(stratum_sl_config: dict):
    """The same messages are served over websocket."""
    other = Miner(stratum_sl_config, WsTransport)
    try:
        assert other.register()["status"] == ACCEPTED
        assert other.order == [REGISTER_RESPONSE, SET_TARGET, MINING_JOB]
        response = other.submit(other.short())
        assert response["reason"] == "low-difficulty"
    finally:
        other.close()


# ─── Framing ─────────────────────────────────────────────────────────────────

def test_message_in_fragments(connection: Miner):
    """A message is read whole, however it is segmented by tcp."""
    for byte in register_request("fragments", "endpoint-test/1", 1):
        connection.send(bytes([byte]))
        time.sleep(0.002)
    assert connection.wait(REGISTER_RESPONSE)["status"] == ACCEPTED


def test_messages_coalesced(miner: Miner):
    """Messages of one tcp segment are answered each, in order."""
    shares = [miner.short(share_id=share_id, rolled=share_id)
              for share_id in (7, 8, 9)]
    miner.send(b"".join(submit_share(share) for share in shares))
    assert [miner.wait(SHARE_RESPONSE)["share_id"] for _ in shares] == \
        [7, 8, 9]


@pytest.mark.parametrize("stream", [
    struct.pack("<IIII", 1, 1, 1, 0) + bytes(16),
    struct.pack("<II", 0, 0),
    struct.pack("<II", 0, 1 << 24),
    b"\xff" * 64,
    encode(9, bytes(8)),
], ids=["segments", "empty", "oversized", "noise", "unknown"])
def test_invalid_message_closed(miner: Miner, stream: bytes):
    miner.send(stream)
    assert miner.closed()


# ─── Target and job ──────────────────────────────────────────────────────────

def test_target_not_above_maximum_nor_zero(miner: Miner):
    assert 0 < miner.target["target"] < 1 << 256


def test_target_not_below_block(miner: Miner):
    """A share is never harder than the block."""
    assert miner.target["target"] >= expand(miner.job["nbits"])


def test_job_rolling_mask(miner: Miner):
    assert miner.job["rolling_mask"] in (ROLLING_MASK, 0)


def test_job_builds_on_top(miner: Miner, native_config: dict):
    """The job is of the block after the confirmed top."""
    for _ in range(3):
        try:
            top = native_top(native_config)
        except requests.RequestException as exc:
            pytest.skip(f"needs the native interface: {exc}")
        try:
            while True:
                miner.wait(MINING_JOB, _QUIET_SECONDS)
        except TimeoutError:
            pass
        if native_top(native_config)["hash"] == top["hash"]:
            break
    assert miner.job["previous"][::-1].hex() == top["hash"]
    assert miner.job["height"] == top["height"] + 1


def test_job_coinbase(miner: Miner):
    """The template is a coinbase of the height that pays what it declares."""
    job = miner.job
    coinbase = parse_coinbase(miner.coinbase(miner.share()))
    assert coinbase["inputs"] == 1
    assert coinbase["prevout"] == bytes(32) + b"\xff" * 4
    assert script_height(coinbase["script"]) == job["height"]
    assert 2 <= len(coinbase["script"]) <= 100
    assert sum(value for value, _ in coinbase["outputs"]) == job["total_sats"]


def test_job_script_size(miner: Miner):
    """The closed script size is declared, the open is the miner's."""
    size = len(miner.job["head"]) + len(miner.extranonce()) + \
        len(miner.job["graffiti"]) + len(miner.job["tail"])
    assert miner.job["script_sig_len"] in (0, size)
    assert bool(miner.job["script_sig_len"]) is not miner.open


def test_job_witness_commitment(miner: Miner):
    """The server's outputs include one witness commitment, of no value."""
    commitments = [(value, script) for value, script in
        parse_coinbase(miner.coinbase(miner.share()))["outputs"]
        if script.startswith(bytes.fromhex("6a24aa21a9ed"))]
    assert len(commitments) == 1
    assert commitments[0][0] == 0
    assert len(commitments[0][1]) == 38


def test_job_merkle_path_of_tx_count(miner: Miner):
    """The path has one hash for each level above the coinbase."""
    count = miner.job["tx_count"]
    assert count >= 1
    assert len(miner.job["path"]) == (count - 1).bit_length()


def test_job_unallocated(miner: Miner):
    """The miner allocates all of the reward, or none."""
    job = miner.job
    assert job["unallocated_sats"] in (0, job["total_sats"])
    if job["unallocated_sats"]:
        assert miner.open


def test_job_weight_budget_holds_extranonce(miner: Miner):
    size = len(miner.extranonce()) + miner.job["graffiti_budget"]
    assert miner.job["weight_budget"] >= 4 * size


# ─── Shares answered, connection kept ────────────────────────────────────────

def answered(miner: Miner, share: dict, status: int, reason: str):
    """The share has the response, and the connection answers another."""
    response = miner.submit(share)
    assert response == {"share_id": share["share_id"],
        "job_id": share["job_id"], "status": status, "found": False,
        "reason": reason}
    again = miner.submit(miner.short(share_id=99, rolled=77))
    assert again["share_id"] == 99


def test_share_low_difficulty(miner: Miner):
    answered(miner, miner.short(share_id=200), REJECTED, "low-difficulty")


def test_share_version_rolled(miner: Miner):
    """The general purpose version bits may be rolled."""
    if not miner.job["rolling_mask"]:
        pytest.skip("the job is signed, its version is not rolled")
    share = miner.short(version=miner.job["version"] ^ ROLLING_MASK)
    answered(miner, share, REJECTED, "low-difficulty")


def test_share_time_rolled(miner: Miner):
    share = miner.short(ntime=miner.job["ntime"] + 1)
    answered(miner, share, REJECTED, "low-difficulty")


def test_share_unknown_target_stale(miner: Miner):
    """A target not known is of no use but to the block."""
    share = miner.short(target_id=(miner.target["target_id"] + 100) % 256)
    answered(miner, share, STALE, "stale-target")


def test_share_unknown_job_stale(miner: Miner):
    share = miner.short(job_id=miner.job["job_id"] + 1_000_000)
    answered(miner, share, STALE, "stale-job")


def test_share_time_too_old(miner: Miner):
    share = miner.short(ntime=miner.job["ntime"] - 1)
    answered(miner, share, REJECTED, "time-too-old")


def test_share_time_too_new(miner: Miner):
    share = miner.short(ntime=int(time.time()) + _TIMESTAMP_LIMIT + 600)
    answered(miner, share, REJECTED, "time-too-new")


def test_share_superseded_target_stale(miner: Miner):
    """A share of a target supersedes the targets before it."""
    target_id = miner.target["target_id"]
    if not target_id:
        pytest.skip("the target was not set")
    miner.submit(miner.short())
    share = miner.short(target_id=target_id - 1)
    answered(miner, share, STALE, "stale-target")


# ─── Shares refused, connection dropped ──────────────────────────────────────

def dropped(miner: Miner, share: dict, reason: str):
    """The share has the reason, and the connection is closed."""
    response = miner.submit(share)
    assert response == {"share_id": share["share_id"],
        "job_id": share["job_id"], "status": REJECTED, "found": False,
        "reason": reason}
    assert miner.closed()


@pytest.mark.xfail(strict=True, raises=Closed, reason="closed without the "
    "specified response: the channel stops on protocol violation first")
def test_share_before_register_dropped(connection: Miner):
    share = {"share_id": 3, "target_id": 0, "job_id": 0, "nonce": 0,
             "ntime": int(time.time()), "version": 0x20000000,
             "extranonce": bytes(8), "graffiti": b"", "vout_count": 0,
             "vouts": b"", "weight_need": 1}
    dropped(connection, share, "invalid-session")


@pytest.mark.parametrize("weight", [0, _MAXIMUM_WEIGHT + 1])
def test_share_weight_need_closed(miner: Miner, weight: int):
    """A weight that cannot be needed is not answered."""
    miner.send(submit_share(miner.short(weight_need=weight)))
    with pytest.raises(Closed):
        miner.wait(SHARE_RESPONSE)


def test_share_version_mask_dropped(miner: Miner):
    share = miner.short(version=miner.job["version"] ^ 1)
    dropped(miner, share, "invalid-version-mask")


def test_share_other_extranonce_dropped(miner: Miner):
    """The extranonce starts with that of the session."""
    other = bytes([miner.extranonce()[0] ^ 1]) + miner.extranonce()[1:]
    dropped(miner, miner.short(extranonce=other), "invalid-extranonce-prefix")


def test_share_short_extranonce_dropped(miner: Miner):
    short = miner.session["extranonce"][:-1]
    dropped(miner, miner.short(extranonce=short), "invalid-extranonce-prefix")


def test_share_long_extranonce_dropped(miner: Miner):
    prefix = miner.session["extranonce"]
    long = prefix + bytes(_MAXIMUM_EXTRANONCE + 1 - len(prefix))
    dropped(miner, miner.short(extranonce=long), "invalid-extranonce-prefix")


def test_share_graffiti_over_budget_dropped(miner: Miner):
    graffiti = b"x" * (miner.job["graffiti_budget"] + 1)
    dropped(miner, miner.short(graffiti=graffiti), "graffiti-budget-exceeded")


def test_share_uncounted_outputs_dropped(miner: Miner):
    share = miner.short(vout_count=0, vouts=output(1000))
    dropped(miner, share, "unexpected-miner-vouts")


# ─── Closed coinbase ─────────────────────────────────────────────────────────

@pytest.fixture
def closed_miner(miner: Miner) -> Miner:
    if miner.open:
        pytest.skip("the coinbase is open")
    return miner


def test_closed_pays_reward(closed_miner: Miner):
    """The server's first output is the whole reward."""
    assert closed_miner.job["unallocated_sats"] == 0
    assert closed_miner.job["graffiti_budget"] == 0
    assert closed_miner.job["vouts"].startswith(
        struct.pack("<Q", closed_miner.job["total_sats"]))


def test_closed_outputs_dropped(closed_miner: Miner):
    share = closed_miner.short(vout_count=1, vouts=output(1000))
    dropped(closed_miner, share, "coinbase-weight-exceeded")


@pytest.mark.parametrize("change", [-1, 1])
def test_closed_extranonce_size_dropped(closed_miner: Miner, change: int):
    """The extranonce is of the declared script size."""
    extranonce = (closed_miner.extranonce() + b"\0")[
        :len(closed_miner.extranonce()) + change]
    share = closed_miner.short(extranonce=extranonce)
    dropped(closed_miner, share, "invalid-scriptsig-length")


# ─── Open coinbase ───────────────────────────────────────────────────────────

@pytest.fixture
def managed_miner(miner: Miner) -> Miner:
    if not miner.job["unallocated_sats"]:
        pytest.skip("the miner does not allocate the reward, set "
                    "[stratum_sl] miner_outputs")
    return miner


def test_open_outputs_split_reward(managed_miner: Miner):
    """Outputs that sum to the reward are valid, so the work is checked."""
    half = managed_miner.job["unallocated_sats"] // 2
    rest = managed_miner.job["unallocated_sats"] - half
    share = managed_miner.short(vout_count=2,
        vouts=output(half) + output(rest))
    answered(managed_miner, share, REJECTED, "low-difficulty")


def test_open_graffiti_within_budget(managed_miner: Miner):
    budget = managed_miner.job["graffiti_budget"]
    if not budget:
        pytest.skip("no [stratum_sl] graffiti_budget")
    share = managed_miner.short(graffiti=b"g" * budget)
    answered(managed_miner, share, REJECTED, "low-difficulty")


def _reward(change: int):
    return lambda sats: (1, output(sats + change))


@pytest.mark.parametrize("outputs, reason", [
    (_reward(1), "reward-overclaim"),
    (_reward(-1), "unallocated-funds-prohibited"),
    (lambda sats: (0, b""), "unallocated-funds-prohibited"),
    (lambda sats: (2, output(sats - 545) + output(545)), "dust-output"),
    (lambda sats: (1, output(sats, b"")), "script0-prohibited"),
    (lambda sats: (2, output(sats)), "malformed-payout-output"),
    (lambda sats: (1, output(sats)[:-1]), "malformed-payout-output"),
    (lambda sats: (1, output(sats) + b"\0"), "payout-output-size-mismatch"),
    (lambda sats: (1, output(sats, b"\x4c")), "malformed-payout-script"),
    (lambda sats: (2, output(sats) + output(0, b"\x6a\xac")),
        "malformed-payout-script"),
], ids=["over", "under", "none", "dust", "empty_script", "missing",
        "truncated", "trailing", "underflow", "op_return_code"])
def test_open_outputs_dropped(managed_miner: Miner, outputs, reason: str):
    count, vouts = outputs(managed_miner.job["unallocated_sats"])
    share = managed_miner.share(vout_count=count, vouts=vouts)
    dropped(managed_miner, share, reason)


def test_open_weight_exceeded_dropped(managed_miner: Miner):
    """The miner's bytes are within the declared weight."""
    data = bytes(managed_miner.job["weight_budget"] // 4)
    script = b"\x6a\x4c" + bytes([min(len(data), 255)]) + data[:255]
    vouts = output(managed_miner.job["unallocated_sats"]) + output(0, script)
    share = managed_miner.share(vout_count=2, vouts=vouts)
    dropped(managed_miner, share, "coinbase-weight-exceeded")


def test_open_sigops_exceeded_dropped(managed_miner: Miner):
    """Signature operations of the miner's outputs are within the reserve."""
    script = b"\xae" * 60
    vouts = output(managed_miner.job["unallocated_sats"], script)
    share = managed_miner.share(vout_count=1, vouts=vouts)
    dropped(managed_miner, share, "coinbase-sigops-exceeded")


# ─── Accepted shares (regtest) ───────────────────────────────────────────────

def test_mine_block(miner: Miner, native_config: dict):
    """A share that meets the block target is the confirmed top."""
    height = miner.job["height"]
    hash = miner.mine(rolled=1)
    assert miner.job["height"] == height + 1
    top = native_top(native_config)
    assert (top["hash"], top["height"]) == (hash, height)


def test_mine_block_rolled_version_and_time(miner: Miner,
        native_config: dict):
    hash = miner.mine(rolled=2, ntime=miner.job["ntime"] + 1,
        version=miner.job["version"] ^ 0x00002000)
    assert native_top(native_config)["hash"] == hash


def test_mine_block_over_websocket(stratum_sl_config: dict,
        native_config: dict):
    other = Miner(stratum_sl_config, WsTransport)
    try:
        other.register()
        hash = other.mine()
        assert native_top(native_config)["hash"] == hash
    finally:
        other.close()


def test_mine_coinbase_confirmed(miner: Miner, native_config: dict):
    """The confirmed coinbase is the one the miner built."""
    fields = {"rolled": 3}
    if miner.job["graffiti_budget"]:
        fields["graffiti"] = b"endpoint-test"
    share = miner.solve(**fields)
    expected = miner.coinbase(share)
    hash = miner.mine(**fields)
    response = requests.get(f"{native_config['base_url']}/block/hash/{hash}"
        "/tx/0?format=json&witness=false", timeout=10)
    tx = response.json()
    script = expected[42:42 + expected[41]]
    assert script[-13:] == b"endpoint-test" or not fields.get("graffiti")
    assert tx["hash"] == dsha256(expected)[::-1].hex()


def test_resubmitted_block_stale(miner: Miner):
    """The job of a found block is superseded by that building on it."""
    share = miner.solve(rolled=4)
    job_id = miner.job["job_id"]
    miner.mine(rolled=4)
    response = miner.submit(share)
    assert response == {"share_id": share["share_id"], "job_id": job_id,
        "status": STALE, "found": False, "reason": "stale-prevhash"}


def test_block_replaces_job_of_other_miner(miner: Miner,
        stratum_sl_config: dict):
    """Each miner is sent the job that builds on the new block."""
    other = Miner(stratum_sl_config)
    try:
        other.register()
        hash = miner.mine(rolled=5)
        while other.job["previous"][::-1].hex() != hash:
            other.wait(MINING_JOB)
        assert other.job["height"] == miner.job["height"]
    finally:
        other.close()


def test_rig_in_mining_snapshot(connection: Miner, admin_config: dict):
    """The admin interface lists the miner once it has an accepted share."""
    agent = f"endpoint-test/{secrets.token_hex(4)}"
    connection.send(register_request("rig.worker", agent, 1))
    connection.session = connection.wait(REGISTER_RESPONSE)
    connection.wait(MINING_JOB)
    height = connection.job["height"]
    hash = connection.mine()
    try:
        snapshot = requests.get(f"{admin_config['base_url']}"
            "/v1/mining?format=json", timeout=10).json()
    except requests.RequestException as exc:
        pytest.skip(f"needs the admin interface: {exc}")
    rig = next(rig for rig in snapshot["rigs"] if rig["client"] == agent)
    assert (rig["service"], rig["transport"]) == ("stratum_sl", "tcp")
    assert rig["accepted"] == rig["blocks"] == 1
    assert rig["shares"][0]["height"] == height
    block = next(item for item in snapshot["blocks"] if item["hash"] == hash)
    assert (block["height"], block["rig"]) == (height, rig["id"])


@pytest.mark.xfail(strict=True, reason="job identifiers are of the session, "
    "specified as of the server (a job is sent to all miners unchanged)")
def test_job_same_for_each_miner(miner: Miner, stratum_sl_config: dict):
    miner.mine(rolled=6)
    other = Miner(stratum_sl_config)
    try:
        other.register()
        if other.job["previous"] != miner.job["previous"]:
            pytest.skip("another block was found")
        assert other.job["job_id"] == miner.job["job_id"]
    finally:
        other.close()


# ─── New block (slow) ────────────────────────────────────────────────────────

@pytest.mark.slow
def test_job_follows_block(miner: Miner, request):
    """A real block replaces the job, whose shares are then stale."""
    previous = miner.job["previous"]
    stale = miner.short()
    deadline = time.monotonic() + float(
        request.config.getoption("--subscription-timeout"))
    while miner.job["previous"] == previous:
        try:
            miner.wait(MINING_JOB, max(0.1, deadline - time.monotonic()))
        except TimeoutError:
            pytest.skip("no block within --subscription-timeout")
    assert miner.submit(stale)["reason"] == "stale-prevhash"
