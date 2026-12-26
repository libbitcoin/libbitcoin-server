"""
Tests for libbitcoin-server native REST API.

Tests the /v1/ endpoints for blockchain exploration including blocks,
transactions, inputs, outputs, addresses, and accounts.

Run with:
    pytest test_native.py
    pytest test_native.py --native-host=192.168.1.100 --native-port=8181
"""

import json
import os
import time
import pytest
import requests
from typing import Any, Dict, List, Union
from urllib.parse import quote

from utils import ReferenceData, TestConfig, reverse_hex, validate_hex_hash

JsonLike = Union[Dict[str, Any], List[Any], str, int, float, bool, None]


def get_json(
    base_url: str,
    endpoint: str,
    test_name: str = "",
    timeout: float = TestConfig.DEFAULT_HTTP_TIMEOUT,
    allow_404: bool = False,
    allow_error_status: tuple = (400, 404, 503)
) -> JsonLike:
    """GET → JSON with latency logging and auto-unwrap of [dict] → dict"""
    url = f"{base_url}/{endpoint}?format=json"

    if os.getenv("NATIVE_DEBUG"):
        print(f">>> GET {url}", flush=True)

    _t0 = time.monotonic()
    try:
        resp = requests.get(url, timeout=timeout, headers={"Connection": "close"})
        _elapsed = time.monotonic() - _t0

        if os.getenv("NATIVE_DEBUG"):
            try:
                print(f"<<< {endpoint} ({_elapsed * 1000:.1f} ms):", json.dumps(resp.json(), indent=2), flush=True)
            except Exception:
                pass

        if resp.status_code in allow_error_status:
            if allow_404 and resp.status_code == 404:
                return None
            resp.raise_for_status()

        resp.raise_for_status()
        try:
            data = resp.json()
        except requests.exceptions.JSONDecodeError:
            pytest.skip(f"Non-JSON response from {url} (status {resp.status_code})")

        # Auto-unwrap single-element list containing dict
        if isinstance(data, list) and len(data) == 1 and isinstance(data[0], dict):
            data = data[0]

        return data

    except requests.exceptions.HTTPError as e:
        code = getattr(e.response, 'status_code', '?')
        raise
    except Exception as e:
        raise


# ═══════════════════════════════════════════════════════════════════════════════
# GENERAL / STATUS ENDPOINTS
# ═══════════════════════════════════════════════════════════════════════════════

def test_configuration(native_config):
    """Test /v1/configuration endpoint."""
    data = get_json(native_config["base_url"], "configuration")
    assert isinstance(data, (dict, list, str))
    assert len(data) > 0 if isinstance(data, (dict, list)) else bool(data)


@pytest.mark.requires_height(ReferenceData.KNOWN_HEIGHT)
def get_tops(native_config) -> list:
    """The strong tops: confirmed, then candidate where distinct (a list)."""
    url = f"{native_config['base_url']}/top?format=json"
    response = requests.get(url, timeout=TestConfig.DEFAULT_HTTP_TIMEOUT)
    response.raise_for_status()
    return response.json()


def test_top(native_config):
    """Test /v1/top endpoint - chain top information."""
    data = get_tops(native_config)
    assert isinstance(data, list) and 1 <= len(data) <= 2
    assert data[0]["chain"] == "confirmed"
    assert data[0]["height"] >= ReferenceData.KNOWN_HEIGHT
    if len(data) == 2:
        assert data[1]["chain"] == "candidate"


# ═══════════════════════════════════════════════════════════════════════════════
# BLOCK ENDPOINTS
# ═══════════════════════════════════════════════════════════════════════════════

def test_block_by_hash(native_config):
    """Test /v1/block/hash/{blockhash}"""
    data = get_json(native_config["base_url"], f"block/hash/{ReferenceData.KNOWN_BLOCK_HASH}")
    assert isinstance(data, dict)
    assert "header" in data
    header = data["header"]
    assert header["hash"] == ReferenceData.KNOWN_BLOCK_HASH
    assert header["height"] == ReferenceData.KNOWN_HEIGHT


def test_block_by_height(native_config):
    """Test /v1/block/confirmed/{height}"""
    data = get_json(native_config["base_url"], f"block/confirmed/{ReferenceData.KNOWN_HEIGHT}")
    assert isinstance(data, dict)
    assert "header" in data
    header = data["header"]
    assert header["height"] == ReferenceData.KNOWN_HEIGHT
    assert header["hash"] == ReferenceData.KNOWN_BLOCK_HASH


def test_block_header_by_hash(native_config):
    """Test /v1/block/hash/{blockhash}/header"""
    data = get_json(native_config["base_url"], f"block/hash/{ReferenceData.KNOWN_BLOCK_HASH}/header")
    assert isinstance(data, dict)
    assert data["hash"] == ReferenceData.KNOWN_BLOCK_HASH


def test_block_header_by_height(native_config):
    """Test /v1/block/confirmed/{height}/header"""
    data = get_json(native_config["base_url"], f"block/confirmed/{ReferenceData.KNOWN_HEIGHT}/header")
    assert isinstance(data, dict)
    assert data["height"] == ReferenceData.KNOWN_HEIGHT


def test_header_context_by_hash(native_config):
    """Test /v1/block/hash/{blockhash}/header/context"""
    data = get_json(native_config["base_url"], f"block/hash/{ReferenceData.KNOWN_BLOCK_HASH}/header/context")
    if data is not None:
        assert isinstance(data, dict)
        assert data["height"] == ReferenceData.KNOWN_HEIGHT


