"""
Tests for the libbitcoin-server mempool.space interface.

mempool.space is an independent service on its own binding, serving the
esplora interface plus two methods of its own (as mempool.space serves them
under its /api/v1 prefix):

    /v1/fees/recommended
    /v1/difficulty-adjustment

Every target may carry a leading /api, as mempool.space clients configure
https://host/api as the base url. This suite covers the mempool.space surface
and spot checks the inherited esplora interface only to verify dispatch --
test_esplora.py covers the esplora methods themselves. The retarget values
are compared with those of the native /v1/retarget, which shares the
computation.

The suite skips entirely when no mempool.space service is bound.

Run with:
    pytest test_mempool_space.py
    pytest test_mempool_space.py --mempool-space-port=9280
"""

import socket
import time

import pytest
import requests

from utils import ReferenceData, TestConfig

TIMEOUT = TestConfig.DEFAULT_HTTP_TIMEOUT

# Retarget period and the factor that bounds a difficulty change (percent).
INTERVAL = 2016
MINIMUM_CHANGE = -75.0
MAXIMUM_CHANGE = 300.0

DIFFICULTY_KEYS = {
    "progressPercent", "difficultyChange", "estimatedRetargetDate",
    "remainingBlocks", "remainingTime", "previousRetarget", "previousTime",
    "nextRetargetHeight", "timeAvg", "adjustedTimeAvg", "timeOffset",
    "expectedBlocks"
}

FEE_KEYS = {"fastestFee", "halfHourFee", "hourFee", "economyFee", "minimumFee"}


@pytest.fixture(scope="module", autouse=True)
def bound(mempool_space_config):
    """Skip the suite when no mempool.space service is bound."""
    host, port = mempool_space_config["host"], mempool_space_config["port"]
    try:
        socket.create_connection((host, port), timeout=5).close()
    except OSError as exc:
        pytest.skip(f"no mempool.space service at {host}:{port} ({exc})")


def get(base_url: str, endpoint: str) -> requests.Response:
    """GET the endpoint, returning the raw response."""
    return requests.get(f"{base_url}/{endpoint}", timeout=TIMEOUT,
                        headers={"Connection": "close"})


def get_json(base_url: str, endpoint: str):
    """GET the endpoint, asserting success and returning parsed json."""
    response = get(base_url, endpoint)
    assert response.status_code == 200, f"{endpoint}: {response.status_code}"
    return response.json()


def get_height(base_url: str, endpoint: str) -> int:
    """GET a decimal height, asserting success."""
    response = get(base_url, endpoint)
    assert response.status_code == 200, f"{endpoint}: {response.status_code}"
    return int(response.text.strip())


# ═══════════════════════════════════════════════════════════════════════════════
# ESPLORA DISPATCH AND /api PREFIX
# ═══════════════════════════════════════════════════════════════════════════════

def test_esplora_tip_height(mempool_space_config):
    """An esplora target is served by the inherited esplora interface."""
    height = get_height(mempool_space_config["base_url"], "blocks/tip/height")
    assert height >= ReferenceData.KNOWN_HEIGHT


def test_api_tip_height(mempool_space_config):
    """A leading /api is accepted on an esplora target."""
    base_url = mempool_space_config["base_url"]
    plain = get_height(base_url, "blocks/tip/height")
    prefixed = get_height(base_url, "api/blocks/tip/height")
    assert abs(prefixed - plain) <= 1


def test_api_genesis_hash(mempool_space_config):
    """A leading /api is accepted on a parameterized esplora target."""
    response = get(mempool_space_config["base_url"], "api/block-height/0")
    assert response.status_code == 200
    assert response.text.strip() == ReferenceData.GENESIS_HASH


def test_api_alone_not_found(mempool_space_config):
    """/api without a target is not found."""
    response = get(mempool_space_config["base_url"], "api")
    assert response.status_code == 404


def test_api_twice_not_found(mempool_space_config):
    """Only one leading /api is accepted."""
    response = get(mempool_space_config["base_url"], "api/api/blocks/tip/height")
    assert response.status_code == 404


def test_unknown_v1_not_found(mempool_space_config):
    """An unknown /v1 target is not found."""
    response = get(mempool_space_config["base_url"], "api/v1/mining/pools")
    assert response.status_code == 404


def test_difficulty_without_v1_not_found(mempool_space_config):
    """The mempool.space methods require the /v1 segment."""
    response = get(mempool_space_config["base_url"], "api/difficulty-adjustment")
    assert response.status_code == 404


def test_esplora_service_rejects_v1(esplora_config):
    """The esplora service does not serve the mempool.space methods."""
    response = get(esplora_config["base_url"], "v1/difficulty-adjustment")
    assert response.status_code == 404


def test_esplora_service_rejects_api(esplora_config):
    """The esplora service does not accept a leading /api."""
    response = get(esplora_config["base_url"], "api/blocks/tip/height")
    assert response.status_code == 404


# ═══════════════════════════════════════════════════════════════════════════════
# DIFFICULTY ADJUSTMENT
# ═══════════════════════════════════════════════════════════════════════════════

def test_difficulty_adjustment_keys(mempool_space_config):
    """GET /v1/difficulty-adjustment returns the mempool.space fields."""
    adjustment = get_json(mempool_space_config["base_url"],
                          "v1/difficulty-adjustment")
    assert set(adjustment) == DIFFICULTY_KEYS


