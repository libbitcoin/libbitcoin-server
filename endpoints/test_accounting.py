"""
Tests for the libbitcoin-server accounting service.

With [accounting] configured the server pushes the events of its mining pool
over websocket, for share accounting outside the node:

    registered      a rig registers, on its first accepted share
    deregistered    a rig closes
    accepted        a share is accepted
    rejected        a share of a registered rig is rejected
    found           a share is a block, which is submitted

The service is websocket only, takes no request and has no snapshot: each
event is one text frame, {"notify":"mining","data":{<event>:{...}}}, sent to
the sockets open when it happens.

These tests open the feed, then mine on the stratum v1 service as a rig of
their own and compare the events with what the rig did. A rig registers with
an accepted share, so the share target must be reachable by hashing in python
(a small [stratum_v1] minimum_difficulty), otherwise the tests skip.

Where the block target is not reachable (mainnet, testnet) a share is
accepted, and its resubmission is a duplicate. Where it is (regtest) each
share is a block, found and confirmed, which extends the chain and replaces
the job, so its resubmission is stale:

    [accounting]
    bind = 127.0.0.1:9180
    connections = 10
    [stratum_v1]
    minimum_difficulty = 0.001

Run with:
    pytest test_accounting.py
    pytest test_accounting.py --accounting-port=9180 --stratum-v1-port=8880
"""

from __future__ import annotations

import hashlib
import json
import secrets
import struct
import time

import pytest
import requests
import websocket

from test_stratum_v1 import (Miner, StratumClient, authorize, decode_segwit,
                             dsha256, error_code, expand, native_top,
                             parse_coinbase, script_height, share_target,
                             tries, word_swap)

_EVENTS = {"registered", "deregistered", "accepted", "rejected", "found"}
_REGISTERED = {"id", "service", "transport", "address", "client",
               "extranonce", "workers", "connected", "rejected"}
_DEREGISTERED = {"rig", "reason"}
_SHARE = {"share", "rig", "worker", "payout", "time", "height",
          "target", "difficulty", "miner_built", "pool_paid", "result",
          "hash"}
_REJECTED = {"rig", "count", "worker", "payout", "reason"}

_JOB_NOT_FOUND = 21
_DUPLICATE_SHARE = 22
_LOW_DIFFICULTY_SHARE = 23

# Hashes a share may take on average (about a minute in python).
_SOLVABLE_TRIES = 1 << 25

# Seconds to search for one share, and to wait for one event.
_SOLVE_SECONDS = 300.0
_EVENT_SECONDS = 15.0

# Seconds for the server to answer a suggested difficulty with a new one.
_SETTLE_SECONDS = 2.0

# Seconds of clock difference allowed between the server and the tests.
_CLOCK_SKEW = 120


# ─── Feed ────────────────────────────────────────────────────────────────────

class Feed:
    """One websocket to the accounting service, events retained."""

    def __init__(self, config: dict):
        url = f"ws://{config['host']}:{config['port']}/"
        self.socket = websocket.create_connection(url,
            timeout=config["timeout"])
        self.events: list[tuple[str, dict]] = []

    def close(self):
        self.socket.close()

    def send(self, text: str):
        self.socket.send(text)

    def _read(self, deadline: float) -> bool:
        """Retain the next event, false if none arrives by the deadline."""
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            return False
        self.socket.settimeout(remaining)
        try:
            frame = json.loads(self.socket.recv())
        except websocket.WebSocketTimeoutException:
            return False
        assert isinstance(frame, dict), frame
        assert set(frame) == {"notify", "data"}, frame
        assert frame["notify"] == "mining"
        assert len(frame["data"]) == 1, frame
        name, members = next(iter(frame["data"].items()))
        assert name in _EVENTS, frame
        self.events.append((name, members))
        return True

    def find(self, name: str, **members) -> list[dict]:
        """The retained events of the name with the given members."""
        return [event for kind, event in self.events if kind == name and
                all(event.get(key) == value for key, value in members.items())]

    def wait(self, name: str, **members) -> dict:
        """The first event of the name with the given members."""
        deadline = time.monotonic() + _EVENT_SECONDS
        while not self.find(name, **members):
            assert self._read(deadline), f"no {name} event with {members}"
        return self.find(name, **members)[0]

    def drain(self, seconds: float):
        """Retain the events of the next seconds."""
        deadline = time.monotonic() + seconds
        while self._read(deadline):
            pass


