#!/usr/bin/env python3
"""Create the signet root: challenge key, miner key, node.cfg and bx.cfg.

    setup.py <root> [host]

Needs bx in PATH (or BX). Refuses to overwrite a root.
"""
import os
import socket
import sys

import lib

HERE = os.path.dirname(os.path.abspath(__file__))

BX_CFG = """[bitcoin]
network = signet

[forks]
bip360 = true
bip_csmux = true
bip_panic = true
bip_hashcover = true

[server]
url = http://127.0.0.1:38180
"""


def write(path: str, text: str, mode: int) -> None:
    with os.fdopen(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, mode),
                   "w", encoding="ascii") as file:
        file.write(text)


def setup(root: str, host: str) -> None:
    root = os.path.abspath(root)
    config = os.path.join(root, "node.cfg")
    if os.path.exists(config):
        raise SystemExit(f"{config} exists")
    keys = os.path.join(root, "keys")
    os.makedirs(keys, mode=0o700, exist_ok=True)

    # The challenge key signs blocks, the miner key receives the rewards.
    public = {}
    secret = {}
    for name in ("challenge", "miner"):
        secret[name] = lib.bx("ec-new", stdin=lib.random(32), config=False)
        public[name] = lib.bx("ec-to-public", stdin=secret[name], config=False)
        write(os.path.join(keys, f"{name}.secret"), secret[name] + "\n", 0o600)
        write(os.path.join(keys, f"{name}.public"), public[name] + "\n", 0o644)

    wif = lib.bx("ec-to-wif", "-n", "signet", stdin=secret["challenge"],
                 config=False)
    address = lib.bx("ec-to-witness", "-n", "signet", stdin=public["miner"],
                     config=False)
    write(os.path.join(keys, "miner.address"), address + "\n", 0o644)

    with open(os.path.join(HERE, "node.cfg.in"), encoding="ascii") as file:
        text = file.read()
    for name, value in (("@ROOT@", root), ("@PUBLIC@", public["challenge"]),
                        ("@WIF@", wif), ("@HOST@", host)):
        text = text.replace(name, value)
    write(config, text, 0o600)
    write(os.path.join(root, "bx.cfg"), BX_CFG, 0o644)

    print(f"root:      {root}")
    print(f"challenge: [{public['challenge']}] checksig")
    print(f"miner:     {address}")
    print(f"start:     bs -c {config}")


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        raise SystemExit("usage: setup.py <root> [host]")
    setup(sys.argv[1], sys.argv[2] if len(sys.argv) == 3 else socket.getfqdn())
