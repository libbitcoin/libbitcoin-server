"""
Browser tests for the native web pages (the block explorer).

Loads the pages of a running server in headless Chromium and compares what
they show with the native API of the same server, so they work on any network.
A test also fails if the page throws, logs an error, gets a server error or
contacts another host. Nothing is mined or broadcast.

Needs playwright (pip install playwright, playwright install chromium), and
skips without it.

Run with:
    pytest test_web_native.py
    pytest test_web_native.py --native-host=node --web-channel=chrome
"""

import json

import pytest
import requests

from utils import ReferenceData
from web import exactly, integer

pytest.importorskip("playwright.sync_api", reason="needs playwright")
from playwright.sync_api import expect

TITLE = "Libbitcoin Server"
UNKNOWN_HASH = "ab" * 32

# The hash of the p2kh output script of ReferenceData.EXAMPLE_ADDRESS.
ADDRESS_SCRIPT_HASH = "55f4cd3dabddd62707b374f69f66b97f5f53dac5b204bd6c09dcad39b54862d1"

# Path, main heading and title of the pages that need no chain data.
PAGES = [
    ("/v1", "Overview", TITLE),
    ("/v1/block", "Blocks", f"Blocks · {TITLE}"),
    ("/v1/headers", "Blocks", f"Blocks · {TITLE}"),
    ("/v1/fees", "Fees", f"Fees · {TITLE}"),
    ("/v1/miner", "Web Miner", f"Web Miner · {TITLE}"),
    ("/v1/wallet", "Wallet", f"Wallet · {TITLE}"),
    ("/v1/configuration", "Configuration", f"Configuration · {TITLE}"),
    ("/v1/investigations", "Saved investigations", f"Saved investigations · {TITLE}"),
    ("/v1/unknown", "Page not found", f"Page Not Found · {TITLE}"),
    ("/unknown", "Page not found", f"Page Not Found · {TITLE}"),
]

NARROW = ["/v1", "/v1/block", "/v1/block/confirmed/0", "/v1/fees",
    "/v1/miner", "/v1/wallet", "/v1/configuration", "/v1/investigations"]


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
def tab(open_tab, native_config):
    """A browser page at the native site."""
    return open_tab(native_config)


@pytest.fixture
def coinbase(get):
    """The txid of the coinbase of block 1."""
    if get("/top")[0]["height"] < 1:
        pytest.skip("needs confirmed height 1")
    return get("/block/confirmed/1/txs")[0]


def search(tab, text):
    """Search from the bar in the header of the blocks page."""
    tab.open("/v1/block")
    box = tab.page.get_by_role("searchbox", name="Search blocks")
    box.fill(text)
    box.press("Enter")


# Pages
# -----------------------------------------------------------------------------

@pytest.mark.parametrize("path,heading,title", PAGES)
def test_page_opens(tab, path, heading, title):
    """A page opens from its address, with its heading and title."""
    tab.open(path)
    expect(tab.heading(heading)).to_be_visible()
    expect(tab.page).to_have_title(title)
    assert tab.path() == path


def test_root_opens_overview(tab):
    """The root of the site leads to the overview."""
    tab.open("/")
    expect(tab.heading("Overview")).to_be_visible()
    assert tab.path() == "/v1"


@pytest.mark.parametrize("link,heading", [
    ("Blocks", "Blocks"),
    ("Saved", "Saved investigations"),
])
def test_navigation_and_back(tab, link, heading):
    """A header link opens its page, and back returns to the overview."""
    tab.open("/v1")
    tab.page.get_by_role("navigation").get_by_role("link", name=link, exact=True).click()
    expect(tab.heading(heading)).to_be_visible()
    tab.page.go_back()
    expect(tab.heading("Overview")).to_be_visible()


def test_header_names_network(tab, get):
    """The header names the network of the node."""
    tab.open("/v1/block")
    network = get("/configuration")["node"]["network"]
    expect(tab.page.get_by_role("banner")).to_contain_text(network)


def test_theme_survives_reload(tab):
    """The selected theme is applied, and kept over a reload."""
    tab.open("/v1/configuration")
    root = tab.page.locator("html")
    expect(root).to_have_attribute("data-theme", "midnight")
    tab.page.get_by_label("Theme", exact=True).select_option("light")
    expect(root).to_have_attribute("data-theme", "light")
    tab.page.reload()
    expect(root).to_have_attribute("data-theme", "light")


@pytest.mark.parametrize("path", NARROW)
def test_page_fits_phone(tab, path):
    """The page does not scroll sideways at phone width."""
    tab.page.set_viewport_size({"width": 390, "height": 844})
    tab.open(path)
    expect(tab.page.get_by_role("heading", level=1)).to_be_visible()
    tab.page.wait_for_timeout(1000)
    assert tab.overflow() <= 0


# Chain
# -----------------------------------------------------------------------------

