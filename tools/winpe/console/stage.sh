#!/usr/bin/env bash
# Copy one WinPE image to /sources and verify it byte for byte.
# Usage: stage.sh <wim> <name on /sources>   Settings and order of the scripts: README.md
set -u
exec 2>&1
for v in NX_ALLOW_DIR NX_LIMIT_RATE; do  # before anything is changed: the restore needs three folders and enough speed
    [ -z "${!v:-}" ] || { echo "$v=${!v} is set, so nx-connect could refuse or cut short this test or its restore. Nothing was changed. If you may lift that limit, run: unset $v"; exit 1; }
done
: "${IOWA_ORIG:?set it to the folder with the original BCD, bl31.bin and bl33.bin}"
SRC=${1:-}; N=${2:-}; ORIG_BCD=$IOWA_ORIG/BCD

[ -n "$SRC" ] && [ -n "$N" ] || { echo "usage: stage.sh <wim> <name on /sources>"; exit 2; }
case "$N" in
    boot.wim|*/*|*..*) echo "refusing unsafe remote name: $N"; exit 2 ;;
esac
[ -f "$SRC" ] || { echo "missing WIM: $SRC"; exit 1; }
[ -f "$ORIG_BCD" ] || { echo "missing reference BCD: $ORIG_BCD"; exit 1; }

[ -n "${TMPDIR:-}" ] && [ ! -d "$TMPDIR" ] && unset TMPDIR
W=$(mktemp -d "${TMPDIR:-/tmp}/iowa-stage.XXXXXX") || { echo "cannot create temp dir"; exit 1; }
child=
trap 'rm -rf "$W"' EXIT
trap '[ -n "${child:-}" ] && kill -TERM "$child" 2>/dev/null && wait "$child" 2>/dev/null || true; echo "interrupted; partial /sources/$N may remain on SD — re-run stage.sh or perestore.sh $N"; exit 130' INT
trap '[ -n "${child:-}" ] && kill -TERM "$child" 2>/dev/null && wait "$child" 2>/dev/null || true; echo "terminated; partial /sources/$N may remain on SD — re-run stage.sh or perestore.sh $N"; exit 143' TERM

nx() { timeout "${lim:-60}" nx-connect "$@" & child=$!; wait "$child"; local rc=$?; child=; [ "$rc" = 0 ] || echo "nx-connect $1 failed ($rc) $(date +%T)" >&2; return "$rc"; }
# unlock gives up by itself after 25 s (nx-connect 0.3.3) or about 65 s (later). Do not cut it short.
wake() { for _ in $(seq 400); do nx status 2>/dev/null | grep -q '"connected":true' && { nx input HOME; sleep 2; lim=90 nx unlock --yes --wait; return 0; }; sleep 2; done; return 1; }
gone=0  # once waiting was in vain, do not wait again for every further file
awake() { [ "$gone" = 0 ] || return 1; nx status 2>/dev/null | grep -q '"connected":true' || wake || { gone=1; return 1; }; }
has_entry() {  # 0 = there, 1 = not there, 2 = unknown
    local out; out=$(nx ls "$1") || return 2
    python3 -IS -c 'import json,sys
try: names=[e["name"] for e in json.loads(sys.stdin.read())["entries"]]
except (ValueError,KeyError,TypeError): sys.exit(2)
sys.exit(0 if sys.argv[1] in names else 3)' "$2" <<<"$out"
    case $? in 0) return 0 ;; 3) return 1 ;; *) echo "unreadable listing of $1"; return 2 ;; esac
}

wake || { echo "never connected"; exit 1; }; echo "connected $(date +%T)"
nx screenshot "$W/s1.jpg" >/dev/null || true
nx ls /sources || { echo "cannot list /sources"; exit 1; }
nx ls /EFI/Microsoft/Boot || { echo "cannot list /EFI/Microsoft/Boot"; exit 1; }

bcd_ok=0
for try in 1 2 3 4; do
    awake || { echo "lost connection reading BCD"; exit 1; }
    rm -f "$W/bcd.sd"
    nx pull /EFI/Microsoft/Boot/BCD "$W/bcd.sd" && { bcd_ok=1; break; }
done
[ "$bcd_ok" = 1 ] || { echo "failed to pull /EFI/Microsoft/Boot/BCD"; exit 1; }
if cmp -s "$W/bcd.sd" "$ORIG_BCD"; then
    echo "SD BCD is the known original"
elif [ "${ALLOW_SWAPPED_BCD:-0}" = 1 ]; then
    echo "WARNING: SD BCD differs from original (allowed by ALLOW_SWAPPED_BCD=1)"
else
    echo "SD BCD does not match known original; run perestore.sh first"
    exit 1
fi

ok=0
for try in 1 2 3 4; do
    awake || { echo "lost connection"; break; }
    has_entry /sources "$N"; rc=$?
    if [ "$rc" = 2 ]; then echo "ls /sources failed"; continue; fi
    if [ "$rc" = 0 ]; then nx rm --yes "/sources/$N" || { echo "rm /sources/$N failed"; continue; }; fi
    t=$SECONDS
    lim=400 nx push "$SRC" "/sources/$N" || { echo "push failed"; continue; }
    echo "pushed in $((SECONDS-t)) s"
    awake || { echo "lost connection after push"; break; }
    rm -f "$W/back.wim"
    if lim=400 nx pull "/sources/$N" "$W/back.wim" && cmp -s "$SRC" "$W/back.wim"; then
        echo "WIM verified"; rm -f "$W/back.wim"; ok=1; break
    fi
    echo "WIM verify failed"; rm -f "$W/back.wim"
done

if [ "$ok" != 1 ]; then
    if awake; then
        has_entry /sources "$N" && nx rm --yes "/sources/$N" && echo "removed unverified /sources/$N"
    fi
    echo "done ok=0 $(date +%T)"
    exit 1
fi
awake && nx screenshot "$W/s2.jpg" >/dev/null || true
echo "done ok=1 $(date +%T)"
