#!/usr/bin/env bash
# Swap BCD, run WinPE test, print result folder. Restore is separate (perestore.sh).
# Usage: petest.sh <test BCD> <folder with the test bl31.bin and bl33.bin> [WIM name on /sources]
set -u
exec 2>&1
for v in NX_ALLOW_DIR NX_LIMIT_RATE; do  # before anything is changed: the restore needs three folders and enough speed
    [ -z "${!v:-}" ] || { echo "$v=${!v} is set, so nx-connect could refuse or cut short this test or its restore. Nothing was changed. If you may lift that limit, run: unset $v"; exit 1; }
done
: "${PORT_TEST:?set it to the path of port-test.py}"
bcd=${1:-}; fw=${2:-}; wim=${3:-}; PT=$PORT_TEST

[ -f "$bcd" ] || { echo "missing BCD: $bcd"; exit 1; }
[ -f "$fw/bl31.bin" ] && [ -f "$fw/bl33.bin" ] || { echo "missing firmware pair in $fw"; exit 1; }
[ -f "$PT" ] || { echo "missing port-test.py: $PT"; exit 1; }
if [ -z "$wim" ]; then
    wim=$(strings -el "$bcd" 2>/dev/null | sed -n 's/.*\\sources\\//Ip' | sort -u)
fi
[ "$(wc -l <<<"$wim")" = 1 ] && [ -n "$wim" ] || { echo "cannot tell which WIM $bcd starts; give its name as the third argument"; exit 1; }

[ -n "${TMPDIR:-}" ] && [ ! -d "$TMPDIR" ] && unset TMPDIR
W=$(mktemp -d "${TMPDIR:-/tmp}/iowa-petest.XXXXXX") || { echo "cannot create temp dir"; exit 1; }
export TMPDIR="$W"
child=
trap 'rm -rf "$W"' EXIT
trap '[ -n "${child:-}" ] && kill -TERM "$child" 2>/dev/null && wait "$child" 2>/dev/null || true; exit 130' INT
trap '[ -n "${child:-}" ] && kill -TERM "$child" 2>/dev/null && wait "$child" 2>/dev/null || true; exit 143' TERM

nx() { timeout "${lim:-60}" nx-connect "$@" & child=$!; wait "$child"; local rc=$?; child=; [ "$rc" = 0 ] || echo "nx-connect $1 failed ($rc) $(date +%T)" >&2; return "$rc"; }
# unlock gives up by itself after 25 s (nx-connect 0.3.3) or about 65 s (later). Do not cut it short.
wake() { for _ in $(seq 400); do nx status 2>/dev/null | grep -q '"connected":true' && { nx input HOME; sleep 2; lim=90 nx unlock --yes --wait; return 0; }; sleep 2; done; return 1; }
awake() { nx status 2>/dev/null | grep -q '"connected":true' || wake; }
has_entry() {  # 0 = there, 1 = not there, 2 = unknown
    local out; out=$(nx ls "$1") || return 2
    python3 -IS -c 'import json,sys
try: names=[e["name"] for e in json.loads(sys.stdin.read())["entries"]]
except (ValueError,KeyError,TypeError): sys.exit(2)
sys.exit(0 if sys.argv[1] in names else 3)' "$2" <<<"$out"
    case $? in 0) return 0 ;; 3) return 1 ;; *) echo "unreadable listing of $1"; return 2 ;; esac
}

wake || { echo "never connected"; exit 1; }
has_entry /sources "$wim" || { echo "expected WIM /sources/$wim not found on SD; refusing to swap BCD"; exit 1; }
nx ls /switchroot/iowa-pe || { echo "cannot list /switchroot/iowa-pe"; exit 1; }

ok=0
for try in 1 2 3 4; do
    awake || { echo "lost connection"; break; }
    nx replace --yes "$bcd" /EFI/Microsoft/Boot/BCD || continue
    rm -f "$W/b.chk"
    nx pull /EFI/Microsoft/Boot/BCD "$W/b.chk" && cmp -s "$W/b.chk" "$bcd" && { ok=1; break; }
done
[ "$ok" = 1 ] || { echo "BCD swap failed"; exit 1; }

python3 "$PT" --bl31 "$fw/bl31.bin" --bl33 "$fw/bl33.bin" --folder iowa-pe --entry "Iowa WinPE RAM test"
rc=$?
echo "exit $rc"
exit "$rc"
