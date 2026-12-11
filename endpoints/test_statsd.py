"""
Statsd push coverage for libbitcoin-server.

With [statsd] configured the server sends its metrics to each client
endpoint as statsd lines in udp datagrams, one round per collected snapshot:

    <name>:<value>|g    a gauge, at its value
    <name>:<value>|c    a counter, as its increase since the round before

A name is the metric family and suffix with the first underscore as a dot,
then each label value as a segment, under [statsd] prefix if configured.
Histogram and summary sums and counts are sent as counters, buckets are not
sent.

These tests listen on the client endpoint for two rounds, read the admin
metrics after each, and compare the two. They skip unless --statsd-port is
given, and must run where the configured client endpoint is reachable:

    [metrics]
    enable = true
    [statsd]
    client = 127.0.0.1:8125

Run with:
    pytest test_statsd.py --statsd-port=8125 --admin-port=8080
    pytest test_statsd.py --statsd-port=8125 --statsd-prefix=node1
"""

from __future__ import annotations

import re
import socket
import time

import pytest
import requests

# The largest datagram payload the server packs lines into.
_MAXIMUM_DATAGRAM = 1432

# Characters of the statsd line syntax, replaced in a name segment.
_RESERVED = ":|@#, \n\r"

# Seconds without a datagram that end a round.
_ROUND_GAP = 1.0

# Gauges taken from the clock when read, so later in the admin metrics.
_AGES = ".peer_age_seconds."

_LINE = re.compile(r"^([^:|@#, \n\r]+):(-?[0-9][0-9.e+-]*|-?inf|nan)\|([gc])$")
_SAMPLE = re.compile(r"^([A-Za-z_:][A-Za-z0-9_:]*)(?:\{(.*)\})? (\S+)$")
_LABEL = re.compile(r'[A-Za-z_][A-Za-z0-9_]*="((?:[^"\\]|\\.)*)"')
_SUFFIXES = ("_bucket", "_sum", "_count")


# ─── Helpers ─────────────────────────────────────────────────────────────────

def segment(value: str) -> str:
    """A label value as a name segment."""
    if not value:
        return "_"
    return "".join("_" if c in _RESERVED else c for c in value)


def unescape(value: str) -> str:
    return value.replace('\\"', '"').replace("\\n", "\n").replace("\\\\", "\\")


def statsd_name(sample: str, labels: str | None, prefix: str) -> str:
    """The statsd name of a metrics sample."""
    name = sample.replace("_", ".", 1)
    for value in _LABEL.findall(labels or ""):
        name += "." + segment(unescape(value))
    return f"{segment(prefix)}.{name}" if prefix else name


def read_metrics(admin_config: dict, prefix: str) -> dict:
    """
    The admin metrics by statsd role: the gauges and the counters (with
    histogram and summary sums and counts), each a map of statsd name to
    value, and the names of the samples that are not sent.
    """
    response = requests.get(f"{admin_config['base_url']}/v1/metrics",
        headers={"Accept": "text/plain"}, timeout=30)
    response.raise_for_status()

    kinds: dict[str, str] = {}
    out = {"gauge": {}, "counter": {}, "none": set()}
    for line in response.text.splitlines():
        if line.startswith("# TYPE "):
            _, _, family, kind = line.split(" ", 3)
            kinds[family] = kind.strip()
            continue
        match = _SAMPLE.match(line)
        if line.startswith("#") or not match:
            continue

        sample, labels, value = match.groups()
        family, suffix = sample, ""
        if sample not in kinds:
            for candidate in _SUFFIXES:
                if sample.endswith(candidate):
                    family, suffix = sample[:-len(candidate)], candidate
                    break

        kind = kinds.get(family, "untyped")
        name = statsd_name(sample, labels, prefix)
        if kind == "gauge":
            out["gauge"][name] = float(value)
        elif kind == "counter" or suffix in ("_sum", "_count"):
            out["counter"][name] = float(value)
        else:
            out["none"].add(name)
    return out


