#!/bin/bash
# Create the signet root: challenge key, miner key and node.cfg.
#   setup.sh <root> [host]
# Needs bx in PATH. Refuses to overwrite a root.
set -euo pipefail

ROOT=${1:?usage: setup.sh <root> [host]}
HOST=${2:-$(hostname -f)}
HERE=$(cd "$(dirname "$0")" && pwd)

[ -e "$ROOT/node.cfg" ] && { echo "$ROOT/node.cfg exists" >&2; exit 1; }
mkdir -p "$ROOT/keys"
chmod 700 "$ROOT/keys"
ROOT=$(cd "$ROOT" && pwd)

# The challenge key signs blocks, the miner key receives the block rewards.
for name in challenge miner; do
    od -An -N32 -tx1 /dev/urandom | tr -d ' \n' | bx ec-new > "$ROOT/keys/$name.secret"
    bx ec-to-public < "$ROOT/keys/$name.secret" > "$ROOT/keys/$name.public"
done
chmod 600 "$ROOT"/keys/*.secret

WIF=$(bx ec-to-wif -n signet < "$ROOT/keys/challenge.secret")
PUBLIC=$(cat "$ROOT/keys/challenge.public")
bx ec-to-witness -n signet < "$ROOT/keys/miner.public" > "$ROOT/keys/miner.address"

sed -e "s|@ROOT@|$ROOT|" -e "s|@PUBLIC@|$PUBLIC|" -e "s|@WIF@|$WIF|" \
    -e "s|@HOST@|$HOST|g" "$HERE/node.cfg.in" > "$ROOT/node.cfg"
chmod 600 "$ROOT/node.cfg"

echo "root:      $ROOT"
echo "challenge: [$PUBLIC] checksig"
echo "miner:     $(cat "$ROOT/keys/miner.address")"
echo "start:     bs -c $ROOT/node.cfg"