def test_overview_shows_top(tab, get):
    """The overview shows the confirmed top height, over the websocket."""
    tab.open("/v1")
    shown = tab.value("Top Block")
    tab.until(lambda: integer(get("/top")[0]["height"]) in shown.inner_text(), "top height")
    assert tab.sockets


def test_blocks_lists_top(tab, get):
    """The blocks page links the top block, and the template above it."""
    tab.open("/v1/block")
    links = tab.page.get_by_role("main").get_by_role("link")

    def listed():
        top = get("/top")[0]
        return (links.filter(has_text=top["hash"]).count() > 0
            and links.filter(has_text=f"Template {integer(top['height'] + 1)}").count() > 0)

    tab.until(listed, "top block and template")


@pytest.mark.requires_height(100)
def test_blocks_load_more(tab):
    """Loading more blocks extends the list."""
    tab.open("/v1/block")
    more = tab.page.get_by_role("button", name="Load more blocks")
    expect(more).to_be_visible()
    rows = tab.page.get_by_role("main").get_by_role("listitem")
    before = rows.count()
    more.click()
    tab.until(lambda: rows.count() >= before + 10, "more blocks")


def test_top_opens_top_block(tab, get):
    """The top path leads to the block at the top."""
    tab.open("/v1/top")
    expect(tab.page.get_by_role("heading", level=1)).not_to_have_text("—")
    tab.until(lambda: "/v1/block/hash/" in tab.page.url, "redirect")
    opened = tab.path().rsplit("/", 1)[1]
    assert get("/top")[0]["height"] - get(f"/block/hash/{opened}/header")["height"] in (0, 1)


def test_block_matches_api(tab, get):
    """The block page shows the values the API gives for genesis."""
    header = get("/block/confirmed/0/header")
    details = get("/block/confirmed/0/details")
    tab.open("/v1/block/confirmed/0")
    expect(tab.heading("0")).to_be_visible()
    expect(tab.page.get_by_role("main")).to_contain_text(header["hash"])
    expect(tab.value("Merkle root")).to_have_text(header["merkle_root"])
    expect(tab.value("Nonce")).to_have_text(hex(header["nonce"]))
    expect(tab.value("Bits")).to_have_text(hex(header["bits"]))
    expect(tab.value("Transactions")).to_have_text(integer(details["count"]))
    expect(tab.value("Weight")).to_have_text(integer(details["weight"]))
    expect(tab.value("Subsidy")).to_have_text(f"{integer(details['subsidy'])} sats")
    expect(tab.page.get_by_text(exactly("confirmed")).first).to_be_visible()


@pytest.mark.requires_height(2)
def test_block_steps(tab):
    """Next and previous step along the chain, and stop at genesis."""
    tab.open("/v1/block/confirmed/1")
    expect(tab.heading("1")).to_be_visible()
    tab.page.get_by_role("link", name="Next →").click()
    expect(tab.heading("2")).to_be_visible()
    tab.page.get_by_role("link", name="← Previous").click()
    expect(tab.heading("1")).to_be_visible()
    tab.page.get_by_role("link", name="← Previous").click()
    expect(tab.heading("0")).to_be_visible()
    expect(tab.page.get_by_role("link", name="← Previous")).to_have_count(0)


def test_block_unknown(tab):
    """A height above the chain is reported as not found."""
    tab.open("/v1/block/confirmed/99999999")
    expect(tab.page.get_by_text("Could not load block")).to_be_visible()
    expect(tab.page.get_by_text("Request failed 404")).to_be_visible()


def test_transaction_matches_api(tab, get, coinbase):
    """The transaction page shows the values the API gives."""
    total = sum(output["value"] for output in get(f"/output/{coinbase}"))
    tab.open(f"/v1/tx/{coinbase}")
    expect(tab.page.get_by_role("main")).to_contain_text(coinbase)
    expect(tab.value("Block height")).to_have_text("1")
    expect(tab.value("Total output")).to_have_text(f"{total / 100_000_000:,.8f} btc")
    expect(tab.page.get_by_label("Output 0", exact=True)).to_be_visible()


def test_configuration_matches_api(tab, get):
    """The configuration page shows the configuration the API gives."""
    tab.open("/v1/configuration")
    shown = tab.page.locator("pre")
    expect(shown).to_be_visible()
    assert json.loads(shown.inner_text()) == get("/configuration")


# Search
# -----------------------------------------------------------------------------

def test_search_height(tab):
    """A height leads to its block."""
    search(tab, "0")
    expect(tab.heading("0")).to_be_visible()
    assert tab.path() == "/v1/block/confirmed/0"


def test_search_block_hash(tab, get):
    """A block hash leads to its block."""
    genesis = get("/block/confirmed/0/header")["hash"]
    search(tab, genesis)
    expect(tab.heading("0")).to_be_visible()
    assert tab.path() == f"/v1/block/hash/{genesis}"


def test_search_txid(tab, coinbase):
    """A txid leads to its transaction."""
    search(tab, coinbase)
    expect(tab.value("Block height")).to_have_text("1")
    assert tab.path() == f"/v1/tx/{coinbase}"


