"""
Tests for the faucet of the libbitcoin-server native interface.

With [wallet] faucet_private_key configured the native interface pays claims
from the unspent outputs of the witness key hash address of the key:

    GET  /v1/faucet            {address, spendable, immature, unconfirmed,
                               daily_paid}
    POST /v1/faucet/<address>  the hash of the tx paying the address

A claim is refused with 429 (faucet_cooldown, faucet_exhausted) or with 503
(faucet_unfunded), the reason as text. Without the key both are 501.

The limits are read from /v1/configuration and the funds from /v1/faucet, and
each claim is expected to be paid or refused as they imply, so the suite runs
against any faucet: an unfunded one refuses every claim. The limits are held
in memory, so a claim paid by an earlier run counts until the server restarts.

A faucet is funded and its payments are confirmed by a bitcoind wallet that
is a peer of the server, on regtest (--faucet-wallet). With it the suite
deposits to the faucet, mines, and expects each payment in the tx pool of
bitcoind and in its next block:

    [wallet]
    faucet_private_key = cMahea7zqjxrtgAbB7LSGbcQUr1uX1ojuat9jZodMN87JcbXMTcA
    faucet_cooldown_minutes = 0
    faucet_daily_limit = 0

Run with:
    pytest test_faucet.py
    pytest test_faucet.py --native-port=18181 \\
        --faucet-wallet=http://user:password@localhost:18443/wallet/name
"""

from __future__ import annotations

import secrets
import time
from concurrent.futures import ThreadPoolExecutor

import pytest
import requests

from test_stratum_v1 import decode_segwit, encode_segwit, native_top

_BALANCE = {"address", "spendable", "immature", "unconfirmed", "daily_paid"}
_COOLDOWN = (429, "faucet_cooldown")
_EXHAUSTED = (429, "faucet_exhausted")
_UNFUNDED = (503, "faucet_unfunded")

# Satoshis above the amount that fund any payment (its fee and change).
_MARGIN = 10_000

# Deposits made with --faucet-wallet, each of this many claims.
_DEPOSITS = 3
_DEPOSIT_CLAIMS = 100

_CONCURRENT = 12
_SEQUENTIAL = 6

# Seconds for a tx or block of the wallet's node to reach the server.
_POLL_SECONDS = 30.0

# An address of another network than the one given.
_OTHER = {
    "bc": "tb1qw508d6qejxtdg4y5r3zarvary0c5xw7kxpjzsx",
    "tb": "bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kv8f3t4",
    "bcrt": "bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kv8f3t4"
}

# Payments and deposits of this run.
_paid: list[str] = []
_confirmed: list[str] = []
_pending: list[str] = []


# ─── Server ──────────────────────────────────────────────────────────────────

def get(config: dict, target: str, media: str = "json") -> requests.Response:
    url = f"{config['base_url']}/{target}?format={media}"
    return requests.get(url, timeout=config["timeout"])


def post(config: dict, target: str) -> requests.Response:
    url = f"{config['base_url']}/{target}?format=json"
    return requests.post(url, timeout=config["timeout"])


def settings(config: dict) -> dict:
    """The wallet settings of the server."""
    response = get(config, "configuration")
    assert response.status_code == 200, response.text
    return response.json().get("wallet", {})


def balance(config: dict) -> dict:
    response = get(config, "faucet")
    assert response.status_code == 200, response.text
    return response.json()


def claim(config: dict, address: str) -> tuple[int, str]:
    """The status with the hash of the payment, or the reason of a refusal."""
    response = post(config, f"faucet/{address}")
    paid = response.status_code == 200
    return response.status_code, response.json() if paid else response.text


def mnemonic(address: str) -> str:
    """The output script of a witness address, as the server writes it."""
    _, version, program = decode_segwit(address)
    assert version == 0, address
    return f"zero [{program.hex()}]"


def until(predicate, seconds: float = _POLL_SECONDS):
    """The first true value of the predicate, or its last value."""
    deadline = time.monotonic() + seconds
    while True:
        value = predicate()
        if value or time.monotonic() >= deadline:
            return value
        time.sleep(0.5)


@pytest.fixture(scope="module")
def config(native_config: dict, faucet_config: dict) -> dict:
    return {**native_config, **faucet_config}