def test_header_context_by_height(native_config):
    """Test /v1/block/confirmed/{height}/header/context"""
    data = get_json(native_config["base_url"], f"block/confirmed/{ReferenceData.KNOWN_HEIGHT}/header/context")
    if data is not None:
        assert isinstance(data, dict)
        assert data["height"] == ReferenceData.KNOWN_HEIGHT


def test_block_details_by_hash(native_config):
    """Test /v1/block/hash/{blockhash}/details"""
    data = get_json(native_config["base_url"], f"block/hash/{ReferenceData.KNOWN_BLOCK_HASH}/details")
    assert isinstance(data, dict)
    assert data["height"] == ReferenceData.KNOWN_HEIGHT


def test_block_details_by_height(native_config):
    """Test /v1/block/confirmed/{height}/details"""
    data = get_json(native_config["base_url"], f"block/confirmed/{ReferenceData.KNOWN_HEIGHT}/details")
    assert isinstance(data, dict)
    assert data["hash"] == ReferenceData.KNOWN_BLOCK_HASH


def test_block_txs_by_hash(native_config):
    """Test /v1/block/hash/{blockhash}/txs - all transactions in block"""
    data = get_json(native_config["base_url"], f"block/hash/{ReferenceData.KNOWN_BLOCK_HASH}/txs")
    assert isinstance(data, list), "txs endpoint should return list of tx hashes"
    assert len(data) >= 1
    assert isinstance(data[0], str), "Expected list of tx hashes (strings)"
    assert data[0] == ReferenceData.KNOWN_TX_HASH, f"First tx should be {ReferenceData.KNOWN_TX_HASH}"


def test_block_txs_by_height(native_config):
    """Test /v1/block/confirmed/{height}/txs"""
    data = get_json(native_config["base_url"], f"block/confirmed/{ReferenceData.KNOWN_HEIGHT}/txs")
    assert isinstance(data, list)
    assert len(data) >= 1
    assert isinstance(data[0], str)


@pytest.mark.requires_height(ReferenceData.FIRST_TX_BLOCK_HEIGHT)
def test_block_txs_details_by_height(native_config):
    """Test /v1/block/confirmed/{height}/txs/details - coinbase and an outside spend"""
    data = get_json(native_config["base_url"], f"block/confirmed/{ReferenceData.FIRST_TX_BLOCK_HEIGHT}/txs/details")
    assert data == ReferenceData.FIRST_TX_BLOCK_DETAILS


@pytest.mark.requires_height(ReferenceData.FIRST_TX_BLOCK_HEIGHT)
def test_block_txs_details_by_hash(native_config):
    """Test /v1/block/hash/{blockhash}/txs/details"""
    data = get_json(native_config["base_url"], f"block/hash/{ReferenceData.FIRST_TX_BLOCK_HASH}/txs/details")
    assert data == ReferenceData.FIRST_TX_BLOCK_DETAILS


def test_block_txs_details_data(native_config):
    """Test /v1/block/confirmed/{height}/txs/details as fixed width records"""
    url = f"{native_config['base_url']}/block/confirmed/0/txs/details?format=data"
    response = requests.get(url, timeout=TestConfig.DEFAULT_HTTP_TIMEOUT)
    assert response.status_code == 200
    assert len(response.content) == 36


def test_block_tx_by_position_hash(native_config):
    """Test /v1/block/hash/{blockhash}/tx/{position}"""
    data = get_json(native_config["base_url"], f"block/hash/{ReferenceData.KNOWN_BLOCK_HASH}/tx/0")
    assert isinstance(data, dict)
    assert "hash" in data


def test_block_tx_by_position_height(native_config):
    """Test /v1/block/confirmed/{height}/tx/{position}"""
    data = get_json(native_config["base_url"], f"block/confirmed/{ReferenceData.KNOWN_HEIGHT}/tx/0")
    assert isinstance(data, dict)
    assert "hash" in data


def test_block_tx_input_script_height(native_config):
    """Test /v1/block/confirmed/{height}/tx/{position}/input/{index}/script"""
    data = get_json(native_config["base_url"], f"block/confirmed/{ReferenceData.KNOWN_HEIGHT}/tx/0/input/0/script")
    assert isinstance(data, (str, dict))


def test_block_tx_output_script_hash(native_config):
    """Test /v1/block/hash/{blockhash}/tx/{position}/output/{index}/script"""
    data = get_json(native_config["base_url"], f"block/hash/{ReferenceData.KNOWN_BLOCK_HASH}/tx/0/output/0/script")
    assert isinstance(data, (str, dict))


# ═══════════════════════════════════════════════════════════════════════════════
# BLOCK FILTER ENDPOINTS (BIP 158)
# ═══════════════════════════════════════════════════════════════════════════════

@pytest.mark.parametrize("filter_type", [ReferenceData.FILTER_TYPE_NEUTRINO])
def test_block_filter_by_hash(native_config, filter_type):
    """Test /v1/block/hash/{blockhash}/filter/{type}"""
    try:
        data = get_json(
            native_config["base_url"],
            f"block/hash/{ReferenceData.KNOWN_BLOCK_HASH}/filter/{filter_type}",
            allow_error_status=(400, 404, 501)
        )
        if data is not None:
            assert isinstance(data, (dict, str))
    except requests.exceptions.HTTPError as e:
        if e.response.status_code == 501:
            pytest.skip(f"Filter type '{filter_type}' not implemented")
        raise


