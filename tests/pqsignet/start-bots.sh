#!/bin/bash
# Wait for the first block reward to mature, fund the bots once, run them.
#   start-bots.sh <root> <bots dir> <count>
# Environment: BX (bx binary), CFG (bx.cfg).
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
# shellcheck source=lib.sh
. "$HERE/lib.sh"

ROOT=${1:?usage: start-bots.sh <root> <bots dir> <count>}
BOTS=${2:?missing bots dir}
COUNT=${3:?missing count}

if ! ls -d "$BOTS"/bot-* > /dev/null 2>&1; then
    until top=$(height) && [ "$top" -ge 102 ]; do sleep 10; done
    "$HERE/fund.sh" "$ROOT" "$BOTS" "$COUNT"
fi

exec "$HERE/bot.sh" run "$BOTS"/bot-*
