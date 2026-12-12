#!/bin/bash
# Traffic bot: holds one coin and pays it to itself once per block, cycling
# the output type through KINDS (lib.sh), so every type is created and spent.
#   bot.sh new <dir>            create the keys, print the funding script
#   bot.sh fund <dir> <txid> <index> <value>   record the funding coin (wpkh)
#   bot.sh run <dir>...         loop: one spend of each bot after each new block
#   bot.sh step <dir>           one spend
# Environment: BX (bx binary), CFG (bx.cfg).
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
# shellcheck source=lib.sh
. "$HERE/lib.sh"

COMMAND=${1:?usage: bot.sh new|fund|run|step <dir> ...}
DIR=${2:?usage: bot.sh $COMMAND <dir>}
STATE=$DIR/state

# The state is one file of shell assignments, replaced atomically.
save() {
    cat > "$STATE.new" <<EOF
EC=$EC
SHRINCS=$SHRINCS
COUNT=$COUNT
TXID=$TXID
INDEX=$INDEX
VALUE=$VALUE
KIND=$KIND
COIN_SHRINCS=$COIN_SHRINCS
SPENDS=$SPENDS
EOF
    mv "$STATE.new" "$STATE"
}

# next_kind <kind>: the kind that follows in the cycle.
next_kind() {
    local i
    for i in "${!KINDS[@]}"; do
        [ "${KINDS[$i]}" = "$1" ] || continue
        echo "${KINDS[$(( (i + 1) % ${#KINDS[@]} ))]}"
    done
}

step() {
    # shellcheck source=/dev/null
    . "$STATE"
    [ -n "$TXID" ] || { echo "$DIR: not funded" >&2; return 1; }

    # A stateful signature consumes a count, recorded before it is signed.
    local count=$COUNT kind=$KIND coin=$COIN_SHRINCS
    case $kind in *-stateful) COUNT=$((COUNT + 1)); save ;; esac

    # An exhausted stateful key is replaced for the outputs that follow.
    if [ "$COUNT" -ge "$DEPTH" ]; then
        SHRINCS=$(random 48)
        COUNT=0
    fi

    local next value tx signed result
    next=$(next_kind "$kind")
    value=$((VALUE - FEE))
    tx=$(bx tx-encode --version 2 --input "$TXID:$INDEX" \
        --output "$(script "$next" "$EC" "$SHRINCS"):$value")
    signed=$(bx input-set --witness \
        "$(witness "$kind" "$EC" "$coin" "$count" "$VALUE" "$tx")" "" "$tx")

    if ! result=$(bx send-tx "$signed" 2>&1); then
        echo "$(date +%T) $DIR $kind -> $next rejected: $result" >&2
        save
        return 1
    fi

    TXID=$(bx tx-decode "$tx" | bx get-hash)
    INDEX=0 VALUE=$value KIND=$next COIN_SHRINCS=$SHRINCS
    SPENDS=$((SPENDS + 1))
    save
    echo "$(date +%T) $DIR $kind -> $next $TXID"
}

case $COMMAND in
    new)
        mkdir -p "$DIR"
        [ -e "$STATE" ] && { echo "$STATE exists" >&2; exit 1; }
        EC=$(random 32 | bx ec-new)
        SHRINCS=$(random 48)
        COUNT=0 TXID='' INDEX=0 VALUE=0 KIND=wpkh COIN_SHRINCS=$SHRINCS SPENDS=0
        save
        chmod 600 "$STATE"
        script wpkh "$EC" "$SHRINCS"
        ;;
    fund)
        . "$STATE"
        TXID=$3 INDEX=$4 VALUE=$5 KIND=wpkh
        save
        ;;
    step)
        step
        ;;
    run)
        last=$(height)
        while true; do
            top=$(height) || { sleep 5; continue; }
            if [ "$top" != "$last" ]; then
                last=$top
                for DIR in "${@:2}"; do
                    STATE=$DIR/state
                    step || true
                done
            fi
            sleep 2
        done
        ;;
    *)
        echo "unknown command $COMMAND" >&2
        exit 1
        ;;
esac
