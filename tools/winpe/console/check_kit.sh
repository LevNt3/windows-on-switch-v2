#!/usr/bin/env bash
# Are these scripts, this nx-connect and these saved boot files safe to use together? Only reads files on this computer:
# it never starts nx-connect or the scripts it checks.
# Usage: check_kit.sh [folder with stage.sh, petest.sh and perestore.sh] [nx-connect program]
set -u
kit=${1:-$(dirname "$(readlink -f "$0")")}; nx=${2:-$(command -v nx-connect)}
old=0 bad=0
code() { command grep -v '^[[:space:]]*#' "$kit/$1"; }
has() { code "$1" | command grep -qF -- "$2"; }

for s in stage petest perestore; do
    [ -r "$kit/$s.sh" ] || { echo "BAD  $kit/$s.sh is missing"; bad=1; continue; }
    limit=$(code $s.sh | sed -n 's/.*lim=\([0-9]\{1,\}\) nx unlock --yes --wait.*/\1/p' | head -n 1)
    if [ "${limit:-0}" -gt 65 ] && has $s.sh 'timeout "${lim:-60}"'; then echo "ok   $s.sh: unlock gets $limit s"
    else echo "OLD  $s.sh: stops unlock too early for the later host (needs more than 65 s)"; old=1; fi
    if [ $s = perestore ]; then guard='lim=${NX_LIMIT_RATE:+400}'; else guard='for v in NX_ALLOW_DIR NX_LIMIT_RATE; do'; fi
    if has $s.sh "$guard"; then echo "ok   $s.sh: handles NX_ALLOW_DIR and NX_LIMIT_RATE"
    else echo "OLD  $s.sh: does not handle NX_ALLOW_DIR and NX_LIMIT_RATE"; old=1; fi
done

# --version says 0.3.3 for both, so look for a setting that only the later host knows.
if [ ! -r "$nx" ]; then echo "BAD  nx-connect not found"; bad=1
elif command grep -qaF NX_ALLOW_DIR "$nx"; then
    echo "     $nx is the later host"
    [ $old = 0 ] || { echo "BAD  old scripts with the later host"; bad=1; }
else echo "     $nx is 0.3.3 or older: old and new scripts both work"; fi

if [ -z "${IOWA_ORIG:-}" ]; then echo "     IOWA_ORIG is not set: saved boot files not checked"
elif (cd "$IOWA_ORIG" && [ -s BCD ] && [ -s bl31.bin ] && [ -s bl33.bin ] &&
      [ "$(command grep -cE ' [ *](BCD|bl31\.bin|bl33\.bin)$' SHA256SUMS)" = 3 ] && sha256sum --quiet -c SHA256SUMS); then
    echo "ok   $IOWA_ORIG: all three boot files match SHA256SUMS"
else echo "BAD  $IOWA_ORIG: boot files or SHA256SUMS missing or damaged"; bad=1; fi

if [ $bad = 1 ]; then echo "Do not run a test."; elif [ -z "${IOWA_ORIG:-}" ]; then echo "Safe together, but the saved boot files were not checked."
else echo "Safe together."; fi
exit $bad
