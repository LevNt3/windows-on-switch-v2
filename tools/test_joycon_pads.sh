#!/usr/bin/env bash
# Run the firmware's pin code on made-up registers that start with the values run 5 found on the console, and check the pins
# of both Joy-Con rails. A line in PinMux.h alone proves nothing: half of that table is commented out.
set -euo pipefail
cd "$(dirname "$0")/../edk2-switch-iowa"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/test.c" <<'C'
#include "Drivers/PinMuxDxe/Tegra210/pinmux.c"
#include "Drivers/PinMuxDxe/pinmux-common.c"
#include "Drivers/PinMuxDxe/Gpio.c"
#undef printf
int printf(const char *format, ...); // the system header defines size_t differently
#define COUNT(a) (int)(sizeof(a) / sizeof((a)[0]))
static UINT32 pad[1024], gpio[1024], unused[1024];
static UINT32 *at(UINTN address) { return (address >> 12 == 0x70003 ? pad : address >> 12 == 0x6000D ? gpio : unused) + (address & 0xFFF) / 4; }
UINT32 EFIAPI MmioRead32(UINTN address) { return *at(address); }
UINT32 EFIAPI MmioWrite32(UINTN address, UINT32 value) { return *at(address) = value; }
int main(void) {
    // register, value on the console in run 5, wanted
    static const UINT32 pads[][3] = {
        { 0x700030F4, 0x00, 0x00 }, { 0x700030F8, 0x68, 0x68 }, { 0x700030FC, 0x20, 0x20 }, { 0x70003100, 0x68, 0x68 }, // right TX RX RTS CTS
        { 0x70003104, 0x00, 0x00 }, { 0x70003108, 0x74, 0x68 }, { 0x7000310C, 0x74, 0x20 }, { 0x70003110, 0x78, 0x68 }, // left, the same
        { 0x700031A4, 0x74, 0x25 }, { 0x70003260, 0x6074, 0x6026 },  // 5 V left and right: driven, pull-down
        { 0x70003248, 0x50, 0x50 }, { 0x70003250, 0x50, 0x50 },      // attach pins: inputs
    };
    int bad = 0;
    for (int i = 0; i < COUNT(pads); i++) *at(pads[i][0]) = pads[i][1];
    *at(0x6000D720) = *at(0x6000D228) = 0xFF; // output levels, all high
    gpio_config_table(nintendo_switch_gpio_inits, COUNT(nintendo_switch_gpio_inits));
    pinmux_config_pingrp_table(nintendo_switch_pingrps, COUNT(nintendo_switch_pingrps));
    for (int i = 0; i < COUNT(pads); i++) if (*at(pads[i][0]) != pads[i][2])
        printf("0x%x is 0x%x, wanted 0x%x\n", pads[i][0], *at(pads[i][0]), pads[i][2]), bad = 1;
    // PCC3 and PK3 are outputs and low: no 5 V before Windows asks for it
    for (UINTN base = 0x6000D208; base; base = base == 0x6000D208 ? 0x6000D700 : 0)
        if (!(*at(base) & 8) || !(*at(base + 0x10) & 8) || *at(base + 0x20) & 8) printf("5 V pin at 0x%lx is not low\n", (unsigned long)base), bad = 1;
    printf("Joy-Con pins: %s\n", bad ? "FAILED" : "PASS");
    return bad;
}
C
gcc -DMDEPKG_NDEBUG -std=gnu11 -w -fshort-wchar -ffunction-sections -Wl,--gc-sections -Iedk2/MdePkg/Include/X64 -Iedk2/MdePkg/Include -Iedk2/EmbeddedPkg/Include \
    -INintendoSwitchPkg/Include -INintendoSwitchPkg -INintendoSwitchPkg/Drivers/PinMuxDxe "$tmp/test.c" -o "$tmp/test"
"$tmp/test"
