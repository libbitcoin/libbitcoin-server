"""Shared by setup.py, fund.py, bot.py and start_bots.py.

The transaction scripts take the bx binary from the environment variable BX
(default: bx in PATH) and its configuration file from CFG.
"""
import os
import re
import subprocess

# The leaves of an unbalanced stateful SHRINCS tree, one signature each.
DEPTH = 32

# The fee of each transaction, above 1 sat/vbyte for the largest witness.
FEE = 3000

# The output types a bot cycles through.
KINDS = ["wpkh", "panic-stateful", "hashcover-stateful", "taproot",
         "panic-stateless", "hashcover-stateless"]


class BxError(Exception):
    """A bx command failed; the message is its output."""


def bx(command: str, *arguments, stdin: str | None = None,
       config: bool = True) -> str:
    """The output of a bx command, which reads stdin where it is given."""
    line = [os.environ.get("BX", "bx"), command]
    if config:
        line += ["-c", os.environ["CFG"]]
    line += [str(argument) for argument in arguments]
    done = subprocess.run(line, input=stdin, capture_output=True, text=True)
    if done.returncode != 0:
        raise BxError((done.stdout + done.stderr).strip())
    return done.stdout.strip()


def random(size: int) -> str:
    return os.urandom(size).hex()


def height() -> int:
    """The height of the top block."""
    return int(re.search(r'"height":(\d+)', bx("fetch-top")).group(1))


def txid(tx: str) -> str:
    return bx("get-hash", stdin=bx("tx-decode", tx))


def stateful(kind: str) -> bool:
    return kind.endswith("-stateful")


def depth_option(kind: str) -> list[str]:
    """The stateful tree option of a kind, or nothing."""
    return ["--depth", str(DEPTH)] if stateful(kind) else []


def leaf_version(kind: str) -> int:
    """0xc2 (CHECKSIGMUX) or 0xc0 (tapscript)."""
    return 194 if kind.startswith("panic-") else 192


def leaf(kind: str, shrincs: str) -> str:
    """The script tree leaf of a P2MR kind."""
    key = bx("shrincs-public", *depth_option(kind), shrincs)
    if kind.startswith("panic-"):
        return f"[03{key}] checksig"
    return f"[{key}] checkshrincs"


def script(kind: str, ec: str, shrincs: str) -> str:
    """The output script of a kind."""
    if kind == "wpkh":
        address = bx("ec-to-witness", stdin=bx("ec-to-public", ec))
    elif kind == "taproot":
        address = bx("ec-to-taproot", stdin=bx("ec-to-public", ec))
    else:
        root = bx("taproot-root", "-v", leaf_version(kind),
                  stdin=leaf(kind, shrincs))
        address = bx("p2mr-address", stdin=root)
    return bx("witness-to-script", stdin=address)


def witness(kind: str, ec: str, shrincs: str, count: int, value: int,
            tx: str) -> str:
    """The witness of input 0 of the one input transaction spending a kind."""
    previous = script(kind, ec, shrincs)
    if kind == "wpkh":
        hash160 = previous[previous.index("[") + 1:previous.rindex("]")]
        text = f"dup hash160 [{hash160}] equalverify checksig"
        signature = bx("input-sign", "--segwit", "--value", value, ec, text,
                       tx)
        return f"[{signature}] [{bx('ec-to-public', ec)}]"
    if kind == "taproot":
        signature = bx("input-sign", "--taproot", "--prevout",
                       f"{previous}:{value}", ec, "", tx)
        return f"[{signature}]"
    text = leaf(kind, shrincs)
    options = ["--prevout", f"{previous}:{value}"]
    if kind.startswith("hashcover-"):
        options.append("--tapscript")
    if stateful(kind):
        options += ["--depth", DEPTH, "--count", count]
    signature = bx("shrincs-sign", *options, shrincs, text, tx)
    control = bx("p2mr-control", "-v", leaf_version(kind))
    return f"[{signature}] [{bx('script-encode', text)}] [{control}]"


def sign(kind: str, ec: str, shrincs: str, count: int, value: int,
         tx: str) -> str:
    """The transaction with the witness of its input 0 set."""
    return bx("input-set", "--witness",
              witness(kind, ec, shrincs, count, value, tx), "", tx)
