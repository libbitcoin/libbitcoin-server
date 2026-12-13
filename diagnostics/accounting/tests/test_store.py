"""
Tests of the rows the store writes, against sqlite3 in memory: it takes the
same statements as an ODBC connection, and the PostgreSQL table definitions.
"""

from __future__ import annotations

import sqlite3
from datetime import datetime
from pathlib import Path

import pytest

from bs_accounting.proxy import parse
from bs_accounting.store import CLOSED, OPENED, Event, Store

_SCHEMA = Path(__file__).parent.parent / "schema" / "postgresql.sql"
_NODE = "test"
_TS = datetime(2026, 12, 12, 7, 59, 0)
_T0 = datetime(2026, 12, 12, 8, 0, 0)
_T1 = datetime(2026, 12, 12, 8, 0, 1)
_T2 = datetime(2026, 12, 12, 8, 0, 2)

sqlite3.register_adapter(datetime, lambda value: value.isoformat(" "))

_REGISTERED = {"id": "7", "service": "stratum_v1", "transport": "tcp",
    "address": "172.21.7.7:40112", "client": "bosminer", "extranonce": "0a0b",
    "workers": ["ant07"], "connected": 1797101800000, "rejected": 2}


def share(number: int, result: str = "accepted") -> dict:
    return {"share": number, "rig": "7", "worker": "ant07",
        "payout": "c5" * 32, "time": 1797101810000, "height": 9375,
        "target": 453152077, "difficulty": 25680.2999192801,
        "miner_built": False, "pool_paid": True, "result": result,
        "hash": "ab" * 32}


def rejected(count: int) -> dict:
    return {"rig": "7", "count": count, "worker": "ant07",
        "payout": "c5" * 32, "reason": "duplicate"}


@pytest.fixture
def bare() -> Store:
    connection = sqlite3.connect(":memory:")
    connection.executescript(_SCHEMA.read_text())
    return Store(connection, sqlite3.IntegrityError, _NODE)


@pytest.fixture
def store(bare: Store) -> Store:
    """A store with a session opened at _TS."""
    bare.write([Event(OPENED, {}, _TS)], _TS)
    return bare


def rows(store: Store, query: str) -> list[tuple]:
    return store.connection.execute(query).fetchall()


def test_parse__event__name_and_members():
    frame = '{"notify":"mining","data":{"rejected":{"rig":"1"}}}'
    assert parse(frame) == ("rejected", {"rig": "1"})


@pytest.mark.parametrize("frame", ["", "[]", '{"notify":"mining"}',
    '{"notify":"other","data":{"accepted":{}}}',
    '{"notify":"mining","data":{"accepted":{},"found":{}}}',
    '{"notify":"mining","data":{"accepted":1}}'])
def test_parse__not_an_event__none(frame: str):
    assert parse(frame) is None


def test_write__registered__rig_row(store: Store):
    store.write([Event("registered", _REGISTERED, _T0)], _T0)
    assert rows(store, "SELECT node, session, rig_id, service, transport, "
        "address, client, extranonce, connected, rejected_before, "
        "registered_at, deregistered_at FROM rig") == [(_NODE,
        "2026-12-12 07:59:00", 7, "stratum_v1", "tcp",
        "172.21.7.7:40112", "bosminer", "0a0b", "2026-12-12 18:56:40", 2,
        "2026-12-12 08:00:00", None)]


def test_write__deregistered__rig_closed(store: Store):
    store.write([Event("registered", _REGISTERED, _T0)], _T0)
    store.write([Event("deregistered",
        {"rig": "7", "reason": "peer disconnect"}, _T1)], _T1)
    assert rows(store, "SELECT client, deregistered_at, deregister_reason "
        "FROM rig") == [("bosminer", "2026-12-12 08:00:01",
        "peer disconnect")]


def test_write__deregistered_unknown_rig__rig_row(store: Store):
    store.write([Event("deregistered",
        {"rig": "9", "reason": "peer disconnect"}, _T1)], _T1)
    assert rows(store, "SELECT rig_id, client, deregister_reason FROM rig") \
        == [(9, None, "peer disconnect")]


def test_write__accepted__share_row(store: Store):
    store.write([Event("accepted", share(8636), _T0)], _T0)
    assert rows(store, "SELECT * FROM share") == [(_NODE,
        "2026-12-12 07:59:00", 8636, 7, "ant07", "c5" * 32,
        "2026-12-12 18:56:50", 9375, 453152077,
        25680.2999192801, 0, 1, 0, "ab" * 32)]


def test_write__found__block(store: Store):
    store.write([Event("found", share(8637, "submitted"), _T0)], _T0)
    assert rows(store, "SELECT share_id, is_block FROM share") == [(8637, 1)]


def test_write__accepted_and_found__one_row(store: Store):
    store.write([Event("accepted", share(8637, "submitted"), _T0),
        Event("found", share(8637, "submitted"), _T0)], _T0)
    assert rows(store, "SELECT share_id, is_block FROM share") == [(8637, 1)]
    assert store.duplicates == 1


def test_write__rejected__rejection_row(store: Store):
    store.write([Event("rejected", rejected(3), _T1)], _T1)
    assert rows(store, "SELECT * FROM rejection") == [(_NODE,
        "2026-12-12 07:59:00", 7, 3, "ant07", "c5" * 32, "duplicate",
        "2026-12-12 08:00:01")]


