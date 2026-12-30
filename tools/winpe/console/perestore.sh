#!/usr/bin/env bash
# Put the original WinPE boot files back, compare them with known-good checksums, and optionally delete staged test WIM(s).
# Every run that starts leaves a report. Its last line is RESULT and the state. Without that line the run was killed and
# proves nothing.
# Usage: perestore.sh [remote-wim-to-delete ...]
# Exit codes: 0 PASS, 1 FAILED, 2 wrong use, 4 UNPROVEN (everything is back, but without checksums or without a complete
# report), 5 BUSY (another script is running: nothing was done, no report), 129, 130 or 143 INTERRUPTED
set -u
exec 2>&1
trap '' PIPE  # a restore goes on when nobody reads its output any more
here=$(dirname "$(readlink -f "$0")")
: "${IOWA_ORIG:?set it to the folder with the original BCD, bl31.bin and bl33.bin}"
sums=${IOWA_MANIFEST:-$IOWA_ORIG/SHA256SUMS}
reports=${IOWA_REPORTS:-${XDG_STATE_HOME:-$HOME/.local/state}/iowa-console}

for w in "$@"; do
    case "$w" in
        ""|boot.wim|*/*|*..*) echo "refusing unsafe WIM name to delete: $w"; exit 2 ;;
    esac
done

. "$here/common.sh" || exit 1
report=$reports/restore-$(date -u +%Y%m%dT%H%M%SZ)-$$.txt; unproven=
{ (umask 077; mkdir -p "$reports" && set -C && : >"$report") && sync "$report" "$reports"; } 2>/dev/null ||
    { echo "WARNING: cannot save a report in $reports. The restore goes on."; unproven="no complete report"; }
note() {  # to the screen and, safe from a crash at once, to the report
    printf '%s\n' "$*"
    { printf '%s %s\n' "$(date -u +%FT%TZ)" "$*" >>"$report" && sync "$report"; } 2>/dev/null || unproven="no complete report"
}
finish() {  # <state> <exit code> [reason]
    trap '' INT TERM HUP
    local state=$1 code=$2 why=${3:-}
    if [ "$code" = 0 ] && [ -n "$unproven" ]; then state=UNPROVEN code=4 why=$unproven; fi
    note "RESULT $state${why:+: $why}"
    if [ "$code" = 0 ] && [ -n "$unproven" ]; then echo "UNPROVEN: the end of the report could not be saved"; code=4; fi
    echo "Report: $report"
    exit "$code"
}

stop() {  # <signal> <exit code>
    trap '' INT TERM HUP
    kill_child
    finish INTERRUPTED "$2" "SIG$1. The card may be half restored. Run this again."
}
trap 'stop HUP 129' HUP; trap 'stop INT 130' INT; trap 'stop TERM 143' TERM

note "START $here/perestore.sh $* (sha256 $(sha256sum <"$here/perestore.sh" | cut -d' ' -f1))"
nxc=$(command -v nx-connect) && note "HOST $nxc (sha256 $(sha256sum <"$nxc" | cut -d' ' -f1))"

[ -n "$W" ] || finish FAILED 1 "cannot create temp dir. Nothing was changed"
r=$W/orig; mkdir "$r"  # checked copies: a change of the originals during the restore does not reach the card
for f in BCD bl31.bin bl33.bin; do
    [ -f "$IOWA_ORIG/$f" ] || finish FAILED 1 "missing local backup: $IOWA_ORIG/$f. Nothing was changed"
    cp -- "$IOWA_ORIG/$f" "$r/$f" || finish FAILED 1 "cannot read local backup: $IOWA_ORIG/$f. Nothing was changed"
done
if [ "$sums" = none ]; then
    unproven="restored without known-good checksums (IOWA_MANIFEST=none)"
    note "WARNING $unproven"
else
    python3 -ISB "$here/verify_backups.py" "$sums" "$r" >"$W/check"; rc=$?
    while IFS= read -r line; do note "BACKUP ${line//"$r"/$IOWA_ORIG}"; done <"$W/check"
    [ "$rc" = 0 ] || finish FAILED 1 "the local backups do not match $sums. Nothing was changed. Find good copies with verify_backups.py. Only if there are no checksums: IOWA_MANIFEST=none restores without proof"
fi

# Limits from outside are respected, but they never stop a restore from trying.
[ -z "${NX_ALLOW_DIR:-}" ] || note "WARNING: NX_ALLOW_DIR=$NX_ALLOW_DIR is set. If nx-connect refuses the files below and you may lift that limit, run: unset NX_ALLOW_DIR"
lim=${NX_LIMIT_RATE:+400}  # slow transfers get more than 60 s

wake || finish FAILED 1 "never connected. Nothing was changed"

fail=0
put() {
    local src=$1 dst=$2 dir base try rc want got why=
    dir=$(dirname "$dst"); base=$(basename "$dst")
    want=$(sha256sum <"$src")
    for try in 1 2 3 4 5; do
        awake || { why="lost connection"; break; }
        has_entry "$dir" "$base"; rc=$?
        if [ "$rc" = 1 ]; then
            nx push "$src" "$dst" || continue
        elif [ "$rc" = 0 ]; then
            nx replace --yes "$src" "$dst" || continue
        else
            continue
        fi
        rm -f "$W/b.chk"
        nx pull "$dst" "$W/b.chk" || continue
        got=$(sha256sum <"$W/b.chk")
        if [ "$got" = "$want" ] && cmp -s "$W/b.chk" "$src"; then
            note "RESTORED $dst sha256 ${got%% *} try $try"
            return 0
        fi
        why="the card has sha256 ${got%% *}"
    done
    note "FAILED $dst: $why"
    fail=1
    return 1
}

put "$r/BCD" /EFI/Microsoft/Boot/BCD
put "$r/bl31.bin" /switchroot/iowa-pe/bl31.bin
put "$r/bl33.bin" /switchroot/iowa-pe/bl33.bin

for w in "$@"; do
    removed=0 why=
    for try in 1 2 3 4 5; do
        awake || { why="lost connection"; break; }
        has_entry /sources "$w"; rc=$?
        if [ "$rc" = 1 ]; then note "ABSENT /sources/$w"; removed=1; break; fi
        if [ "$rc" = 0 ] && nx rm --yes "/sources/$w"; then
            has_entry /sources "$w"; [ $? = 1 ] && { note "REMOVED /sources/$w"; removed=1; break; }
        fi
    done
    [ "$removed" = 1 ] || { note "FAILED remove /sources/$w: $why"; fail=1; }
done

[ "$gone" = 0 ] || echo "The Switch is not connected. Connect it and run this again: nothing here is lost."
[ "$fail" = 0 ] || finish FAILED 1 "not everything is back. Run this again"
finish PASS 0