@pytest.mark.parametrize("filter_type", [ReferenceData.FILTER_TYPE_NEUTRINO])
def test_block_filter_hash_by_hash(native_config, filter_type):
    """Test /v1/block/hash/{blockhash}/filter/{type}/hash"""
    try:
        data = get_json(
            native_config["base_url"],
            f"block/hash/{ReferenceData.KNOWN_BLOCK_HASH}/filter/{filter_type}/hash",
            allow_error_status=(400, 404, 501)
        )
        if data is not None:
            assert isinstance(data, str)
            assert len(data) == 64  # SHA-256 hash
    except requests.exceptions.HTTPError as e:
        if e.response.status_code == 501:
            pytest.skip(f"Filter hash for type '{filter_type}' not implemented")
        raise


@pytest.mark.parametrize("filter_type", [ReferenceData.FILTER_TYPE_NEUTRINO])
def test_block_filter_header_by_hash(native_config, filter_type):
    """Test /v1/block/hash/{blockhash}/filter/{type}/header"""
    try:
        data = get_json(
            native_config["base_url"],
            f"block/hash/{ReferenceData.KNOWN_BLOCK_HASH}/filter/{filter_type}/header",
            allow_error_status=(400, 404, 501)
        )
        if data is not None:
            assert isinstance(data, (dict, str))
    except requests.exceptions.HTTPError as e:
        if e.response.status_code == 501:
            pytest.skip(f"Filter header for type '{filter_type}' not implemented")
        raise


# ═══════════════════════════════════════════════════════════════════════════════
# TRANSACTION ENDPOINTS
# ═══════════════════════════════════════════════════════════════════════════════

def test_tx_by_hash(native_config):
    """Test /v1/tx/{txhash}"""
    data = get_json(native_config["base_url"], f"tx/{ReferenceData.KNOWN_TX_HASH}")
    assert isinstance(data, dict)
    assert data["hash"] == ReferenceData.KNOWN_TX_HASH


def test_tx_header(native_config):
    """Test /v1/tx/{txhash}/header - block header of confirming block"""
    try:
        data = get_json(
            native_config["base_url"],
            f"tx/{ReferenceData.KNOWN_TX_HASH}/header",
            allow_error_status=(400, 404, 501)
        )
        if data is not None:
            assert isinstance(data, dict)
            assert "hash" in data or "height" in data
    except requests.exceptions.HTTPError as e:
        if e.response.status_code == 501:
            pytest.skip("tx/header endpoint not implemented")
        raise


def test_tx_details(native_config):
    """Test /v1/tx/{txhash}/details - extended transaction information"""
    try:
        data = get_json(
            native_config["base_url"],
            f"tx/{ReferenceData.KNOWN_TX_HASH}/details",
            allow_error_status=(400, 404, 501)
        )
        if data is not None:
            assert isinstance(data, dict)
    except requests.exceptions.HTTPError as e:
        if e.response.status_code == 501:
            pytest.skip("tx/details endpoint not implemented")
        raise



# ═══════════════════════════════════════════════════════════════════════════════
# INPUT ENDPOINTS
# ═══════════════════════════════════════════════════════════════════════════════

def test_inputs_by_tx(native_config):
    """Test /v1/input/{txhash} - all inputs in transaction"""
    data = get_json(native_config["base_url"], f"input/{ReferenceData.KNOWN_TX_HASH}")

    if isinstance(data, dict):
        # Single input case
        assert "point" in data or "previous_output" in data
        assert "script" in data or "sequence" in data
        assert data.get("sequence", 0) == 4294967295  # Coinbase typical
    elif isinstance(data, list):
        # List of inputs
        assert len(data) >= 1
        assert isinstance(data[0], dict)
        assert "point" in data[0] or "script" in data[0]
    else:
        pytest.fail(f"Unexpected type for inputs: {type(data)}")


def test_single_input(native_config):
    """Test /v1/input/{txhash}/{index}"""
    data = get_json(native_config["base_url"], f"input/{ReferenceData.KNOWN_TX_HASH}/0")
    assert isinstance(data, dict)


def test_input_script(native_config):
    """Test /v1/input/{txhash}/{index}/script"""
    try:
        data = get_json(
            native_config["base_url"],
            f"input/{ReferenceData.KNOWN_TX_HASH}/0/script",
            allow_error_status=(400, 404, 501)
        )
        if data is not None:
            assert isinstance(data, (str, dict))
    except requests.exceptions.HTTPError as e:
        if e.response.status_code == 501:
            pytest.skip("input/script endpoint not implemented")
        raise


@pytest.mark.requires_height(ReferenceData.SEGWIT_HEIGHT)
def test_input_witness(native_config):
    """Test /v1/input/{txhash}/{index}/witness - uses first SegWit block (481824)"""
    try:
        data = get_json(
            native_config["base_url"],
            f"input/{ReferenceData.SEGWIT_TX_HASH_P2WPKH}/0/witness",
            allow_error_status=(400, 404, 501)
        )
        assert data is not None, "Expected witness data for P2WPKH SegWit transaction"
        assert isinstance(data, (str, dict, list))
    except requests.exceptions.HTTPError as e:
        if e.response.status_code == 501:
            pytest.skip("input/witness endpoint not implemented")
        raise


# ═══════════════════════════════════════════════════════════════════════════════
# OUTPUT ENDPOINTS
# ═══════════════════════════════════════════════════════════════════════════════

def test_outputs_by_tx(native_config):
    """Test /v1/output/{txhash} - all outputs in transaction"""
    data = get_json(native_config["base_url"], f"output/{ReferenceData.KNOWN_TX_HASH}")

    if isinstance(data, dict):
        # Single output case
        assert "value" in data
        assert "script" in data
        assert data["value"] == 5000000000  # Coinbase reward at height 9000
    elif isinstance(data, list):
        # List of outputs
        assert len(data) >= 1
        assert isinstance(data[0], dict)
        assert "value" in data[0]
        assert data[0]["value"] > 0
    else:
        pytest.fail(f"Unexpected type for outputs: {type(data)}")