def test_api_difficulty_adjustment_keys(mempool_space_config):
    """GET /api/v1/difficulty-adjustment is the same method."""
    adjustment = get_json(mempool_space_config["base_url"],
                          "api/v1/difficulty-adjustment")
    assert set(adjustment) == DIFFICULTY_KEYS


def test_difficulty_adjustment_heights(mempool_space_config):
    """The next retarget height is a period boundary above the top."""
    base_url = mempool_space_config["base_url"]
    top = get_height(base_url, "blocks/tip/height")
    adjustment = get_json(base_url, "v1/difficulty-adjustment")
    next_height = adjustment["nextRetargetHeight"]
    assert next_height % INTERVAL == 0
    assert 0 < adjustment["remainingBlocks"] <= INTERVAL
    assert abs(next_height - adjustment["remainingBlocks"] - top) <= 1


def test_difficulty_adjustment_ranges(mempool_space_config):
    """Progress and changes are percentages within the retarget bounds."""
    adjustment = get_json(mempool_space_config["base_url"],
                          "v1/difficulty-adjustment")
    assert 0.0 <= adjustment["progressPercent"] < 100.0
    assert MINIMUM_CHANGE <= adjustment["difficultyChange"] <= MAXIMUM_CHANGE
    assert MINIMUM_CHANGE <= adjustment["previousRetarget"] <= MAXIMUM_CHANGE
    assert adjustment["expectedBlocks"] >= 0.0


def test_difficulty_adjustment_times(mempool_space_config):
    """Times are milliseconds, the period start a past unix time in seconds."""
    now = time.time()
    adjustment = get_json(mempool_space_config["base_url"],
                          "v1/difficulty-adjustment")
    assert adjustment["estimatedRetargetDate"] > now * 1000
    assert adjustment["remainingTime"] >= 0
    assert adjustment["timeAvg"] > 0
    assert adjustment["adjustedTimeAvg"] > 0
    assert adjustment["timeOffset"] <= 0
    assert 0 < adjustment["previousTime"] <= now + 7200


def test_difficulty_adjustment_matches_native(mempool_space_config, native_config):
    """The mempool.space and native retarget values share one computation."""
    adjustment = get_json(mempool_space_config["base_url"],
                          "v1/difficulty-adjustment")
    response = requests.get(f"{native_config['base_url']}/retarget?format=json",
                            timeout=TIMEOUT)
    assert response.status_code == 200
    retarget = response.json()
    assert retarget["next"] == adjustment["nextRetargetHeight"]
    assert retarget["start"] == adjustment["previousTime"]
    assert retarget["previous"] == pytest.approx(adjustment["previousRetarget"])
    assert retarget["change"] == pytest.approx(adjustment["difficultyChange"],
                                               abs=0.1)
    assert retarget["average"] * 1000 == pytest.approx(adjustment["timeAvg"],
                                                       rel=0.01)


def test_difficulty_adjustment_extra_segment_not_found(mempool_space_config):
    """A segment after /v1/difficulty-adjustment is not found."""
    response = get(mempool_space_config["base_url"],
                   "v1/difficulty-adjustment/extra")
    assert response.status_code == 404


def test_difficulty_adjustment_post_not_allowed(mempool_space_config):
    """/v1/difficulty-adjustment is GET only."""
    response = requests.post(
        f"{mempool_space_config['base_url']}/v1/difficulty-adjustment",
        data="", timeout=TIMEOUT, headers={"Connection": "close"})
    assert response.status_code == 405


# ═══════════════════════════════════════════════════════════════════════════════
# RECOMMENDED FEES
# ═══════════════════════════════════════════════════════════════════════════════

@pytest.mark.requires_pool
def test_fees_recommended_keys(mempool_space_config):
    """GET /v1/fees/recommended returns the mempool.space fields."""
    fees = get_json(mempool_space_config["base_url"], "v1/fees/recommended")
    assert set(fees) == FEE_KEYS


@pytest.mark.requires_pool
def test_api_fees_recommended_keys(mempool_space_config):
    """GET /api/v1/fees/recommended is the same method."""
    fees = get_json(mempool_space_config["base_url"], "api/v1/fees/recommended")
    assert set(fees) == FEE_KEYS


@pytest.mark.requires_pool
def test_fees_recommended_ordered(mempool_space_config):
    """Rates are whole sat/vB, ordered from fastest down to the minimum."""
    fees = get_json(mempool_space_config["base_url"], "v1/fees/recommended")
    rates = [fees[key] for key in ("fastestFee", "halfHourFee", "hourFee",
                                   "economyFee", "minimumFee")]
    assert all(isinstance(rate, int) for rate in rates)
    assert rates == sorted(rates, reverse=True)
    assert rates[-1] >= 1


def test_fees_recommended_extra_segment_not_found(mempool_space_config):
    """A segment after /v1/fees/recommended is not found."""
    response = get(mempool_space_config["base_url"],
                   "v1/fees/recommended/extra")
    assert response.status_code == 404


def test_fees_missing_subcomponent_not_found(mempool_space_config):
    """/v1/fees without a subcomponent is not found."""
    response = get(mempool_space_config["base_url"], "v1/fees")
    assert response.status_code == 404
