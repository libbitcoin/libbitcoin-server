#!/usr/bin/env python3
"""Create bots and fund them from one matured block reward of the miner key.

    fund.py <root> <bots dir> <count> [satoshi each]

<root> is the signet root made by setup.py. Each run spends the reward of the
next unused height, recorded in <root>/keys/funded.
Environment: BX (bx binary), CFG (bx.cfg).
"""
import glob
import os
import re
import sys

import lib
from bot import Bot

MATURITY = 100


def fund(root: str, directory: str, count: int, each: int) -> None:
    funded = os.path.join(root, "keys", "funded")
    source = 1
    if os.path.exists(funded):
        with open(funded, encoding="ascii") as file:
            source = int(file.read()) + 1

    top = lib.height()
    if source + MATURITY > top:
        raise SystemExit(f"the reward of height {source} matures at "
                         f"{source + MATURITY}, top is {top}")

    with open(os.path.join(root, "keys", "miner.secret"),
              encoding="ascii") as file:
        miner = file.read().strip()
    reward = lib.bx("fetch-block-tx", "--height", source, 0)
    coin = lib.bx("get-hash", stdin=reward)
    value = int(re.search(r'"outputs":\[\{"value":(\d+)', reward).group(1))

    os.makedirs(directory, exist_ok=True)
    existing = len(glob.glob(os.path.join(directory, "bot-*")))
    bots = [Bot(os.path.join(directory, f"bot-{existing + number:03d}"))
            for number in range(1, count + 1)]
    outputs = []
    for bot in bots:
        outputs += ["--output", f"{bot.new()}:{each}"]

    change = value - count * each - lib.FEE
    outputs += ["--output", f"{lib.script('wpkh', miner, '', '')}:{change}"]
    tx = lib.bx("tx-encode", "--version", 2, "--input", f"{coin}:0", *outputs)
    print(lib.bx("send-tx", lib.sign("wpkh", miner, "", "", 0, value, tx)))
    with open(funded, "w", encoding="ascii") as file:
        file.write(f"{source}\n")

    # Each bot starts at a different kind, so every block carries every kind.
    funding = lib.txid(tx)
    for index, bot in enumerate(bots):
        bot.fund(funding, index, each)
        for _ in range((existing + index) % len(lib.KINDS)):
            bot.step()
    print(f"funded {count} bots with {funding} (reward of height {source})")


if __name__ == "__main__":
    if len(sys.argv) not in (4, 5):
        raise SystemExit("usage: fund.py <root> <bots dir> <count> "
                         "[satoshi each]")
    fund(sys.argv[1], sys.argv[2], int(sys.argv[3]),
         int(sys.argv[4]) if len(sys.argv) == 5 else 100_000_000)