def test_single_output(native_config):
    """Test /v1/output/{txhash}/{index}"""
    data = get_json(native_config["base_url"], f"output/{ReferenceData.KNOWN_TX_HASH}/0")
    assert isinstance(data, dict)
    assert "value" in data
    assert data["value"] > 0


def test_output_script(native_config):
    """Test /v1/output/{txhash}/{index}/script"""
    try:
        data = get_json(
            native_config["base_url"],
            f"output/{ReferenceData.KNOWN_TX_HASH}/0/script",
            allow_error_status=(400, 404, 501)
        )
        if data is not None:
            assert isinstance(data, (str, dict))
    except requests.exceptions.HTTPError as e:
        if e.response.status_code == 501:
            pytest.skip("output/script endpoint not implemented")
        raise


@pytest.mark.requires_current
def test_output_spender(native_config):
    """Test /v1/output/{txhash}/{index}/spender - uses first Bitcoin tx (block 170, output 0 spent by Hal Finney)"""
    try:
        data = get_json(
            native_config["base_url"],
            f"output/{ReferenceData.FIRST_TX_HASH}/0/spender",
            allow_error_status=(400, 404, 501)
        )
        assert isinstance(data, dict)
    except requests.exceptions.HTTPError as e:
        if e.response.status_code == 501:
            pytest.skip("output/spender endpoint not implemented")
        raise


@pytest.mark.requires_current
def test_output_spenders(native_config):
    """Test /v1/output/{txhash}/{index}/spenders - uses first Bitcoin tx (block 170, output 0 spent by Hal Finney)"""
    try:
        data = get_json(
            native_config["base_url"],
            f"output/{ReferenceData.FIRST_TX_HASH}/0/spenders",
            allow_error_status=(400, 404, 501)
        )
        assert isinstance(data, (list, dict))
    except requests.exceptions.HTTPError as e:
        if e.response.status_code == 501:
            pytest.skip("output/spenders endpoint not implemented")
        raise


# ═══════════════════════════════════════════════════════════════════════════════
# ADDRESS ENDPOINTS
# ═══════════════════════════════════════════════════════════════════════════════

def test_address_all(native_config):
    """Test /v1/address/{scripthash} - all transactions and UTXOs"""
    try:
        data = get_json(
            native_config["base_url"],
            f"address/{ReferenceData.KNOWN_OUTPUT_SCRIPT_HASH}",
            allow_404=True,
            allow_error_status=(400, 404, 501)
        )
        if data is not None:
            assert isinstance(data, (dict, list))
    except requests.exceptions.HTTPError as e:
        if e.response.status_code == 501:
            pytest.skip("501 Not Implemented → feature pending")
        raise


def test_address_confirmed(native_config):
    """Test /v1/address/{scripthash}/confirmed"""
    try:
        data = get_json(
            native_config["base_url"],
            f"address/{ReferenceData.KNOWN_OUTPUT_SCRIPT_HASH}/confirmed",
            allow_404=True,
            allow_error_status=(400, 404, 501)
        )
        if data is not None:
            assert isinstance(data, (dict, list))
    except requests.exceptions.HTTPError as e:
        if e.response.status_code == 501:
            pytest.skip("address/confirmed not implemented")
        raise


def test_address_unconfirmed(native_config):
    """Test /v1/address/{scripthash}/unconfirmed"""
    try:
        data = get_json(
            native_config["base_url"],
            f"address/{ReferenceData.KNOWN_OUTPUT_SCRIPT_HASH}/unconfirmed",
            allow_404=True,
            allow_error_status=(400, 404, 501)
        )
        if data is not None:
            assert isinstance(data, (dict, list))
    except requests.exceptions.HTTPError as e:
        if e.response.status_code == 501:
            pytest.skip("address/unconfirmed not implemented")
        raise


def test_address_balance(native_config):
    """Test /v1/address/{scripthash}/balance"""
    try:
        data = get_json(
            native_config["base_url"],
            f"address/{ReferenceData.KNOWN_OUTPUT_SCRIPT_HASH}/balance",
            allow_404=True,
            allow_error_status=(400, 404, 501)
        )
        if data is not None:
            if isinstance(data, dict):
                assert "confirmed" in data or "balance" in data
            else:
                assert isinstance(data, int)
    except requests.exceptions.HTTPError as e:
        if e.response.status_code == 501:
            pytest.skip("address/balance not implemented")
        raise


# ═══════════════════════════════════════════════════════════════════════════════
# ACCOUNT ENDPOINTS
# ═══════════════════════════════════════════════════════════════════════════════

ACCOUNT_KEYS = {"descriptor", "height", "branches", "txs", "conflicts"}
ACCOUNT_BRANCH_KEYS = {"descriptor", "next_index", "next_address", "used"}
ACCOUNT_BRANCH = {
    "descriptor": f"{ReferenceData.ACCOUNT_DESCRIPTOR}#{ReferenceData.ACCOUNT_CHECKSUM}",
    "next_index": 1,
    "next_address": None,
    "used": 1,
}
ACCOUNT_UNCONFIRMED = 0xffffffff


def account_get(native_config, descriptor: str, view: str = "", query: str = "format=json", safe: str = "/") -> requests.Response:
    """GET a view of the account of a descriptor, skipped without an address index."""
    url = f"{native_config['base_url']}/account/{quote(descriptor, safe=safe)}{view}?{query}"
    response = requests.get(url, timeout=TestConfig.DEFAULT_RPC_TIMEOUT)
    if response.status_code == 501:
        pytest.skip("account endpoint not implemented (address index disabled)")
    return response


