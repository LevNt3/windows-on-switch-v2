#!/usr/bin/env bash
# Run the Iowa USB clock, port power and Wi-Fi start-up code against simulated registers and chips.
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
include=(-Iedk2/MdePkg/Include/X64 -Iedk2/MdePkg/Include -Iedk2/ShellPkg/Include -Iedk2/EmbeddedPkg/Include
    -INintendoSwitchPkg/Include -INintendoSwitchPkg)
for part in USB_PART WIFI_PART; do
    gcc -std=gnu11 -O1 -ffunction-sections -fdata-sections -Wall -Wextra -Werror -Wno-unused -Wno-sign-compare \
        -Wno-missing-field-initializers -fshort-wchar -D$part "${include[@]}" -c ../tools/test_wifi_prepare.c -o "$tmp/$part.o"
done
gcc -Wl,--gc-sections "$tmp/USB_PART.o" "$tmp/WIFI_PART.o" -o "$tmp/wifi"
"$tmp/wifi"
