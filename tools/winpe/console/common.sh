# Shared by stage.sh, petest.sh and perestore.sh, which source it: one of them at a time, a temporary folder and the
# connection to the Switch.
child=

# The lock belongs to the open file, not to a process. Everything that a script starts keeps it too, so it is free only when
# the last helper has ended. The file stays empty. Never delete it: the next script would lock a new one.
# A script that inherits the open file from a caller with the lock runs under that lock.
# shortcut: a caller must not run two scripts at once under its own lock, add a lock per level if one ever has to.
lock=$HOME/.local/state/iowa-console.lock lockfd=
for f in /proc/$$/fd/*; do [ "$f" -ef "$lock" ] && lockfd=${f##*/}; done
if [ -z "$lockfd" ]; then
    lockfd=9
    [ -e "$lock" ] || { mkdir -p "${lock%/*}" && : >>"$lock"; }
    exec 9<"$lock" || { echo "cannot open the lock $lock. Nothing was changed."; exit 1; }
fi
flock -n -E 5 "$lockfd"
case $? in
    0) ;;
    5)  exec {lockfd}<&-
        echo "BUSY: another stage.sh, petest.sh or perestore.sh is using the Switch. Nothing was changed. Wait until it has ended:"
        for f in $(find /proc/[0-9]*/fd -lname "$(readlink -f "$lock")" 2>/dev/null | cut -d/ -f3 | sort -nu); do
            echo "  process $f: $(tr '\0' ' ' 2>/dev/null <"/proc/$f/cmdline")"
        done
        exit 5 ;;
    *)  echo "cannot lock $lock. Nothing was changed."; exit 1 ;;
esac

[ -n "${TMPDIR:-}" ] && [ ! -d "$TMPDIR" ] && unset TMPDIR
W=$(mktemp -d "${TMPDIR:-/tmp}/iowa-console.XXXXXX") || W=
trap '[ -z "$W" ] || rm -rf "$W"' EXIT

# Slow programs run in the background with their number in $child. Only then does bash react to a signal at once.
# setpriv: they are stopped too when this script is killed and cannot do it itself.
kill_child() { [ -n "$child" ] && kill -TERM "$child" 2>/dev/null && wait "$child" 2>/dev/null; child=; }

# The output goes through files, so nx-connect does not fail when nobody reads it. Do not redirect the output of these
# functions: a signal is handled inside them, and its message would be lost.
call() { setpriv --pdeathsig TERM timeout "${lim:-60}" nx-connect "$@" >"$W/out" 2>"$W/err" & child=$!; wait "$child"; local rc=$?; child=; return "$rc"; }
failed() { why="$1 failed ($2) $(tail -n 1 "$W/err")"; cat "$W/err"; echo "nx-connect $1 failed ($2) $(date +%T)"; }
nx() { call "$@"; local rc=$?; cat "$W/out"; [ "$rc" = 0 ] || failed "$1" "$rc"; return "$rc"; }
connected() { call status && grep -q '"connected":true' "$W/out"; }
# unlock gives up by itself after 25 s (nx-connect 0.3.3) or about 65 s (later). Do not cut it short.
wake() { for _ in $(seq 400); do connected && { nx input HOME; sleep 2; lim=90 nx unlock --yes --wait; return 0; }; sleep 2; done; return 1; }
gone=0  # once waiting was in vain, do not wait again for every further file
awake() { [ "$gone" = 0 ] || return 1; connected || wake || { gone=1; return 1; }; }
has_entry() {  # 0 = there, 1 = not there, 2 = unknown
    call ls "$1" || { failed ls $?; return 2; }
    python3 -IS -c 'import json,sys
try: names=[e["name"] for e in json.loads(sys.stdin.read())["entries"]]
except (ValueError,KeyError,TypeError): sys.exit(2)
sys.exit(0 if sys.argv[1] in names else 3)' "$2" <"$W/out"
    case $? in 0) return 0 ;; 3) return 1 ;; *) why="unreadable listing of $1"; echo "$why"; return 2 ;; esac
}
