"""
Tests for the libbitcoin-server admin service.

The admin service adds to the native interface the state of the node:

    /v1/mining                              rigs and the blocks they found
    /v1/mining/subscribe?stop=<bool>        the same, then pool events
    /v1/metrics                             node metrics (json or Prometheus)
    /v1/metrics/subscribe?stop=<bool>       the same, then each snapshot
    /v1/log/subscribe?filter=<mask>         log messages of the levels
    /v1/event/subscribe?filter=<mask>       events of the identifiers

Over websocket the request is the target as a text message, answered with one
message, and the subscriptions then push {"notify":<name>,"data":...}. Over
http there is no push, so the mining and metrics subscriptions are refused.

These tests cover answers to valid requests and the pushes. Misbehaving
clients are covered by test_robustness_admin.py and the dashboard by
test_web_admin.py.

Metrics tests skip unless [metrics] enable = true, and wait for snapshots, so
they take minutes unless diagnostics_seconds is small. The tests of mining
mine on the stratum local service of a regtest node (see test_stratum_sl.py)
and skip elsewhere.

Run with:
    pytest test_admin.py
    pytest test_admin.py --admin-port=8080 --native-port=8181
"""

from __future__ import annotations

import json
import math
import re
import secrets
import time

import pytest
import requests
import websocket

from test_stratum_sl import (MINING_JOB, REGISTER_RESPONSE, Miner,
                             register_request)

# A mask is an exact json number.
_MAXIMUM_MASK = (1 << 53) - 1

# Log levels (bits of the log filter).
_SESSION, _PROXY = 2, 4

# Event identifiers (bits of the event filter).
_BLOCK_ORGANIZED, _SHARE_ACCEPTED, _BLOCK_FOUND = 7, 18, 20

# Seconds to wait for a push, and without one that show none is sent.
_PUSH_SECONDS = 10.0
_QUIET_SECONDS = 1.5

# Seconds above the [metrics] diagnostics_seconds cycle (default 60).
_CYCLE_SECONDS = 75.0

_RIG = {"id", "service", "transport", "address", "client", "workers",
        "connected", "rejected", "difficulty", "hashrate", "accepted",
        "blocks", "last_share", "shares", "history"}
_BLOCK = {"hash", "height", "time", "rig"}


# ─── Client ──────────────────────────────────────────────────────────────────

def get(config: dict, target: str, **headers) -> requests.Response:
    try:
        return requests.get(config["base_url"] + target, headers=headers,
            timeout=10)
    except requests.RequestException as exc:
        pytest.skip(f"Cannot connect to the admin service: {exc}")


class Socket:
    """A websocket to the admin service."""

    def __init__(self, config: dict):
        self.url = f"ws://{config['host']}:{config['port']}/"
        try:
            self.socket = websocket.create_connection(self.url, timeout=10)
        except (OSError, websocket.WebSocketException) as exc:
            pytest.skip(f"Cannot connect to the admin service: {exc}")
        self.pushed: list[tuple[str, object]] = []

    def close(self):
        self.socket.close()

    def _receive(self, deadline: float) -> str | None:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            return None
        self.socket.settimeout(remaining)
        try:
            out = self.socket.recv()
        except websocket.WebSocketTimeoutException:
            return None
        assert isinstance(out, str)
        return out

    def _retain(self, message: str) -> bool:
        """Retain a push, false if the message is not one."""
        if not message.startswith('{"notify"'):
            return False
        push = json.loads(message)
        assert set(push) == {"notify", "data"}
        self.pushed.append((push["notify"], push["data"]))
        return True

    def text(self, target: str) -> str:
        """The response to the target, retaining pushes before it."""
        self.socket.send(target)
        deadline = time.monotonic() + _PUSH_SECONDS
        while True:
            message = self._receive(deadline)
            assert message is not None, f"no response to {target}"
            if not self._retain(message):
                return message

    def request(self, target: str):
        return json.loads(self.text(target))

    def drain(self, seconds: float):
        """Retain the pushes of the next seconds."""
        deadline = time.monotonic() + seconds
        while (message := self._receive(deadline)) is not None:
            assert self._retain(message), message

    def wait(self, match, seconds: float = _PUSH_SECONDS):
        """The data of the first push that matches, None if there is none."""
        deadline = time.monotonic() + seconds
        seen = 0
        while True:
            for _, data in self.pushed[seen:]:
                if match(data):
                    return data
            seen = len(self.pushed)
            message = self._receive(deadline)
            if message is None:
                return None
            assert self._retain(message), message