def receive_round(listener: socket.socket, timeout: float) -> list[bytes]:
    """The datagrams of the next round, empty if none arrives in time."""
    datagrams: list[bytes] = []
    listener.settimeout(timeout)
    try:
        while True:
            datagrams.append(listener.recvfrom(65535)[0])
            listener.settimeout(_ROUND_GAP)
    except socket.timeout:
        return datagrams


def parse(datagrams: list[bytes]) -> list[tuple[str, float, str]]:
    """The lines of a round as (name, value, type), malformed lines failing."""
    lines = []
    for datagram in datagrams:
        for line in datagram.decode("utf-8").split("\n"):
            match = _LINE.match(line)
            assert match, f"malformed statsd line: {line!r}"
            lines.append((match.group(1), float(match.group(2)),
                match.group(3)))
    return lines


def gauges(lines: list[tuple[str, float, str]]) -> dict[str, float]:
    """The last value of each gauge (a negative one is first set to zero)."""
    return {name: value for name, value, kind in lines if kind == "g"}


def counters(lines: list[tuple[str, float, str]]) -> dict[str, float]:
    return {name: value for name, value, kind in lines if kind == "c"}


# ─── Fixtures ────────────────────────────────────────────────────────────────

@pytest.fixture(scope="module")
def rounds(statsd_config: dict, admin_config: dict) -> list[dict]:
    """
    Two consecutive rounds as sent to the client endpoint, each with its
    datagrams, parsed lines, arrival time, the admin metrics read once it
    arrived (the metrics of the snapshot the round was sent from, unless
    another was collected in between), and the seconds from send to read.
    """
    if statsd_config["port"] is None:
        pytest.skip("no statsd client endpoint (--statsd-port)")

    address = (statsd_config["host"], statsd_config["port"])
    listener = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        listener.bind(address)
    except OSError as error:
        listener.close()
        pytest.skip(f"cannot listen on {address[0]}:{address[1]}: {error}")

    out = []
    with listener:
        # A round under way when listening began is not whole.
        receive_round(listener, _ROUND_GAP)
        for _ in range(2):
            datagrams = receive_round(listener, statsd_config["timeout"])
            if not datagrams:
                pytest.skip(f"no statsd datagram on {address[0]}:{address[1]}"
                    f" within {statsd_config['timeout']:.0f}s, is [statsd] "
                    "client configured to it?")
            arrived = time.monotonic()
            metrics = read_metrics(admin_config, statsd_config["prefix"])
            out.append({
                "datagrams": datagrams,
                "time": arrived,
                "metrics": metrics,
                "lag": time.monotonic() - arrived + _ROUND_GAP,
                "lines": None
            })

    for entry in out:
        entry["lines"] = parse(entry["datagrams"])
    return out


@pytest.fixture(scope="module", params=[0, 1], ids=["first", "second"])
def sent(request, rounds: list[dict]) -> dict:
    """Each of the two rounds."""
    return rounds[request.param]


# ─── Datagrams ───────────────────────────────────────────────────────────────

def test_datagram_within_maximum(sent: dict):
    """A datagram fits an ethernet frame, a longer line is sent alone."""
    for datagram in sent["datagrams"]:
        assert len(datagram) <= _MAXIMUM_DATAGRAM or b"\n" not in datagram


def test_datagram_lines_joined_by_newline(sent: dict):
    """Lines are joined by one newline, with none leading or trailing."""
    for datagram in sent["datagrams"]:
        assert datagram
        assert not datagram.startswith(b"\n")
        assert not datagram.endswith(b"\n")
        assert b"\n\n" not in datagram
        assert b"\r" not in datagram