@pytest.fixture(scope="module")
def faucet(config: dict) -> dict:
    """The configured faucet, skipped without one."""
    wallet = settings(config)
    address = wallet.get("faucet_address")
    if not address:
        pytest.skip("no faucet configured ([wallet] faucet_private_key)")
    return {
        "address": address,
        "prefix": decode_segwit(address)[0],
        "amount": wallet["faucet_amount"],
        "cooldown": wallet["faucet_cooldown_minutes"],
        "limit": wallet["faucet_daily_limit"]
    }


def fresh(faucet: dict) -> str:
    """An address of the faucet's network that was never paid."""
    return encode_segwit(faucet["prefix"], 0, secrets.token_bytes(20))


def room(faucet: dict, before: dict) -> int:
    """The claims the daily limit leaves."""
    if not faucet["limit"]:
        return _CONCURRENT + _SEQUENTIAL
    return max(faucet["limit"] - before["daily_paid"], 0) // faucet["amount"]


def spends(config: dict, hash_: str) -> list[tuple[str, int]]:
    """The outputs spent by a tx."""
    tx = get(config, f"tx/{hash_}").json()
    return [(i["point"]["hash"], i["point"]["index"]) for i in tx["inputs"]]


def check_payment(config: dict, faucet: dict, hash_: str, address: str):
    """The tx spends outputs of the faucet, pays the claim and its change."""
    response = get(config, f"tx/{hash_}")
    assert response.status_code == 200, response.text
    tx = response.json()
    assert tx["hash"] == hash_

    script = mnemonic(faucet["address"])
    spent = 0
    assert tx["inputs"]
    for item in tx["inputs"]:
        point = item["point"]
        output = get(config, f"output/{point['hash']}/{point['index']}").json()
        assert output["script"] == script, output
        assert item["witness"], item
        spent += output["value"]

    payee = mnemonic(address)
    claims = [out for out in tx["outputs"] if out["script"] == payee]
    change = [out for out in tx["outputs"] if out["script"] == script]
    assert [out["value"] for out in claims] == [faucet["amount"]], tx
    assert len(claims) + len(change) == len(tx["outputs"]), tx
    assert len(change) <= 1, tx

    fee = spent - sum(out["value"] for out in tx["outputs"])
    assert 0 < fee < _MARGIN, fee


def check_claim(config: dict, faucet: dict, before: dict, address: str,
    result: tuple[int, str]):
    """One claim at a time is paid or refused as the balance before implies."""
    status, body = result
    amount = faucet["amount"]
    after = balance(config)
    if status == 200:
        assert room(faucet, before) > 0, before
        assert before["spendable"] >= amount, before
        assert after["daily_paid"] == before["daily_paid"] + amount, after
        check_payment(config, faucet, body, address)
        _paid.append(body)
        return

    assert after["daily_paid"] == before["daily_paid"], after
    if result == _COOLDOWN:
        assert faucet["cooldown"] > 0, result
    elif result == _EXHAUSTED:
        assert room(faucet, before) == 0, before
    elif result == _UNFUNDED:
        assert before["spendable"] < amount + _MARGIN, before
    else:
        pytest.fail(f"claim answered {status} {body}")


# ─── Wallet of a bitcoind peer (regtest) ─────────────────────────────────────

class Wallet:
    """The JSON-RPC interface of a bitcoind wallet."""

    def __init__(self, url: str, timeout: float):
        self.url = url
        self.timeout = timeout

    def call(self, method: str, *params):
        request = {"jsonrpc": "1.0", "id": 0, "method": method,
                   "params": list(params)}
        reply = requests.post(self.url, json=request, timeout=self.timeout)
        reply = reply.json()
        assert reply["error"] is None, reply["error"]
        return reply["result"]

    def deposit(self, address: str, satoshis: int) -> str:
        return self.call("sendtoaddress", address, f"{satoshis / 1e8:.8f}")

    def mine(self, address: str | None = None) -> str:
        """Mine one block to the address (default: one of the wallet)."""
        payee = address or self.call("getnewaddress")
        return self.call("generatetoaddress", 1, payee)[0]


@pytest.fixture(scope="module")
def wallet(config: dict) -> Wallet:
    if not config["wallet"]:
        pytest.skip("needs --faucet-wallet (a bitcoind wallet, regtest)")
    return Wallet(config["wallet"], config["timeout"])