@pytest.fixture
def sockets(admin_config: dict):
    """Open websockets, closed after the test."""
    out = []

    def opener() -> Socket:
        out.append(Socket(admin_config))
        return out[-1]

    yield opener
    for item in out:
        item.close()


@pytest.fixture
def feed(sockets) -> Socket:
    return sockets()


@pytest.fixture
def rig(stratum_sl_config: dict):
    """A registered stratum local miner of its own client name (regtest)."""
    miner = Miner(stratum_sl_config)
    miner.agent = f"endpoint-test/{secrets.token_hex(4)}"
    try:
        miner.send(register_request("account.rig", miner.agent, 1))
        miner.session = miner.wait(REGISTER_RESPONSE)
        miner.wait(MINING_JOB)
        yield miner
    finally:
        miner.close()


# ─── Targets ─────────────────────────────────────────────────────────────────

@pytest.mark.parametrize("target, reason", [
    ("/v1/", "missing_target"),
    ("/v1/log", "invalid_subcomponent"),
    ("/v1/log/unsubscribe", "invalid_subcomponent"),
    ("/v1/event", "invalid_subcomponent"),
    ("/v1/event/x", "invalid_subcomponent"),
    ("/v1/mining/x", "invalid_subcomponent"),
    ("/v1/metrics/x", "invalid_subcomponent"),
    ("/v1/log/subscribe/x", "extra_segment"),
    ("/v1/mining/subscribe/x", "extra_segment"),
])
def test_target_invalid(admin_config: dict, target: str, reason: str):
    """A bad target is answered with the reason."""
    response = get(admin_config, target + "?format=json")
    assert response.status_code == 400
    assert f"reason={reason}]" in response.text


@pytest.mark.parametrize("target", ["/v1/log/subscribe", "/v1/event/subscribe"])
@pytest.mark.parametrize("filter", ["x", "-1", "1.5", "", str(1 << 64)])
def test_filter_invalid(admin_config: dict, target: str, filter: str):
    response = get(admin_config, f"{target}?format=json&filter={filter}")
    assert response.status_code == 400


def test_filter_above_exact_number(admin_config: dict):
    """A mask that a json number cannot hold is refused."""
    target = "/v1/event/subscribe?format=json&filter="
    assert get(admin_config, target + str(_MAXIMUM_MASK)).status_code == 200
    assert get(admin_config,
        target + str(_MAXIMUM_MASK + 1)).status_code == 400


def test_native_target_served(admin_config: dict, native_config: dict):
    """The native interface is served by the admin service."""
    response = get(admin_config, "/v1/configuration?format=json")
    assert response.status_code == 200
    try:
        native = requests.get(f"{native_config['base_url']}/configuration"
            "?format=json", timeout=10)
    except requests.RequestException as exc:
        pytest.skip(f"needs the native interface: {exc}")
    assert response.json()["prefix"] == native.json()["prefix"]


@pytest.mark.parametrize("target", ["/v1/mining", "/v1/metrics",
                                    "/v1/log/subscribe", "/v1/event/subscribe"])
def test_admin_target_not_native(native_config: dict, target: str):
    """The native service has no admin target."""
    try:
        response = requests.get(f"http://{native_config['host']}:"
            f"{native_config['port']}{target}?format=json", timeout=10)
    except requests.RequestException as exc:
        pytest.skip(f"needs the native interface: {exc}")
    assert response.status_code == 400


