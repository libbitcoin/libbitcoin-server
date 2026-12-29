#!/usr/bin/env python3
"""Paced CPU miner for a signed signet, over stratum v1.

The node signs each job (BIP325), so only the nonce is searched. One block is
mined, then the miner idles until the interval has passed.

    miner.py --address tb1q... [--host 127.0.0.1] [--port 38880]
             [--interval 60] [--workers 8]
"""
import argparse
import hashlib
import json
import multiprocessing
import select
import socket
import struct
import sys
import time

CHUNK = 1 << 18


def dsha256(data: bytes) -> bytes:
    return hashlib.sha256(hashlib.sha256(data).digest()).digest()


def word_swap(data: bytes) -> bytes:
    return b"".join(data[i:i + 4][::-1] for i in range(0, len(data), 4))


def expand(bits: int) -> int:
    return (bits & 0x007fffff) << (8 * ((bits >> 24) - 3))


def search(task: tuple[bytes, int, int]) -> int | None:
    """The first nonce of the chunk whose header hash meets the target."""
    head, target, start = task
    middle = hashlib.sha256(head[:64])
    tail = head[64:]
    sha256, pack = hashlib.sha256, struct.pack
    for nonce in range(start, min(start + CHUNK, 1 << 32)):
        state = middle.copy()
        state.update(tail + pack("<I", nonce))
        digest = sha256(state.digest()).digest()
        if int.from_bytes(digest, "little") <= target:
            return nonce
    return None


class Client:
    def __init__(self, host: str, port: int):
        self.socket = socket.create_connection((host, port))
        self.buffer = b""
        self.ident = 0
        self.job = None
        self.extranonce1 = b""
        self.extranonce2_size = 0
        self.results = {}

    def send(self, method: str, params: list) -> int:
        self.ident += 1
        message = {"id": self.ident, "method": method, "params": params}
        self.socket.sendall(json.dumps(message).encode() + b"\n")
        return self.ident

    def pump(self, timeout: float) -> None:
        """Read what has arrived, keeping the latest job and all results."""
        while select.select([self.socket], [], [], timeout)[0]:
            timeout = 0
            data = self.socket.recv(65536)
            if not data:
                sys.exit("connection closed by the node")
            self.buffer += data
            *lines, self.buffer = self.buffer.split(b"\n")
            for line in filter(None, lines):
                self.handle(json.loads(line))

    def handle(self, message: dict) -> None:
        if message.get("method") == "mining.notify":
            self.job = message["params"]
        elif message.get("id") is not None:
            self.results[message["id"]] = message

    def call(self, method: str, params: list) -> dict:
        ident = self.send(method, params)
        while ident not in self.results:
            self.pump(1.0)
        return self.results.pop(ident)

    def head(self) -> tuple[bytes, int]:
        """The job's header without its nonce, and the block target."""
        _, previous, coinb1, coinb2, branch, version, bits, ntime, _ = self.job
        root = dsha256(bytes.fromhex(coinb1) + self.extranonce1 +
                       bytes(self.extranonce2_size) + bytes.fromhex(coinb2))
        for item in branch:
            root = dsha256(root + bytes.fromhex(item))
        head = struct.pack("<I", int(version, 16)) + \
            word_swap(bytes.fromhex(previous)) + root + \
            struct.pack("<II", int(ntime, 16), int(bits, 16))
        return head, expand(int(bits, 16))


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=38880)
    parser.add_argument("--address", required=True)
    parser.add_argument("--interval", type=float, default=60.0)
    parser.add_argument("--workers", type=int, default=8)
    arguments = parser.parse_args()

    client = Client(arguments.host, arguments.port)
    subscribed = client.call("mining.subscribe", ["pqsignet-miner/1.0"])
    client.extranonce1 = bytes.fromhex(subscribed["result"][1])
    client.extranonce2_size = subscribed["result"][2]
    authorized = client.call("mining.authorize", [arguments.address, ""])
    if not authorized.get("result"):
        sys.exit(f"authorize failed: {authorized}")

    pool = multiprocessing.Pool(arguments.workers)
    next_block = time.monotonic()
    blocks = 0
    while True:
        client.pump(0.2)
        if client.job is None or time.monotonic() < next_block:
            continue

        job = client.job
        head, target = client.head()
        start, nonce = 0, None
        while nonce is None and client.job is job and start < 1 << 32:
            tasks = [(head, target, start + CHUNK * worker)
                     for worker in range(arguments.workers)]
            found = [n for n in pool.map(search, tasks) if n is not None]
            nonce = found[0] if found else None
            start += CHUNK * arguments.workers
            client.pump(0)

        if nonce is None:
            continue

        extranonce2 = bytes(client.extranonce2_size).hex()
        response = client.call("mining.submit", [arguments.address, job[0],
                               extranonce2, job[7], f"{nonce:08x}"])
        stamp = time.strftime("%H:%M:%S")
        if response.get("result"):
            blocks += 1
            next_block = time.monotonic() + arguments.interval
            print(f"{stamp} block {blocks} job {job[0]} nonce {nonce:08x}",
                  flush=True)
        else:
            print(f"{stamp} rejected job {job[0]}: {response.get('error')}",
                  flush=True)


if __name__ == "__main__":
    main()
