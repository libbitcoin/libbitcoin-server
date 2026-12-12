"""
Writes mining feed events as rows.

The store takes any DB-API connection with the qmark parameter style (pyodbc,
sqlite3) and uses only INSERT and UPDATE with parameters, so it does not
depend on the database behind the driver.

A row that is already there (the unique key is violated) is skipped. This
makes a batch safe to write again after a failure, and lets the accepted and
found events of one share both arrive.

The node numbers rigs and shares from zero again when it restarts, so their
rows are keyed by the feed session in which they arrived: a session ends
whenever the node stops. A share or deregistration belongs to the last rig of
its rig_id registered in or before its session, as the proxy may reconnect
while the node keeps running.
"""

from __future__ import annotations

import logging
from datetime import datetime, timezone
from typing import NamedTuple

log = logging.getLogger("bs_accounting")

# Events of the proxy itself, queued with those of the feed so that every
# write is in the order it happened.
OPENED = "opened"
CLOSED = "closed"

_SHARES = {"accepted", "found"}


def _counted(event: Event) -> bool:
    """Whether the event is one of the feed."""
    return event.name not in (OPENED, CLOSED)


class Event(NamedTuple):
    name: str
    members: dict
    received: datetime


def utc_now() -> datetime:
    """The time as the tables hold it: UTC, without a zone."""
    return datetime.now(timezone.utc).replace(tzinfo=None)


def from_milliseconds(value: int) -> datetime:
    """A feed time, milliseconds since the epoch."""
    return datetime.fromtimestamp(value / 1000, timezone.utc) \
        .replace(tzinfo=None)


class Store:
    def __init__(self, connection, integrity_error: type[Exception],
                 node: str):
        self.connection = connection
        self.integrity_error = integrity_error
        self.node = node
        self.session: datetime | None = None
        self.duplicates = 0

    def write(self, events: list[Event], now: datetime):
        """
        Write the events in one transaction and mark the session alive. If a
        row of the batch is already there the batch is written again one
        event at a time, without that row.
        """
        cursor = self.connection.cursor()
        session = self.session
        try:
            for event in events:
                self._apply(cursor, event)
            self._alive(cursor, now, sum(map(_counted, events)))
            self.connection.commit()
            return
        except self.integrity_error:
            self.connection.rollback()
            self.session = session
        except Exception:
            self.session = session
            raise

        written = 0
        for event in events:
            try:
                self._apply(cursor, event)
                self.connection.commit()
                written += _counted(event)
            except self.integrity_error:
                self.connection.rollback()
                self.duplicates += 1
                log.info("already written: %s %s", event.name, event.members)

        self._alive(cursor, now, written)
        self.connection.commit()

    def _apply(self, cursor, event: Event):
        try:
            self._row(cursor, event)
        except (KeyError, TypeError, ValueError) as error:
            log.warning("malformed event (%r): %s %s", error, event.name,
                event.members)

    def _row(self, cursor, event: Event):
        name, members, received = event
        if name == OPENED:
            self._opened(cursor, received)
        elif self.session is None:
            log.warning("event outside a session: %s %s", name, members)
        elif name == CLOSED:
            self._closed(cursor, members, received)
        elif name == "registered":
            self._registered(cursor, members, received)
        elif name == "deregistered":
            self._deregistered(cursor, members, received)
        elif name in _SHARES:
            self._share(cursor, members)
        elif name == "rejected":
            self._rejected(cursor, members, received)
        else:
            log.warning("unknown event: %s %s", name, members)

    def _opened(self, cursor, received: datetime):
        # Set first: the session is this one also if its row is already there.
        self.session = received
        cursor.execute(
            "INSERT INTO feed_session (node, opened_at, alive_at, events) "
            "VALUES (?, ?, ?, 0)", (self.node, received, received))

    def _closed(self, cursor, members: dict, received: datetime):
        cursor.execute(
            "UPDATE feed_session SET alive_at = ?, closed_at = ?, "
            "close_reason = ? WHERE node = ? AND opened_at = ?",
            (received, received, members["reason"], self.node, self.session))
        self.session = None

    def _alive(self, cursor, now: datetime, events: int):
        if self.session is None:
            return
        cursor.execute(
            "UPDATE feed_session SET alive_at = ?, events = events + ? "
            "WHERE node = ? AND opened_at = ?",
            (now, events, self.node, self.session))

    def _registered(self, cursor, members: dict, received: datetime):
        cursor.execute(
            "INSERT INTO rig (node, session, rig_id, service, transport, "
            "address, client, extranonce, connected, rejected_before, "
            "registered_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
            (self.node, self.session, int(members["id"]), members["service"],
             members["transport"], members["address"], members["client"],
             members["extranonce"], from_milliseconds(members["connected"]),
             members["rejected"], received))

    def _deregistered(self, cursor, members: dict, received: datetime):
        rig = int(members["rig"])
        cursor.execute(
            "UPDATE rig SET deregistered_at = ?, deregister_reason = ? "
            "WHERE node = ? AND rig_id = ? AND deregistered_at IS NULL "
            "AND session = (SELECT MAX(session) FROM rig WHERE node = ? "
            "AND rig_id = ?)",
            (received, members["reason"], self.node, rig, self.node, rig))

        # The rig registered while the proxy was not on the feed.
        if cursor.rowcount == 0:
            cursor.execute(
                "INSERT INTO rig (node, session, rig_id, deregistered_at, "
                "deregister_reason) VALUES (?, ?, ?, ?, ?)",
                (self.node, self.session, rig, received, members["reason"]))

    def _share(self, cursor, members: dict):
        cursor.execute(
            "INSERT INTO share (node, session, share_id, rig_id, worker, "
            "payout, share_time, height, target, difficulty, miner_built, "
            "pool_paid, is_block, hash) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
            (self.node, self.session, members["share"], int(members["rig"]),
             members["worker"], members["payout"],
             from_milliseconds(members["time"]), members["height"],
             members["target"], members["difficulty"],
             members["miner_built"], members["pool_paid"],
             members["result"] == "submitted", members["hash"]))

    def _rejected(self, cursor, members: dict, received: datetime):
        cursor.execute(
            "INSERT INTO rejection (node, session, rig_id, rejected_count, "
            "worker, payout, reason, received_at) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?)",
            (self.node, self.session, int(members["rig"]), members["count"],
             members["worker"], members["payout"], members["reason"],
             received))