# ─── Media ───────────────────────────────────────────────────────────────────

@pytest.mark.parametrize("target", ["/v1/mining", "/v1/log/subscribe",
                                    "/v1/event/subscribe"])
def test_media_json_only(admin_config: dict, target: str):
    """A method with one representation refuses another."""
    accepted = get(admin_config, target, Accept="application/json")
    assert accepted.status_code == 200
    assert accepted.headers["Content-Type"].startswith("application/json")
    assert get(admin_config, target, Accept="text/plain").status_code == 406
    assert get(admin_config, target + "?format=text").status_code == 406


@pytest.mark.parametrize("target", ["/v1/mining", "/v1/metrics"])
def test_media_unknown_format(admin_config: dict, target: str):
    assert get(admin_config, target + "?format=xml").status_code == 400


def test_media_format_overrides_accept(admin_config: dict):
    response = get(admin_config, "/v1/mining?format=json", Accept="text/html")
    assert response.status_code == 200
    assert response.headers["Content-Type"].startswith("application/json")


def test_media_html_is_page(admin_config: dict):
    """A browser is answered with the dashboard page."""
    response = get(admin_config, "/v1/mining", Accept="text/html")
    assert response.status_code == 200
    assert response.headers["Content-Type"].startswith("text/html")


# ─── Subscriptions over http ─────────────────────────────────────────────────

@pytest.mark.parametrize("target", ["/v1/mining/subscribe",
                                    "/v1/metrics/subscribe"])
def test_http_subscribe_refused(admin_config: dict, target: str):
    assert get(admin_config, target + "?format=json").status_code == 406


@pytest.mark.parametrize("target", ["/v1/log/subscribe", "/v1/event/subscribe"])
def test_http_filter_is_of_connection(admin_config: dict, target: str):
    """The filter is kept by a connection, and not by another."""
    with requests.Session() as session:
        url = f"{admin_config['base_url']}{target}?format=json"
        try:
            first = session.get(f"{url}&filter=5", timeout=10).json()
        except requests.RequestException as exc:
            pytest.skip(f"Cannot connect to the admin service: {exc}")
        assert first == {"previous": 0}
        assert session.get(url, timeout=10).json() == {"previous": 5}
    assert get(admin_config, f"{target}?format=json").json() == \
        {"previous": 0}


# ─── Websocket requests ──────────────────────────────────────────────────────

def test_websocket_defaults_to_json(feed: Socket):
    assert set(feed.request("/v1/mining")) == {"rigs", "blocks"}


def test_websocket_native_target(feed: Socket, admin_config: dict):
    assert feed.request("/v1/configuration") == \
        get(admin_config, "/v1/configuration?format=json").json()


def test_websocket_media_refused(feed: Socket):
    assert feed.text("/v1/mining?format=text") == "Not Acceptable"


def test_websocket_bad_target_keeps_connection(feed: Socket):
    """A bad target is answered, and the next request is served."""
    assert "reason=invalid_subcomponent" in feed.text("/v1/log")
    assert set(feed.request("/v1/mining")) == {"rigs", "blocks"}


# The native service answers websocket requests the same way.
_BAD_QUERY = {"admin": "/v1/log/subscribe?filter=abc",
              "native": "/v1/top?format=bogus"}
_BAD_TARGET = {"admin": "/v1/log", "native": "/v1/tx/zz"}


@pytest.fixture(params=["admin", "native"])
def service_socket(request, admin_config: dict, native_config: dict):
    """A websocket to the admin or the native service."""
    config = admin_config if request.param == "admin" else native_config
    out = Socket(config)
    out.service = request.param
    yield out
    out.close()


@pytest.mark.xfail(strict=True,
    reason="a bad query value is answered, then the websocket is closed")
def test_websocket_bad_query_keeps_connection(service_socket: Socket):
    """As a bad target, a bad query value is answered and the next served."""
    assert service_socket.text(_BAD_QUERY[service_socket.service]) == \
        "Bad Request"
    assert service_socket.text("/v1/top").startswith("[")


