"""
Browser tests for the admin web pages (the node dashboard).

Loads the dashboard of a running server in headless Chromium and compares
what it shows, and what it subscribes to, with the native and admin APIs of
the same server. A test also fails if the page throws, logs an error, gets a
server error or contacts another host. Nothing on the node is changed.

Needs playwright (pip install playwright, playwright install chromium), and
skips without it.

Run with:
    pytest test_web_admin.py
    pytest test_web_admin.py --admin-host=node --native-host=node
"""

import re

import pytest
import requests

from web import integer

pytest.importorskip("playwright.sync_api", reason="needs playwright")
from playwright.sync_api import expect

VIEWS = [
    ("/", "Overview"),
    ("/v1/mining", "Mining"),
    ("/v1/logs", "Logs"),
    ("/v1/events", "Events"),
    ("/v1/wallet", "Wallet"),
    ("/v1/metrics", "Metrics"),
]

# Log filter bits.
NEWS = 1 << 1
FAULT = 1 << 6


@pytest.fixture
def get(native_config):
    """Get a native API object."""
    def getter(path):
        response = requests.get(native_config["base_url"] + path,
            params={"format": "json"}, timeout=30)
        response.raise_for_status()
        return response.json()
    return getter


@pytest.fixture
def tab(open_tab, admin_config):
    """A browser page at the admin site."""
    return open_tab(admin_config)


def subscribed(tab, stream):
    """The filter of the last subscription sent for a stream."""
    prefix = f"/v1/{stream}/subscribe?filter="
    filters = [frame for frame in tab.sent if str(frame).startswith(prefix)]
    return int(filters[-1][len(prefix):]) if filters else None


# Views
# -----------------------------------------------------------------------------

@pytest.mark.parametrize("path,heading", VIEWS)
def test_view_opens(tab, path, heading):
    """A view opens from its address, which it keeps."""
    tab.open(path)
    expect(tab.heading(heading)).to_be_visible()
    expect(tab.page).to_have_title("Libbitcoin Admin")
    assert tab.path() == path


@pytest.mark.parametrize("view", ["Mining", "Logs", "Events"])
def test_view_survives_reload(tab, view):
    """A view opened from the header is the one a reload shows."""
    tab.open("/")
    tab.page.get_by_role("navigation").get_by_role("button", name=view, exact=True).click()
    expect(tab.heading(view)).to_be_visible()
    assert tab.path() == f"/v1/{view.lower()}"
    tab.page.reload()
    expect(tab.heading(view)).to_be_visible()


def test_unknown_opens_overview(tab):
    """An unknown path shows the overview, at the root."""
    tab.open("/v1/unknown")
    expect(tab.heading("Overview")).to_be_visible()
    assert tab.path() == "/"


@pytest.mark.parametrize("path,heading", VIEWS)
def test_view_fits_phone(tab, path, heading):
    """The view does not scroll sideways at phone width."""
    tab.page.set_viewport_size({"width": 390, "height": 844})
    tab.open(path)
    expect(tab.heading(heading)).to_be_visible()
    tab.page.wait_for_timeout(1000)
    assert tab.overflow() <= 0


# Overview
# -----------------------------------------------------------------------------

def test_overview_connects(tab):
    """The overview reports its websocket connected, with no notice."""
    tab.open("/")
    expect(tab.value("Connection")).to_have_text(re.compile(r"^ws://"))
    expect(tab.page.get_by_text("via native WebSocket")).to_be_visible()
    expect(tab.page.get_by_text("Transport notice")).to_have_count(0)


def test_overview_shows_top(tab, get):
    """The overview shows the confirmed top height."""
    tab.open("/")
    shown = tab.value("Current top")
    tab.until(lambda: shown.inner_text().strip() == integer(get("/top")[0]["height"]), "top height")


def test_header_names_network(tab, get):
    """The header names the network of the node."""
    tab.open("/")
    network = get("/configuration")["node"]["network"]
    expect(tab.page.get_by_role("banner")).to_contain_text(network)


def test_explorer_link(tab, get):
    """The explorer link is the advertised native site, else disabled."""
    server = get("/configuration").get("server") or {}
    urls = [url for url in (server.get("native") or {}).get("advertise") or []
        if url.lower().startswith(("http://", "https://"))]
    plain = [url for url in urls if url.lower().startswith("http://")]
    tab.open("/")
    navigation = tab.page.get_by_role("navigation")
    if urls:
        target = (plain or urls)[0].rstrip("/") + "/v1"
        expect(navigation.get_by_role("link", name="Explorer")).to_have_attribute("href", target)
    else:
        expect(navigation.get_by_title("The native site is not advertised")).to_be_visible()


