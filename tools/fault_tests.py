#!/usr/bin/env python3
"""
Fault-test store and pool recovery of bs on regtest: kills and disk full.

Source: bs (the built console executable), run under gdb.
Output: pass/fail per case, nonzero exit on any failure.

Run from the repository root (Linux only):
  python3 tools/fault_tests.py <bs> [case ...]

A peer node holds the chain and a subject node syncs from it. The subject runs
as a gdb inferior, so a case can kill it at a function (a breakpoint armed at
run time), and its store is on a sized tmpfs, so a case can fill the disk
under it. Blocks are mined from the subject's templates (getblocktemplate,
submitblock) and transactions are unsigned spends of P2WSH(OP_TRUE) outputs,
so neither a wallet nor another implementation is required.

Each case ends with recovery checks: the subject restores from snapshot only
when the case left its store flush locked, logs no fault, resyncs to the peer
with an empty pool, pools a workload exactly, confirms it by accepted template
blocks, and retains a held pool across a clean close and reopen.
Defaults to all cases, in the order of CASES.

Requires python3 and gdb, and passwordless sudo to mount the tmpfs for the
disk full cases (else --skip-disk-full, or --disk with a mounted directory).
"""

import argparse
import concurrent.futures
import hashlib
import json
import os
import random
import re
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.request

CASES = ["kill_admit", "kill_compact", "kill_snapshot", "kill_restore",
    "kill_open", "kill_trim", "df_admit", "df_archive", "df_snapshot"]
POLL_SECONDS = 0.5
CLOSE_SECONDS = 120
START_SECONDS = 300
SYNC_SECONDS = 300
GDB_SECONDS = 600
DELIVERY_THREADS = 8

# Interface ports, offset per node.
ADMIN = 8080
NATIVE = 8181
BITCOIND = 8332
SUBJECT = 20
PEER = 30
PEER_P2P = 18464

# Mounted store size of the subject, the disk space bs keeps free, the space
# left above it to fill a disk, and the space left to fail a store copy.
DISK_SIZE = "2G"
HEADROOM = 1 << 28
MARGIN = 1 << 16
COPY_SPACE = 1 << 20

CONFIG = """[folders]
store = {folder}/store
console = {folder}
events = {folder}
peers = {folder}

[node]
delay_inbound = false

[bitcoind]
bind = 127.0.0.1:{bitcoind}
connections = 16

[admin]
bind = 127.0.0.1:{admin}

[native]
bind = 127.0.0.1:{native}

{network}"""

# Accepts the subject, connecting to none and pooling nothing.
PEERING = """[outbound]
connections = 0

[inbound]
bind = 127.0.0.1:{peer}
connections = 8
enable_loopback = true

[peer]
enable_relay = false
"""

# Syncs from the peer only.
SUBJECTING = """[outbound]
connections = 0

[inbound]
connections = 0

[manual]
peer = 127.0.0.1:{peer}
"""

# The kill points: function name patterns (gdb rbreak) by name.
BREAKS = {
    "move_pool": r"database::store<.*>::move_pool",
    "rename_ex": r"database::file::rename_ex",
    "load_envelope": r"database::store<.*>::load_envelope",
    "open_load": r"database::store<.*>::open_load",
}

# Each breakpoint stops only when armed: the arm file names its pattern and
# the number of hits to pass first. A stop prints a backtrace and kills bs.
GDB_SCRIPT = """
import gdb, os
gdb.execute("set pagination off")
gdb.execute("set confirm off")
gdb.execute("set print thread-events off")
gdb.execute("set startup-with-shell off")
for name in ("SIGINT", "SIGTERM", "SIGPIPE"):
    gdb.execute("handle " + name + " nostop noprint pass")
ARM = {arm!r}
groups = {{}}
for name, pattern in {breaks!r}.items():
    known = set(point.number for point in gdb.breakpoints())
    gdb.execute("rbreak " + pattern, to_string=True)
    for point in gdb.breakpoints():
        if point.number not in known:
            groups[point.number] = name
hits = [0]
class Armed(gdb.Function):
    def __init__(self):
        super().__init__("ft_armed")
    def invoke(self, number):
        try:
            name, passed = open(ARM).read().split()
        except Exception:
            return 0
        if groups.get(int(number)) != name:
            return 0
        hits[0] += 1
        return int(hits[0] > int(passed))
Armed()
for point in gdb.breakpoints():
    point.condition = "$ft_armed({{}})".format(point.number)
stops = []
gdb.events.stop.connect(stops.append)
print("FT-ARMED {{}}".format(len(groups)), flush=True)
gdb.execute("run")
if gdb.selected_inferior().pid:
    gdb.execute("bt 24")
    killed = stops and isinstance(stops[-1], gdb.BreakpointEvent)
    gdb.execute("kill")
    print("FT-KILLED" if killed else "FT-SIGNALED", flush=True)
else:
    print("FT-EXITED", flush=True)
"""