def synchronize(config: dict, wallet: Wallet):
    """Wait for the server to confirm the top block of the wallet's node."""
    top = wallet.call("getbestblockhash")
    assert until(lambda: native_top(config)["hash"] == top), top


# ─── Configuration ───────────────────────────────────────────────────────────

def test_not_configured_is_not_implemented(config: dict):
    wallet = settings(config)
    if "faucet_address" not in wallet:
        pytest.skip("the server has no faucet")
    if wallet["faucet_address"]:
        pytest.skip("a faucet is configured")
    assert get(config, "faucet").status_code == 501
    assert post(config, f"faucet/{_OTHER['tb']}").status_code == 501


def test_configuration_serves_faucet(faucet: dict):
    prefix, version, program = decode_segwit(faucet["address"])
    assert prefix in _OTHER
    assert (version, len(program)) == (0, 20)
    assert isinstance(faucet["amount"], int) and faucet["amount"] > 0
    assert isinstance(faucet["cooldown"], int) and faucet["cooldown"] >= 0
    assert isinstance(faucet["limit"], int) and faucet["limit"] >= 0


# ─── Balance ─────────────────────────────────────────────────────────────────

def test_balance_json(config: dict, faucet: dict):
    data = balance(config)
    assert set(data) == _BALANCE
    assert data["address"] == faucet["address"]
    amounts = [data[name] for name in _BALANCE - {"address"}]
    assert all(isinstance(value, int) and value >= 0 for value in amounts)
    assert not faucet["limit"] or data["daily_paid"] <= faucet["limit"]


def test_balance_text_and_data_are_spendable(config: dict, faucet: dict):
    spendable = balance(config)["spendable"]
    text = get(config, "faucet", "text")
    data = get(config, "faucet", "data")
    assert (text.status_code, data.status_code) == (200, 200)
    assert int.from_bytes(bytes.fromhex(text.text), "little") == spendable
    assert int.from_bytes(data.content, "little") == spendable


def test_balance_post_not_allowed(config: dict, faucet: dict):
    assert post(config, "faucet").status_code == 405


# ─── Invalid claims ──────────────────────────────────────────────────────────

def test_claim_get_not_allowed(config: dict, faucet: dict):
    assert get(config, f"faucet/{fresh(faucet)}").status_code == 405


def test_claim_invalid_address(config: dict, faucet: dict):
    before = balance(config)
    assert post(config, "faucet/invalid").status_code == 400
    assert balance(config) == before


def test_claim_address_of_other_network(config: dict, faucet: dict):
    before = balance(config)
    other = _OTHER[faucet["prefix"]]
    assert post(config, f"faucet/{other}").status_code == 400
    assert balance(config) == before


# ─── Deposits (--faucet-wallet) ──────────────────────────────────────────────

def test_confirmed_deposits_are_spendable(config: dict, faucet: dict,
    wallet: Wallet):
    synchronize(config, wallet)
    before = balance(config)
    value = _DEPOSIT_CLAIMS * faucet["amount"]
    for _ in range(_DEPOSITS):
        _confirmed.append(wallet.deposit(faucet["address"], value))
    wallet.mine()
    synchronize(config, wallet)

    # An earlier deposit confirms with these, and a coinbase may mature.
    spendable = before["spendable"] + before["unconfirmed"] + _DEPOSITS * value
    assert until(lambda: balance(config)["spendable"] >= spendable)
    assert balance(config)["unconfirmed"] == 0


def test_coinbase_is_immature(config: dict, faucet: dict, wallet: Wallet):
    before = balance(config)
    wallet.mine(faucet["address"])
    synchronize(config, wallet)
    assert until(lambda: balance(config)["immature"] > before["immature"])
    assert balance(config)["spendable"] == before["spendable"]


def test_unconfirmed_deposit_is_not_spendable(config: dict, faucet: dict,
    wallet: Wallet):
    before = balance(config)
    value = _DEPOSIT_CLAIMS * faucet["amount"]
    _pending.append(wallet.deposit(faucet["address"], value))
    unconfirmed = before["unconfirmed"] + value
    assert until(lambda: balance(config)["unconfirmed"] == unconfirmed)
    assert balance(config)["spendable"] == before["spendable"]


# ─── Claims ──────────────────────────────────────────────────────────────────

@pytest.fixture(scope="module")
def first(config: dict, faucet: dict) -> dict:
    """The first claim of the run."""
    before = balance(config)
    address = fresh(faucet)
    result = claim(config, address)
    return {"before": before, "address": address, "result": result}