def test_datagrams_packed(sent: dict):
    """A datagram is closed only by a line that does not fit it."""
    datagrams = sent["datagrams"]
    sizes = [len(datagram) for datagram in datagrams]
    heads = [len(datagram.split(b"\n", 1)[0]) for datagram in datagrams]
    open_ = sum(1 for size, head in zip(sizes, heads[1:])
        if size + 1 + head <= _MAXIMUM_DATAGRAM)

    # Datagrams may arrive out of order, so one early close is tolerated.
    assert open_ <= 1


# ─── Lines ───────────────────────────────────────────────────────────────────

def test_line_is_gauge_or_counter(sent: dict):
    """Every line is <name>:<value>|g or <name>:<value>|c (see parse)."""
    assert sent["lines"]
    assert {kind for _, _, kind in sent["lines"]} <= {"g", "c"}


def test_name_under_prefix(sent: dict, statsd_config: dict):
    """A name is the family under the configured prefix, if any."""
    prefix = statsd_config["prefix"]
    head = f"{segment(prefix)}." if prefix else ""
    for name, _, _ in sent["lines"]:
        assert name.startswith(head)
        assert name[len(head):].startswith(("bs.", "process."))


def test_no_histogram_bucket_sent(sent: dict):
    """Histogram buckets are not sent."""
    assert not sent["metrics"]["none"] & {name for name, _, _ in sent["lines"]}
    assert not [name for name, _, _ in sent["lines"] if "_bucket" in name]


# ─── Gauges ──────────────────────────────────────────────────────────────────

def test_every_gauge_sent(sent: dict):
    """The gauges sent are the gauges of the admin metrics."""
    assert set(gauges(sent["lines"])) == set(sent["metrics"]["gauge"])


def test_gauge_values_match_metrics(sent: dict):
    """
    A gauge is sent at its value in the admin metrics. An age is taken from
    the clock, so it is ahead in the metrics by the seconds since the round.
    """
    served = sent["metrics"]["gauge"]
    for name, value in gauges(sent["lines"]).items():
        if _AGES in f".{name}.":
            assert 0 <= served[name] - value <= sent["lag"] + 1, name
        else:
            assert value == pytest.approx(served[name], rel=1e-6), name


def test_negative_gauge_set_from_zero(sent: dict):
    """
    A signed gauge value is a delta in statsd, so a negative gauge is set to
    zero first. No other gauge is sent twice in a round.
    """
    lines = sent["lines"]
    seen: dict[str, list[float]] = {}
    for name, value, kind in lines:
        if kind == "g":
            seen.setdefault(name, []).append(value)

    for name, values in seen.items():
        if values[-1] < 0:
            assert values == [0.0, values[-1]], name
        else:
            assert len(values) == 1, name


# ─── Counters ────────────────────────────────────────────────────────────────

def test_counter_is_metrics_counter(sent: dict):
    """
    Counters sent are counters of the admin metrics, or the sum or count of a
    histogram or summary.
    """
    assert set(counters(sent["lines"])) <= set(sent["metrics"]["counter"])


def test_counter_increment_positive(sent: dict):
    """A counter that did not increase is not sent."""
    for name, value in counters(sent["lines"]).items():
        assert value > 0, name


def test_counter_sent_once(sent: dict):
    names = [name for name, _, kind in sent["lines"] if kind == "c"]
    assert len(names) == len(set(names))


def test_counter_increment_matches_metrics(rounds: list[dict]):
    """
    A counter is sent as its increase since the round before: the difference
    of the admin metrics read at the two rounds.
    """
    before, after = (entry["metrics"]["counter"] for entry in rounds)
    increments = counters(rounds[1]["lines"])
    for name in after:
        if name not in before:
            continue
        increase = after[name] - before[name]
        if increase > 0:
            assert increments.get(name) == pytest.approx(increase,
                rel=1e-6, abs=1e-6), name
        else:
            assert name not in increments, name


# ─── Rounds ──────────────────────────────────────────────────────────────────

def test_rounds_apart(rounds: list[dict]):
    """One round is sent per snapshot, not continuously."""
    assert rounds[1]["time"] - rounds[0]["time"] > _ROUND_GAP
