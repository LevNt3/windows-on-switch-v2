# Shared by stage.sh, petest.sh and perestore.sh, which source it: a temporary folder and the connection to the Switch.
child=
[ -n "${TMPDIR:-}" ] && [ ! -d "$TMPDIR" ] && unset TMPDIR
W=$(mktemp -d "${TMPDIR:-/tmp}/iowa-console.XXXXXX") || W=
trap '[ -z "$W" ] || rm -rf "$W"' EXIT

# Slow programs run in the background with their number in $child. Only then does bash react to a signal at once.
kill_child() { [ -n "$child" ] && kill -TERM "$child" 2>/dev/null && wait "$child" 2>/dev/null; child=; }

# The output goes through files, so nx-connect does not fail when nobody reads it. Do not redirect the output of these
# functions: a signal is handled inside them, and its message would be lost.
call() { timeout "${lim:-60}" nx-connect "$@" >"$W/out" 2>"$W/err" & child=$!; wait "$child"; local rc=$?; child=; return "$rc"; }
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