# A fault in the log of any run, other than a store failure that the same run
# reports as disk full (recoverable).
FAULTS = re.compile(r"store fault|failure storing|node fault|fault lock|"
    r"unrecoverable|segmentation fault|terminate called|FT-SIGNALED", re.I)
DISK_FULL = re.compile(r"Disk full \[\d+\] bytes required following, (\S+)")
RESTORED = re.compile(r"recover_snapshot|restore_table")

# Regtest genesis hash, the proof of work limit (bits) and halving interval.
REGTEST_GENESIS = (
    "0f9188f13cb7b2c71f2a335e3a4fc328bf5beb436012afca590b1a11466e2206")
REGTEST_BITS = 0x207fffff
REGTEST_SUBSIDY_INTERVAL = 150
COINBASE_MATURITY = 100
RULES = ["segwit", "consensuscleanup"]

# Outputs pay to P2WSH(OP_TRUE), spent by a witness of the script alone.
OP_TRUE = b"\x51"
PAY = b"\x00\x20" + hashlib.sha256(OP_TRUE).digest()
FAN_OUT = 200
DUST = 10000


class Failure(Exception):
    """A failed case check."""


def say(*args):
    print(" ".join(str(arg) for arg in args), flush=True)


def check(condition, *args):
    if not condition:
        raise Failure(" ".join(str(arg) for arg in args))

# ── rpc ─────────────────────────────────────────────────────────────────────

class RpcError(Exception):
    """A bitcoind interface error response."""


