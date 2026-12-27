"""
Tests for the faucet of the libbitcoin-server native interface.

With [wallet] faucet_private_key configured the native interface pays claims
from the unspent outputs of the witness key hash address of the key:

    GET /v1/faucet   the funds and the limits of the client
    POST /v1/faucet  the hash of the tx paying the address in the body

A claim is refused with 429 (faucet_cooldown, faucet_exhausted) or with 503
(faucet_unfunded), the reason as text. Without the key it is 501.

The limits are read from /v1/configuration and the funds from /v1/address, and
each claim is expected to be paid or refused as they imply, so the suite runs
against any faucet: an unfunded one refuses every claim. The limits are held
in memory, so a claim paid by an earlier run counts until the server restarts.
The claims are skipped while the chain of the server is not current.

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

_COOLDOWN = (429, "faucet_cooldown")
_EXHAUSTED = (429, "faucet_exhausted")
_UNFUNDED = (503, "faucet_unfunded")
_CLOSED = (503, "pooling disabled")

# Satoshis above the amount that fund any payment (its fee and change).
_MARGIN = 10_000

# Deposits made with --faucet-wallet, each of this many claims.
_DEPOSITS = 3
_DEPOSIT_CLAIMS = 100

# Confirmations of a spendable coinbase.
_MATURITY = 100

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


def post(config: dict, address: str) -> requests.Response:
    url = f"{config['base_url']}/faucet?format=json"
    return requests.post(url, data=address, timeout=config["timeout"],
        headers={"Content-Type": "text/plain"})


def settings(config: dict) -> dict:
    """The wallet settings of the server."""
    response = get(config, "configuration")
    assert response.status_code == 200, response.text
    return response.json().get("wallet", {})


def claim(config: dict, address: str) -> tuple[int, str]:
    """The status with the hash of the payment, or the reason of a refusal."""
    response = post(config, address)
    paid = response.status_code == 200
    result = response.status_code, response.json() if paid else response.text
    if result == _CLOSED:
        pytest.skip("the chain is not current")
    return result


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


def room(faucet: dict) -> int:
    """The most claims the daily limit leaves, as others may have claimed."""
    if not faucet["limit"]:
        return _CONCURRENT + _SEQUENTIAL
    return max(faucet["limit"] // faucet["amount"] - len(_paid), 0)


def spends(config: dict, hash_: str) -> list[tuple[str, int]]:
    """The outputs spent by a tx."""
    tx = get(config, f"tx/{hash_}").json()
    return [(i["point"]["hash"], i["point"]["index"]) for i in tx["inputs"]]


def outpoints(config: dict, faucet: dict, view: str) -> list[dict]:
    """The unspent outputs of the faucet address."""
    response = get(config, f"address/{faucet['address']}/{view}")
    if response.status_code == 404:
        return []
    assert response.status_code == 200, response.text
    return response.json()


def is_payment(config: dict, faucet: dict, hash_: str) -> bool:
    """Whether each input of a tx spends the script of the faucet."""
    script = mnemonic(faucet["address"])
    return all(get(config, f"output/{prevout}/{index}").json()["script"] ==
        script for prevout, index in spends(config, hash_))


def is_spent(config: dict, point: dict) -> bool:
    """Whether any tx spends the output, as an unconfirmed one may."""
    response = get(config, f"output/{point['hash']}/{point['index']}/spenders")
    return response.status_code == 200 and bool(response.json())


def balance(config: dict, faucet: dict) -> dict:
    """The value of the outputs that are spendable, immature or deposits."""
    out = {"spendable": 0, "immature": 0, "unconfirmed": 0}
    next_height = native_top(config)["height"] + 1
    for item in outpoints(config, faucet, "confirmed"):
        if is_spent(config, item["point"]):
            continue
        tx = get(config, f"tx/{item['point']['hash']}/details").json()
        mature = not tx["coinbase"] or \
            next_height >= tx["confirmed"]["height"] + _MATURITY
        out["spendable" if mature else "immature"] += item["value"]
    for item in outpoints(config, faucet, "unconfirmed"):
        paid = is_payment(config, faucet, item["point"]["hash"])
        out["spendable" if paid else "unconfirmed"] += item["value"]
    return out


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
    if status == 200:
        assert room(faucet) > 0, _paid
        assert before["spendable"] >= amount, before
        check_payment(config, faucet, body, address)
        _paid.append(body)
        return

    if result == _COOLDOWN:
        assert faucet["cooldown"] > 0, result
    elif result == _EXHAUSTED:
        assert faucet["limit"] > 0, result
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
    assert post(config, _OTHER['tb']).status_code == 501


def test_configuration_serves_faucet(config: dict, faucet: dict):
    prefix, version, program = decode_segwit(faucet["address"])
    assert prefix in _OTHER
    assert (version, len(program)) == (0, 20)
    assert isinstance(faucet["amount"], int) and faucet["amount"] > 0
    assert isinstance(faucet["cooldown"], int) and faucet["cooldown"] >= 0
    assert isinstance(faucet["limit"], int) and faucet["limit"] >= 0
    assert settings(config)["faucet_fee_rate"] >= 0


# ─── State ───────────────────────────────────────────────────────────────────

def state(config: dict) -> dict:
    """The funds of the faucet and the limits of this client."""
    response = get(config, "faucet")
    if (response.status_code, response.text) == _CLOSED:
        pytest.skip("the chain is not current")
    assert response.status_code == 200, response.text
    return response.json()


def test_state_is_json_only(config: dict, faucet: dict):
    assert get(config, "faucet", "text").status_code == 406
    assert get(config, "faucet", "data").status_code == 406


def test_state_matches_balance_and_limits(config: dict, faucet: dict):
    value = state(config)
    assert value["spendable"] == balance(config, faucet)["spendable"]
    assert 0 <= value["next_claim_seconds"] <= faucet["cooldown"] * 60
    if faucet["limit"]:
        assert 0 <= value["daily_remaining"] <= faucet["limit"]
        assert 0 <= value["daily_reset_seconds"] <= 24 * 60 * 60
    else:
        assert value["daily_remaining"] is None
        assert value["daily_reset_seconds"] is None


# ─── Invalid claims ──────────────────────────────────────────────────────────

def test_claim_without_address(config: dict, faucet: dict):
    assert post(config, "").status_code == 400


def test_address_in_target_is_bad_request(config: dict, faucet: dict):
    assert get(config, f"faucet/{fresh(faucet)}").status_code == 400


def test_claim_invalid_address(config: dict, faucet: dict):
    before = balance(config, faucet)
    assert post(config, "invalid").status_code == 400
    assert balance(config, faucet) == before


def test_claim_address_of_other_network(config: dict, faucet: dict):
    before = balance(config, faucet)
    other = _OTHER[faucet["prefix"]]
    assert post(config, other).status_code == 400
    assert balance(config, faucet) == before


# ─── Deposits (--faucet-wallet) ──────────────────────────────────────────────

def test_confirmed_deposits_are_spendable(config: dict, faucet: dict,
    wallet: Wallet):
    synchronize(config, wallet)
    before = balance(config, faucet)
    value = _DEPOSIT_CLAIMS * faucet["amount"]
    for _ in range(_DEPOSITS):
        _confirmed.append(wallet.deposit(faucet["address"], value))
    wallet.mine()
    synchronize(config, wallet)

    # An earlier deposit confirms with these, and a coinbase may mature.
    spendable = before["spendable"] + before["unconfirmed"] + _DEPOSITS * value
    assert until(lambda: balance(config, faucet)["spendable"] >= spendable)
    assert balance(config, faucet)["unconfirmed"] == 0


def test_coinbase_is_immature(config: dict, faucet: dict, wallet: Wallet):
    before = balance(config, faucet)
    wallet.mine(faucet["address"])
    synchronize(config, wallet)
    assert until(lambda: balance(config, faucet)["immature"] > before["immature"])
    assert balance(config, faucet)["spendable"] == before["spendable"]


def test_unconfirmed_deposit_is_not_spendable(config: dict, faucet: dict,
    wallet: Wallet):
    before = balance(config, faucet)
    value = _DEPOSIT_CLAIMS * faucet["amount"]
    _pending.append(wallet.deposit(faucet["address"], value))
    unconfirmed = before["unconfirmed"] + value
    assert until(lambda: balance(config, faucet)["unconfirmed"] == unconfirmed)
    assert balance(config, faucet)["spendable"] == before["spendable"]


# ─── Claims ──────────────────────────────────────────────────────────────────

@pytest.fixture(scope="module")
def first(config: dict, faucet: dict) -> dict:
    """The first claim of the run."""
    before = balance(config, faucet)
    address = fresh(faucet)
    result = claim(config, address)
    return {"before": before, "address": address, "result": result}


def test_claim_paid_or_refused(config: dict, faucet: dict, first: dict):
    check_claim(config, faucet, first["before"], first["address"],
        first["result"])

    # Sufficient funds without limits pay the claim.
    funded = first["before"]["spendable"] >= faucet["amount"] + _MARGIN
    if funded and not faucet["limit"] and not faucet["cooldown"]:
        assert first["result"][0] == 200, first["result"]


def test_state_after_paid_claim_is_limited(config: dict, faucet: dict,
    first: dict):
    if first["result"][0] != 200:
        pytest.skip("needs a paid claim")
    value = state(config)
    assert (value["next_claim_seconds"] > 0) == (faucet["cooldown"] > 0)
    if faucet["limit"]:
        assert value["daily_remaining"] <= faucet["limit"] - faucet["amount"]
        assert value["daily_reset_seconds"] > 0


def test_claim_of_client_within_cooldown_refused(config: dict, faucet: dict,
    first: dict):
    if not faucet["cooldown"] or first["result"][0] != 200:
        pytest.skip("needs a cooldown and a paid claim")
    before = balance(config, faucet)
    assert claim(config, fresh(faucet)) == _COOLDOWN
    assert claim(config, first["address"]) == _COOLDOWN
    assert balance(config, faucet) == before


def test_concurrent_claims_within_cooldown_refused(config: dict, faucet: dict,
    first: dict):
    if not faucet["cooldown"] or first["result"][0] != 200:
        pytest.skip("needs a cooldown and a paid claim")
    before = balance(config, faucet)
    addresses = [fresh(faucet) for _ in range(_CONCURRENT)]
    with ThreadPoolExecutor(_CONCURRENT) as pool:
        results = list(pool.map(lambda to: claim(config, to), addresses))
    assert results == [_COOLDOWN] * _CONCURRENT
    assert balance(config, faucet) == before


def test_concurrent_claims_spend_different_outputs(config: dict,
    faucet: dict):
    if faucet["cooldown"]:
        pytest.skip("needs no cooldown (one client)")
    before = balance(config, faucet)
    addresses = [fresh(faucet) for _ in range(_CONCURRENT)]
    with ThreadPoolExecutor(_CONCURRENT) as pool:
        results = list(pool.map(lambda to: claim(config, to), addresses))

    paid = [(body, to) for (status, body), to in zip(results, addresses)
        if status == 200]
    refused = {result for result in results if result[0] != 200}
    assert refused <= {_UNFUNDED, _EXHAUSTED}, refused
    assert len(paid) <= room(faucet)
    assert _EXHAUSTED not in refused or faucet["limit"]
    for hash_, address in paid:
        check_payment(config, faucet, hash_, address)
    _paid.extend(hash_ for hash_, _ in paid)

    # Payments are sequential, so one deposit funds all of its claims.
    funded = before["spendable"] >= _CONCURRENT * (faucet["amount"] + _MARGIN)
    if funded and not faucet["limit"]:
        assert len(paid) == _CONCURRENT, results

    spent = [point for hash_, _ in paid for point in spends(config, hash_)]
    assert len(set(spent)) == len(spent), spent


def test_sequential_claims_spend_change(config: dict, faucet: dict):
    if faucet["cooldown"]:
        pytest.skip("needs no cooldown (one client)")
    for _ in range(_SEQUENTIAL):
        before = balance(config, faucet)
        address = fresh(faucet)
        result = claim(config, address)
        check_claim(config, faucet, before, address, result)
        funded = before["spendable"] >= faucet["amount"] + _MARGIN
        if funded and not faucet["limit"]:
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
    assert until(lambda: balance(config, faucet)["unconfirmed"] == 0)
