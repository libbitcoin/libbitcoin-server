# Post-quantum signet kit

Scripts that run a private signed signet with the post-quantum forks active:
P2MR (BIP 360), leaf version 0xc2 and PANIC, with SHRINCS and P-521 schnorr
signatures.
One `bs` node signs the blocks, a CPU miner keeps them coming, and a set of
bots creates transactions of every output type in every block.

```
 miner.py ──stratum v1 :38880──┐
                               ▼
 bots (bot.py, bx) ──native──▶ bs node ◀── browsers: explorer and web miner
                    :38180     signs       (:38180), stratum (:38880, :38980),
                               blocks      admin (:38080); p2p :38333
```

## Requirements

- `bs` and `bx` built from master (libbitcoin-server and libbitcoin-explorer).
- python3 (3.10 or later, standard library only).

## Files

| File | Purpose |
|---|---|
| `setup.py` | creates the signet root: challenge key, miner key, `node.cfg`, `bx.cfg` |
| `node.cfg.in` | template of the node configuration |
| `miner.py` | stratum v1 CPU miner for a signed signet |
| `lib.py` | shared functions: output scripts and witnesses of each type |
| `fund.py` | creates bots and funds them from one matured block reward |
| `bot.py` | one bot: holds a coin and spends it to itself once per block |
| `start_bots.py` | funds the bots once the first reward matures, then runs them |

## Setup

```sh
./setup.py ~/pqsignet/node <host>     # prints the miner address
```

`setup.py` needs `bx` in `PATH` (or named by `BX`) and refuses to overwrite an
existing root. The secrets are in `<root>/keys` and in `node.cfg` (the signing
key as WIF). `bx.cfg` is the configuration the bots pass to `bx`.

## Run

Each of the three runs until stopped, so start each in its own terminal or
tmux session.

```sh
cd ~/pqsignet/node && bs -c node.cfg

./miner.py --address "$(cat ~/pqsignet/node/keys/miner.address)" \
    --interval 0 --workers 4

BX=$(command -v bx) CFG=~/pqsignet/node/bx.cfg \
    ./start_bots.py ~/pqsignet/node ~/pqsignet/bots 12
```

- `--interval 0` mines without pause; `--interval 60` mines one block, then
  idles until 60 seconds have passed.
- `start_bots.py` waits for height 102, funds the bots from the reward of
  block 1, then steps every bot once after each new block.
- The web miner is at `http://<host>:38180/v1/miner`.

## The chain

- The standard signet genesis block with an own challenge
  (`[<public key>] checksig`), so the network is separate from the public
  signet. The node names its network by its genesis block, so the genesis is
  kept.
- The node holds the challenge key and signs every stratum job. A miner
  searches the nonce only.
- The four forks are set in `[forks]` and activated by
  `bip9_bit4_start = 4294967295`.
- Blocks target 60 seconds and the difficulty retargets every 60 blocks, by at
  most a factor of four. It starts at the signet minimum.
- The node has no seeds (`[outbound] connections = 0`). Another node joins
  with the same `[bitcoin]` and `[forks]` settings and a `[manual]` peer.
- The admin pages are bound to all interfaces without a login.

## The bots

Each bot holds one coin and pays it to itself, with the next output type of
this cycle:

```
wpkh → panic-stateful → taproot → panic-stateless → p521 → wpkh
```

| Type | Output | Spend |
|---|---|---|
| `wpkh` | P2WPKH | ECDSA signature |
| `taproot` | P2TR, key path | Schnorr signature |
| `panic-*` | P2MR, leaf `[<shrincs key>] checksig`, leaf version `0xc2` | SHRINCS signature and hash type |
| `p521` | P2MR, leaf `[<p521 key>] checksig`, leaf version `0xc2` | P-521 schnorr signature and hash type |

A stateless SHRINCS signature is 5778 bytes. A stateful one (unbalanced tree
of depth 32) is 549 bytes for the first signature of a key, growing by 16 or
17 with each one after it, to 1048. A stateful
count must never be used twice, so a bot records the count before it signs and
takes a new key after 32 signatures. A P-521 schnorr signature is 133 bytes.

The bots start at different types, so every block carries every type. The
state of a bot is the file `<bots dir>/bot-NNN/state`.

## Stopping

The coin of a bot is usually unconfirmed. Stop in this order, so that no bot
is left with a coin the node no longer has:

1. Stop the bots between two rounds (after the last bot has spent).
2. Wait for one more block, which confirms their transactions.
3. Stop the miner, then the node (SIGINT, then Enter at its prompt).