def open_feed(config: dict) -> Feed:
    try:
        return Feed(config)
    except (OSError, websocket.WebSocketException) as exc:
        pytest.skip(f"Cannot connect to the accounting service: {exc}")


# ─── Rig ─────────────────────────────────────────────────────────────────────

def solve(miner: Miner, extranonce2: bytes) -> tuple[int, bytes] | None:
    """The first nonce whose header hash meets the share target, if found."""
    limit = share_target(miner.difficulty).to_bytes(32, "big")
    header = miner.header(extranonce2, miner.ntime, 0)
    middle, tail = hashlib.sha256(header[:64]), header[64:76]
    deadline = time.monotonic() + _SOLVE_SECONDS
    for nonce in range(1 << 32):
        state = middle.copy()
        state.update(tail + struct.pack("<I", nonce))
        digest = hashlib.sha256(state.digest()).digest()
        if digest[::-1] <= limit:
            return nonce, digest
        if not nonce & 0xffff and time.monotonic() > deadline:
            return None
    return None


class Rig:
    """A stratum v1 connection of its own client name and worker account."""

    def __init__(self, config: dict):
        self.token = secrets.token_hex(4)
        self.agent = f"accounting-test/{self.token}"
        self.worker = f"{config['worker']}.{self.token}"
        self.rejections = 0
        self.rolls = 0
        try:
            self.client = StratumClient(config["host"], config["port"],
                config["timeout"])
        except OSError as exc:
            pytest.skip(f"Cannot connect to Stratum v1 server: {exc}")

        self.address = "{}:{}".format(*self.client.sock.getsockname()[:2])
        response = self.client.call("mining.subscribe", [self.agent])
        if authorize(self.client, config, self.worker)["result"] is not True:
            pytest.skip("Worker not authorized, set --stratum-v1-worker to an "
                        "address or configure [stratum_v1] payout_address")

        _, self.extranonce1, size = response["result"]
        difficulty = self.client.notification("mining.set_difficulty")
        params = self.client.notification("mining.notify")["params"]

        # The minimum is notified with a job, unless already mined at.
        self.client.call("mining.suggest_difficulty", [0])
        try:
            difficulty = self.client.notification("mining.set_difficulty",
                _SETTLE_SECONDS)
            params = self.client.notification("mining.notify")["params"]
        except TimeoutError:
            pass

        self.miner = Miner(self.client, self.worker, self.extranonce1, size,
            difficulty["params"][0], params)
        if tries(share_target(self.miner.difficulty)) > _SOLVABLE_TRIES:
            self.close()
            pytest.skip(f"share difficulty {self.miner.difficulty} not "
                        "reachable in python, lower [stratum_v1] "
                        "minimum_difficulty")

    def close(self):
        self.client.close()

    def roll(self) -> bytes:
        """An extranonce2 not used by the rig before."""
        self.rolls += 1
        return self.rolls.to_bytes(self.miner.extranonce2_size, "little")

    def height(self) -> int:
        """The height of the block the current job builds."""
        coinbase = self.miner.coinbase(bytes(self.miner.extranonce2_size))
        return script_height(parse_coinbase(coinbase)["script"])

    def refuse(self, code: int, **fields) -> dict:
        """Submit a share that is refused with the code."""
        response = self.miner.submit(**fields)
        assert error_code(response) == code
        self.rejections += 1
        return response

    def low(self) -> tuple[bytes, int]:
        """An extranonce2 and nonce whose hash is above share and block."""
        target = max(share_target(self.miner.difficulty),
            expand(self.miner.bits))
        extranonce2 = self.roll()
        for nonce in range(1000):
            header = self.miner.header(extranonce2, self.miner.ntime, nonce)
            if int.from_bytes(dsha256(header), "little") > target:
                return extranonce2, nonce
        pytest.skip("no hash above the share target")

    def credit(self, worker: str | None = None) -> dict:
        """
        Mine and submit a share that is accepted, on the job current when it
        is found. Returns what the share is: its submit fields, hash, height,
        difficulty and whether it is also a block.
        """
        for _ in range(3):
            extranonce2 = self.roll()
            found = solve(self.miner, extranonce2)
            if found is None:
                pytest.skip("no share found in time")
            nonce, digest = found
            share = {"extranonce2": extranonce2, "nonce": nonce,
                     "job": self.miner.job_id,
                     "worker": worker or self.worker,
                     "hash": digest[::-1].hex(), "height": self.height(),
                     "difficulty": self.miner.difficulty,
                     "block": int.from_bytes(digest, "little") <=
                         expand(self.miner.bits)}
            response = self.miner.submit(extranonce2, nonce, worker=worker)
            if response["result"] is True:
                if share["block"]:
                    self.follow(share["hash"])
                return share

            # The job was replaced during the search, take the next.
            assert error_code(response) == _JOB_NOT_FOUND
            self.rejections += 1
            self.miner.params = self.client.notification(
                "mining.notify")["params"]
        pytest.fail("no share accepted on three jobs")

    def follow(self, block: str):
        """Take the job that builds on the block the rig mined."""
        while True:
            params = self.client.notification("mining.notify")["params"]
            if word_swap(bytes.fromhex(params[1]))[::-1].hex() == block:
                self.miner.params = params
                return


