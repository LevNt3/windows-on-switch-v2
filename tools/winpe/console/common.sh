# Shared by stage.sh, petest.sh and perestore.sh, which source it: one of them at a time, a report, a temporary folder and
# the connection to the Switch.
child=
trap '' PIPE  # go on when nobody reads the output any more

# A lock belongs to the open file, not to a process. Everything that a script starts keeps it too, so it is free only when
# the last helper has ended. The files stay empty. Never delete them: the next script would lock a new one.
open() {  # <lock file>: sets $fd
    [ -e "$1" ] || { mkdir -p "${1%/*}" && : >>"$1"; }
    exec {fd}<"$1" || { echo "cannot open the lock $1. Nothing was changed."; exit 1; }
}
take() {  # <lock file> <flock option ...>: takes the lock on $fd or ends
    local file=$1 pid; shift
    flock "$@" -E 5 "$fd"
    case $? in
        0) return ;;
        5)  exec {fd}<&-
            echo "BUSY: another stage.sh, petest.sh or perestore.sh is using the Switch. Nothing was changed. Wait until it has ended:"
            for pid in $(find /proc/[0-9]*/fd -lname "$(readlink -f "$file")" 2>/dev/null | cut -d/ -f3 | sort -nu); do
                echo "  process $pid: $(tr '\0' ' ' 2>/dev/null <"/proc/$pid/cmdline")"
            done
            exit 5 ;;
        *)  echo "cannot lock $file. Nothing was changed."; exit 1 ;;
    esac
}
# The first lock is for a whole turn. A caller can hold it around several scripts, which then inherit the open file.
lock=$HOME/.local/state/iowa-console.lock fd=
for f in /proc/$$/fd/*; do [ "$f" -ef "$lock" ] && fd=${f##*/}; done
[ -n "$fd" ] || open "$lock"
take "$lock" -n
# The second is for one script and is never inherited from a caller, so two scripts under the same first lock cannot overlap.
# It waits 2 s because helpers of a script that was just killed need a moment to end.
open "$lock.run"
take "$lock.run" -w 2

# Every script that has the locks leaves a report: restore-, stage- or test-<time>-<process>.txt
kind=$(basename "$0" .sh); kind=${kind#pe}
reports=${IOWA_REPORTS:-${XDG_STATE_HOME:-$HOME/.local/state}/iowa-console}
report=$reports/$kind-$(date -u +%Y%m%dT%H%M%SZ)-$$.txt; unproven=
{ (umask 077; mkdir -p "$reports" && set -C && : >"$report") && sync "$report" "$reports"; } 2>/dev/null ||
    { echo "WARNING: cannot save a report in $reports. The $kind goes on."; unproven="no complete report"; }
note() {  # to the screen and, safe from a crash at once, to the report
    printf '%s\n' "$*"
    { printf '%s %s\n' "$(date -u +%FT%TZ)" "$*" >>"$report" && sync "$report"; } 2>/dev/null || unproven="no complete report"
}
finish() {  # <state> <exit code> [reason]
    trap '' INT TERM HUP
    local state=$1 code=$2 why=${3:-}
    [ "$kind" = restore ] || unproven=  # only a restore has to be proven
    if [ "$code" = 0 ] && [ -n "$unproven" ]; then state=UNPROVEN code=4 why=$unproven; fi
    note "RESULT $state${why:+: $why}"
    if [ "$kind$code" = restore0 ] && [ -n "$unproven" ]; then echo "UNPROVEN: the end of the report could not be saved"; code=4; fi
    echo "Report: $report"
    exit "$code"
}
sha() { sha256sum <"$1" | cut -d' ' -f1; }
note "START $here/$(basename "$0") $* (sha256 $(sha "$0"), common.sh $(sha "${BASH_SOURCE[0]}"))"
nxc=$(command -v nx-connect) && note "HOST $nxc (sha256 $(sha "$nxc"))"

[ -n "${TMPDIR:-}" ] && [ ! -d "$TMPDIR" ] && unset TMPDIR
W=$(mktemp -d "${TMPDIR:-/tmp}/iowa-console.XXXXXX") || W=
trap '[ -z "$W" ] || rm -rf "$W"' EXIT

# Slow programs run in the background with their number in $child. Only then does bash react to a signal at once.
# setpriv: they are stopped too when this script is killed and cannot do it itself.
kill_child() { [ -n "$child" ] && kill -TERM "$child" 2>/dev/null && wait "$child" 2>/dev/null; child=; }

# The output goes through files, so nx-connect does not fail when nobody reads it. Do not redirect the output of these
# functions: a signal is handled inside them, and its message would be lost.
call() { setpriv --pdeathsig TERM timeout "${lim:-60}" nx-connect "$@" >"$W/out" 2>"$W/err" & child=$!; wait "$child"; local rc=$?; child=; return "$rc"; }
failed() { why="$1 failed ($2) $(tail -n 1 "$W/err")"; cat "$W/err"; note "nx-connect $1 failed ($2) $(tail -n 1 "$W/err")"; }
nx() { call "$@"; local rc=$?; cat "$W/out"; [ "$rc" = 0 ] || failed "$1" "$rc"; return "$rc"; }
connected() { call status && grep -q '"connected":true' "$W/out"; }
# unlock gives up by itself after 25 s (nx-connect 0.3.3) or about 65 s (later). Do not cut it short.
wake() { for _ in $(seq 400); do connected && { nx input HOME; sleep 2; lim=90 nx unlock --yes --wait; return 0; }; sleep 2; done; return 1; }
gone=0  # once waiting was in vain, do not wait again for every further file
awake() { [ "$gone" = 0 ] || return 1; connected || wake || { gone=1; return 1; }; }
wifi=/SwitchWOA/Wifi/WifiPrepare.efi
verify_wifi_on_card() {
    nx pull "$wifi" "$W/remote.efi" &&
        python3 -ISB "$here/check_wifi.py" "$W/remote.efi" &&
        note "VERIFIED $wifi sha256 $(sha "$W/remote.efi")"
}
has_entry() {  # 0 = there, 1 = not there, 2 = unknown
    call ls "$1" || { failed ls $?; return 2; }
    python3 -IS -c 'import json,sys
try: names=[e["name"] for e in json.loads(sys.stdin.read())["entries"]]
except (ValueError,KeyError,TypeError): sys.exit(2)
sys.exit(0 if sys.argv[1].casefold() in [n.casefold() for n in names] else 3)' "$2" <"$W/out"
    case $? in 0) return 0 ;; 3) return 1 ;; *) why="unreadable listing of $1"; note "$why"; return 2 ;; esac
}