def rpc(port, method, *params, timeout=120):
    """Call a bitcoind interface method, returning its result."""
    payload = json.dumps({"jsonrpc": "1.0", "id": 1, "method": method,
        "params": list(params)}).encode()
    request = urllib.request.Request("http://127.0.0.1:{}/".format(port),
        data=payload, headers={"Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(request, timeout=timeout) as response:
            reply = json.load(response)
    except urllib.error.HTTPError as error:
        reply = json.load(error)

    if reply.get("error") is not None:
        raise RpcError("{}: {}".format(method, reply["error"]))

    return reply.get("result")

# ── node ────────────────────────────────────────────────────────────────────

class Node:
    """A bs process and its folder, the subject run as a gdb inferior."""

    def __init__(self, bs, folder, name, offset, network, debug):
        self.bs = bs
        self.folder = folder
        self.name = name
        self.port = BITCOIND + offset
        self.debug = debug
        self.process = None
        self.mark = 0
        self.log = os.path.join(folder, "run.stdout")
        self.arm_file = os.path.join(folder, "arm")
        self.config = os.path.join(folder, "bs.cfg")
        with open(self.config, "w") as file:
            file.write(CONFIG.format(folder=folder, bitcoind=self.port,
                admin=ADMIN + offset, native=NATIVE + offset,
                network=network.format(peer=PEER_P2P)))

    def rpc(self, method, *params, timeout=120):
        return rpc(self.port, method, *params, timeout=timeout)

    def text(self):
        """The log of the current (or last) run."""
        with open(self.log, "rb") as file:
            file.seek(self.mark)
            return file.read().decode(errors="replace")

    def size(self):
        return os.path.getsize(self.log)

    def running(self):
        return self.process is not None and self.process.poll() is None

    def pid(self):
        """The bs process id, the child of gdb when debugged."""
        if not self.debug:
            return self.process.pid

        for entry in os.listdir("/proc"):
            if entry.isdigit():
                try:
                    with open("/proc/{}/stat".format(entry)) as file:
                        fields = file.read().rsplit(")", 1)[1].split()
                except OSError:
                    continue
                if int(fields[1]) == self.process.pid:
                    return int(entry)
        return None

    def launch(self, arm=None):
        """Start bs (armed for a kill if given), waiting for rpc."""
        check(not self.running(), self.name, "already running")
        if os.path.exists(self.arm_file):
            os.remove(self.arm_file)
        if arm:
            self.arm(*arm)

        command = [self.bs, "--config", self.config, "--net", "regtest",
            "--accept"]
        if self.debug:
            script = os.path.join(self.folder, "gdb.py")
            with open(script, "w") as file:
                file.write(GDB_SCRIPT.format(arm=self.arm_file,
                    breaks=BREAKS))
            command = ["gdb", "-q", "-nx", "-batch", "-x", script,
                "--args"] + command

        log = open(self.log, "ab")
        self.mark = log.tell()
        self.process = subprocess.Popen(command, stdin=subprocess.PIPE,
            stdout=log, stderr=subprocess.STDOUT)
        log.close()
        if arm is None:
            self.wait_rpc()

    def arm(self, name, passed=0):
        """Arm the named kill point, to stop after passed hits."""
        with open(self.arm_file, "w") as file:
            file.write("{} {}".format(name, passed))

    def wait_rpc(self, timeout=START_SECONDS):
        end = time.time() + timeout
        while time.time() < end:
            check(self.running(), self.name, "exited during start:\n" +
                tail(self.text()))
            try:
                return self.rpc("getblockcount", timeout=5)
            except Exception:
                time.sleep(POLL_SECONDS)
        raise Failure("{}: rpc not up".format(self.name))

    def console(self, text):
        self.process.stdin.write(text.encode() + b"\n")
        self.process.stdin.flush()

    def close(self):
        """Close bs gracefully (interrupt, then the exit prompt)."""
        if not self.running():
            return

        os.kill(self.pid(), signal.SIGINT)
        check(self.wait_text("== shutdown ==", CLOSE_SECONDS), self.name,
            "did not close:\n" + tail(self.text()))

        # bs waits at "Press <enter> to exit..." after shutdown.
        try:
            self.process.communicate(b"\n", timeout=30)
        except subprocess.TimeoutExpired:
            self.process.kill()
            raise Failure("{}: did not exit after shutdown".format(self.name))

    def kill(self):
        """SIGKILL bs, leaving its store flush locked."""
        os.kill(self.pid(), signal.SIGKILL)
        self.process.communicate(timeout=60)

    def wait_kill(self, timeout=GDB_SECONDS):
        """Wait for an armed kill, returning the backtrace frames."""
        try:
            self.process.communicate(timeout=timeout)
        except subprocess.TimeoutExpired:
            os.kill(self.pid(), signal.SIGKILL)
            self.process.communicate(timeout=60)
            raise Failure("{}: kill point not reached".format(self.name))

        text = self.text()
        check("FT-KILLED" in text, self.name, "not killed at kill point:\n" +
            tail(text))
        frames = [line for line in text.splitlines() if line.startswith("#")]
        say("  killed in", *(frame.split(" in ")[-1][:100]
            for frame in frames[:3]))
        return frames

    def line(self, pattern, since=0):
        """The first run log line matching the pattern, or None."""
        return next((line for line in self.text()[since:].splitlines()
            if re.search(pattern, line)), None)

    def wait_text(self, pattern, timeout, since=0):
        """Wait for the pattern in the run log, True if it appears."""
        end = time.time() + timeout
        while time.time() < end:
            if re.search(pattern, self.text()[since:]):
                return True
            if not self.running():
                return bool(re.search(pattern, self.text()[since:]))
            time.sleep(POLL_SECONDS)
        return False


def tail(text, lines=40):
    kept = [line for line in text.splitlines()
        if "_file(" not in line and "_table(" not in line]
    return "\n".join("    " + line for line in kept[-lines:])


def faults(text):
    """Fault lines, less store failures reported as disk full."""
    full = set(DISK_FULL.findall(text))
    return [line for line in text.splitlines() if FAULTS.search(line) and
        not ("Failure storing" in line and line.split()[-1] in full)]

# ── transactions ────────────────────────────────────────────────────────────

def sha256d(data):
    """The bitcoin double sha256 hash."""
    return hashlib.sha256(hashlib.sha256(data).digest()).digest()


def varint(value):
    if value < 0xfd:
        return bytes([value])
    if value <= 0xffff:
        return b"\xfd" + struct.pack("<H", value)
    return b"\xfe" + struct.pack("<I", value)


def output(value, script=PAY):
    return struct.pack("<Q", value) + varint(len(script)) + script


def spend(coins, count, rate):
    """A tx spending coins to count equal outputs at rate (sat/vbyte)."""
    weight = 4 * (10 + 41 * len(coins) + 43 * count) + 2 + 3 * len(coins)
    fee = rate * ((weight + 3) // 4)
    value = (sum(coin[1] for coin in coins) - fee) // count
    check(value >= DUST, "workload coins too small")
    inputs = b"".join(point + b"\x00" + struct.pack("<I", 0xfffffffd)
        for point, _ in coins)
    outputs = b"".join(output(value) for _ in range(count))
    body = (varint(len(coins)) + inputs + varint(count) + outputs)
    locktime = struct.pack("<I", 0)
    version = struct.pack("<I", 2)
    txid = sha256d(version + body + locktime)
    witness = b"".join(b"\x01\x01" + OP_TRUE for _ in coins)
    raw = version + b"\x00\x01" + body + witness + locktime
    return {"raw": raw, "txid": txid, "outputs": [(txid +
        struct.pack("<I", index), value) for index in range(count)]}


def workload(rng, coins, count, conflicts=True):
    """Txs of mixed shape over coins, in waves (parents before children).

    Independent spends, chains, trees (with a child of two parents), and
    conflicting pairs (the second at a higher fee, delivered later).
    """
    waves = [[], [], [], [], [], []]
    pairs = []
    total = 0
    while total < count and coins:
        shape = rng.choice(["single", "chain", "tree", "conflict"]
            if conflicts else ["single", "chain", "tree"])
        coin = coins.pop()
        rate = rng.randint(2, 40)
        if shape == "single":
            waves[0].append(spend([coin], rng.randint(1, 2), rate))
            total += 1
        elif shape == "chain":
            length = rng.randint(2, len(waves))
            for depth in range(length):
                tx = spend([coin], 1, rng.randint(2, 40))
                waves[depth].append(tx)
                coin = tx["outputs"][0]
            total += length
        elif shape == "tree":
            parent = spend([coin], rng.randint(2, 4), rate)
            waves[0].append(parent)
            children = [spend([out], 1, rng.randint(2, 40))
                for out in parent["outputs"]]
            waves[1].extend(children)
            waves[2].append(spend([children[0]["outputs"][0],
                children[1]["outputs"][0]], 1, rng.randint(2, 40)))
            total += len(children) + 2
        else:
            first = spend([coin], 1, rate)
            second = spend([coin], 2, rate * 3 + 5)
            waves[0].append(first)
            waves[1].append(second)
            pairs.append((first["txid"], second["txid"]))
            total += 2
    return {"waves": [wave for wave in waves if wave], "pairs": pairs,
        "count": total}


def deliver(node, load, stop=None):
    """Send the workload by sendrawtransaction, returning accepted txids."""
    accepted = set()
    rejected = []

    def send(tx):
        if stop is not None and stop.is_set():
            return
        try:
            node.rpc("sendrawtransaction", tx["raw"].hex(), timeout=60)
            accepted.add(tx["txid"])
        except Exception as error:
            rejected.append((tx["txid"], str(error)))

    with concurrent.futures.ThreadPoolExecutor(DELIVERY_THREADS) as pool:
        for wave in load["waves"]:
            list(pool.map(send, wave))
    return accepted, rejected


def expected_pool(load, accepted, rejected):
    """The pool count of a delivery: one of each conflict, all others."""
    conflicting = set(txid for pair in load["pairs"] for txid in pair)
    unexpected = [item for item in rejected if item[0] not in conflicting]
    check(not unexpected, "rejected:", unexpected[:3])
    both = sum(1 for first, second in load["pairs"]
        if first in accepted and second in accepted)
    return len(accepted) - both

# ── blocks ──────────────────────────────────────────────────────────────────

def script_number(value):
    """A bip34 minimal push of the height."""
    if 1 <= value <= 16:
        return bytes([0x50 + value])

    data = b""
    while value:
        data += bytes([value & 0xff])
        value >>= 8
    if data[-1] & 0x80:
        data += b"\x00"

    return bytes([len(data)]) + data


def coinbase(height, value, commitment=None):
    """A coinbase of value to P2WSH(OP_TRUE), by bip34 and bip54 rules."""
    script = script_number(height) + b"\x04" + struct.pack("<I", height)
    outputs = [output(value)]
    if commitment is not None:
        outputs.append(output(0, commitment))
    body = (b"\x01" + b"\x00" * 32 + struct.pack("<I", 0xffffffff) +
        varint(len(script)) + script + struct.pack("<I", 0xfffffffe) +
        varint(len(outputs)) + b"".join(outputs))
    version = struct.pack("<I", 1)
    locktime = struct.pack("<I", height - 1)
    txid = sha256d(version + body + locktime)
    if commitment is None:
        return txid, version + body + locktime

    reserved = b"\x01\x20" + b"\x00" * 32
    return txid, version + b"\x00\x01" + body + reserved + locktime


def merkle(hashes):
    while len(hashes) > 1:
        if len(hashes) % 2:
            hashes.append(hashes[-1])
        hashes = [sha256d(hashes[index] + hashes[index + 1])
            for index in range(0, len(hashes), 2)]
    return hashes[0]


def commitment(wtxids):
    """The bip141 commitment script over wtxids (less the coinbase)."""
    root = merkle([b"\x00" * 32] + list(wtxids))
    return bytes.fromhex("6a24aa21a9ed") + sha256d(root + b"\x00" * 32)


def solve(version, previous, txids, timestamp, bits, txs):
    """A serialized block of the txs, solved at the target of bits."""
    target = (bits & 0xffffff) << (8 * ((bits >> 24) - 3))
    prefix = (struct.pack("<I", version) + previous + merkle(list(txids)) +
        struct.pack("<II", timestamp, bits))
    for nonce in range(1 << 32):
        header = prefix + struct.pack("<I", nonce)
        digest = sha256d(header)
        if int.from_bytes(digest, "little") <= target:
            return digest, header + varint(len(txs)) + b"".join(txs)

    raise RuntimeError("no regtest solution")


def subsidy(height):
    return (50 * 100000000) >> (height // REGTEST_SUBSIDY_INTERVAL)


def build(previous, height, timestamp, txs=()):
    """A block over previous of the txs ({raw, txid}), with commitment."""
    wtxids = [sha256d(tx["raw"]) for tx in txs]
    script = commitment(wtxids) if txs else None
    cbid, cb = coinbase(height, subsidy(height), script)
    return cbid, solve(0x20000000, previous, [cbid] + [tx["txid"]
        for tx in txs], timestamp, REGTEST_BITS, [cb] + [tx["raw"]
        for tx in txs])


def from_template(template):
    """A block of the template, its coinbase paying the template value."""
    txs = [bytes.fromhex(tx["data"]) for tx in template["transactions"]]
    txids = [bytes.fromhex(tx["txid"])[::-1]
        for tx in template["transactions"]]
    script = template.get("default_witness_commitment")
    script = bytes.fromhex(script) if script and txs else None
    height = template["height"]
    cbid, cb = coinbase(height, template["coinbasevalue"], script)
    previous = bytes.fromhex(template["previousblockhash"])[::-1]
    _, block = solve(template["version"], previous, [cbid] + txids,
        template["curtime"], int(template["bits"], 16), [cb] + txs)
    return height, cbid, block

# ── harness ─────────────────────────────────────────────────────────────────

class Harness:
    """The peer and subject nodes, the disk and the spendable coins."""

    def __init__(self, bs, root, disk, txs, seed):
        self.disk = disk
        self.txs = txs
        self.seed = seed
        self.filler = os.path.join(disk, "filler") if disk else None
        self.coinbases = []
        self.coins = []
        self.clock = 0
        peer = os.path.join(root, "peer")
        subject = os.path.join(disk or root, "subject")
        os.makedirs(peer)
        os.makedirs(subject)
        self.peer = Node(bs, peer, "peer", PEER, PEERING, False)
        self.subject = Node(bs, subject, "subject", SUBJECT, SUBJECTING,
            True)

    # chain

    def top(self, node):
        return node.rpc("getblockcount")

    def submit(self, node, block):
        return node.rpc("submitblock", block.hex(), timeout=300)

    def timestamp(self):
        """A block time above all prior (so above median time past)."""
        self.clock = max(self.clock + 1, int(time.time()))
        return self.clock

    def mine_peer(self, count):
        """Mine coinbase-only blocks to the peer."""
        previous = bytes.fromhex(self.peer.rpc("getbestblockhash"))[::-1]
        height = self.top(self.peer)
        for index in range(1, count + 1):
            cbid, (previous, block) = build(previous, height + index,
                self.timestamp())
            result = self.submit(self.peer, block)
            check(result is None, "peer refused block", height + index,
                result)
            self.coinbases.append((cbid, height + index))

    def mine_txs(self, txs):
        """Mine blocks of the txs (topologically ordered) to the peer."""
        previous = bytes.fromhex(self.peer.rpc("getbestblockhash"))[::-1]
        height = self.top(self.peer)
        for start in range(0, len(txs), 2000):
            height += 1
            cbid, (previous, block) = build(previous, height,
                self.timestamp(), txs[start:start + 2000])
            result = self.submit(self.peer, block)
            check(result is None, "peer refused block", height, result)
            self.coinbases.append((cbid, height))

    def synced(self, timeout=SYNC_SECONDS):
        """Wait for the subject to reach the peer's top."""
        target = self.top(self.peer)
        end = time.time() + timeout
        while time.time() < end:
            check(self.subject.running(), "subject exited:\n" +
                tail(self.subject.text()))
            try:
                if self.top(self.subject) >= target:
                    return target
            except Exception:
                pass
            time.sleep(POLL_SECONDS)
        raise Failure("subject not synced to {}".format(target))

    def pool(self):
        return self.subject.rpc("getmempoolinfo")["size"]

    def pooled(self, expected, timeout=60):
        """Wait for the pool count to reach expected, True if it does."""
        end = time.time() + timeout
        while self.pool() != expected:
            if time.time() > end:
                return False
            time.sleep(POLL_SECONDS)
        return True

    def template(self, timeout=120):
        end = time.time() + timeout
        while True:
            try:
                return self.subject.rpc("getblocktemplate", {"rules": RULES})
            except RpcError:
                if time.time() > end:
                    raise
                time.sleep(1)

    def drain(self, blocks=50):
        """Mine the subject's templates until its pool is empty.

        Every block must be accepted by the subject, then by the peer.
        """
        for _ in range(blocks):
            if self.pool() == 0:
                break
            template = self.template()
            height, cbid, block = from_template(template)
            self.clock = max(self.clock, template["curtime"])
            result = self.submit(self.subject, block)
            check(result is None, "subject refused own template block",
                height, result)
            result = self.submit(self.peer, block)
            check(result is None or result.startswith("duplicate"),
                "peer refused block", height, result)
            self.coinbases.append((cbid, height))
            self.synced()
        check(self.pool() == 0, "pool not drained:", self.pool())

    def drain_unchecked(self):
        """Mine the subject's templates while it may be killed."""
        try:
            for _ in range(50):
                template = self.template(30)
                height, cbid, block = from_template(template)
                self.clock = max(self.clock, template["curtime"])
                self.submit(self.subject, block)
                self.submit(self.peer, block)
                self.coinbases.append((cbid, height))
        except Exception:
            pass

    # coins

    def take(self, count):
        """Spendable coins, funded from mature coinbases as required."""
        if len(self.coins) < count:
            self.fund(count - len(self.coins))
        taken, self.coins = self.coins[:count], self.coins[count:]
        return taken

    def fund(self, count):
        top = self.top(self.subject)
        mature = [item for item in self.coinbases
            if top + 1 - item[1] >= COINBASE_MATURITY]
        needed = (count + FAN_OUT - 1) // FAN_OUT
        if len(mature) < needed:
            self.mine_peer(needed - len(mature) + COINBASE_MATURITY)
            self.synced()
            return self.fund(count)

        funding = []
        for cbid, height in mature[:needed]:
            self.coinbases.remove((cbid, height))
            point = cbid + struct.pack("<I", 0)
            funding.append(spend([(point, subsidy(height))], FAN_OUT, 2))
        accepted, rejected = deliver(self.subject, {"waves": [funding]})
        check(not rejected, "funding rejected:", rejected[:3])
        self.drain()
        for tx in funding:
            self.coins.extend(tx["outputs"])

    def load(self, offset, scale=1, conflicts=True):
        rng = random.Random(self.seed + offset)
        count = self.txs * scale
        coins = self.take(count)
        load = workload(rng, coins, count, conflicts)
        self.coins.extend(coins)
        return load

    # disk

    def free(self):
        stat = os.statvfs(self.disk)
        return stat.f_bavail * stat.f_frsize

    def fill(self, leave):
        """Allocate a filler file leaving leave bytes free."""
        self.unfill()
        size = self.free() - leave
        if size > 0:
            descriptor = os.open(self.filler, os.O_CREAT | os.O_WRONLY)
            try:
                os.posix_fallocate(descriptor, 0, size)
            finally:
                os.close(descriptor)

    def unfill(self):
        if self.filler and os.path.exists(self.filler):
            os.remove(self.filler)

    # checks

    def health(self, offset):
        """Pool a workload exactly, then confirm it by template blocks."""
        load = self.load(offset)
        accepted, rejected = deliver(self.subject, load)
        expected = expected_pool(load, accepted, rejected)
        check(self.pooled(expected), "pool", self.pool(), "expected",
            expected)
        self.drain()
        return load["count"]

    def hold(self, offset):
        """Pool a workload and leave it unconfirmed."""
        load = self.load(offset)
        accepted, rejected = deliver(self.subject, load)
        expected = expected_pool(load, accepted, rejected)
        check(self.pooled(expected), "held pool", self.pool(), "expected",
            expected)
        return expected

    def recover(self, restore, offset):
        """Restart if down, then the recovery checks of every case."""
        if not self.subject.running():
            self.subject.launch()

        text = self.subject.text()
        restored = bool(RESTORED.search(text))
        check(restored == restore, "restored", restored, "expected", restore)
        check(not faults(text), "faults:", faults(text)[:3])
        height = self.synced()
        check(self.pool() == 0, "pool not empty after recovery:", self.pool())
        count = self.health(offset)
        held = self.hold(offset + 1)
        self.subject.close()
        self.subject.launch()
        check(self.pool() == held, "pool", held, "not retained across close:",
            self.pool())
        self.drain()
        check(not faults(self.subject.text()), "faults after reopen:",
            faults(self.subject.text())[:3])
        say("  restored {}, synced at {}, confirmed {} txs, retained {} at {}"
            .format(restored, height, count, held, self.top(self.subject)))

# ── cases ───────────────────────────────────────────────────────────────────

def kill_admit(harness, offset):
    """SIGKILL while the pool admits a workload."""
    load = harness.load(offset)
    stop = threading.Event()
    thread = threading.Thread(target=deliver, args=(harness.subject, load,
        stop), daemon=True)
    thread.start()
    end = time.time() + 300
    while harness.pool() < load["count"] // 3:
        check(time.time() < end, "workload not admitted")
        time.sleep(0.1)
    harness.subject.kill()
    stop.set()
    thread.join(120)
    return True


def kill_compact(harness, offset):
    """Kill in pool compaction, as confirmation leaves rows dead."""
    harness.hold(offset)
    harness.subject.arm("move_pool")
    threading.Thread(target=harness.drain_unchecked, daemon=True).start()
    harness.subject.wait_kill()
    return True


def kill_snapshot(harness, offset):
    """Kill in a live snapshot, between its renames."""
    harness.hold(offset)
    harness.subject.arm("rename_ex", 1)
    harness.subject.console("b")
    harness.subject.wait_kill()
    return True


def kill_restored(harness, offset, name):
    """Kill, then kill again in the restore of the next start."""
    harness.hold(offset)
    harness.subject.kill()
    harness.subject.launch((name, 0))
    frames = harness.subject.wait_kill()
    check(any("restore" in frame for frame in frames), "not in restore")
    return True


def kill_restore(harness, offset):
    """Kill in restore, as it loads the envelope."""
    return kill_restored(harness, offset, "load_envelope")


def kill_open(harness, offset):
    """Kill in restore, between pool head creation and table load."""
    return kill_restored(harness, offset, "open_load")


def kill_trim(harness, offset):
    """Kill in the snapshot of trim, at the first settled block of a run."""
    harness.hold(offset)
    harness.subject.close()
    harness.subject.launch(("rename_ex", 1))
    harness.subject.wait_rpc()
    harness.mine_peer(1)
    frames = harness.subject.wait_kill()
    check(any("trim" in frame for frame in frames), "not in trim")
    return True


def disk_full(harness, mark, action):
    """Fill the disk, act, and expect disk full, then resume once freed."""
    harness.fill(HEADROOM + MARGIN)
    try:
        action()
        full = harness.subject.wait_text(r"Disk full", 300, mark)
        bad = faults(harness.subject.text()[mark:])
        time.sleep(5)
    finally:
        harness.unfill()
    check(full, "disk full not reached")
    check(not bad, "faulted on disk full:", bad[:3])
    check(harness.subject.wait_text(r"Resuming network", 300, mark),
        "network not resumed after space freed")
    say("  " + harness.subject.line(r"Disk full", mark))


def df_admit(harness, offset):
    """Disk full while the pool admits a workload."""
    load = harness.load(offset)
    mark = len(harness.subject.text())
    stop = threading.Event()
    thread = threading.Thread(target=deliver, args=(harness.subject, load,
        stop), daemon=True)
    disk_full(harness, mark, thread.start)
    stop.set()
    thread.join(300)
    harness.drain()
    return False


def df_archive(harness, offset):
    """Disk full while archiving blocks of txs the subject has not seen."""
    load = harness.load(offset, 3, False)
    txs = [tx for wave in load["waves"] for tx in wave]
    mark = len(harness.subject.text())
    disk_full(harness, mark, lambda: harness.mine_txs(txs))
    harness.synced()
    return False


def df_snapshot(harness, offset):
    """Disk full in a live snapshot, then a snapshot once freed."""
    harness.hold(offset)
    mark = len(harness.subject.text())
    harness.fill(COPY_SPACE)
    try:
        harness.subject.console("b")
        failed = harness.subject.wait_text(r"Snapshot failed", 300, mark)
        bad = faults(harness.subject.text()[mark:])
        time.sleep(3)
    finally:
        harness.unfill()
    check(failed, "snapshot did not fail on a full disk")
    say("  " + harness.subject.line(r"Snapshot failed", mark))
    check(not bad, "faulted on snapshot:", bad[:3])
    mark = len(harness.subject.text())
    harness.subject.console("b")
    check(harness.subject.wait_text(r"Snapshot complete", 300, mark),
        "snapshot failed once freed")
    harness.drain()
    return False

# ── run ─────────────────────────────────────────────────────────────────────

def run(harness, name, offset):
    """Run a case and its recovery checks, True if all pass."""
    say("{}: running".format(name))
    begin = time.time()
    try:
        restore = globals()[name](harness, offset)
        harness.recover(restore, offset + 2)
    except Exception as error:
        say("{}: failed: {}".format(name, error))
        harness.unfill()
        if harness.subject.running():
            say(tail(harness.subject.text()))
        return False

    say("{}: passed in {}s".format(name, int(time.time() - begin)))
    return True


def mount(path, size):
    os.makedirs(path)
    subprocess.run(["sudo", "-n", "mount", "-t", "tmpfs", "-o",
        "size={},mode=1777".format(size), "tmpfs", path], check=True)


def unmount(path):
    subprocess.run(["sudo", "-n", "umount", path])


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[1])
    parser.add_argument("bs", help="bs executable")
    parser.add_argument("cases", nargs="*", default=CASES,
        help="cases to run, of: " + ", ".join(CASES))
    parser.add_argument("--txs", type=int, default=1500,
        help="transactions per workload")
    parser.add_argument("--seed", type=int, default=1, help="workload seed")
    parser.add_argument("--disk", help="mounted directory for the subject "
        "store (else a tmpfs mounted by sudo)")
    parser.add_argument("--disk-size", default=DISK_SIZE,
        help="size of the mounted tmpfs")
    parser.add_argument("--skip-disk-full", action="store_true",
        help="skip the disk full cases (no mount)")
    options = parser.parse_args()

    if not sys.platform.startswith("linux"):
        sys.exit("Linux only.")
    if shutil.which("gdb") is None:
        sys.exit("Requires gdb.")
    unknown = [name for name in options.cases if name not in CASES]
    if unknown:
        sys.exit("Unknown cases: {}".format(", ".join(unknown)))

    cases = [name for name in options.cases if not
        (options.skip_disk_full and name.startswith("df_"))]
    root = tempfile.mkdtemp(prefix="bs-faults-")
    disk = options.disk
    mounted = None
    if disk is None and not options.skip_disk_full:
        mounted = disk = os.path.join(root, "disk")
        mount(mounted, options.disk_size)

    failed = []
    harness = None
    try:
        harness = Harness(os.path.abspath(options.bs), root, disk,
            options.txs, options.seed)
        harness.peer.launch()
        harness.mine_peer(COINBASE_MATURITY + 10)
        harness.subject.launch()
        harness.synced()
        say("setup: synced at", harness.top(harness.subject))
        harness.recover(False, 0)
        say("setup: healthy")
        for index, name in enumerate(cases):
            if not run(harness, name, 10 * (index + 1)):
                failed.append(name)
    except Exception as error:
        say("setup: failed: {}".format(error))
        failed.append("setup")
    finally:
        if harness is not None:
            harness.unfill()
            for node in (harness.subject, harness.peer):
                try:
                    node.close()
                except Exception as error:
                    say("{}: {}".format(node.name, error))
                    if node.running():
                        node.process.kill()
        if failed and harness is not None:
            shutil.copy(harness.subject.log, os.path.join(root,
                "subject.stdout"))
        if mounted:
            unmount(mounted)
        if not failed:
            shutil.rmtree(root, ignore_errors=True)

    if failed:
        sys.exit("Failed: {} (logs in {})".format(", ".join(failed), root))

    print("All fault cases passed.")


if __name__ == "__main__":
    main()