def test_write__batch_written_twice__same_rows(store: Store):
    batch = [Event("registered", _REGISTERED, _T0),
        Event("accepted", share(1), _T0), Event("rejected", rejected(3), _T0),
        Event("accepted", share(2), _T0)]
    store.write(batch, _T0)
    store.write(batch + [Event("accepted", share(3), _T1)], _T1)
    assert rows(store, "SELECT share_id FROM share ORDER BY share_id") == \
        [(1,), (2,), (3,)]
    assert rows(store, "SELECT COUNT(*) FROM rig") == [(1,)]
    assert rows(store, "SELECT COUNT(*) FROM rejection") == [(1,)]


def test_write__unknown_event__skipped(store: Store):
    store.write([Event("renamed", {}, _T0), Event("accepted", share(1), _T0)],
        _T0)
    assert rows(store, "SELECT share_id FROM share") == [(1,)]


def test_write__session__opened_alive_closed(bare: Store):
    bare.write([Event(OPENED, {}, _T0), Event("accepted", share(1), _T0)],
        _T1)
    assert rows(bare, "SELECT * FROM feed_session") == [(_NODE,
        "2026-12-12 08:00:00", "2026-12-12 08:00:01", None, None, 1)]

    bare.write([Event(CLOSED, {"reason": "proxy stopped"}, _T2)], _T2)
    assert rows(bare, "SELECT opened_at, closed_at, close_reason, events "
        "FROM feed_session") == [("2026-12-12 08:00:00",
        "2026-12-12 08:00:02", "proxy stopped", 1)]
    assert bare.session is None


def test_write__empty_batch__session_alive(bare: Store):
    bare.write([Event(OPENED, {}, _T0)], _T0)
    bare.write([], _T2)
    assert rows(bare, "SELECT alive_at, events FROM feed_session") == \
        [("2026-12-12 08:00:02", 0)]


def test_write__opened_written_twice__session_kept(bare: Store):
    batch = [Event(OPENED, {}, _T0)]
    bare.write(batch, _T0)
    bare.session = None
    bare.write(batch + [Event("accepted", share(1), _T1)], _T1)
    assert bare.session == _T0
    assert rows(bare, "SELECT alive_at, events FROM feed_session") == \
        [("2026-12-12 08:00:01", 1)]


def test_write__malformed_event__skipped(store: Store):
    store.write([Event("accepted", {"share": 1}, _T0),
        Event("registered", dict(_REGISTERED, id="x"), _T0),
        Event("accepted", share(2), _T0)], _T0)
    assert rows(store, "SELECT share_id FROM share") == [(2,)]
    assert rows(store, "SELECT COUNT(*) FROM rig") == [(0,)]


def test_write__failure__session_restored(bare: Store):
    bare.write([Event(OPENED, {}, _T0)], _T0)
    with pytest.raises(sqlite3.Error):
        bare.connection.execute("DROP TABLE rejection")
        bare.write([Event(OPENED, {}, _T1),
            Event("rejected", rejected(1), _T1)], _T1)
    bare.connection.rollback()
    assert bare.session == _T0


def test_write__event_outside_session__skipped(bare: Store):
    bare.write([Event("accepted", share(1), _T0)], _T0)
    assert rows(bare, "SELECT COUNT(*) FROM share") == [(0,)]


def test_write__ids_again_in_new_session__new_rows(store: Store):
    store.write([Event("registered", _REGISTERED, _T0),
        Event("accepted", share(1), _T0), Event("rejected", rejected(3), _T0),
        Event(CLOSED, {"reason": "end of stream"}, _T1),
        Event(OPENED, {}, _T2), Event("registered", _REGISTERED, _T2),
        Event("accepted", share(1), _T2), Event("rejected", rejected(3), _T2)],
        _T2)
    assert store.duplicates == 0
    assert rows(store, "SELECT session, share_id FROM share ORDER BY 1") == \
        [("2026-12-12 07:59:00", 1), ("2026-12-12 08:00:02", 1)]
    assert rows(store, "SELECT COUNT(*) FROM rig") == [(2,)]
    assert rows(store, "SELECT COUNT(*) FROM rejection") == [(2,)]


def test_write__deregistered__rig_of_session_closed(store: Store):
    store.write([Event("registered", _REGISTERED, _T0),
        Event(CLOSED, {"reason": "end of stream"}, _T0),
        Event(OPENED, {}, _T1), Event("registered", _REGISTERED, _T1),
        Event("deregistered", {"rig": "7", "reason": "peer disconnect"},
        _T2)], _T2)
    assert rows(store, "SELECT session, deregister_reason FROM rig "
        "ORDER BY 1") == [("2026-12-12 07:59:00", None),
        ("2026-12-12 08:00:01", "peer disconnect")]


def test_write__deregistered_in_later_session__rig_closed(store: Store):
    store.write([Event("registered", _REGISTERED, _T0),
        Event(CLOSED, {"reason": "proxy stopped"}, _T0),
        Event(OPENED, {}, _T1),
        Event("deregistered", {"rig": "7", "reason": "peer disconnect"},
        _T2)], _T2)
    assert rows(store, "SELECT session, deregistered_at, deregister_reason "
        "FROM rig") == [("2026-12-12 07:59:00", "2026-12-12 08:00:02",
        "peer disconnect")]


def test_write__deregistered_twice__second_rig_row(store: Store):
    deregistered = {"rig": "7", "reason": "peer disconnect"}
    store.write([Event("registered", _REGISTERED, _T0),
        Event("deregistered", deregistered, _T1),
        Event(CLOSED, {"reason": "end of stream"}, _T1),
        Event(OPENED, {}, _T2), Event("deregistered", deregistered, _T2)],
        _T2)
    assert rows(store, "SELECT session, client FROM rig ORDER BY 1") == \
        [("2026-12-12 07:59:00", "bosminer"), ("2026-12-12 08:00:02", None)]