def confirmed_top(native_config: dict, share: dict) -> str | None:
    """The confirmed top once a block is organized, None if not a block."""
    if not share["block"]:
        return None
    deadline = time.monotonic() + _EVENT_SECONDS
    try:
        while native_top(native_config)["hash"] != share["hash"] and \
                time.monotonic() < deadline:
            time.sleep(0.2)
        return native_top(native_config)["hash"]
    except (requests.RequestException, KeyError, ValueError):
        return None


def label(worker: str, payout: str) -> str:
    """
    The worker of a credited share: the name, or what follows the account
    where the account is the address the share pays.
    """
    return worker if not int(payout, 16) else worker.partition(".")[2]


def script_hash(version: int, program: bytes) -> str:
    """The script hash of a segwit output, as the server encodes it."""
    opcode = 0 if version == 0 else 0x50 + version
    script = bytes([opcode, len(program)]) + program
    return hashlib.sha256(script).digest()[::-1].hex()


# ─── Story ───────────────────────────────────────────────────────────────────

@pytest.fixture(scope="module")
def story(accounting_config: dict, stratum_v1_config: dict,
          native_config: dict) -> dict:
    """
    One rig from its connection to its close, with the feed open throughout
    (feed) and a feed opened after the rig registered (late).
    """
    feed = open_feed(accounting_config)
    started = int(time.time())
    rig = Rig(stratum_v1_config)
    out = {"feed": feed, "rig": rig, "started": started}
    try:
        # Before its first accepted share the rig is not registered.
        rig.refuse(_LOW_DIFFICULTY_SHARE, **dict(zip(("extranonce2", "nonce"),
            rig.low())))
        out["early"] = rig.rejections
        feed.drain(2)
        out["unregistered"] = list(feed.events)

        out["first"] = rig.credit()
        out["top"] = confirmed_top(native_config, out["first"])
        out["registered"] = feed.wait("registered", client=rig.agent)
        identity = out["registered"]["id"]
        name = "found" if out["first"]["block"] else "accepted"
        out["accepted"] = feed.wait(name, hash=out["first"]["hash"])

        late = open_feed(accounting_config)
        out["late"] = late
        feed.send("/v1/top?format=json")

        # The job of a block is replaced, so its share is stale again.
        first = out["first"]
        out["counted"] = rig.rejections
        rig.refuse(_JOB_NOT_FOUND if first["block"] else _DUPLICATE_SHARE,
            extranonce2=first["extranonce2"], nonce=first["nonce"],
            job_id=first["job"])
        out["resubmitted"] = feed.wait("rejected", rig=identity,
            count=rig.rejections)

        extranonce2, nonce = rig.low()
        rig.refuse(_LOW_DIFFICULTY_SHARE, extranonce2=extranonce2,
            nonce=nonce)
        out["difficulty"] = feed.wait("rejected", rig=identity,
            count=rig.rejections)

        rig.refuse(_JOB_NOT_FOUND, extranonce2=rig.roll(), nonce=0,
            job_id="ffffffff")
        out["invalid"] = feed.wait("rejected", rig=identity,
            count=rig.rejections)

        # A second worker of the rig's account, on the same connection.
        second = f"{rig.worker}-2"
        assert authorize(rig.client, stratum_v1_config, second)[
            "result"] is True

        # Before its first accepted share the worker is not registered.
        extranonce2, nonce = rig.low()
        rig.refuse(_LOW_DIFFICULTY_SHARE, extranonce2=extranonce2,
            nonce=nonce, worker=second)
        out["uncredited"] = rig.rejections

        out["second"] = rig.credit(second)
        name = "found" if out["second"]["block"] else "accepted"
        out["credited"] = feed.wait(name, hash=out["second"]["hash"])

        extranonce2, nonce = rig.low()
        rig.refuse(_LOW_DIFFICULTY_SHARE, extranonce2=extranonce2,
            nonce=nonce, worker=second)
        out["later"] = feed.wait("rejected", rig=identity,
            count=rig.rejections)

        rig.close()
        out["closed"] = int(time.time())
        out["deregistered"] = feed.wait("deregistered", rig=identity)
        late.wait("deregistered", rig=identity)
        yield out
    finally:
        rig.close()
        feed.close()
        if "late" in out:
            out["late"].close()


