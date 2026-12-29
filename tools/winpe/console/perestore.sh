#!/usr/bin/env bash
# Put the original WinPE boot files back, compare byte for byte, and optionally delete staged test WIM(s).
# Usage: perestore.sh [remote-wim-to-delete ...]
set -u
exec 2>&1
: "${IOWA_ORIG:?set it to the folder with the original BCD, bl31.bin and bl33.bin}"
r=$IOWA_ORIG; ORIG_BCD=$r/BCD

for f in "$ORIG_BCD" "$r/bl31.bin" "$r/bl33.bin"; do
    [ -f "$f" ] || { echo "missing local backup: $f"; exit 1; }
done
for w in "$@"; do
    case "$w" in
        ""|boot.wim|*/*|*..*) echo "refusing unsafe WIM name to delete: $w"; exit 2 ;;
    esac
done

[ -n "${TMPDIR:-}" ] && [ ! -d "$TMPDIR" ] && unset TMPDIR
W=$(mktemp -d "${TMPDIR:-/tmp}/iowa-restore.XXXXXX") || { echo "cannot create temp dir"; exit 1; }
child=
trap 'rm -rf "$W"' EXIT
trap '[ -n "${child:-}" ] && kill -TERM "$child" 2>/dev/null && wait "$child" 2>/dev/null || true; exit 130' INT
trap '[ -n "${child:-}" ] && kill -TERM "$child" 2>/dev/null && wait "$child" 2>/dev/null || true; exit 143' TERM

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

# Limits from outside are respected, but they never stop a restore from trying.
[ -z "${NX_ALLOW_DIR:-}" ] || echo "WARNING: NX_ALLOW_DIR=$NX_ALLOW_DIR is set. If nx-connect refuses the files below and you may lift that limit, run: unset NX_ALLOW_DIR"
lim=${NX_LIMIT_RATE:+400}  # slow transfers get more than 60 s

wake || { echo "never connected"; exit 1; }

fail=0
put() {
    local src=$1 dst=$2 dir base try rc
    dir=$(dirname "$dst"); base=$(basename "$dst")
    for try in 1 2 3 4 5; do
        awake || { echo "lost connection restoring $dst"; break; }
        has_entry "$dir" "$base"; rc=$?
        if [ "$rc" = 1 ]; then
            nx push "$src" "$dst" || continue
        elif [ "$rc" = 0 ]; then
            nx replace --yes "$src" "$dst" || continue
        else
            continue
        fi
        rm -f "$W/b.chk"
        if nx pull "$dst" "$W/b.chk" && cmp -s "$W/b.chk" "$src"; then
            echo "RESTORED $dst"
            return 0
        fi
    done
    echo "FAILED $dst"
    fail=1
    return 1
}

put "$ORIG_BCD" /EFI/Microsoft/Boot/BCD
put "$r/bl31.bin" /switchroot/iowa-pe/bl31.bin
put "$r/bl33.bin" /switchroot/iowa-pe/bl33.bin

for w in "$@"; do
    removed=0
    for try in 1 2 3 4 5; do
        awake || { echo "lost connection removing /sources/$w"; break; }
        has_entry /sources "$w"; rc=$?
        if [ "$rc" = 1 ]; then echo "ABSENT /sources/$w"; removed=1; break; fi
        if [ "$rc" = 0 ] && nx rm --yes "/sources/$w"; then
            has_entry /sources "$w"; [ $? = 1 ] && { echo "REMOVED /sources/$w"; removed=1; break; }
        fi
    done
    [ "$removed" = 1 ] || { echo "FAILED remove /sources/$w"; fail=1; }
done

[ "$gone" = 0 ] || echo "The Switch is not connected. Connect it and run this again: nothing here is lost."
exit "$fail"
