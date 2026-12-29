#!/usr/bin/env python3
"""Wait for the first block reward to mature, fund the bots once, run them.

    start_bots.py <root> <bots dir> <count>

Environment: BX (bx binary), CFG (bx.cfg).
"""
import glob
import os
import sys
import time

import bot
import lib
from fund import fund

# The reward of block 1 is spendable in block 102.
FIRST = 102


def top() -> int:
    try:
        return lib.height()
    except lib.BxError:
        return 0


if __name__ == "__main__":
    if len(sys.argv) != 4:
        raise SystemExit("usage: start_bots.py <root> <bots dir> <count>")
    root, directory, count = sys.argv[1], sys.argv[2], int(sys.argv[3])
    pattern = os.path.join(directory, "bot-*")
    try:
        if not glob.glob(pattern):
            while top() < FIRST:
                time.sleep(10)
            fund(root, directory, count, 100_000_000)
        bot.run(sorted(glob.glob(pattern)))
    except KeyboardInterrupt:
        pass
