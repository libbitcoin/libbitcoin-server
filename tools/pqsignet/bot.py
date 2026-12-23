#!/usr/bin/env python3
"""Traffic bot: holds one coin and pays it to itself once per block, cycling
the output type through KINDS (lib.py), so every type is created and spent.

    bot.py new <dir>            create the keys, print the funding script
    bot.py fund <dir> <txid> <index> <value>   record the funding coin (wpkh)
    bot.py run <dir>...         loop: one spend of each bot after each block
    bot.py step <dir>           one spend

Environment: BX (bx binary), CFG (bx.cfg).
"""
import os
import sys
import time

import lib

FIELDS = ["EC", "SHRINCS", "P521", "COUNT", "TXID", "INDEX", "VALUE", "KIND",
          "COIN_SHRINCS", "SPENDS"]
NUMBERS = {"COUNT", "INDEX", "VALUE", "SPENDS"}


class Bot:
    """The state of a bot: one file of NAME=value lines in its directory."""

    def __init__(self, directory: str):
        self.directory = directory
        self.path = os.path.join(directory, "state")
        self.state: dict = {}

    def load(self) -> None:
        with open(self.path, encoding="ascii") as file:
            pairs = dict(line.strip().split("=", 1) for line in file if "="
                         in line)
        self.state = {name: int(pairs[name]) if name in NUMBERS else
                      pairs[name] for name in FIELDS}

    def save(self) -> None:
        """Replace the state file atomically."""
        text = "".join(f"{name}={self.state[name]}\n" for name in FIELDS)
        new = self.path + ".new"
        with os.fdopen(os.open(new, os.O_WRONLY | os.O_CREAT | os.O_TRUNC,
                               0o600), "w", encoding="ascii") as file:
            file.write(text)
        os.replace(new, self.path)

    def new(self) -> str:
        """Create the keys; the funding script."""
        os.makedirs(self.directory, exist_ok=True)
        if os.path.exists(self.path):
            raise SystemExit(f"{self.path} exists")
        shrincs = lib.random(48)
        p521 = lib.bx("p521-new", stdin=lib.random(66))
        self.state = {
            "EC": lib.bx("ec-new", stdin=lib.random(32)), "SHRINCS": shrincs,
            "P521": p521, "COUNT": 0, "TXID": "", "INDEX": 0, "VALUE": 0,
            "KIND": "wpkh", "COIN_SHRINCS": shrincs, "SPENDS": 0}
        self.save()
        return lib.script("wpkh", self.state["EC"], shrincs, p521)

    def fund(self, txid: str, index: int, value: int) -> None:
        self.load()
        self.state.update(TXID=txid, INDEX=index, VALUE=value, KIND="wpkh")
        self.save()

    def step(self) -> bool:
        """Spend the coin to the next kind; false if it was rejected."""
        self.load()
        state = self.state
        if not state["TXID"]:
            log(f"{self.directory}: not funded")
            return False

        # A stateful signature consumes a count, recorded before it is signed.
        count, kind = state["COUNT"], state["KIND"]
        coin = state["COIN_SHRINCS"]
        if lib.stateful(kind):
            state["COUNT"] += 1
            self.save()

        # An exhausted stateful key is replaced for the outputs that follow.
        if state["COUNT"] >= lib.DEPTH:
            state["SHRINCS"] = lib.random(48)
            state["COUNT"] = 0

        following = lib.KINDS[(lib.KINDS.index(kind) + 1) % len(lib.KINDS)]
        value = state["VALUE"] - lib.FEE
        output = lib.script(following, state["EC"], state["SHRINCS"],
                            state["P521"])
        tx = lib.bx("tx-encode", "--version", 2, "--input",
                    f"{state['TXID']}:{state['INDEX']}", "--output",
                    f"{output}:{value}")
        signed = lib.sign(kind, state["EC"], coin, state["P521"], count,
                          state["VALUE"], tx)

        try:
            lib.bx("send-tx", signed)
        except lib.BxError as error:
            log(f"{self.directory} {kind} -> {following} rejected: {error}")
            self.save()
            return False

        state.update(TXID=lib.txid(tx), INDEX=0, VALUE=value, KIND=following,
                     COIN_SHRINCS=state["SHRINCS"])
        state["SPENDS"] += 1
        self.save()
        log(f"{self.directory} {kind} -> {following} {state['TXID']}")
        return True


def log(text: str) -> None:
    print(time.strftime("%T"), text, flush=True)


def run(directories: list[str]) -> None:
    """Step every bot once after each new block."""
    bots = [Bot(directory) for directory in directories]
    last = lib.height()
    while True:
        try:
            top = lib.height()
        except lib.BxError:
            time.sleep(5)
            continue
        if top != last:
            last = top
            for bot in bots:
                try:
                    bot.step()
                except lib.BxError as error:
                    log(f"{bot.directory} failed: {error}")
        time.sleep(2)


def main(arguments: list[str]) -> None:
    usage = "usage: bot.py new|fund|run|step <dir> ..."
    if len(arguments) < 2:
        raise SystemExit(usage)
    command, directory = arguments[0], arguments[1]
    if command == "new":
        print(Bot(directory).new())
    elif command == "fund" and len(arguments) == 5:
        Bot(directory).fund(arguments[2], int(arguments[3]), int(arguments[4]))
    elif command == "step":
        sys.exit(0 if Bot(directory).step() else 1)
    elif command == "run":
        run(arguments[1:])
    else:
        raise SystemExit(usage)


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except KeyboardInterrupt:
        pass