def test_search_outpoint(tab, coinbase):
    """An outpoint leads to its output."""
    search(tab, f"{coinbase}:0")
    expect(tab.value("Block height")).to_have_text("1")
    assert tab.path() == f"/v1/output/{coinbase}/0"


def test_search_address(tab, get):
    """An address leads to its script hash, and shows its unspent outputs."""
    configuration = get("/configuration")
    if configuration["node"]["network"] != "mainnet":
        pytest.skip("needs mainnet")
    if not configuration["store"]["address"]:
        pytest.skip("needs the address index")

    search(tab, ReferenceData.EXAMPLE_ADDRESS)
    expect(tab.page.get_by_text(ReferenceData.EXAMPLE_ADDRESS, exact=True)).to_be_visible()
    assert tab.path() == f"/v1/address/{ADDRESS_SCRIPT_HASH}"
    balance = get(f"/address/{ADDRESS_SCRIPT_HASH}/balance")
    expect(tab.value("Balance")).to_have_text(f"{balance / 100_000_000:,.8f} btc")


@pytest.mark.parametrize("text,heading", [
    ("not a query", "Unrecognized query"),
    (UNKNOWN_HASH, "Hash not found"),
])
def test_search_fails(tab, text, heading):
    """Text of no known form, and a hash of nothing, are told apart."""
    search(tab, text)
    expect(tab.heading(heading)).to_be_visible()


# Pool
# -----------------------------------------------------------------------------

@pytest.mark.requires_pool
def test_fees_match_api(tab, get):
    """The fees page shows the next block estimate the API gives."""
    tab.open("/v1/fees")
    shown = tab.value("Next block")

    def agrees():
        estimates = get("/fees")["estimates"]
        rate = (estimates or {}).get("economical", {}).get("1")
        text = shown.inner_text()
        if not isinstance(rate, (int, float)):
            return text == "—"
        return text.endswith("sat/vB") and abs(float(text.split()[0].replace(",", "")) - rate) <= 0.006

    expect(shown).to_be_visible()
    tab.until(agrees, "next block estimate")


@pytest.mark.requires_pool
def test_fees_mode_survives_reload(tab):
    """The selected estimate mode is kept over a reload."""
    tab.open("/v1/fees")
    modes = tab.page.get_by_role("group", name="Estimate mode")
    expect(modes.get_by_role("button", name="Economical")).to_have_attribute("aria-pressed", "true")
    modes.get_by_role("button", name="Conservative").click()
    tab.page.reload()
    expect(modes.get_by_role("button", name="Conservative")).to_have_attribute("aria-pressed", "true")


@pytest.mark.requires_pool
def test_template_is_next_block(tab, get):
    """The template path leads to the template above the top."""
    tab.open("/v1/template")
    tab.until(lambda: tab.path() == f"/v1/template/{get('/top')[0]['height'] + 1}", "redirect")
    expect(tab.value("Transactions")).to_be_visible()


@pytest.mark.requires_pool
def test_pool_opens(tab):
    """The transactions link opens the pool."""
    tab.open("/v1/block")
    tab.page.get_by_role("navigation").get_by_role("link", name="Transactions", exact=True).click()
    expect(tab.page).to_have_title(f"Transaction Pool · {TITLE}")
    expect(tab.value("Transactions")).to_be_visible()


# Browser state
# -----------------------------------------------------------------------------

def test_bookmark_survives_reload(tab):
    """A saved block is listed under saved investigations after a reload."""
    tab.open("/v1/block/confirmed/0")
    tab.page.get_by_role("button", name="Save block").click()
    tab.page.get_by_role("dialog").get_by_role("button", name="Save", exact=False).last.click()
    expect(tab.page.get_by_role("button", name="Edit saved block")).to_be_visible()
    tab.open("/v1/investigations")
    expect(tab.page.get_by_text("1 saved item", exact=False)).to_be_visible()


def test_miner_waits_for_start(tab):
    """The web miner does not mine, or connect to a pool, until started."""
    tab.open("/v1/miner")
    expect(tab.page.get_by_role("button", name="Start", exact=True)).to_be_visible()
    expect(tab.value("Accepted")).to_have_text("0")
    tab.page.wait_for_timeout(1000)
    assert len(tab.sockets) <= 1


# Live
# -----------------------------------------------------------------------------

@pytest.mark.slow
def test_blocks_follow_new_block(tab, get, request):
    """A new block appears on the open blocks page without a reload."""
    tab.timeout = float(request.config.getoption("--subscription-timeout"))
    height = get("/top")[0]["height"]
    tab.open("/v1/block")
    template = tab.page.get_by_role("link", name=f"Template {integer(height + 1)}")
    expect(template).to_be_visible()
    tab.until(lambda: get("/top")[0]["height"] > height, "new block")
    expect(template).to_have_count(0)