@pytest.mark.xfail(strict=True, reason="the target of a websocket request "
    "is in its message, and the answer names an empty target")
def test_websocket_bad_target_named(service_socket: Socket):
    """The answer names the target, as over http."""
    target = _BAD_TARGET[service_socket.service]
    assert f"target={target}\n" in service_socket.text(target)


def test_websocket_requests_in_order(feed: Socket):
    for _ in range(20):
        feed.socket.send("/v1/mining")
        feed.socket.send("/v1/configuration")
    for _ in range(20):
        assert "rigs" in json.loads(feed.socket.recv())
        assert "rigs" not in json.loads(feed.socket.recv())


# ─── Log and event filters ───────────────────────────────────────────────────

@pytest.mark.parametrize("name", ["log", "event"])
def test_filter_previous(feed: Socket, name: str):
    """Each request answers the mask it replaces, none is none."""
    target = f"/v1/{name}/subscribe"
    quiet = 1 << 50
    assert feed.request(f"{target}?filter={quiet}") == {"previous": 0}
    assert feed.request(f"{target}?filter=0") == {"previous": quiet}
    assert feed.request(f"{target}?filter={quiet}") == {"previous": 0}
    assert feed.request(target) == {"previous": quiet}
    assert feed.request(target) == {"previous": 0}


def test_filters_are_separate(feed: Socket):
    """The log filter is not the event filter."""
    feed.request(f"/v1/log/subscribe?filter={1 << 50}")
    assert feed.request("/v1/event/subscribe") == {"previous": 0}
    assert feed.request("/v1/log/subscribe") == {"previous": 1 << 50}


# ─── Log pushes ──────────────────────────────────────────────────────────────

def local(socket: Socket) -> str:
    """The local endpoint of the socket, by which the server logs it."""
    return "{}:{}".format(*socket.socket.sock.getsockname()[:2])


def test_log_pushed(sockets):
    """The log message of another connection, with its level and time."""
    feed = sockets()
    feed.request(f"/v1/log/subscribe?filter={1 << _SESSION}")
    other = local(sockets())
    message = feed.wait(lambda data: other in data["message"])
    if message is None:
        pytest.skip("the server is built without session logging")
    assert set(message) == {"level", "time", "message"}
    assert message["level"] == _SESSION
    assert abs(message["time"] / 1000 - time.time()) < 120
    assert {name for name, _ in feed.pushed} == {"log"}


def test_log_filter_selects_levels(sockets):
    """Only the levels of the mask are pushed."""
    feed, all_levels = sockets(), sockets()
    feed.request(f"/v1/log/subscribe?filter={1 << _SESSION}")
    all_levels.request("/v1/log/subscribe?filter=1023")
    for _ in range(3):
        sockets().request("/v1/mining")
    for item in (feed, all_levels):
        item.drain(_QUIET_SECONDS)
    assert len({data["level"] for _, data in all_levels.pushed}) > 1
    assert {data["level"] for _, data in feed.pushed} == {_SESSION}


def test_log_stopped(sockets):
    """A zero mask stops the pushes, and another mask resumes them."""
    feed = sockets()
    feed.request(f"/v1/log/subscribe?filter={1 << _SESSION}")
    feed.request("/v1/log/subscribe?filter=0")
    feed.pushed.clear()
    sockets()
    feed.drain(_QUIET_SECONDS)
    assert feed.pushed == []
    feed.request(f"/v1/log/subscribe?filter={1 << _SESSION}")
    other = local(sockets())
    assert feed.wait(lambda data: other in data["message"])


# ─── Event pushes ────────────────────────────────────────────────────────────

def test_event_pushed(feed: Socket, request):
    """Any event: an identifier, its value and time."""
    feed.request(f"/v1/event/subscribe?filter={_MAXIMUM_MASK}")
    event = feed.wait(lambda _: True, float(
        request.config.getoption("--subscription-timeout")))
    if event is None:
        pytest.skip("no event within --subscription-timeout")
    assert set(event) == {"event", "value", "time"}
    assert 0 <= event["event"] < 53
    assert event["value"] >= 0
    assert abs(event["time"] / 1000 - time.time()) < 120


