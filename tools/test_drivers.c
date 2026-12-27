// gcc -std=c11 -Wall -Wextra -Werror -Idrivers-iowa tools/test_drivers.c -o /tmp/test_drivers && /tmp/test_drivers
// Each driver header defines the same u8_t family, which C11 allows.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "SwitchBattery/Max17050Regs.h"
#include "SwitchJoyConRail/JoyConNwcp.h"
#include "SwitchWireless/Bcm4356Proto.h"
#include "TegraUartSerCx/TegraUartHw.h"

static void uart(void) {
    const TEGRA_UART_CAR *b = TegraUartCarFromPhys(0x70006040), *c = TegraUartCarFromPhys(0x70006200),
                         *d = TegraUartCarFromPhys(0x70006300);
    u16_t div;
    // Never touch UART-A, the debug console.
    assert(!TegraUartCarFromPhys(0x70006000));
    assert(b->Source == 0x17C && b->Bit == 1u << 7 && c->Source == 0x1A0 && c->Bit == 1u << 23);
    assert(d->Source == 0x1C0 && d->Bit == 1u << 1 && d->EnableSet == 0x330 && d->ResetClear == 0x314);
    assert(TegraUartClockSource(115200, &div) == 0 && div == 221);
    // PLLP * 2 / (N + 2) / 16 / divisor must be exactly the baud rate.
    u32_t src = TegraUartClockSource(1000000, &div);
    assert(src >> 24 == 1 && 2u * 408000000u / ((src & 0xFF) + 2) == 16u * 1000000u * div);
    src = TegraUartClockSource(3000000, &div);
    assert(src >> 24 == 1 && 2u * 408000000u / ((src & 0xFF) + 2) == 16u * 3000000u * div);
}

static int feed(BCM_H4_RX *rx, const u8_t *p, u32_t n) {
    int packets = 0;
    for (u32_t i = 0; i < n; i++)
        if (BcmH4Feed(rx, p[i])) { packets++; if (i + 1 < n) rx->Type = 0; }
    return packets;
}

static void bluetooth(void) {
    static BCM_H4_RX rx;
    static const u8_t reset_ok[] = { 4, 0x0E, 4, 1, 0x03, 0x0C, 0 };
    static const u8_t failed[] = { 4, 0x0E, 4, 1, 0x03, 0x0C, 0x12 };
    static const u8_t acl[] = { 2, 0x0B, 0x20, 3, 0, 0xAA, 0xBB, 0xCC }, empty[] = { 4, 0x10, 0 };
    // Bytes may arrive in any split; junk before a packet is skipped.
    for (u32_t cut = 0; cut <= sizeof reset_ok; cut++) {
        u8_t junk = 0xFF;
        rx.Type = 0;
        assert(!feed(&rx, &junk, 1));
        int n = feed(&rx, reset_ok, cut);
        assert(n + (cut < sizeof reset_ok ? feed(&rx, reset_ok + cut, sizeof reset_ok - cut) : 0) == 1);
        assert(rx.Len == 6 && BcmIsCommandOk(&rx, HCI_OP_RESET) && !BcmIsCommandOk(&rx, 0x1001));
    }
    rx.Type = 0;
    assert(feed(&rx, failed, sizeof failed) == 1 && !BcmIsCommandOk(&rx, HCI_OP_RESET));
    rx.Type = 0;
    assert(feed(&rx, acl, sizeof acl) == 1 && rx.Type == 2 && rx.Len == 7 && rx.Data[6] == 0xCC);
    rx.Type = 0;
    assert(feed(&rx, empty, sizeof empty) == 1 && rx.Len == 2);
    // The longest packet fits, one byte more is dropped instead of overflowing.
    for (u32_t len = 1021; len <= 1022; len++) {
        static u8_t big[5 + 1022];
        big[0] = 2; big[3] = (u8_t)len; big[4] = (u8_t)(len >> 8);
        rx.Type = 0;
        assert(feed(&rx, big, 5 + len) == (len == 1021));
    }
}

static void joycon(void) {
    u8_t p[32], reply[13] = { 0x19, 0x81, 0x03, 8, 0, 0x94, 1, 1, 0, 0, 0, 0, NWCP_SIDE_RIGHT };
    // The known "get info" request: 19 01 03 07 00 91 01 00 00 00 00 24
    assert(NwcpBuildPacket(p, NWCP_CMD_WIRED, NWCP_SUBCMD_GET_INFO, 0, 0) == 12);
    assert(!memcmp(p, "\x19\x01\x03\x07\x00\x91\x01\x00\x00\x00\x00\x24", 12));
    assert(NwcpGetPayload(reply, 13, 1) == reply + 12 && !NwcpGetPayload(reply, 12, 1) && !NwcpGetPayload(p, 12, 0));
    NWCP_CALIB_AXIS cal = { 2048, 1200, 1200 };
    assert(NwcpNormalizeAxis(2048, &cal, 0) == 0 && NwcpNormalizeAxis(4095, &cal, 0) == 32767);
    assert(NwcpNormalizeAxis(0, &cal, 0) == -32767 && NwcpNormalizeAxis(4095, &cal, 1) == -32767);
}

static void battery(void) {
    assert(Max17050RawToMah(8620) == 4310 && Max17050MahToMwh(4310) == 15947);
    assert(Max17050RawToMv(0xD200) == 4200 && Max17050RawToUa(-6400) == -1000000);
    assert(Max17050RawToTenthsKelvin(25 * 256) == 2981 && Max17050RawToTenthsKelvin(-256) == 2721);
    assert(Max17050RawSocToPercent(0x6400) == 100 && Max17050RawSocToPercent(0x04FF) == 4);
}

int main(void) {
    uart(); bluetooth(); joycon(); battery();
    puts("ok");
}