def account_json(native_config, descriptor: str, view: str = "", query: str = "format=json", safe: str = "/") -> dict:
    """The json model of a view of the account of a descriptor."""
    response = account_get(native_config, descriptor, view, query, safe)
    response.raise_for_status()
    return response.json()


def account_status(native_config, target: str) -> int:
    """The status of an account target given verbatim."""
    url = f"{native_config['base_url']}/{target}"
    status = requests.get(url, timeout=TestConfig.DEFAULT_RPC_TIMEOUT).status_code
    if status == 501:
        pytest.skip("account endpoint not implemented (address index disabled)")
    return status


def account_early_txs(model: dict) -> list:
    """The txs of an account model up to the reference account's spend."""
    return [tx for tx in model["txs"] if tx["height"] is not None and tx["height"] <= ReferenceData.ACCOUNT_SPEND_HEIGHT]


class AccountReader:
    """Reader of the fixed layout (format=data) of an account model."""

    def __init__(self, data: bytes):
        self.data = data
        self.offset = 0

    def take(self, size: int) -> bytes:
        chunk = self.data[self.offset:self.offset + size]
        assert len(chunk) == size, "account data truncated"
        self.offset += size
        return chunk

    def little(self, size: int) -> int:
        return int.from_bytes(self.take(size), "little")

    def variable(self) -> int:
        prefix = self.little(1)
        return prefix if prefix < 0xfd else self.little(1 << (prefix - 0xfc))

    def string(self) -> str:
        return self.take(self.variable()).decode()

    def hash(self) -> str:
        return reverse_hex(self.take(32).hex())

    def hashes(self) -> list:
        return [self.hash() for _ in range(self.variable())]


def decode_account(data: bytes) -> dict:
    """The json model of an account from its fixed layout."""
    reader = AccountReader(data)
    model = {"descriptor": reader.string(), "height": reader.little(4), "branches": [], "txs": [], "conflicts": []}
    for _ in range(reader.variable()):
        branch = {"descriptor": reader.string(), "next_index": reader.little(4)}
        branch["next_address"] = reader.string() or None
        branch["used"] = reader.variable()
        model["branches"].append(branch)

    keys = reader.hashes()
    for _ in range(reader.variable()):
        tx = {"hash": reader.hash(), "height": reader.little(4), "position": reader.variable(),
              "time": reader.little(4), "coinbase": bool(reader.little(1)), "outputs": [], "inputs": []}
        if tx["height"] == ACCOUNT_UNCONFIRMED:
            tx["height"] = None
        for _ in range(reader.variable()):
            tx["outputs"].append({"index": reader.variable(), "value": reader.variable(), "address": keys[reader.variable()]})
        for _ in range(reader.variable()):
            # A prevout among the account's txs is its one-based position.
            position = reader.variable()
            tx["inputs"].append({"hash": position or reader.hash(), "index": reader.variable(),
                                 "value": reader.variable(), "address": keys[reader.variable()]})
        model["txs"].append(tx)

    for tx in model["txs"]:
        for point in tx["inputs"]:
            if isinstance(point["hash"], int):
                point["hash"] = model["txs"][point["hash"] - 1]["hash"]

    for _ in range(reader.variable()):
        conflict = {"complete": bool(reader.little(1)), "exact": bool(reader.little(1)),
                    "pessimistic": reader.hashes(), "optimistic": reader.hashes(), "expected": reader.hashes(), "txs": []}
        for _ in range(reader.variable()):
            member = {"hash": reader.hash(), "inputs": []}
            for _ in range(reader.variable()):
                member["inputs"].append({"hash": reader.hash(), "index": reader.variable(), "value": reader.variable()})
            conflict["txs"].append(member)
        model["conflicts"].append(conflict)

    assert reader.offset == len(data), "account data has trailing bytes"
    return model


@pytest.mark.requires_height(ReferenceData.ACCOUNT_SPEND_HEIGHT)
def test_account_all(native_config):
    """Test /v1/account/{descriptor} - branches and all txs of the account"""
    data = account_json(native_config, ReferenceData.ACCOUNT_DESCRIPTOR)
    assert set(data) == ACCOUNT_KEYS
    assert data["descriptor"] == ReferenceData.ACCOUNT_DESCRIPTOR
    assert data["height"] >= ReferenceData.ACCOUNT_SPEND_HEIGHT
    assert data["branches"] == [ACCOUNT_BRANCH]
    assert account_early_txs(data) == ReferenceData.ACCOUNT_TXS


@pytest.mark.requires_height(ReferenceData.ACCOUNT_SPEND_HEIGHT)
def test_account_confirmed(native_config):
    """Test /v1/account/{descriptor}/confirmed - confirmed txs only"""
    data = account_json(native_config, ReferenceData.ACCOUNT_DESCRIPTOR, "/confirmed")
    assert data["branches"] == [ACCOUNT_BRANCH]
    assert account_early_txs(data) == ReferenceData.ACCOUNT_TXS
    assert all(tx["height"] is not None for tx in data["txs"])
    assert data["conflicts"] == []


@pytest.mark.requires_height(ReferenceData.ACCOUNT_SPEND_HEIGHT)
def test_account_unconfirmed(native_config):
    """Test /v1/account/{descriptor}/unconfirmed - unconfirmed txs only"""
    data = account_json(native_config, ReferenceData.ACCOUNT_DESCRIPTOR, "/unconfirmed")
    assert set(data) == ACCOUNT_KEYS
    assert data["branches"] == [ACCOUNT_BRANCH]
    assert all(tx["height"] is None for tx in data["txs"])


