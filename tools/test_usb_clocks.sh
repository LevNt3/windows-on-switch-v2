#!/usr/bin/env bash
# Run the Iowa USB clock and port power code against simulated registers and chips.
set -euo pipefail
cd "$(dirname "$0")/../edk2-switch-iowa"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
grep -E '^#define (BM_|BQ_|GPIO_(BASE|CNF|OE|OUT) )' \
    NintendoSwitchPkg/Drivers/UsbPowerAuditDxe/UsbPowerAudit.c > "$tmp/regs.h"
for name in clocks power; do
    gcc -std=c11 -Wall -Wextra -Werror -fshort-wchar -Iedk2/MdePkg/Include/X64 \
        -Iedk2/MdePkg/Include -INintendoSwitchPkg -I"$tmp" "../tools/test_usb_$name.c" -o "$tmp/$name"
    "$tmp/$name"
done