# ─── Service ─────────────────────────────────────────────────────────────────

def test_request_without_upgrade_refused(accounting_config: dict):
    """The service is websocket only: 426, and the connection is closed."""
    url = f"http://{accounting_config['host']}:{accounting_config['port']}/"
    try:
        response = requests.get(url, timeout=accounting_config["timeout"])
    except requests.ConnectionError as exc:
        pytest.skip(f"Cannot connect to the accounting service: {exc}")
    assert response.status_code == 426
    assert response.headers.get("Connection", "").lower() == "close"


@pytest.mark.parametrize("target", ["/v1/log/subscribe?format=json",
                                    "/v1/metrics", "/nowhere"])
def test_request_target_not_served(accounting_config: dict, target: str):
    """No target of the admin service is served, with or without upgrade."""
    url = f"http://{accounting_config['host']}:{accounting_config['port']}"
    try:
        response = requests.get(url + target,
            timeout=accounting_config["timeout"])
    except requests.ConnectionError as exc:
        pytest.skip(f"Cannot connect to the accounting service: {exc}")
    assert response.status_code == 426


def test_upgrade_on_any_target(accounting_config: dict):
    """The feed opens on any target, as it takes no request."""
    open_feed(accounting_config).close()
    url = "ws://{host}:{port}/v1/any/target".format(**accounting_config)
    feed = websocket.create_connection(url,
        timeout=accounting_config["timeout"])
    assert feed.connected
    feed.close()


# ─── Events ──────────────────────────────────────────────────────────────────

def test_unregistered_rig_not_notified(story: dict):
    """A rig without an accepted share has no event, also when rejected."""
    rig = story["rig"]
    events = json.dumps(story["unregistered"])
    assert rig.agent not in events and rig.worker not in events


def test_registered_members(story: dict):
    assert set(story["registered"]) == _REGISTERED


def test_registered_identifies_connection(story: dict):
    """The rig is the stratum connection: service, transport, peer, client."""
    rig, registered = story["rig"], story["registered"]
    assert registered["service"] == "stratum_v1"
    assert registered["transport"] == "tcp"
    assert registered["address"] == rig.address
    assert registered["client"] == rig.agent
    assert registered["extranonce"] == rig.extranonce1
    assert registered["workers"] == [label(rig.worker,
        story["accepted"]["payout"])]


def test_registered_id_is_decimal(story: dict):
    identity = story["registered"]["id"]
    assert isinstance(identity, str) and identity == str(int(identity))


