# Shared by fund.sh and bot.sh. Needs BX (the bx binary) and CFG (bx.cfg).

# The leaves of an unbalanced stateful SHRINCS tree, one signature each.
DEPTH=32

# The fee of each transaction, above 1 sat/vbyte for the largest witness.
FEE=3000

# The output types a bot cycles through.
KINDS=(wpkh panic-stateful hashcover-stateful taproot panic-stateless
    hashcover-stateless)

bx() { "$BX" "$1" -c "$CFG" "${@:2}"; }

random() { od -An -N"$1" -tx1 /dev/urandom | tr -d ' \n'; }

height() { bx fetch-top | sed -E 's/.*"height":([0-9]+).*/\1/'; }

# depth_option <kind>: the stateful tree option of a kind, or nothing.
depth_option() {
    case $1 in *-stateful) echo "--depth $DEPTH" ;; esac
}

# leaf_version <kind>: 0xc2 (CHECKSIGMUX) or 0xc0 (tapscript).
leaf_version() {
    case $1 in panic-*) echo 194 ;; *) echo 192 ;; esac
}

# leaf <kind> <shrincs secret>: the script tree leaf of a P2MR kind.
leaf() {
    local key
    # shellcheck disable=SC2046
    key=$(bx shrincs-public $(depth_option "$1") "$2")
    case $1 in
        panic-*) echo "[03$key] checksig" ;;
        hashcover-*) echo "[$key] checkshrincs" ;;
    esac
}

# script <kind> <ec secret> <shrincs secret>: the output script of a kind.
script() {
    case $1 in
        wpkh)
            bx ec-to-public "$2" | bx ec-to-witness | bx witness-to-script ;;
        taproot)
            bx ec-to-public "$2" | bx ec-to-taproot | bx witness-to-script ;;
        *)
            leaf "$1" "$3" | bx taproot-root -v "$(leaf_version "$1")" |
                bx p2mr-address | bx witness-to-script ;;
    esac
}

# witness <kind> <ec secret> <shrincs secret> <count> <value> <tx>:
# the witness of input 0 of the single input transaction that spends a kind.
witness() {
    local kind=$1 ec=$2 shrincs=$3 count=$4 value=$5 tx=$6
    local previous public hash text signature
    previous=$(script "$kind" "$ec" "$shrincs")
    case $kind in
        wpkh)
            public=$(bx ec-to-public "$ec")
            hash=${previous#*[}
            text="dup hash160 [${hash%]}] equalverify checksig"
            signature=$(bx input-sign --segwit --value "$value" "$ec" \
                "$text" "$tx")
            echo "[$signature] [$public]" ;;
        taproot)
            signature=$(bx input-sign --taproot \
                --prevout "$previous:$value" "$ec" "" "$tx")
            echo "[$signature]" ;;
        *)
            text=$(leaf "$kind" "$shrincs")
            local options=(--prevout "$previous:$value")
            case $kind in hashcover-*) options+=(--tapscript) ;; esac
            case $kind in *-stateful)
                options+=(--depth "$DEPTH" --count "$count") ;; esac
            signature=$(bx shrincs-sign "${options[@]}" "$shrincs" "$text" \
                "$tx")
            echo "[$signature] [$(bx script-encode "$text")]" \
                "[$(bx p2mr-control -v "$(leaf_version "$kind")")]" ;;
    esac
}