def test_claim_paid_or_refused(config: dict, faucet: dict, first: dict):
    check_claim(config, faucet, first["before"], first["address"],
        first["result"])

    # Sufficient funds and limits pay the claim.
    funded = first["before"]["spendable"] >= faucet["amount"] + _MARGIN
    if funded and room(faucet, first["before"]) and not faucet["cooldown"]:
        assert first["result"][0] == 200, first["result"]


def test_claim_of_client_within_cooldown_refused(config: dict, faucet: dict,
    first: dict):
    if not faucet["cooldown"] or first["result"][0] != 200:
        pytest.skip("needs a cooldown and a paid claim")
    before = balance(config)
    assert claim(config, fresh(faucet)) == _COOLDOWN
    assert claim(config, first["address"]) == _COOLDOWN
    assert balance(config) == before


def test_concurrent_claims_within_cooldown_refused(config: dict, faucet: dict,
    first: dict):
    if not faucet["cooldown"] or first["result"][0] != 200:
        pytest.skip("needs a cooldown and a paid claim")
    before = balance(config)
    addresses = [fresh(faucet) for _ in range(_CONCURRENT)]
    with ThreadPoolExecutor(_CONCURRENT) as pool:
        results = list(pool.map(lambda to: claim(config, to), addresses))
    assert results == [_COOLDOWN] * _CONCURRENT
    assert balance(config) == before


def test_concurrent_claims_spend_different_outputs(config: dict,
    faucet: dict):
    if faucet["cooldown"]:
        pytest.skip("needs no cooldown (one client)")
    before = balance(config)
    addresses = [fresh(faucet) for _ in range(_CONCURRENT)]
    with ThreadPoolExecutor(_CONCURRENT) as pool:
        results = list(pool.map(lambda to: claim(config, to), addresses))

    paid = [(body, to) for (status, body), to in zip(results, addresses)
        if status == 200]
    refused = {result for result in results if result[0] != 200}
    assert refused <= {_UNFUNDED, _EXHAUSTED}, refused
    assert len(paid) <= room(faucet, before)
    assert _EXHAUSTED not in refused or len(paid) == room(faucet, before)
    for hash_, address in paid:
        check_payment(config, faucet, hash_, address)
    _paid.extend(hash_ for hash_, _ in paid)

    # Each of the deposits funds a claim, at least.
    funded = before["spendable"] >= faucet["amount"] + _MARGIN
    least = _DEPOSITS if _confirmed else int(funded)
    assert len(paid) >= min(least, room(faucet, before)), results

    spent = [point for hash_, _ in paid for point in spends(config, hash_)]
    assert len(set(spent)) == len(spent), spent
    daily = before["daily_paid"] + len(paid) * faucet["amount"]
    assert balance(config)["daily_paid"] == daily


def test_sequential_claims_spend_change(config: dict, faucet: dict):
    if faucet["cooldown"]:
        pytest.skip("needs no cooldown (one client)")
    for _ in range(_SEQUENTIAL):
        before = balance(config)
        address = fresh(faucet)
        result = claim(config, address)
        check_claim(config, faucet, before, address, result)
        funded = before["spendable"] >= faucet["amount"] + _MARGIN
        if funded and room(faucet, before):
            assert result[0] == 200, result


def test_unconfirmed_deposit_is_not_spent(config: dict, faucet: dict):
    if not _pending or not _paid:
        pytest.skip("needs an unconfirmed deposit and a payment")
    spent = {point[0] for hash_ in _paid for point in spends(config, hash_)}
    assert not spent & set(_pending), spent


# ─── Payments (--faucet-wallet) ──────────────────────────────────────────────

def test_payments_in_tx_pool_of_peer(config: dict, faucet: dict,
    wallet: Wallet):
    if not _paid:
        pytest.skip("no claim was paid")
    paid = set(_paid)
    assert until(lambda: paid <= set(wallet.call("getrawmempool"))), paid


def test_payments_confirm(config: dict, faucet: dict, wallet: Wallet):
    if not _paid:
        pytest.skip("no claim was paid")
    block = wallet.call("getblock", wallet.mine())
    assert set(_paid) <= set(block["tx"])
    synchronize(config, wallet)
    assert until(lambda: balance(config)["unconfirmed"] == 0)
