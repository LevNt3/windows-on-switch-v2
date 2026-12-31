#!/usr/bin/env bash
# Copy one WinPE image to /sources and verify it byte for byte.
# Usage: stage.sh <wim> <name on /sources> [WifiPrepare.efi]   Settings and order of the scripts: README.md
set -u
exec 2>&1
for v in NX_ALLOW_DIR NX_LIMIT_RATE; do  # before anything is changed: the restore needs three folders and enough speed
    [ -z "${!v:-}" ] || { echo "$v=${!v} is set, so nx-connect could refuse or cut short this test or its restore. Nothing was changed. If you may lift that limit, run: unset $v"; exit 1; }
done
: "${IOWA_ORIG:?set it to the folder with the original BCD, bl31.bin and bl33.bin}"
SRC=${1:-}; N=${2:-}; ORIG_BCD=$IOWA_ORIG/BCD

[ -n "$SRC" ] && [ -n "$N" ] || { echo "usage: stage.sh <wim> <name on /sources> [WifiPrepare.efi]"; exit 2; }
case "${N,,}" in
    boot.wim|*/*|*..*) echo "refusing unsafe remote name: $N"; exit 2 ;;
esac
[ -f "$SRC" ] || { echo "missing WIM: $SRC"; exit 1; }
here=$(dirname "$(readlink -f "$0")")
. "$here/common.sh" || exit 1
# Nothing starts without originals that are known to be good: perestore.sh would refuse damaged ones.
sums=${IOWA_MANIFEST:-$IOWA_ORIG/SHA256SUMS}
python3 -ISB "$here/verify_backups.py" "$sums" "$IOWA_ORIG" || finish FAILED 1 "the saved originals in $IOWA_ORIG do not match $sums. Nothing was changed."

[ -n "$W" ] || finish FAILED 1 "cannot create temp dir"
stop() {  # <exit code>
    trap '' INT TERM HUP
    kill_child
    finish INTERRUPTED "$1" "partial /sources/$N may remain on SD — re-run stage.sh or perestore.sh $N"
}
trap 'stop 129' HUP; trap 'stop 130' INT; trap 'stop 143' TERM

if [ "$#" -gt 2 ]; then
    [ "$#" = 3 ] && python3 -ISB "$here/check_wifi.py" "$3" "$W/wifi.efi" ||
        finish FAILED 1 "Wi-Fi application refused before staging"
fi
note "IMAGE $SRC sha256 $(sha "$SRC") for /sources/$N"
wake || finish FAILED 1 "never connected"; echo "connected $(date +%T)"
nx screenshot "$W/s1.jpg" || true
nx ls /sources || finish FAILED 1 "cannot list /sources"
nx ls /EFI/Microsoft/Boot || finish FAILED 1 "cannot list /EFI/Microsoft/Boot"

bcd_ok=0
for try in 1 2 3 4; do
    awake || finish FAILED 1 "lost connection reading BCD"
    rm -f "$W/bcd.sd"
    nx pull /EFI/Microsoft/Boot/BCD "$W/bcd.sd" && { bcd_ok=1; break; }
done
[ "$bcd_ok" = 1 ] || finish FAILED 1 "failed to pull /EFI/Microsoft/Boot/BCD"
if cmp -s "$W/bcd.sd" "$ORIG_BCD"; then
    echo "SD BCD is the known original"
elif [ "${ALLOW_SWAPPED_BCD:-0}" = 1 ]; then
    note "WARNING: SD BCD differs from original (allowed by ALLOW_SWAPPED_BCD=1)"
else
    finish FAILED 1 "SD BCD does not match known original; run perestore.sh first"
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
        note "WIM verified /sources/$N try $try"; rm -f "$W/back.wim"; ok=1; break
    fi
    note "WIM verify failed"; rm -f "$W/back.wim"
done

if [ "$ok" != 1 ]; then
    if awake; then
        has_entry /sources "$N" && nx rm --yes "/sources/$N" && note "removed unverified /sources/$N"
    fi
    finish FAILED 1 "/sources/$N could not be copied and verified"
fi
if [ -f "$W/wifi.efi" ]; then
    # push creates a new file, but no folder, and refuses to replace an existing one.
    has_entry /SwitchWOA Wifi || nx mkdir "${wifi%/*}"
    nx push "$W/wifi.efi" "$wifi" && verify_wifi_on_card ||
        finish FAILED 1 "could not stage and verify $wifi"
fi
awake && nx screenshot "$W/s2.jpg" || true
finish PASS 0
