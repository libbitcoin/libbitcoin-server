"""
ODBC proxy of the libbitcoin-server accounting feed.

Reads the mining events one node pushes over websocket ([accounting]) and
writes them through ODBC. The feed has no snapshot and no replay, so the
proxy records each of its connections to the feed (feed_session): what
happened between two of them is missing.

    bs-accounting-proxy proxy.toml
"""

from __future__ import annotations

import json
import logging
import signal
import ssl
import sys
import time
import tomllib
from collections import deque
from pathlib import Path

import pyodbc
import websocket

from .store import CLOSED, OPENED, Event, Store, log, utc_now

# Seconds between two attempts to reach the feed or the database.
_RETRY_SECONDS = 5.0

# Seconds without an event after which the feed is pinged and the session is
# marked alive.
_IDLE_SECONDS = 30.0

_CONNECT_SECONDS = 10


def parse(frame: str) -> tuple[str, dict] | None:
    """The event of one text frame, none if the frame is not an event."""
    try:
        message = json.loads(frame)
        if message["notify"] != "mining" or len(message["data"]) != 1:
            return None
        name, members = next(iter(message["data"].items()))
        return (name, members) if isinstance(members, dict) else None
    except (ValueError, KeyError, TypeError):
        return None


class Proxy:
    def __init__(self, config: dict, directory: Path):
        feed, batch = config["feed"], config.get("batch", {})
        self.url = feed["url"]
        self.node = feed["node"]
        self.ca = directory / feed["ca"] if "ca" in feed else None
        self.connection_string = config["database"]["connection"]
        self.batch_events = batch.get("events", 500)
        self.batch_seconds = batch.get("seconds", 1.0)
        self.retained = batch.get("retained", 100000)
        self.pending: deque[Event] = deque()
        self.store = Store(None, pyodbc.IntegrityError, self.node)
        self.dropped = 0
        self.written = time.monotonic()
        self.retry = 0.0

    # ─── Database ────────────────────────────────────────────────────────

    def queue(self, name: str, members: dict):
        self.pending.append(Event(name, members, utc_now()))
        if len(self.pending) > self.retained:
            self.pending.popleft()
            self.dropped += 1
            if self.dropped % 1000 == 1:
                log.error("database unreachable, %d events dropped",
                    self.dropped)

    def flush(self):
        """Write what is pending. On failure it stays pending."""
        now = time.monotonic()
        if now < self.retry:
            return
        try:
            if self.store.connection is None:
                self.store.connection = pyodbc.connect(
                    self.connection_string, autocommit=False,
                    timeout=_CONNECT_SECONDS)
                log.info("database connected")

            # An empty batch marks the session alive.
            while True:
                size = min(len(self.pending), self.batch_events)
                events = [self.pending[index] for index in range(size)]
                self.store.write(events, utc_now())
                for _ in range(size):
                    self.pending.popleft()
                if not self.pending:
                    break
            self.written = now
        except pyodbc.Error as error:
            log.error("database: %s (%d events pending)", error,
                len(self.pending))
            self.close_database()
            self.retry = now + _RETRY_SECONDS

    def close_database(self):
        if self.store.connection is None:
            return
        try:
            self.store.connection.close()
        except pyodbc.Error:
            pass
        self.store.connection = None

    # ─── Feed ────────────────────────────────────────────────────────────

    def connect(self) -> websocket.WebSocket:
        options = {}
        if self.url.startswith("wss://"):
            context = ssl.create_default_context(
                cafile=str(self.ca) if self.ca else None)
            context.minimum_version = ssl.TLSVersion.TLSv1_3
            options["sslopt"] = {"context": context}
        return websocket.create_connection(self.url,
            timeout=_CONNECT_SECONDS, **options)

    def session(self, stop: list):
        """One connection to the feed, until it fails or the proxy stops."""
        socket = self.connect()
        log.info("feed open: %s", self.url)
        self.queue(OPENED, {})
        reason = "proxy stopped"
        heard = time.monotonic()
        try:
            socket.settimeout(self.batch_seconds)
            while not stop:
                try:
                    frame = socket.recv()
                except websocket.WebSocketTimeoutException:
                    frame = None

                now = time.monotonic()
                if frame is not None:
                    heard = now
                    event = parse(frame) if isinstance(frame, str) else None
                    if event is None:
                        log.warning("not an event: %r", frame[:200])
                    else:
                        self.queue(*event)
                elif now - heard >= _IDLE_SECONDS:
                    heard = now
                    socket.ping()

                full = len(self.pending) >= self.batch_events
                due = now - self.written >= self.batch_seconds
                if self.pending and (full or due) or \
                    now - self.written >= _IDLE_SECONDS:
                    self.flush()
        except (websocket.WebSocketException, OSError) as error:
            reason = str(error) or type(error).__name__
            raise
        finally:
            self.queue(CLOSED, {"reason": reason})
            self.retry = 0.0
            self.flush()
            try:
                socket.close()
            except (websocket.WebSocketException, OSError):
                pass

    def run(self, stop: list):
        while not stop:
            try:
                self.session(stop)
            except (websocket.WebSocketException, OSError) as error:
                log.error("feed: %s", error or type(error).__name__)
                deadline = time.monotonic() + _RETRY_SECONDS
                while not stop and time.monotonic() < deadline:
                    time.sleep(0.2)
                    if self.pending:
                        self.flush()

        self.retry = 0.0
        if self.pending:
            self.flush()
        self.close_database()
        if self.pending:
            log.error("stopped with %d events unwritten", len(self.pending))


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__.strip(), file=sys.stderr)
        return 2

    logging.basicConfig(level=logging.INFO, stream=sys.stderr,
        format="%(asctime)s %(levelname)s %(message)s")

    path = Path(sys.argv[1])
    with path.open("rb") as file:
        config = tomllib.load(file)

    stop: list = []
    for number in (signal.SIGINT, signal.SIGTERM):
        signal.signal(number, lambda *_: stop.append(True))

    Proxy(config, path.resolve().parent).run(stop)
    log.info("stopped")
    return 0


if __name__ == "__main__":
    sys.exit(main())