def test_event_block(sockets, rig: Miner):
    """The events of a block that is found, selected by the mask."""
    feed, other = sockets(), sockets()
    mask = 1 << _BLOCK_ORGANIZED | 1 << _BLOCK_FOUND
    feed.request(f"/v1/event/subscribe?filter={mask}")
    other.request(f"/v1/event/subscribe?filter={1 << 50}")
    height = rig.job["height"]
    rig.mine()
    feed.drain(_QUIET_SECONDS)
    events = {data["event"]: data["value"] for _, data in feed.pushed}
    assert set(events) == {_BLOCK_ORGANIZED, _BLOCK_FOUND}
    assert events[_BLOCK_ORGANIZED] == height
    other.drain(0.1)
    assert other.pushed == []


# ─── Mining ──────────────────────────────────────────────────────────────────

def test_mining_snapshot(admin_config: dict):
    """The active rigs, and the last blocks, newest first."""
    snapshot = get(admin_config, "/v1/mining?format=json").json()
    assert set(snapshot) == {"rigs", "blocks"}
    for item in snapshot["rigs"]:
        assert set(item) == _RIG
        assert item["service"] in ("stratum_v1", "stratum_v2", "stratum_sl")
        assert item["blocks"] <= item["accepted"]
        assert len(item["shares"]) <= 20
        times = [share["time"] for share in item["shares"]]
        assert times == sorted(times, reverse=True)
    assert len(snapshot["blocks"]) <= 10
    for item in snapshot["blocks"]:
        assert set(item) == _BLOCK
        assert re.fullmatch("[0-9a-f]{64}", item["hash"])
    times = [item["time"] for item in snapshot["blocks"]]
    assert times == sorted(times, reverse=True)


def test_mining_subscribe_is_snapshot(feed: Socket):
    assert set(feed.request("/v1/mining/subscribe")) == {"rigs", "blocks"}
    assert feed.text("/v1/mining/subscribe?stop=true") == ""


def test_mining_feed(feed: Socket, rig: Miner):
    """The events of a rig from its first accepted share to its close."""
    feed.request("/v1/mining/subscribe")
    rig.submit(rig.short())
    height = rig.job["height"]
    hash = rig.mine()

    registered = feed.wait(lambda data: data.get("registered", {}).get(
        "client") == rig.agent)["registered"]
    assert registered["service"] == "stratum_sl"
    assert registered["rejected"] == 1
    found = feed.wait(lambda data: data.get("found", {}).get(
        "hash") == hash)["found"]
    assert (found["rig"], found["height"]) == (registered["id"], height)

    rig.submit(rig.short(rolled=1))
    rejected = feed.wait(lambda data: "rejected" in data)["rejected"]
    assert (rejected["rig"], rejected["count"], rejected["reason"]) == \
        (registered["id"], 2, "difficulty")

    rig.close()
    closed = feed.wait(lambda data: "deregistered" in data)["deregistered"]
    assert closed["rig"] == registered["id"]
    assert {name for name, _ in feed.pushed} == {"mining"}


def test_mining_feed_stopped(sockets, rig: Miner):
    """Stop ends the feed of its connection only."""
    stopped, other = sockets(), sockets()
    for item in (stopped, other):
        item.request("/v1/mining/subscribe")
    stopped.text("/v1/mining/subscribe?stop=true")
    rig.mine()
    assert other.wait(lambda data: "found" in data)
    stopped.drain(_QUIET_SECONDS)
    assert stopped.pushed == []


