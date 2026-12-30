#!/usr/bin/env bash
# Swap BCD, run WinPE test, print result folder. Restore is separate (perestore.sh).
# Usage: petest.sh <test BCD> <folder with the test bl31.bin and bl33.bin> [WIM name on /sources]
set -u
exec 2>&1
for v in NX_ALLOW_DIR NX_LIMIT_RATE; do  # before anything is changed: the restore needs three folders and enough speed
    [ -z "${!v:-}" ] || { echo "$v=${!v} is set, so nx-connect could refuse or cut short this test or its restore. Nothing was changed. If you may lift that limit, run: unset $v"; exit 1; }
done
: "${PORT_TEST:?set it to the path of port-test.py}"
: "${IOWA_ORIG:?set it to the folder with the original BCD, bl31.bin and bl33.bin}"
bcd=${1:-}; fw=${2:-}; wim=${3:-}; PT=$PORT_TEST

[ -f "$bcd" ] || { echo "missing BCD: $bcd"; exit 1; }
[ -f "$fw/bl31.bin" ] && [ -f "$fw/bl33.bin" ] || { echo "missing firmware pair in $fw"; exit 1; }
[ -f "$PT" ] || { echo "missing port-test.py: $PT"; exit 1; }
if [ -z "$wim" ]; then
    wim=$(strings -el "$bcd" 2>/dev/null | sed -n 's/.*\\sources\\//Ip' | sort -u)
fi
[ "$(wc -l <<<"$wim")" = 1 ] && [ -n "$wim" ] || { echo "cannot tell which WIM $bcd starts; give its name as the third argument"; exit 1; }
here=$(dirname "$(readlink -f "$0")")
. "$here/common.sh" || exit 1
# Nothing starts without originals that are known to be good: perestore.sh would refuse damaged ones.
sums=${IOWA_MANIFEST:-$IOWA_ORIG/SHA256SUMS}
python3 -ISB "$here/verify_backups.py" "$sums" "$IOWA_ORIG" || { echo "the saved originals in $IOWA_ORIG do not match $sums. Nothing was changed."; exit 1; }

[ -n "$W" ] || { echo "cannot create temp dir"; exit 1; }
export TMPDIR="$W"
stop() {  # <exit code>
    kill_child
    echo "interrupted; the card may have test boot files. Run perestore.sh $wim"; exit "$1"
}
trap 'stop 129' HUP; trap 'stop 130' INT; trap 'stop 143' TERM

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

# timeout 0 sets no limit. It passes a signal on to everything that port-test.py started.
setpriv --pdeathsig TERM timeout 0 python3 "$PT" --bl31 "$fw/bl31.bin" --bl33 "$fw/bl33.bin" --folder iowa-pe --entry "Iowa WinPE RAM test" & child=$!
wait "$child"; rc=$?; child=
echo "exit $rc"
exit "$rc"