@pytest.mark.parametrize("media", [TestConfig.FORMAT_JSON, TestConfig.FORMAT_TEXT, TestConfig.FORMAT_DATA])
def test_account_balance(native_config, media):
    """Test /v1/account/{descriptor}/balance is the balance of its one address"""
    account = account_get(native_config, ReferenceData.ACCOUNT_DESCRIPTOR, "/balance", f"format={media}")
    url = f"{native_config['base_url']}/address/{ReferenceData.ACCOUNT_SCRIPT_HASH}/balance?format={media}"
    address = requests.get(url, timeout=TestConfig.DEFAULT_RPC_TIMEOUT)
    assert account.status_code == 200
    assert account.content == address.content


@pytest.mark.requires_height(ReferenceData.ACCOUNT_SPEND_HEIGHT)
def test_account_balance_spent(native_config):
    """Test /v1/account/{descriptor}/balance is the unspent confirmed value"""
    data = account_json(native_config, ReferenceData.ACCOUNT_DESCRIPTOR, "/confirmed")
    received = sum(output["value"] for tx in data["txs"] for output in tx["outputs"])
    spent = sum(point["value"] for tx in data["txs"] for point in tx["inputs"])
    assert account_json(native_config, ReferenceData.ACCOUNT_DESCRIPTOR, "/balance") == received - spent


def test_account_checksum(native_config):
    """Test /v1/account/{descriptor}#{checksum} echoes the descriptor as given"""
    descriptor = ACCOUNT_BRANCH["descriptor"]
    data = account_json(native_config, descriptor)
    assert data["descriptor"] == descriptor
    assert data["branches"] == [ACCOUNT_BRANCH]


def test_account_checksum_view(native_config):
    """Test /v1/account/{descriptor}#{checksum}/balance - a view follows the checksum"""
    assert account_get(native_config, ACCOUNT_BRANCH["descriptor"], "/balance").status_code == 200


@pytest.mark.requires_height(ReferenceData.ACCOUNT_SPEND_HEIGHT)
def test_account_data(native_config):
    """Test /v1/account/{descriptor} fixed layout carries the json model"""
    expected = account_json(native_config, ReferenceData.ACCOUNT_DESCRIPTOR, "/confirmed")
    response = account_get(native_config, ReferenceData.ACCOUNT_DESCRIPTOR, "/confirmed", "format=data")
    assert response.status_code == 200
    assert response.headers["Content-Type"] == "application/octet-stream"
    decoded = decode_account(response.content)
    assert decoded.pop("height") >= expected.pop("height")
    assert decoded == expected


@pytest.mark.requires_height(ReferenceData.ACCOUNT_SPEND_HEIGHT)
def test_account_text(native_config):
    """Test /v1/account/{descriptor} text is the base16 fixed layout"""
    expected = account_json(native_config, ReferenceData.ACCOUNT_DESCRIPTOR, "/confirmed")
    response = account_get(native_config, ReferenceData.ACCOUNT_DESCRIPTOR, "/confirmed", "format=text")
    assert response.status_code == 200
    decoded = decode_account(bytes.fromhex(response.text))
    assert decoded.pop("height") >= expected.pop("height")
    assert decoded == expected


def test_account_ranged(native_config):
    """Test /v1/account/{descriptor} of a ranged descriptor walks its addresses"""
    data = account_json(native_config, ReferenceData.ACCOUNT_RANGED_DESCRIPTOR)
    branch = data["branches"][0]
    used = {coin["address"] for tx in data["txs"] for coin in tx["outputs"] + tx["inputs"]}
    assert set(branch) == ACCOUNT_BRANCH_KEYS
    assert branch["descriptor"].startswith(f"{ReferenceData.ACCOUNT_RANGED_DESCRIPTOR}#")
    assert branch["used"] <= branch["next_index"]
    assert branch["next_address"].startswith("bc1q")
    assert len(used) >= branch["used"]
    assert all(validate_hex_hash(address) for address in used)


def test_account_ranged_views(native_config):
    """Test the confirmed and unconfirmed views are disjoint parts of the account"""
    everything = {tx["hash"] for tx in account_json(native_config, ReferenceData.ACCOUNT_RANGED_DESCRIPTOR)["txs"]}
    confirmed = account_json(native_config, ReferenceData.ACCOUNT_RANGED_DESCRIPTOR, "/confirmed")["txs"]
    unconfirmed = account_json(native_config, ReferenceData.ACCOUNT_RANGED_DESCRIPTOR, "/unconfirmed")["txs"]
    assert {tx["hash"] for tx in confirmed} <= everything
    assert len({tx["hash"] for tx in confirmed}) == len(confirmed)
    assert not {tx["hash"] for tx in confirmed} & {tx["hash"] for tx in unconfirmed}


def test_account_ranged_gap(native_config):
    """Test /v1/account/{descriptor}?gap= bounds the walk past the last used address"""
    default = account_json(native_config, ReferenceData.ACCOUNT_RANGED_DESCRIPTOR)["branches"][0]
    narrow = account_json(native_config, ReferenceData.ACCOUNT_RANGED_DESCRIPTOR, query="format=json&gap=1")["branches"][0]
    none = account_json(native_config, ReferenceData.ACCOUNT_RANGED_DESCRIPTOR, query="format=json&gap=0")
    assert narrow["next_index"] <= default["next_index"]
    assert narrow["used"] <= default["used"]
    assert none["branches"][0]["next_index"] == 0
    assert none["txs"] == []


