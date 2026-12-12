#!/bin/bash
# Create bots and fund them from one matured block reward of the miner key.
#   fund.sh <root> <bots dir> <count> [satoshi each]
# <root> is the signet root made by setup.sh. Each run spends the reward of
# the next unused height, recorded in <root>/keys/funded.
# Environment: BX (bx binary), CFG (bx.cfg).
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
# shellcheck source=lib.sh
. "$HERE/lib.sh"

ROOT=${1:?usage: fund.sh <root> <bots dir> <count> [satoshi each]}
BOTS=${2:?missing bots dir}
COUNT=${3:?missing count}
EACH=${4:-100000000}
MATURITY=100

source=$(( $(cat "$ROOT/keys/funded" 2>/dev/null || echo 0) + 1 ))
top=$(height)
if [ $((source + MATURITY)) -gt "$top" ]; then
    echo "the reward of height $source matures at $((source + MATURITY))," \
        "top is $top" >&2
    exit 1
fi

miner=$(cat "$ROOT/keys/miner.secret")
reward=$(bx fetch-block-tx --height "$source" 0)
txid=$(echo "$reward" | bx get-hash)
value=$(echo "$reward" | sed -E 's/.*"outputs":\[\{"value":([0-9]+).*/\1/')

outputs=()
dirs=()
mkdir -p "$BOTS"
existing=$(find "$BOTS" -maxdepth 1 -name 'bot-*' | wc -l)
for i in $(seq 1 "$COUNT"); do
    dir=$BOTS/bot-$(printf '%03d' $((existing + i)))
    outputs+=(--output "$("$HERE/bot.sh" new "$dir"):$EACH")
    dirs+=("$dir")
done

change=$((value - COUNT * EACH - FEE))
outputs+=(--output "$(script wpkh "$miner" ''):$change")

tx=$(bx tx-encode --version 2 --input "$txid:0" "${outputs[@]}")
signed=$(bx input-set --witness \
    "$(witness wpkh "$miner" '' 0 "$value" "$tx")" "" "$tx")
bx send-tx "$signed"
echo "$source" > "$ROOT/keys/funded"

# Each bot starts at a different kind, so every block carries every kind.
funding=$(bx tx-decode "$tx" | bx get-hash)
for i in "${!dirs[@]}"; do
    "$HERE/bot.sh" fund "${dirs[$i]}" "$funding" "$i" "$EACH"
    for _ in $(seq 1 $(( (existing + i) % ${#KINDS[@]} ))); do
        "$HERE/bot.sh" step "${dirs[$i]}"
    done
done
echo "funded $COUNT bots with $funding (reward of height $source)"