def test_mining_snapshot_of_closed_rig(admin_config: dict, rig: Miner):
    """A rig that closes is not listed, its blocks are."""
    hash = rig.mine()

    def snapshot() -> tuple[list, list]:
        out = get(admin_config, "/v1/mining?format=json").json()
        return [item for item in out["rigs"] if item["client"] == rig.agent], \
            [item["hash"] for item in out["blocks"]]

    rigs, blocks = snapshot()
    assert len(rigs) == 1 and blocks[0] == hash
    rig.close()
    deadline = time.monotonic() + _PUSH_SECONDS
    while snapshot()[0] and time.monotonic() < deadline:
        time.sleep(0.1)
    rigs, blocks = snapshot()
    assert rigs == [] and hash in blocks


# ─── Metrics ─────────────────────────────────────────────────────────────────

@pytest.fixture(scope="module")
def metrics(admin_config: dict) -> list[dict]:
    """The metric families as json."""
    response = get(admin_config, "/v1/metrics?format=json")
    if response.status_code == 404:
        pytest.skip("needs [metrics] enable = true")
    assert response.status_code == 200
    return response.json()


_LINE = re.compile(r'([a-zA-Z_:][a-zA-Z0-9_:]*)(?:\{(.*)\})? (\S+)')
_LABEL = re.compile(r'([a-zA-Z_][a-zA-Z0-9_]*)="((?:[^"\\]|\\.)*)"(?:,|$)')


def parse_text(text: str) -> list[dict]:
    """The families of a Prometheus text exposition, as of the json."""
    out = []
    assert text.endswith("\n")
    for line in text.splitlines():
        if line.startswith("# TYPE "):
            _, _, name, kind = line.split(" ")
            out.append({"name": name, "type": kind, "samples": []})
            continue
        if line.startswith("# HELP "):
            continue
        match = _LINE.fullmatch(line)
        assert match, f"not a sample: {line}"
        name, labels, value = match.groups()
        pairs = dict(_LABEL.findall(labels or ""))
        assert _LABEL.sub("", labels or "") == "", line
        out[-1]["samples"].append({"name": name, "labels": pairs,
            "value": float(value)})
    return out


def test_metrics_media(admin_config: dict, metrics):
    """Prometheus is answered by its accept header, or by format."""
    for response in (get(admin_config, "/v1/metrics", Accept="text/plain"),
                     get(admin_config, "/v1/metrics?format=text")):
        assert response.status_code == 200
        assert response.headers["Content-Type"].startswith("text/plain")
        assert response.text.startswith("# ")


def test_metrics_families(metrics: list[dict]):
    """Each family once, its samples named by the family and kind."""
    names = [family["name"] for family in metrics]
    assert len(names) == len(set(names))
    suffixes = {"counter": {""}, "gauge": {""},
                "summary": {"", "_sum", "_count"},
                "histogram": {"_bucket", "_sum", "_count"}}
    for family in metrics:
        assert set(family) == {"name", "type", "samples"}
        allowed = {family["name"] + suffix
            for suffix in suffixes[family["type"]]}
        for sample in family["samples"]:
            assert set(sample) == {"name", "labels", "value"}
            assert sample["name"] in allowed


def test_metrics_counter_names(metrics: list[dict]):
    """A counter is a total, and is not negative."""
    for family in metrics:
        if family["type"] == "counter":
            assert family["name"].endswith("_total"), family["name"]
            assert all(sample["value"] >= 0 for sample in family["samples"])


def test_metrics_samples_unique(metrics: list[dict]):
    """No two samples have the same name and labels."""
    seen = [(sample["name"], tuple(sorted(sample["labels"].items())))
            for family in metrics for sample in family["samples"]]
    assert len(seen) == len(set(seen))


def test_metrics_histograms(metrics: list[dict]):
    """Buckets are cumulative, and that of infinity is the count."""
    series: dict = {}
    for family in metrics:
        if family["type"] != "histogram":
            continue
        for sample in family["samples"]:
            labels = dict(sample["labels"])
            bound = labels.pop("le", None)
            key = (family["name"], tuple(sorted(labels.items())))
            item = series.setdefault(key, {"buckets": []})
            if bound is None:
                item[sample["name"][len(family["name"]):]] = sample["value"]
            else:
                item["buckets"].append((float(bound), sample["value"]))
    assert series
    for key, item in series.items():
        bounds = [bound for bound, _ in item["buckets"]]
        counts = [count for _, count in item["buckets"]]
        assert bounds == sorted(bounds) and bounds[-1] == math.inf, key
        assert counts == sorted(counts), key
        assert counts[-1] == item["_count"], key
        assert item["_sum"] >= 0, key