def test_account_encoded_path(native_config):
    """Test /v1/account/{descriptor} with a fully percent-encoded descriptor"""
    literal = account_json(native_config, ReferenceData.ACCOUNT_RANGED_DESCRIPTOR, "/confirmed")
    encoded = account_json(native_config, ReferenceData.ACCOUNT_RANGED_DESCRIPTOR, "/confirmed", safe="")
    assert encoded["descriptor"] == ReferenceData.ACCOUNT_RANGED_DESCRIPTOR
    assert encoded["branches"][0]["descriptor"] == literal["branches"][0]["descriptor"]


@pytest.mark.parametrize("target, status", [
    ("account?format=json", 400),
    ("account/?format=json", 400),
    (f"account/pk({ReferenceData.ACCOUNT_PUBLIC_KEY}?format=json", 400),
    (f"account/{ReferenceData.ACCOUNT_DESCRIPTOR}/bogus?format=json", 400),
    (f"account/{ReferenceData.ACCOUNT_DESCRIPTOR}/confirmed/balance?format=json", 400),
    (f"account/{ReferenceData.ACCOUNT_DESCRIPTOR}%23{ReferenceData.ACCOUNT_CHECKSUM[::-1]}?format=json", 400),
    (f"account/{ReferenceData.ACCOUNT_DESCRIPTOR}%23?format=json", 400),
    ("account/pk(zz)?format=json", 400),
    ("account/pk(KwDiBf89QgGbjEhKnhXJuH7LrciVrZi3qYjgd9M7rFU73sVHnoWn)?format=json", 400),
    (f"account/wpkh({ReferenceData.ACCOUNT_RANGED_KEY}/<0;1>/*)?format=json", 400),
    (f"account/{ReferenceData.ACCOUNT_DESCRIPTOR}?format=json&gap=x", 400),
    (f"account/{ReferenceData.ACCOUNT_DESCRIPTOR}?format=json&gap=4294967296", 400),
    (f"account/{ReferenceData.ACCOUNT_DESCRIPTOR}?format=json&turbo=x", 400),
    (f"account/{ReferenceData.ACCOUNT_DESCRIPTOR}?format=xml", 400),
    (f"account/{ReferenceData.ACCOUNT_DESCRIPTOR}", 406),
    (f"account/{ReferenceData.ACCOUNT_DESCRIPTOR}/balance", 406),
], ids=["missing", "empty", "unclosed", "unknown-view", "nested-view", "wrong-checksum", "empty-checksum",
        "invalid-key", "private-key", "multipath", "gap-text", "gap-overflow", "turbo-text", "format-xml",
        "no-format", "balance-no-format"])
def test_account_rejected(native_config, target, status):
    """Test /v1/account rejects malformed, private and unformatted requests"""
    assert account_status(native_config, target) == status


@pytest.mark.requires_height(ReferenceData.ACCOUNT_SPEND_HEIGHT)
def test_account_subscribe_http(native_config):
    """Test /v1/account/{descriptor}/subscribe answers with the account"""
    data = account_json(native_config, ReferenceData.ACCOUNT_DESCRIPTOR, "/subscribe")
    assert data["branches"] == [ACCOUNT_BRANCH]
    assert account_early_txs(data) == ReferenceData.ACCOUNT_TXS


def account_ws_exchange(native_config, targets: list) -> list:
    """The replies to targets sent in turn over one websocket."""
    websocket = pytest.importorskip("websocket")
    ws = websocket.create_connection(f"ws://{native_config['host']}:{native_config['port']}/", timeout=TestConfig.DEFAULT_RPC_TIMEOUT)
    try:
        replies = []
        for target in targets:
            ws.send(target)
            replies.append(ws.recv())
        return replies
    finally:
        ws.close()


@pytest.mark.requires_height(ReferenceData.ACCOUNT_SPEND_HEIGHT)
def test_account_subscribe_websocket(native_config):
    """Test /v1/account/{descriptor}/subscribe over websocket: account, then empty on stop"""
    target = f"/v1/account/{ReferenceData.ACCOUNT_DESCRIPTOR}/subscribe"
    account_get(native_config, ReferenceData.ACCOUNT_DESCRIPTOR, "/balance")  # skips without an address index
    first, again, stopped, idle, top = account_ws_exchange(native_config, [
        f"{target}?format=json", f"{target}?format=json", f"{target}?stop=true", f"{target}?stop=true", "/v1/top?format=json"])
    assert json.loads(first)["branches"] == [ACCOUNT_BRANCH]
    assert account_early_txs(json.loads(first)) == ReferenceData.ACCOUNT_TXS
    assert json.loads(again)["branches"] == [ACCOUNT_BRANCH]
    assert stopped == ""
    assert idle == ""
    assert json.loads(top)[0]["chain"] == "confirmed"


# ═══════════════════════════════════════════════════════════════════════════════
# ERROR HANDLING TESTS
# ═══════════════════════════════════════════════════════════════════════════════

def test_non_existing_block_hash(native_config):
    """Test 404 response for non-existing block hash"""
    fake_hash = "0000000000000000000000000000000000000000000000000000000000009999"
    with pytest.raises(requests.exceptions.HTTPError):
        get_json(native_config["base_url"], f"block/hash/{fake_hash}")


def test_invalid_height(native_config):
    """Test 404 response for invalid/future block height"""
    with pytest.raises(requests.exceptions.HTTPError):
        get_json(native_config["base_url"], "block/confirmed/10000000")


def test_unsupported_format(native_config):
    """Test error response for unsupported format parameter"""
    url = f"{native_config['base_url']}/top?format=xml"
    resp = requests.get(url, timeout=5)
    assert resp.status_code in (400, 406, 415), "Should reject unsupported format"


