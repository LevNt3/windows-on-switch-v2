#!/usr/bin/env bash
# Run the Iowa clock code against simulated CAR and PADCTL registers.
set -euo pipefail
cd "$(dirname "$0")/../edk2-switch-iowa"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
gcc -std=c11 -Wall -Wextra -Werror -fshort-wchar -Iedk2/MdePkg/Include/X64 \
    -Iedk2/MdePkg/Include -INintendoSwitchPkg ../tools/test_usb_clocks.c -o "$tmp/test"
"$tmp/test"