def test_metrics_text_is_of_json(admin_config: dict, metrics: list[dict]):
    """The text has the families and samples of the json."""
    def shape(families: list[dict]) -> dict:
        return {family["name"]: (family["type"], {(sample["name"],
            tuple(sorted(sample["labels"].items())))
            for sample in family["samples"]}) for family in families}

    text = shape(parse_text(
        get(admin_config, "/v1/metrics?format=text").text))
    later = shape(get(admin_config, "/v1/metrics?format=json").json())
    assert set(text) == set(later)
    for name, (kind, samples) in text.items():
        assert kind == later[name][0]
        # Peers may come and go between, where a label is of the peer.
        if kind != "gauge":
            assert samples <= later[name][1], name


def _value(families: list[dict], name: str) -> float:
    return next(family for family in families
        if family["name"] == name)["samples"][0]["value"]


def test_metrics_confirmed_height(admin_config: dict, metrics: list[dict]):
    """The height gauge is the confirmed top, once next collected."""
    tops = get(admin_config, "/v1/top?format=json").json()
    height = next(top["height"] for top in tops
        if top.get("chain") == "confirmed")
    deadline = time.monotonic() + _CYCLE_SECONDS
    while _value(metrics, "bs_confirmed_height") < height and \
            time.monotonic() < deadline:
        time.sleep(0.5)
        metrics = get(admin_config, "/v1/metrics?format=json").json()
    assert height <= _value(metrics, "bs_confirmed_height") <= height + 1
    assert _value(metrics, "bs_candidate_height") >= height


def test_metrics_counters_do_not_decrease(admin_config: dict,
        metrics: list[dict]):
    def counters(families: list[dict]) -> dict:
        return {(sample["name"], tuple(sorted(sample["labels"].items()))):
            sample["value"] for family in families
            if family["type"] == "counter" for sample in family["samples"]}

    first = counters(metrics)
    second = counters(get(admin_config, "/v1/metrics?format=json").json())
    assert first.keys() <= second.keys()
    assert [key for key, value in first.items() if second[key] < value] == []


def test_metrics_subscribe(sockets, metrics: list[dict]):
    """The snapshot, then each as it is taken, until stopped."""
    feed, stopped = sockets(), sockets()
    names = {family["name"] for family in metrics}
    for item in (feed, stopped):
        first = item.request("/v1/metrics/subscribe")
        assert {family["name"] for family in first} == names
    assert stopped.text("/v1/metrics/subscribe?stop=true") == ""
    stopped.pushed.clear()

    pushed = feed.wait(lambda _: True, _CYCLE_SECONDS)
    assert pushed is not None, "no snapshot pushed"
    assert feed.pushed[0][0] == "metrics"
    assert {family["name"] for family in pushed} == names
    stopped.drain(_QUIET_SECONDS)
    assert stopped.pushed == []


def test_metrics_count_found_block(feed: Socket, metrics, rig: Miner):
    """The counters of the mining pool follow a block that is found."""
    names = ("bs_block_found_total", "bs_rig_registered_total",
             "bs_block_organized_total")

    def collected() -> list[float]:
        """The counters of the next snapshot."""
        feed.pushed.clear()
        families = feed.wait(lambda _: True, _CYCLE_SECONDS)
        assert families is not None, "no snapshot pushed"
        return [_value(families, name) for name in names]

    feed.request("/v1/metrics/subscribe")
    before = collected()
    rig.mine()

    # The block may be found as a snapshot is taken.
    expected = [value + 1 for value in before]
    assert expected in (collected(), collected())