# ═══════════════════════════════════════════════════════════════════════════════
# TEMPLATE
# ═══════════════════════════════════════════════════════════════════════════════

def confirmed_top(native_config) -> int:
    """The confirmed top height."""
    return get_tops(native_config)[0]["height"]


def template_status(native_config, height: int) -> int:
    """The status of the template at height."""
    url = f"{native_config['base_url']}/template/{height}?format=json"
    return requests.get(url, timeout=TestConfig.DEFAULT_HTTP_TIMEOUT).status_code


def template_key_sets(native_config, height: int) -> set:
    """The distinct key sets of the elements of the template at height."""
    url = f"{native_config['base_url']}/template/{height}/txs/details?format=json"
    response = requests.get(url, timeout=TestConfig.DEFAULT_HTTP_TIMEOUT)
    response.raise_for_status()
    return {frozenset(element) for element in response.json()}


def test_template_at_top_not_found(native_config):
    """Test /v1/template/{height} has no template at the confirmed top"""
    assert template_status(native_config, confirmed_top(native_config)) == 404


def test_template_beyond_next_not_found(native_config):
    """Test /v1/template/{height} has no template beyond the next block"""
    assert template_status(native_config, confirmed_top(native_config) + 1000) == 404


def test_template_text_not_acceptable(native_config):
    """Test /v1/template/{height} is json only"""
    url = f"{native_config['base_url']}/template/{confirmed_top(native_config) + 1}?format=text"
    assert requests.get(url, timeout=TestConfig.DEFAULT_HTTP_TIMEOUT).status_code == 406


@pytest.mark.requires_pool
def test_template_next_elements(native_config):
    """Test /v1/template/{height} of the next block has tx details elements"""
    assert template_key_sets(native_config, confirmed_top(native_config) + 1) <= {frozenset(ReferenceData.TX_DETAILS_KEYS)}


def template_summary_keys(native_config, height: int) -> set:
    """The keys of the summary of the template at height."""
    url = f"{native_config['base_url']}/template/{height}?format=json"
    response = requests.get(url, timeout=TestConfig.DEFAULT_HTTP_TIMEOUT)
    response.raise_for_status()
    return set(response.json())


@pytest.mark.requires_pool
def test_template_next_summary(native_config):
    """Test /v1/template/{height} of the next block is its summary"""
    assert template_summary_keys(native_config, confirmed_top(native_config) + 1) == {"height", "count", "virtual", "weight", "fees", "clusters"}


# ═══════════════════════════════════════════════════════════════════════════════
# RETARGET AND RECOMMENDED FEES
# ═══════════════════════════════════════════════════════════════════════════════

RETARGET_KEYS = {"height", "interval", "next", "remaining", "progress", "change", "previous", "start", "estimate", "expected", "average", "adjusted", "offset"}
RECOMMENDED_KEYS = {"fastest", "half_hour", "hour", "economy", "minimum"}


def get_retarget(native_config) -> dict:
    """The retarget estimate."""
    url = f"{native_config['base_url']}/retarget?format=json"
    response = requests.get(url, timeout=TestConfig.DEFAULT_HTTP_TIMEOUT)
    response.raise_for_status()
    return response.json()


def test_retarget_keys(native_config):
    """Test /v1/retarget returns the retarget estimate"""
    assert set(get_retarget(native_config)) == RETARGET_KEYS


def test_retarget_heights(native_config):
    """Test /v1/retarget next height is the period boundary above its height"""
    retarget = get_retarget(native_config)
    assert retarget["next"] % retarget["interval"] == 0
    assert retarget["next"] == retarget["height"] + retarget["remaining"]
    assert 0 < retarget["remaining"] <= retarget["interval"]


def test_retarget_ranges(native_config):
    """Test /v1/retarget progress and changes are percentages within the retarget bounds"""
    retarget = get_retarget(native_config)
    assert 0.0 <= retarget["progress"] < 100.0
    assert -75.0 <= retarget["change"] <= 300.0
    assert -75.0 <= retarget["previous"] <= 300.0


def test_retarget_times(native_config):
    """Test /v1/retarget times are unix seconds, the estimate after now"""
    now = time.time()
    retarget = get_retarget(native_config)
    assert retarget["estimate"] >= int(now)
    assert 0 < retarget["start"] <= now + 7200
    assert retarget["average"] > 0
    assert retarget["adjusted"] > 0
    assert retarget["offset"] <= 0


def test_retarget_text_not_acceptable(native_config):
    """Test /v1/retarget is json only"""
    url = f"{native_config['base_url']}/retarget?format=text"
    assert requests.get(url, timeout=TestConfig.DEFAULT_HTTP_TIMEOUT).status_code == 406


@pytest.mark.requires_pool
def test_fees_recommended_keys(native_config):
    """Test /v1/fees/recommended returns the recommended rates"""
    assert set(get_json(native_config["base_url"], "fees/recommended")) == RECOMMENDED_KEYS


@pytest.mark.requires_pool
def test_fees_recommended_ordered(native_config):
    """Test /v1/fees/recommended rates are ordered from fastest down to the minimum"""
    fees = get_json(native_config["base_url"], "fees/recommended")
    rates = [fees[key] for key in ("fastest", "half_hour", "hour", "economy", "minimum")]
    assert rates == sorted(rates, reverse=True)
    assert rates[-1] > 0


def test_fees_recommended_text_not_acceptable(native_config):
    """Test /v1/fees/recommended is json only"""
    url = f"{native_config['base_url']}/fees/recommended?format=text"
    assert requests.get(url, timeout=TestConfig.DEFAULT_HTTP_TIMEOUT).status_code == 406
