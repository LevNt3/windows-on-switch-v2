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
# Never a default and never made here: somebody has to approve the firmware and name the list.
: "${IOWA_FIRMWARE_MANIFEST:?set it to the list with the checksums of the approved test firmware (README.md)}"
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
python3 -ISB "$here/verify_backups.py" "$sums" "$IOWA_ORIG" || finish FAILED 1 "the saved originals in $IOWA_ORIG do not match $sums. Nothing was changed."

[ -n "$W" ] || finish FAILED 1 "cannot create temp dir"
export TMPDIR="$W"
stop() {  # <exit code>
    trap '' INT TERM HUP
    kill_child
    finish INTERRUPTED "$1" "the card may have test boot files. Run perestore.sh $wim"
}
trap 'stop 129' HUP; trap 'stop 130' INT; trap 'stop 143' TERM

# Only the approved pair, before anything is sent to the Switch. port-test.py gets the bytes that were checked.
mkdir "$W/fw" || finish FAILED 1 "cannot create temp dir"
python3 -ISB "$here/verify_firmware.py" "$IOWA_FIRMWARE_MANIFEST" "$fw" "$W/fw" >"$W/check" 2>&1; rc=$?
while IFS= read -r line; do note "$line"; done <"$W/check"
[ "$rc" = 0 ] || finish FAILED 1 "$fw is not the firmware approved in $IOWA_FIRMWARE_MANIFEST. Nothing was changed."
# An approved file can still be a mistake. There is no way around this: the user's games and saves are on the card.
python3 -ISB "$here/check_sd_protection.py" "$W/fw/bl33.bin" >"$W/check" 2>&1; rc=$?
while IFS= read -r line; do note "$line"; done <"$W/check"
[ "$rc" = 0 ] || finish FAILED 1 "$fw/bl33.bin is not proven to protect the SD card. Nothing was changed."
# What else runs now, so that the result can be matched with it later. port-test.py does not record it.
for f in "$bcd" "$PT"; do note "USED $f sha256 $(sha "$f")"; done
note "WIM /sources/$wim"
wake || finish FAILED 1 "never connected"
grep -Fqx 'REQUIRES WifiPrepare.efi' "$W/check"
case $? in
    0) verify_wifi_on_card || finish FAILED 1 "Wi-Fi application missing or changed before BCD swap" ;;
    1) ;;
    *) finish FAILED 1 "cannot read firmware requirements" ;;
esac
has_entry /sources "$wim" || finish FAILED 1 "expected WIM /sources/$wim not found on SD; refusing to swap BCD"
nx ls /switchroot/iowa-pe || finish FAILED 1 "cannot list /switchroot/iowa-pe"

ok=0
for try in 1 2 3 4; do
    awake || { echo "lost connection"; break; }
    nx replace --yes "$bcd" /EFI/Microsoft/Boot/BCD || continue
    rm -f "$W/b.chk"
    nx pull /EFI/Microsoft/Boot/BCD "$W/b.chk" && cmp -s "$W/b.chk" "$bcd" && { ok=1; break; }
done
[ "$ok" = 1 ] || finish FAILED 1 "BCD swap failed"

# timeout 0 sets no limit. It passes a signal on to everything that port-test.py started.
setpriv --pdeathsig TERM timeout 0 python3 "$PT" --bl31 "$W/fw/bl31.bin" --bl33 "$W/fw/bl33.bin" --folder iowa-pe --entry "Iowa WinPE RAM test" >"$W/port" 2>&1 & child=$!
wait "$child"; rc=$?; child=
while IFS= read -r line || [ -n "$line" ]; do note "PORT-TEST $line"; done <"$W/port"
case $rc in
    0) finish CAPTURED 0 "judge the log with check_log.py, then run perestore.sh $wim" ;;
    2) finish FAILED 2 "the Switch came back without a capture. Run perestore.sh $wim" ;;
    3) finish FAILED 3 "the Switch did not come back. See README.md, then run perestore.sh $wim" ;;
    *) finish FAILED "$rc" "port-test.py ended with exit code $rc. Run perestore.sh $wim" ;;
esac