def test_registered_connected_time(story: dict):
    """Milliseconds since the epoch, to the second, of the connection."""
    connected = story["registered"]["connected"]
    assert connected % 1000 == 0
    assert story["started"] - _CLOCK_SKEW <= connected // 1000 <= \
        story["closed"] + _CLOCK_SKEW


def test_registered_carries_earlier_rejections(story: dict):
    """Shares rejected before the rig registered are counted with it."""
    assert story["registered"]["rejected"] == story["early"]


def test_registered_once(story: dict):
    """Neither a further share nor a further worker registers the rig again."""
    rig, feed = story["rig"], story["feed"]
    assert len(feed.find("registered", client=rig.agent)) == 1
    assert len(feed.find("registered", id=story["registered"]["id"])) == 1


def test_registered_precedes_its_share(story: dict):
    feed = story["feed"]
    names = [name for name, event in feed.events if
             event is story["registered"] or event is story["accepted"]]
    assert names[0] == "registered" and len(names) == 2


@pytest.mark.parametrize("event,share", [("accepted", "first"),
                                         ("credited", "second")])
def test_accepted_members(story: dict, event: str, share: str):
    assert set(story[event]) == _SHARE


@pytest.mark.parametrize("event,share", [("accepted", "first"),
                                         ("credited", "second")])
def test_accepted_is_the_submitted_share(story: dict, event: str, share: str):
    """The share of the event is the one the rig submitted, at its job."""
    accepted, submitted = story[event], story[share]
    assert accepted["rig"] == story["registered"]["id"]
    assert accepted["worker"] == label(submitted["worker"], accepted["payout"])
    assert accepted["hash"] == submitted["hash"]
    assert accepted["height"] == submitted["height"]
    assert accepted["result"] == \
        ("submitted" if submitted["block"] else "accepted")


@pytest.mark.parametrize("event,share", [("accepted", "first"),
                                         ("credited", "second")])
def test_accepted_target_is_the_share_difficulty(story: dict, event: str,
                                                 share: str):
    """The compact target and the difficulty are those the rig mined at."""
    accepted, submitted = story[event], story[share]
    target = expand(accepted["target"])
    assert int(submitted["hash"], 16) <= target
    assert accepted["difficulty"] == pytest.approx(submitted["difficulty"],
        rel=1e-3)
    assert tries(target) == pytest.approx(
        tries(share_target(submitted["difficulty"])), rel=1e-3)


def test_accepted_time(story: dict):
    accepted = story["accepted"]["time"]
    assert accepted % 1000 == 0
    assert story["started"] - _CLOCK_SKEW <= accepted // 1000 <= \
        story["closed"] + _CLOCK_SKEW


def test_accepted_payout(story: dict):
    """
    The pool built the coinbase. The payout is null where the worker names no
    address, otherwise the script hash of the address its account is.
    """
    accepted = story["accepted"]
    assert accepted["miner_built"] is False
    assert isinstance(accepted["pool_paid"], bool)
    assert len(accepted["payout"]) == 64
    account = decode_segwit(story["rig"].worker.partition(".")[0])
    if account is not None:
        assert accepted["payout"] == script_hash(account[1], account[2])


def test_found_block_is_confirmed(story: dict):
    """A share that is a block is submitted by the pool, and organized."""
    if not story["first"]["block"]:
        pytest.skip("block target not reachable in python (not regtest)")
    if story["top"] is None:
        pytest.skip("native top unavailable")
    assert story["accepted"]["result"] == "submitted"
    assert story["top"] == story["accepted"]["hash"]


def test_accepted_share_rows_distinct(story: dict):
    first, second = story["accepted"]["share"], story["credited"]["share"]
    assert isinstance(first, int) and isinstance(second, int)
    assert first != second


@pytest.mark.parametrize("share", ["resubmitted", "difficulty", "invalid"])
def test_rejected_members(story: dict, share: str):
    assert set(story[share]) == _REJECTED


@pytest.mark.parametrize("share", ["resubmitted", "difficulty", "invalid"])
def test_rejected_reason(story: dict, share: str):
    """
    A resubmitted share (a duplicate, or stale once its job is replaced by
    the block it mined), a hash above the target, a job never issued.
    """
    resubmitted = "stale" if story["first"]["block"] else "duplicate"
    rejected = story[share]
    assert rejected["reason"] == \
        (resubmitted if share == "resubmitted" else share)
    assert rejected["worker"] == story["accepted"]["worker"]
    assert rejected["payout"] == story["accepted"]["payout"]
    assert rejected["rig"] == story["registered"]["id"]


