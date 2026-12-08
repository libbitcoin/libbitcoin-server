"""
Browser helpers for the web page tests (test_web_*.py).

A Tab is one page in a browser context of its own (so no storage is shared
between tests) that records what the page must never do: throw, log an error,
get a server error, or contact a host other than the server under test.
"""

import re
import time
from urllib.parse import urlsplit

# The browser logs this for every 4xx and 5xx, which pages handle (a 404 is
# how an unspent output is reported). Server errors are judged by status.
RESOURCE = "Failed to load resource"

# No pool is kept (relay disabled), and the pool is not open yet.
UNAVAILABLE = {501, 503}

LOCAL = {"blob", "data"}


class Tab:
    """A browser page and the faults it has shown."""

    def __init__(self, page, base, timeout):
        self.page = page
        self.base = base
        self.timeout = timeout
        self.faults = []
        self.sent = []
        self.sockets = []
        page.on("pageerror", lambda error: self.faults.append(f"exception: {error}"))
        page.on("console", self._console)
        page.on("request", lambda request: self._contact(request.url))
        page.on("response", self._response)
        page.on("websocket", self._websocket)

    def _console(self, message):
        if message.type == "error" and RESOURCE not in message.text:
            self.faults.append(f"console: {message.text}")

    def _contact(self, url):
        parts = urlsplit(url)
        if parts.scheme not in LOCAL and parts.netloc != urlsplit(self.base).netloc:
            self.faults.append(f"foreign host: {url}")

    def _response(self, response):
        if response.status >= 500 and response.status not in UNAVAILABLE:
            self.faults.append(f"{response.status}: {response.url}")

    def _websocket(self, socket):
        self._contact(socket.url)
        self.sockets.append(socket.url)
        socket.on("framesent", lambda payload: self.sent.append(payload))

    def open(self, path):
        """Load a path of the site, as if typed into the address bar."""
        response = self.page.goto(self.base + path, wait_until="domcontentloaded")
        assert response.status == 200

    def path(self):
        """The path the page is at."""
        return urlsplit(self.page.url).path

    def heading(self, text):
        """The main heading with exactly this text."""
        return self.page.get_by_role("heading", level=1, name=text, exact=True)

    def value(self, label):
        """The element that follows a label (the first such label)."""
        return self.page.locator(
            f'xpath=//*[self::p or self::dt][normalize-space()="{label}"]'
            "/following-sibling::*[1]").first

    def until(self, condition, what):
        """Wait for a condition, so a value may settle or a block arrive."""
        deadline = time.monotonic() + self.timeout
        while not condition():
            assert time.monotonic() < deadline, f"timed out: {what}"
            self.page.wait_for_timeout(100)

    def overflow(self):
        """The pixels by which the page is wider than the window."""
        return self.page.evaluate(
            "document.documentElement.scrollWidth - document.documentElement.clientWidth")


def integer(value):
    """An integer as the pages format it (en-US)."""
    return f"{value:,}"


def exactly(text):
    """A pattern for an element text that is exactly this."""
    return re.compile(rf"^\s*{re.escape(text)}\s*$")