# Streams
# -----------------------------------------------------------------------------

def test_log_levels_subscribed(tab):
    """Only faults are subscribed until a level is selected, which is kept."""
    tab.open("/v1/logs")
    news = tab.page.get_by_role("checkbox", name="News")
    expect(news).not_to_be_checked()
    tab.until(lambda: subscribed(tab, "log") == FAULT, "fault subscription")
    news.check()
    tab.until(lambda: subscribed(tab, "log") == FAULT | NEWS, "news subscription")
    tab.page.reload()
    expect(news).to_be_checked()


def test_log_pause_keeps_faults(tab):
    """Paused logs are unsubscribed, less faults, until resumed."""
    tab.open("/v1/logs")
    tab.page.get_by_role("checkbox", name="News").check()
    tab.until(lambda: subscribed(tab, "log") == FAULT | NEWS, "news subscription")
    tab.page.get_by_role("button", name="Pause", exact=True).click()
    tab.until(lambda: subscribed(tab, "log") == FAULT, "pause")
    tab.page.get_by_role("button", name="Resume", exact=True).click()
    tab.until(lambda: subscribed(tab, "log") == FAULT | NEWS, "resume")


def test_event_pause_unsubscribes(tab):
    """Paused events are unsubscribed until resumed."""
    tab.open("/v1/events")
    tab.until(lambda: subscribed(tab, "event"), "event subscription")
    subscription = subscribed(tab, "event")
    tab.page.get_by_role("button", name="Pause", exact=True).click()
    tab.until(lambda: subscribed(tab, "event") == 0, "pause")
    tab.page.get_by_role("button", name="Resume", exact=True).click()
    tab.until(lambda: subscribed(tab, "event") == subscription, "resume")


@pytest.mark.requires_pool
@pytest.mark.requires_current
def test_events_arrive(tab, get):
    """Events of a node with a busy pool are listed as they arrive."""
    if get("/configuration")["node"]["network"] != "mainnet":
        pytest.skip("needs mainnet")

    tab.open("/v1/events")
    rows = tab.page.get_by_role("list", name="Received events").get_by_role("listitem")
    expect(rows.first).to_be_visible()


def test_mining_feed(tab):
    """The mining view receives its feed, with or without miners."""
    tab.open("/v1/mining")
    expect(tab.page.get_by_text("Waiting for the mining feed…")).to_have_count(0)
    expect(tab.heading("Mining")).to_be_visible()


# Metrics
# -----------------------------------------------------------------------------

def test_metrics_match_api(tab, admin_config):
    """The metrics view lists the families the API gives, or says disabled."""
    response = requests.get(admin_config["base_url"] + "/v1/metrics?format=text", timeout=30)
    tab.open("/v1/metrics")
    if response.status_code == 404:
        expect(tab.page.get_by_text("Metrics are disabled")).to_be_visible()
        return

    response.raise_for_status()
    families = re.findall(r"^# TYPE (\S+)", response.text, re.MULTILINE)
    headings = tab.page.get_by_role("heading", level=2)
    expect(headings.first).to_be_visible()
    assert sorted(headings.all_inner_texts()) == sorted(families)
    tab.page.get_by_role("searchbox", name="Search metrics").fill(families[0])
    expect(headings.filter(has_text=families[0]).first).to_be_visible()
    tab.page.get_by_role("searchbox", name="Search metrics").fill("no such metric")
    expect(tab.page.get_by_text("No metrics match.")).to_be_visible()


# Settings
# -----------------------------------------------------------------------------

def test_settings_theme_survives_reload(tab):
    """The theme selected in the settings is kept over a reload."""
    tab.open("/")
    tab.page.get_by_role("button", name="Settings", exact=True).click()
    dialog = tab.page.get_by_role("dialog", name="Settings")
    dialog.get_by_label("Theme", exact=True).select_option("light")
    dialog.get_by_role("button", name="Done").click()
    expect(dialog).to_have_count(0)
    tab.page.reload()
    expect(tab.page.locator("html")).to_have_attribute("data-theme", "light")