def test_rejected_count_is_the_rigs(story: dict):
    """The count continues from the rig's rejections before it registered."""
    counts = [story[share]["count"] for share in
              ("resubmitted", "difficulty", "invalid")]
    assert counts == [story["counted"] + step for step in (1, 2, 3)]


def test_unregistered_worker_not_notified(story: dict):
    """
    A share of a worker without an accepted share is rejected without an
    event, and is counted with the rig.
    """
    identity, later = story["registered"]["id"], story["later"]
    assert not story["feed"].find("rejected", rig=identity,
        count=story["uncredited"])
    assert later["count"] == story["uncredited"] + 1


def test_rejected_worker_is_the_credited(story: dict):
    """A rejection names the worker as its accepted shares do."""
    later, credited = story["later"], story["credited"]
    assert set(later) == _REJECTED
    assert later["reason"] == "difficulty"
    assert later["worker"] == credited["worker"]
    assert later["payout"] == credited["payout"]
    assert later["worker"] != story["accepted"]["worker"]


def test_deregistered(story: dict):
    """The rig closes with the message of the code that stopped it."""
    deregistered = story["deregistered"]
    assert set(deregistered) == _DEREGISTERED
    assert deregistered["rig"] == story["registered"]["id"]
    assert deregistered["reason"] == "peer disconnect"
    assert len(story["feed"].find("deregistered",
        rig=story["registered"]["id"])) == 1


def test_rig_events_ordered(story: dict):
    """registered, then the rig's shares in the order submitted, then closed."""
    identity = story["registered"]["id"]
    own = [name for name, event in story["feed"].events if
           identity in (event.get("id"), event.get("rig"))]
    credit = ["found" if story[share]["block"] else "accepted"
              for share in ("first", "second")]
    assert own == ["registered", credit[0], "rejected", "rejected",
                   "rejected", credit[1], "rejected", "deregistered"]


# ─── Feed ────────────────────────────────────────────────────────────────────

def test_feed_takes_no_request(story: dict):
    """
    A message sent to the feed is not answered and does not end it: every
    frame after it is an event, up to the rig's close.
    """
    events = [event for _, event in story["feed"].events]
    sent = events.index(story["resubmitted"])
    assert story["deregistered"] in events[sent:]


def test_feed_has_no_snapshot(story: dict):
    """A feed opened after a rig registered is not told of it."""
    identity = story["registered"]["id"]
    assert not story["late"].find("registered", id=identity)
    assert not story["late"].find("registered", client=story["rig"].agent)


def test_feeds_receive_the_same_events(story: dict):
    """Each open feed is sent each event, in the same order."""
    identity = story["registered"]["id"]
    late = [(name, event) for name, event in story["late"].events if
            identity in (event.get("id"), event.get("rig"))]
    feed = [(name, event) for name, event in story["feed"].events if
            identity in (event.get("id"), event.get("rig"))]
    assert late == feed[-len(late):] and len(late) == 6


def test_invalid_time_drops_and_deregisters(accounting_config: dict,
                                           stratum_v1_config: dict):
    """
    A share whose time invalidates the header is rejected for its time, and
    the rig is dropped, deregistered with that fault as the reason.
    """
    feed = open_feed(accounting_config)
    rig = Rig(stratum_v1_config)
    try:
        share = rig.credit()
        registered = feed.wait("registered", client=rig.agent)
        rig.miner.submit(rig.roll(), 0, ntime="00000000")
        rejected = feed.wait("rejected", rig=registered["id"],
            reason="time")
        deregistered = feed.wait("deregistered", rig=registered["id"])
        assert share["hash"] == feed.wait("found" if share["block"] else
            "accepted", rig=registered["id"])["hash"]
        assert rejected["count"] == rig.rejections + 1
        assert "timestamp" in deregistered["reason"]
    finally:
        rig.close()
        feed.close()
