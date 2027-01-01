// gcc -std=c11 -Wall -Wextra -Werror -Idrivers-iowa tools/test_drivers.c -o /tmp/test_drivers && /tmp/test_drivers
// Each driver header defines the same u8_t family, which C11 allows.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "winpe/crash-log.h"

// Just enough of the Windows kernel for the I2C code and the sensor log.
typedef unsigned int ULONG, *PULONG;
typedef unsigned char UCHAR, BOOLEAN;
typedef unsigned short USHORT;
typedef size_t SIZE_T;
typedef int NTSTATUS;
#define VOID void
#define TRUE 1
#define FALSE 0
#define __forceinline inline
#define min(a, b) ((a) < (b) ? (a) : (b))
#define RtlCopyMemory memcpy
static unsigned long long bus_us;
#define KeStallExecutionProcessor(us) ((void)(bus_us += (us)))
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER 1
#define STATUS_NO_SUCH_DEVICE 2
#define STATUS_IO_DEVICE_ERROR 3
typedef struct { volatile UCHAR *Regs; } TEGRA_I2C_CONTROLLER, *PTEGRA_I2C_CONTROLLER;
static ULONG bus_read(volatile ULONG *reg);
static void bus_write(volatile ULONG *reg, ULONG value);
#define READ_REGISTER_ULONG(reg) bus_read(reg)
#define WRITE_REGISTER_ULONG(reg, value) bus_write(reg, value)
#include "TegraI2cSpb/TegraI2cXfer.h"
#include "winpe/sensor-log.h"

#include "SwitchAudio/Alc5639Ahub.h"
#include "SwitchBattery/Max17050Regs.h"
#include "SwitchFan/FanControl.h"
#include "SwitchJoyConRail/JoyConNwcp.h"
#include "SwitchTouchFtm4/Ftm4Protocol.h"
#include "SwitchWireless/Bcm4356Proto.h"
#include "TegraGpio/TegraGpioHw.h"
#include "TegraUartSerCx/TegraUartHw.h"

static void uart(void) {
    const TEGRA_UART_CAR *b = TegraUartCarFromPhys(0x70006040), *c = TegraUartCarFromPhys(0x70006200),
                         *d = TegraUartCarFromPhys(0x70006300);
    u16_t div;
    // Never touch UART-A, the debug console.
    assert(!TegraUartCarFromPhys(0x70006000));
    assert(b->Source == 0x17C && b->Bit == 1u << 7 && c->Source == 0x1A0 && c->Bit == 1u << 23);
    assert(d->Source == 0x1C0 && d->Bit == 1u << 1 && d->EnableSet == 0x330 && d->ResetClear == 0x314);
    assert(b->Invert == 10 && c->Invert == 10 && !d->Invert);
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

struct bt { int fail, sets, off_ms, on_ms; u8_t pins; };
int BtSetPins(void *ctx, u8_t pins) { struct bt *b = ctx; b->pins = pins; return b->sets++ != b->fail; }
void BtWaitMs(void *ctx, u32_t ms) { struct bt *b = ctx; *(b->pins & BT_PIN_POWER ? &b->on_ms : &b->off_ms) += (int)ms; }

static void bluetooth(void) {
    struct bt chip_ok = { .fail = -1 }, bad = { .fail = 1 }, stuck = { .fail = 0, .pins = 3 };
    assert(BtPowerOn(&chip_ok) && chip_ok.pins == BT_PIN_POWER && chip_ok.off_ms >= 20 && chip_ok.on_ms >= 150);
    assert(!BtPowerOn(&bad) && !BtPowerOn(&stuck) && stuck.sets == 1);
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

// Joy-Con that answers like the captured one in dekuNukem's Nintendo_Switch_Reverse_Engineering notes.
struct pad { u32_t baud; int silent, misses, high, step, sent; }; // "misses": packets it does not hear after the speed change
#define PKT(s) { sizeof(s) - 1, s }
static const struct { u32_t len; const char *data; } console[] = {
    PKT("\x19\x01\x03\x07\x00\xa5\x02\x01\x7e\x00\x00\x00"),
    PKT("\x19\x01\x03\x07\x00\x91\x01\x00\x00\x00\x00\x24"),
    PKT("\x19\x01\x03\x0f\x00\x91\x20\x08\x00\x00\xbd\xb1\xc0\xc6\x2d\x00\x00\x00\x00\x00"),
    PKT("\x19\x01\x03\x07\x00\x91\x11\x00\x00\x00\x00\x0e"),
    PKT("\x19\x01\x03\x07\x00\x91\x10\x00\x00\x00\x00\x3d"),
    PKT("\x19\x01\x03\x0b\x00\x91\x12\x04\x00\x00\x12\xa6\x0f\x00\x00\x00"),
}, answers[] = {
    PKT("\x19\x81\x03\x07\x00\xa5\x02\x02\x7d\x00\x00\x64"),
    PKT("\x19\x81\x03\x0f\x00\x94\x01\x08\x00\x00\xfa\xe8\x01\x31\x67\x9c\x8a\xbb\x7c\x00"),
    PKT("\x19\x81\x03\x07\x00\x94\x20\x00\x00\x00\x00\xa8"),
    PKT("\x19\x81\x03\x07\x00\x94\x11\x00\x00\x0f\x00\x33"),
    PKT("\x19\x81\x03\x07\x00\x94\x10\x00\x00\x00\x00\xd6"),
    PKT("\x19\x81\x03\x07\x00\x94\x12\x00\x00\x00\x00\xb0"),
};

int JcSetBaud(void *ctx, u32_t baud) { return ((struct pad *)ctx)->baud = baud, 1; }

u32_t JcExchange(void *ctx, const u8_t *tx, u32_t len, u8_t *rx, u32_t size) {
    struct pad *j = ctx;
    if (j->step == 2 && !j->high) j->step = 3; // it was not asked to change the speed
    int i = j->step;
    j->sent++;
    assert(i < 6 && len == console[i].len && !memcmp(tx, console[i].data, len) && answers[i].len <= size);
    assert(j->baud == (i < 3 || !j->high ? 1000000u : 3000000u));
    if (i == j->silent || (i == 3 && j->misses-- > 0)) return 0;
    j->step++;
    memcpy(rx, answers[i].data, answers[i].len);
    return answers[i].len;
}

static void joycon(void) {
    u8_t p[32];
    // The known "get info" request: 19 01 03 07 00 91 01 00 00 00 00 24
    assert(NwcpBuildPacket(p, NWCP_CMD_WIRED, NWCP_SUBCMD_GET_INFO, 0, 0) == 12);
    assert(!memcmp(p, "\x19\x01\x03\x07\x00\x91\x01\x00\x00\x00\x00\x24", 12));
    // A captured controller status; short, damaged and outgoing packets are refused.
    u8_t st[62] = "\x19\x81\x03\x38\x00\x92\x00\x31\x00\x00\xe9\x2e\x30\x7f\x40\x00\x00\x00\x65\xf7\x81\x00\x00\x00"
                  "\xc0\x23\x01\xe2\xff\x3e\x10\x0a\x00\xd6\xff\xd0\xff\x23\x01\xe1\xff\x37\x10\x0a\x00\xd6\xff\xcf"
                  "\xff\x29\x01\xdd\xff\x34\x10\x0a\x00\xd7\xff\xce\xff";
    u16_t x, y;
    assert(NwcpGetPayload(st, 61, 12) == st + 12 && !NwcpGetPayload(st, 60, 12) && !NwcpGetPayload(p, 12, 0));
    NwcpUnpackStick12(st + 18, &x, &y);
    assert(x == 0x765 && y == 0x81f);
    for (int i = 5; i < 61; i++) { st[i] ^= 4; assert(!NwcpGetPayload(st, 61, 12)); st[i] ^= 4; }
    for (int step = 0; step <= 6; step++) {
        struct pad j = { 0, step, 0, 1, 0, 0 };
        assert(JcHandshake(&j, NWCP_BAUD_HIGHSPEED) == (step < 6 ? 0 : NWCP_SIDE_LEFT));
        // An unanswered packet ends the handshake; the speed changes only after the Joy-Con agreed to it.
        assert(j.step == step && j.baud == (step < 3 ? 1000000u : 3000000u));
        // Only the first packet at the new speed is repeated.
        assert(j.sent == (step == 3 ? 3 + 10 : step < 6 ? step + 1 : 6));
    }
    for (int misses = 0; misses <= 10; misses++) {
        struct pad j = { 0, 6, misses, 1, 0, 0 };
        assert(JcHandshake(&j, NWCP_BAUD_HIGHSPEED) == (misses < 10 ? NWCP_SIDE_LEFT : 0));
    }
    struct pad slow = { 0, 6, 0, 0, 0, 0 };
    assert(JcHandshake(&slow, NWCP_BAUD_INITIAL) == NWCP_SIDE_LEFT && slow.sent == 5 && slow.baud == 1000000);
    NWCP_CALIB_AXIS cal = { 2048, 1200, 1200 };
    assert(NwcpNormalizeAxis(2048, &cal, 0) == 0 && NwcpNormalizeAxis(4095, &cal, 0) == 32767);
    assert(NwcpNormalizeAxis(0, &cal, 0) == -32767 && NwcpNormalizeAxis(4095, &cal, 1) == -32767);
}

static void battery(void) {
    // DesignCap as read on HAD-001; Hekate's max17050.c names the same 4667 mAh.
    assert(Max17050RawToMah(0x2476) == 4667 && Max17050MahToMwh(4667) == 17267);
    assert(Max17050RawToMah(8620) == 4310 && Max17050MahToMwh(4310) == 15947);
    assert(Max17050RawToMv(0xD200) == 4200 && Max17050RawToUa(-6400) == -1000000);
    assert(Max17050RawToTenthsKelvin(25 * 256) == 2981 && Max17050RawToTenthsKelvin(-256) == 2721);
    assert(Max17050RawSocToPercent(0x6400) == 100 && Max17050RawSocToPercent(0x04FF) == 4);
}

// A simulated GPIO controller: per port CNF, OE, OUT, IN, STA, ENB, LVL, CLR.
static u32_t chip[TEGRA_GPIO_MMIO_SIZE / 4], writes;

u32_t TegraGpioRd(void *regs, u32_t off) {
    assert(regs == chip && off < TEGRA_GPIO_MMIO_SIZE && !(off & 0x83));
    return chip[off / 4];
}

void TegraGpioWr(void *regs, u32_t off, u32_t v) {
    assert(regs == chip && off < TEGRA_GPIO_MMIO_SIZE && !(off & 3));
    u32_t reg = off & 0xF0, *r = &chip[(off & ~GPIO_MASKED) / 4];
    writes++;
    if (reg == GPIO_INT_CLR) chip[(off - GPIO_INT_CLR + GPIO_INT_STA) / 4] &= ~v;
    else if (reg == GPIO_INT_LVL) *r = v;
    else {
        // Everything else must use the masked registers, or it could change a neighbour.
        assert(reg == GPIO_CNF + 0x80 || reg == GPIO_OE + 0x80 || reg == GPIO_OUT + 0x80 || reg == GPIO_INT_ENB + 0x80);
        *r = (*r & ~(v >> 8)) | (v & v >> 8);
    }
}

static int chip_bit(u32_t reg, u32_t pin) { return TegraGpioReadBank(chip, pin / 32, reg) >> pin % 32 & 1; }

static void gpio(void) {
    static const u8_t outputs[] = { 5, 59, 60, 83, 204, 227 }, inputs[] = { 38, 61, 62, 151, 174, 190, 191 };
    static u32_t before[TEGRA_GPIO_MMIO_SIZE / 4];
    for (u32_t fill = 0; fill < 2; fill++) for (u32_t pin = 0; pin < 256; pin++) {
        u32_t bank = pin / 32, bit = 1u << pin % 32;
        int out = memchr(outputs, (int)pin, sizeof outputs) != 0, in = memchr(inputs, (int)pin, sizeof inputs) != 0;
        for (int op = 0; op < 5; op++) {
            for (u32_t i = 0; i < sizeof chip / 4; i++) chip[i] = fill ? 0xFFFFFF : 0;
            memcpy(before, chip, sizeof chip);
            writes = 0;
            int ok = op == 0 ? TegraGpioConnect(chip, bank, bit, 1) : op == 1 ? TegraGpioConnect(chip, bank, bit, 0) :
                     op == 2 ? TegraGpioWritePins(chip, bank, bit, 0) : op == 3 ? TegraGpioWritePins(chip, bank, 0, bit) :
                               TegraGpioEnableInterrupt(chip, bank, pin % 32, 1, 0, 1);
            assert(ok == (op == 1 || op == 4 ? in : op == 3 ? out && pin != 5 : out));
            // A refused pin causes no register write at all, an allowed one changes only itself.
            assert(ok || !writes);
            for (u32_t i = 0; i < sizeof chip / 4; i++) {
                u32_t own = i / 64 == bank && i % 4 == pin % 32 / 8 ? 0x010101u << pin % 8 : 0;
                assert(!((chip[i] ^ before[i]) & ~own));
            }
            if (ok && op == 0) assert(chip_bit(GPIO_OE, pin) && chip_bit(GPIO_CNF, pin) && chip_bit(GPIO_OUT, pin) == (fill || pin == 5));
            if (ok && op == 1) assert(!chip_bit(GPIO_OE, pin) && chip_bit(GPIO_CNF, pin));
            if (ok && op == 2) assert(chip_bit(GPIO_OUT, pin));
            if (ok && op == 3) assert(!chip_bit(GPIO_OUT, pin));
            if (ok && op == 4) assert(chip_bit(GPIO_INT_ENB, pin) && !chip_bit(GPIO_INT_STA, pin) && !chip_bit(GPIO_OE, pin));
        }
    }
    // One bad pin in a group refuses the whole group. PX3 and PK5 switch the USB port power.
    memset(chip, 0, sizeof chip); writes = 0;
    assert(!TegraGpioConnect(chip, 1, 1u << 27 | 1u << 24, 1) && !TegraGpioWritePins(chip, 1, 1u << 28, 1u << 24));
    assert(!(TegraGpioAllowed(5, 7) & 1u << 27) && !(TegraGpioAllowed(2, 7) & 1u << 21));
    // Never read memory past the pin table for a bank or pin that does not exist.
    assert(!TegraGpioEnableInterrupt(chip, 1, 32, 1, 0, 0) && !TegraGpioConnect(chip, 8, 1, 1) && !writes);
    // Trigger bits for PE6 (bank 1, port 0, bit 6): low level, rising edge, both edges.
    assert(TegraGpioEnableInterrupt(chip, 1, 6, 0, 0, 0) && chip[0x160 / 4] == 0);
    assert(TegraGpioEnableInterrupt(chip, 1, 6, 1, 1, 0) && chip[0x160 / 4] == 0x4040);
    assert(TegraGpioEnableInterrupt(chip, 1, 6, 1, 0, 1) && chip[0x160 / 4] == 0x404000);
    assert(!TegraGpioEnableInterrupt(chip, 1, 6, 0, 0, 1));
}

// One Joy-Con rail on the simulated GPIO controller. Pin "fail" refuses to switch on.
struct rail { u32_t pin; int fail, calls; };

int JcSetPin(void *ctx, int which, int high) {
    struct rail *r = ctx;
    u32_t pin = which == JC_PIN_REGULATOR ? 5 : r->pin, bit = 1u << pin % 32;
    r->calls++;
    // The 5 V regulator must be on before the rail is.
    if (high && which == JC_PIN_RAIL) assert(chip_bit(GPIO_OUT, 5));
    return !(high && r->fail == which) && TegraGpioWritePins(chip, pin / 32, high ? bit : 0, high ? 0 : bit);
}

static void rails(void) {
    static const u32_t pins[] = { 227, 83 };
    static u32_t before[TEGRA_GPIO_MMIO_SIZE / 4];
    for (int side = 0; side < 2; side++) for (int fail = -1; fail < JC_PINS; fail++) {
        struct rail r = { pins[side], fail, 0 };
        u32_t other = pins[!side];
        memset(chip, 0, sizeof chip);
        assert(TegraGpioConnect(chip, r.pin / 32, 1u << r.pin % 32, 1) && TegraGpioConnect(chip, 0, 1u << 5, 1));
        memcpy(before, chip, sizeof chip);
        // Opening the pins alone powers nothing. A failure leaves the rail off and the fan running.
        assert(!chip_bit(GPIO_OUT, r.pin) && chip_bit(GPIO_OUT, 5));
        assert(JcRailPower(&r, 1) == (fail < 0) && chip_bit(GPIO_OUT, r.pin) == (fail < 0));
        assert(chip_bit(GPIO_OUT, 5) && !chip_bit(GPIO_OUT, other));
        r.calls = 0;
        assert(JcRailPower(&r, 0) && r.calls == 1 && !memcmp(before, chip, sizeof chip));
    }
}

static void crash_log(void) {
    static unsigned char text[CRASH_LOG_MAX + 1];
    static CRASH_MODULE m[3];
    static const char path[64] = "\\SystemRoot\\System32\\drivers\\battc.sys"; // padded with zeros
    unsigned int bytes = 0;
    CRASH_LOG log = { text, &bytes, 64 };
    CrashModuleSet(&m[0], 0xfffff80000001000, 0x1000, path, sizeof path);
    CrashModuleSet(&m[1], 0xfffff80000001000, 0x800, "x.sys", 5);
    CrashModuleSet(&m[2], 0x10, 1, "a-name-that-is-longer-than-the-table-allows.sys", 47);
    assert(!strcmp(m[0].Name, "battc.sys") && !strcmp(m[1].Name, "x.sys") && strlen(m[2].Name) == 27);
    assert(CrashLogAddress(&log, m, 2, 0xfffff80000001abc) && CrashLogAddress(&log, m, 2, 0xfffff80000001000));
    assert(!CrashLogAddress(&log, m, 2, 0xfffff80000002000) && !CrashLogAddress(&log, m, 2, 0xfffff80000000fff));
    CrashLogHex(&log, ~0ull);
    assert(!strcmp((char *)text, " battc.sys+abc x.sys+0ffffffffffffffff"));
    // Text that does not fit is cut off at the limit.
    for (int i = 0; i < 9; i++) CrashLogText(&log, "0123456789");
    assert(bytes == 64 && !text[64]);
}

static void fan(void) {
    assert(FanRpm(300, 2000) == 4500 && FanRpm(330, 2200) == 4500);
    assert(!FanRpm(0, 2000) && !FanRpm(1, 2000) && !FanRpm(200, 0) && !FanRpm(9999, 2000));
    FAN_STATE s = { FAN_DUTY_UNWATCHED, 0, 0 };
    // Same scale as Hekate: 235 is full speed, bit 24 is off.
    assert(FanPwmValue(0) == 0x81000000u && FanPwmValue(235) == 0x80010000u && FanPwmValue(255) == 0x80010000u);
    assert(FanPwmValue(102) == (0x80000000u | 134u << 16));
    assert(FanUpdate(&s, 1, 30) == 0 && FanUpdate(&s, 1, 40) == FAN_DUTY_MIN && FanUpdate(&s, 1, 38) == FAN_DUTY_MIN);
    assert(FanUpdate(&s, 1, 36) == 0 && FanUpdate(&s, 1, 70) == 235 && FanUpdate(&s, 1, 127) == 235);
    for (u32_t t = 1; t < 128; t++) {
        // Hotter is never slower, and at least as fast as Hekate's steps at 42, 47 and 52 C.
        assert(FanCurve(t) >= FanCurve(t - 1) && FanCurve(t) <= 235);
        assert(FanCurve(t) >= (t >= 52 ? 102 : t >= 47 ? 76 : t >= 42 ? 51 : 0));
        s.Duty = 0;
        assert(FanUpdate(&s, 1, (u8_t)t) == FanCurve(t));
        assert(FanUpdate(&s, 1, (u8_t)(t - 1)) == s.Duty && s.Duty == FanCurve(t)); // no flutter around a step
    }
    // One or two bad readings change nothing, the third means full speed until the sensor works again.
    s.Duty = 60; s.Failures = 0;
    assert(FanUpdate(&s, 0, 0) == 60 && FanUpdate(&s, 0, 0) == 60 && FanUpdate(&s, 0, 0) == 235);
    for (int i = 0; i < 300; i++) assert(FanUpdate(&s, 0, 0) == 235);
    assert(FanUpdate(&s, 1, 45) < 235 && !s.Failures);
    assert(FanTempValid(0x80, 0, 45) && FanTempValid(0xBB, 0, 45) && !FanTempValid(0x80, TMP451_STATUS_OPEN, 45));
    assert(!FanTempValid(0x80, 0, 0) && !FanTempValid(0x80, 0, 128));
    assert(!FanTempValid(0xC0, 0, 45) && !FanTempValid(0x84, 0, 45) && !FanTempValid(0, 0, 45));
}

static u16_t codec[256];
static int codec_calls, codec_fail_at;
int Alc5639Read(void *c, u8_t reg, u16_t *v) { (void)c; if (++codec_calls == codec_fail_at) return 0; *v = codec[reg]; return 1; }
int Alc5639Write(void *c, u8_t reg, u16_t v) {
    (void)c;
    if (++codec_calls == codec_fail_at) return 0;
    codec[reg] = v;
    // At no point may a speaker or headphone output be louder than the limit.
    assert((codec[1] & 0x8080u) == 0x8080u || codec[1] == 0x2020u);
    assert((codec[2] & 0x8080u) == 0x8080u);
    return 1;
}

static void codec_reset(void) {
    codec[0x01] = 0xC8C8; codec[0x02] = 0xC8C8; codec[0x61] = 0x9800;
    codec[0x74] = 0x0C00; codec[0x8C] = 0x0228; codec[0xBF] = 0; codec_calls = codec_fail_at = 0;
}

static int codec_silent(void) { return (codec[1] & 0x8080u) == 0x8080u && !(codec[0x61] & 1); }

static void audio(void) {
    static const struct { u8_t reg; u16_t value; } bad[] = {
        { 0x74, 0x0400 }, { 0x8C, 0x0028 }, { 0x8C, 0x023F }, { 0x8C, 0 }, { 0xBF, 1 }, { 0xBF, 8 } };
    int calls;
    codec_reset();
    assert(Alc5639SpeakerOn(0) && codec[1] == ALC5639_SPK_VOL_LIMIT && codec[0x61] == 0x9801);
    calls = codec_calls;
    assert(Alc5639Silence(0) && codec_silent() && codec[0x61] == 0x9800);
    // Any missing protection or fault keeps it silent, and so does a failed transfer at any step.
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) {
        codec_reset(); codec[bad[i].reg] = bad[i].value;
        assert(!Alc5639SpeakerOn(0) && codec_silent());
    }
    for (int i = 1; i <= calls; i++) {
        codec_reset(); codec_fail_at = i;
        assert(!Alc5639SpeakerOn(0) && codec_silent());
    }
    codec_reset(); codec[1] = ALC5639_SPK_VOL_LIMIT; codec[0x61] = 0x9801; codec_fail_at = 1;
    assert(!Alc5639Silence(0) && !(codec[0x61] & 1)); // mute failed: the amplifier still goes off
}

// Simulated I2C controller with one chip. Bytes take as long as on the wire. If packet mode ends before the
// stop signal is out, the next transfer gets no answer (seen on the console on 2026-12-27). A transfer that
// was given up in the middle leaves the bus stuck until the controller clears it.
enum { NO_ANSWER, BUS_LOST, BUS_HANGS };
static struct {
    _Alignas(4) UCHAR regs[0x100];
    UCHAR address, chip[256], point, first;
    ULONG tx[8], rx[8], word, header, status, bit_us;
    int tx_count, rx_count, size, done, go, busy, running, waited, open, halted, cut, stuck, clear, bytes, deaf, flags_stay;
    unsigned long long at, stop;
    int soc, board; // real temperatures, in sixteenths of a degree
    int wrote[256];
} bus;
// The transfers from fail_at up to fail_until fail at their byte number fail_byte (0 = the address), but none
// after the time fail_end.
static int bus_transfers, fail_at, fail_until, fail_byte, fail_kind;
static unsigned long long fail_end;

static ULONG bus_pop(ULONG *fifo, int *count) {
    ULONG word = fifo[0];
    assert(*count > 0);
    memmove(fifo, fifo + 1, 7 * sizeof *fifo);
    --*count;
    return word;
}

static void bus_fail(int kind) {
    bus.status |= kind == NO_ANSWER ? I2C_INT_NO_ACK : I2C_INT_ARB_LOST;
    if (kind == BUS_LOST) bus.stuck = 1;
    bus.halted = 1; bus.busy = 0; bus.open = 0;
    bus.stop = bus.at + 2 * bus.bit_us;
}

static UCHAR bus_chip_read(void) {
    if (bus.address != TMP451_ADDR) return bus.chip[bus.point++];
    if (!(bus.chip[3] & 0x40)) { // asleep, it keeps the last values
        int soc = bus.soc + (signed char)bus.chip[0x11] * 16 + bus.chip[0x12] / 16;
        bus.chip[0x01] = (UCHAR)(soc >> 4); bus.chip[0x10] = (UCHAR)(soc << 4);
        bus.chip[0x00] = (UCHAR)(bus.board >> 4); bus.chip[0x15] = (UCHAR)(bus.board << 4);
    }
    return bus.chip[bus.point];
}

static void bus_chip_write(UCHAR byte) {
    // The TMP451 has other numbers for writing: 09 -> 03, 0A -> 04. The rest of ours are the same.
    int tmp = bus.address == TMP451_ADDR;
    if (bus.first) { bus.point = byte; bus.first = 0; return; }
    bus.wrote[bus.point]++;
    if (bus.deaf) return; // answers, but keeps its value
    bus.chip[tmp && bus.point == 0x09 ? 0x03 : tmp && bus.point == 0x0A ? 0x04 : bus.point] = byte;
    if (!tmp) bus.point++;
}

static void bus_run(void) {
    while (bus.go && !bus.halted) {
        int read = (bus.header & I2C_PKT_HDR2_READ) != 0;
        if (!bus.busy) {
            if (bus.tx_count < 3) return;
            assert(bus_pop(bus.tx, &bus.tx_count) == I2C_PKT_HDR0_PROTO_I2C);
            bus.size = (int)bus_pop(bus.tx, &bus.tx_count) + 1;
            bus.header = bus_pop(bus.tx, &bus.tx_count);
            if (!bus.open) { bus_transfers++; bus.bytes = 0; }
            bus.busy = 1; bus.done = -1; bus.running = 0; bus.waited = 1;
            continue;
        }
        if (!bus.running) {
            if (bus.done >= 0 && !read && bus.done % 4 == 0) {
                if (!bus.tx_count) { bus.waited = 1; return; }
                bus.word = bus_pop(bus.tx, &bus.tx_count);
            }
            if (bus.waited && bus.at < bus_us) bus.at = bus_us;
            bus.waited = 0; bus.running = 1;
            bus.at += 9 * bus.bit_us;
        }
        if (bus.at > bus_us) return;
        if (bus_transfers >= fail_at && bus_transfers < fail_until && bus.bytes == fail_byte && bus_us < fail_end) {
            if (fail_kind == BUS_HANGS) return;
            bus_fail(fail_kind);
            return;
        }
        if (bus.stuck) { bus_fail(BUS_LOST); return; }
        bus.running = 0; bus.bytes++;
        if (bus.done < 0) {
            if (bus.cut || (bus.header >> 1 & 0x7F) != bus.address) { bus.cut = 0; bus_fail(NO_ANSWER); return; }
            bus.word = 0; bus.first = 1;
        } else if (read) {
            bus.word |= (ULONG)bus_chip_read() << 8 * (bus.done % 4);
            if (bus.done % 4 == 3 || bus.done == bus.size - 1) {
                assert(bus.rx_count < 8);
                bus.rx[bus.rx_count++] = bus.word;
                bus.word = 0;
            }
        } else bus_chip_write((UCHAR)(bus.word >> 8 * (bus.done % 4)));
        if (++bus.done < bus.size) continue;
        bus.status |= I2C_INT_PACKET_COMPLETE;
        bus.busy = 0;
        bus.open = (bus.header & I2C_PKT_HDR2_REP_START) != 0;
        if (!bus.open) bus.stop = bus.at + 2 * bus.bit_us;
    }
}

static unsigned bus_offset(volatile ULONG *reg) {
    unsigned offset = (unsigned)((volatile UCHAR *)reg - bus.regs);
    assert(offset < sizeof bus.regs);
    bus_run();
    return offset;
}

static ULONG bus_read(volatile ULONG *reg) {
    switch (bus_offset(reg)) {
    case TEGRA_I2C_FIFO_STATUS: return (ULONG)(8 - bus.tx_count) << 4 | (ULONG)bus.rx_count;
    case TEGRA_I2C_INT_STATUS: return bus.status;
    case TEGRA_I2C_RX_FIFO: return bus_pop(bus.rx, &bus.rx_count);
    default: return bus.flags_stay ? ~0u : 0; // normally flush and configuration load are done at once
    }
}

static void bus_write(volatile ULONG *reg, ULONG value) {
    switch (bus_offset(reg)) {
    case TEGRA_I2C_INT_STATUS: bus.status &= ~value; break;
    case TEGRA_I2C_FIFO_CONTROL: bus.tx_count = bus.rx_count = bus.halted = 0; break;
    case TEGRA_I2C_BUS_CLEAR_CONFIG: bus.clear = value & I2C_BUS_CLEAR_ENABLE; break;
    case TEGRA_I2C_CONFIG_LOAD:
        if (bus.clear) { bus.clear = bus.stuck = bus.cut = 0; if (!bus.flags_stay) bus.status |= I2C_INT_BUS_CLEAR_DONE; }
        break;
    case TEGRA_I2C_CNFG:
        if (value & I2C_CNFG_PACKET_MODE_GO) { bus.go = 1; break; }
        if (bus.go && (bus.busy || bus.open)) bus.stuck = 1;
        else if (bus.go && bus_us < bus.stop) bus.cut = 1;
        bus.go = bus.busy = bus.open = 0;
        break;
    case TEGRA_I2C_TX_FIFO: assert(bus.go && bus.tx_count < 8); bus.tx[bus.tx_count++] = value; break;
    }
}

static TEGRA_I2C_CONTROLLER i2c1 = { bus.regs };

static void bus_reset(UCHAR address) {
    memset(&bus, 0, sizeof bus);
    bus.address = address; bus.bit_us = 10; // 100 kHz, as set in Dsdt.asl
    bus_us = 0; bus_transfers = fail_at = fail_until = fail_byte = 0; fail_end = ~0ull;
}

static void i2c(void) {
    static const int shapes[][2] = { { 1, 1 }, { 2, 0 }, { 0, 2 }, { 1, 8 }, { 32, 0 }, { 32, 32 } };
    UCHAR out[33], in[33];
    SIZE_T done;
    // Every length, each transfer right after the other, at 100 and 400 kHz and with every offset to the polls.
    for (int fast = 0; fast < 2; fast++) for (ULONG tx = 0; tx <= 32; tx++) for (ULONG rx = 0; rx <= 32; rx++) {
        if (!tx && !rx) continue;
        if (!tx && rx == 1) { bus_reset(0x36); if (fast) bus.bit_us = 3; }
        for (int i = 0; i < 33; i++) { out[i] = (UCHAR)(bus_us + tx * 7 + i); in[i] = 0xEE; }
        out[0] = 5;
        if (tx > 1) memset(bus.chip, 0, 256); else for (int i = 0; i < 256; i++) bus.chip[i] = (UCHAR)(i ^ rx);
        UCHAR from = tx ? (UCHAR)(5 + tx - 1) : bus.point;
        assert(TegraI2cPacketTransfer(&i2c1, 0x36, tx ? out : 0, tx, rx ? in : 0, rx, &done) == STATUS_SUCCESS);
        assert(done == tx + rx && in[rx] == 0xEE);
        assert(!memcmp(bus.chip + 5, out + 1, tx > 1 ? tx - 1 : 0));
        for (ULONG i = 0; i < rx; i++) assert(in[i] == bus.chip[(UCHAR)(from + i)]);
        bus_us += tx % 5;
    }
    // One register again and again. The value is always the present one.
    bus_reset(0x36);
    out[0] = 9;
    for (int i = 0; i < 20000; i++) {
        bus.chip[9] = (UCHAR)(i * 31); bus.chip[10] = (UCHAR)i;
        assert(TegraI2cPacketTransfer(&i2c1, 0x36, out, 1, in, 2, &done) == STATUS_SUCCESS);
        assert(in[0] == bus.chip[9] && in[1] == bus.chip[10]);
    }
    assert(bus_transfers == 20000);
    // A fault at any byte is an error, takes a limited time, and the very next transfer works again.
    for (unsigned s = 0; s < sizeof shapes / sizeof *shapes; s++) for (int kind = NO_ANSWER; kind <= BUS_HANGS; kind++) {
        ULONG tx = (ULONG)shapes[s][0], rx = (ULONG)shapes[s][1];
        int total = (int)((tx ? tx + 1 : 0) + (rx ? rx + 1 : 0));
        for (int byte = 0; byte < total; byte++) {
            if (kind == NO_ANSWER && byte > (int)tx + (tx && rx)) break; // the controller answers read bytes itself
            bus_reset(0x36);
            fail_at = 1; fail_until = 2; fail_byte = byte; fail_kind = kind;
            NTSTATUS status = TegraI2cPacketTransfer(&i2c1, 0x36, out, tx, in, rx, &done);
            assert(status == (kind == NO_ANSWER ? STATUS_NO_SUCH_DEVICE : STATUS_IO_DEVICE_ERROR));
            assert(bus_us < (kind == BUS_HANGS ? TEGRA_I2C_POLL_TIMEOUT_US + 2000 : 7000));
            bus.chip[9] = 0x5A;
            assert(TegraI2cPacketTransfer(&i2c1, 0x36, out, 1, in, 1, &done) == STATUS_SUCCESS && in[0] == 0x5A);
        }
    }
    // What the firmware left behind in the controller does not matter.
    bus_reset(0x36);
    bus.rx_count = 3; bus.tx_count = 2; bus.status = ~0u; bus.chip[9] = 0x77;
    assert(TegraI2cPacketTransfer(&i2c1, 0x36, out, 1, in, 1, &done) == STATUS_SUCCESS && in[0] == 0x77);
    // Flags that never change (flush, configuration load, bus clear) cost a little time, but nothing waits forever.
    bus_reset(0x36);
    bus.flags_stay = 1; bus.chip[9] = 0x66;
    assert(TegraI2cPacketTransfer(&i2c1, 0x36, out, 1, in, 1, &done) == STATUS_SUCCESS && in[0] == 0x66 && bus_us < 1000);
    fail_at = bus_transfers + 1; fail_until = fail_at + 1; fail_byte = 0; fail_kind = BUS_HANGS;
    assert(TegraI2cPacketTransfer(&i2c1, 0x36, out, 1, in, 1, &done) == STATUS_IO_DEVICE_ERROR);
    assert(bus_us < TEGRA_I2C_POLL_TIMEOUT_US + 4000);
    assert(TegraI2cPacketTransfer(&i2c1, 0x36, out, 1, in, 1, &done) == STATUS_SUCCESS && in[0] == 0x66);
    // Impossible lengths never reach the controller.
    bus_reset(0x36);
    assert(TegraI2cPacketTransfer(&i2c1, 0x36, out, 33, 0, 0, &done) == STATUS_INVALID_PARAMETER && !done);
    assert(TegraI2cPacketTransfer(&i2c1, 0x36, out, 1, in, 33, &done) == STATUS_INVALID_PARAMETER);
    assert(TegraI2cPacketTransfer(&i2c1, 0x36, 0, 0, 0, 0, &done) == STATUS_INVALID_PARAMETER && !bus_us);
}

// The sensor as it was found on the console on 2026-12-27 (results/2026-12-27-180003/log.txt).
static void console_sensor(void) {
    static const UCHAR as_found[][2] = { { 0xFE, 0x55 }, { 0x04, 8 }, { 0x05, 0x55 }, { 0x07, 0x55 }, { 0x19, 0x6C },
                                         { 0x20, 0x55 }, { 0x21, 0x0A } };
    bus_reset(TMP451_ADDR);
    for (unsigned i = 0; i < sizeof as_found / 2; i++) bus.chip[as_found[i][0]] = as_found[i][1];
    bus.soc = 0x31B; bus.board = 0x252;
}

static unsigned long long run_from;
static char run_text[16384];
static unsigned long long SensorNow(void) { return run_from * TICKS + bus_us * TICKS / 1000000; }
static void SensorWait(unsigned int Seconds) { bus_us += Seconds * 1000000ull; }
static void SensorFlush(CRASH_LOG *Log) {
    assert(*Log->Bytes < Log->Limit); // nothing was cut off
    strncat(run_text, (char *)Log->Text, *Log->Bytes);
    assert(strlen(run_text) < sizeof run_text - 1024);
    *Log->Bytes = 0;
}

// One whole run of the sensor log. Returns 1 if the sensor has all its settings back at the end.
static int run_log(unsigned long long From) {
    static unsigned char text[1024];
    volatile unsigned int bytes = 0;
    static const UCHAR settings[] = { 3, 4, 0x11, 0x12 };
    UCHAR found[256];
    CRASH_LOG log = { text, &bytes, sizeof text };
    int same = 1;
    memcpy(found, bus.chip, 256);
    run_text[0] = 0; run_from = From;
    SensorRun(&log, &i2c1);
    assert(SensorNow() < (From < 140 ? LIMIT : From + 110) * TICKS);
    // The simulated temperature stays the same, so any other value was read from a half set up sensor.
    for (char *t = run_text; (t = strstr(t, " SoC ")); t++) assert(!strncmp(t, " SoC 37.1 board 37.1\n", 21));
    for (int i = 0; i < 4; i++) same &= bus.chip[settings[i]] == found[settings[i]];
    return same;
}

static void sensors(void) {
    static unsigned char text[4096];
    volatile unsigned int bytes = 0;
    CRASH_LOG log = { text, &bytes, sizeof text - 1 };
    SENSOR_SETTING settings[4];
    int transfers;

    // The same start as in the console's log, then samples until shortly before the restart.
    console_sensor();
    assert(run_log(53) && strstr(run_text,
        "sensor as found: fe=55 2=0 3=0 4=8 5=55 6=0 7=55 8=0 19=6c 20=55 21=a 11=0 12=0 0=25 15=20 1=31 10=b0\n"
        "sensor: register 11 set to f3\nsensor: register 12 set to 80\n[t=55.0] SoC 37.1 board 37.1\n") == run_text);
    assert(strstr(run_text, "[t=173.") && strstr(run_text, "] sensor: settings are as found again\n"));
    assert(!strstr(run_text, "no answer") && !strstr(run_text, "could not"));
    transfers = bus_transfers;
    // One failed transfer is not even noticed.
    for (int i = 1; i <= transfers; i += 5) {
        console_sensor();
        fail_at = i; fail_until = i + 1;
        assert(run_log(53) && !strstr(run_text, "no answer") && !strstr(run_text, "could not"));
    }
    // Three in a row anywhere in the run: the log goes on, and the settings still end up as found.
    for (int kind = NO_ANSWER; kind <= BUS_HANGS; kind++) for (int i = 1; i <= transfers; i++) {
        console_sensor();
        fail_at = i; fail_until = i + 3; fail_kind = kind; fail_byte = i % 3;
        assert(run_log(53) && strstr(run_text, " SoC ") && strstr(run_text, "sensor: settings are as found again\n"));
    }
    // The bus fails for longer, up to 1 s after the first try to restore. The settings still come back.
    for (int late = 0; late < 2; late++) for (int i = 1; i <= transfers; i += i < 30 ? 1 : 4) {
        console_sensor();
        fail_at = i; fail_until = 1 << 30; fail_kind = i % 3; fail_end = late ? 122000000 : 5000000;
        assert(run_log(53));
    }
    // It never works again: no endless loop, and the log does not claim success.
    for (int i = 1; i <= transfers; i += 7) {
        console_sensor();
        fail_at = i; fail_until = 1 << 30; fail_kind = BUS_HANGS;
        (void)run_log(53);
        assert(i <= 17 ? !strstr(run_text, "set to") : !!strstr(run_text, "could not put the settings back"));
        assert(!strstr(run_text, "as found again"));
    }
    // A counter that did not start at this boot.
    console_sensor();
    assert(run_log(9000) && strstr(run_text, "[t=9098."));

    // As Hekate's menu leaves it: asleep, one measurement in 4 s. Only what differs is written.
    console_sensor();
    bus.chip[3] = 0xC0; bus.chip[4] = 2; bus.chip[0x11] = 0xF3; bus.chip[0x12] = 0x80;
    assert(SensorStart(&log, &i2c1, settings) == 1 && bus.chip[3] == 0x80 && bus.chip[4] == 4);
    assert(bus.wrote[0x09] == 1 && bus.wrote[0x0A] == 1 && !bus.wrote[0x11] && !bus.wrote[0x12]);
    bus.deaf = 1;
    assert(!SensorRestore(&log, &i2c1, settings));
    bus.deaf = 0;
    assert(SensorRestore(&log, &i2c1, settings) && bus.chip[3] == 0xC0 && bus.chip[4] == 2);
    // A sensor that already runs as needed is only read.
    bus.chip[3] = 0x80; bus.chip[4] = 8; memset(bus.wrote, 0, sizeof bus.wrote);
    assert(SensorStart(&log, &i2c1, settings) == 1);
    for (int i = 0; i < 256; i++) assert(!bus.wrote[i]);

    bytes = 0; memset(text, 0, sizeof text);
    SensorTime(&log, 19200000ull * 61 + 9600000);
    assert(!strcmp((char *)text, "[t=61.5] "));
    assert(SensorEnd(50 * TICKS) == 174 * TICKS && SensorEnd(139 * TICKS) == 174 * TICKS);
    assert(SensorEnd(140 * TICKS) == 240 * TICKS && SensorEnd(9000 * TICKS) == 9100 * TICKS);
}

int FanSensorRead(void *c, u8_t reg, u8_t *v) {
    SIZE_T done;
    return TegraI2cPacketTransfer(c, TMP451_ADDR, &reg, 1, v, 1, &done) == STATUS_SUCCESS;
}
int FanSensorWrite(void *c, u8_t reg, u8_t v) {
    UCHAR data[2] = { reg, v };
    SIZE_T done;
    return TegraI2cPacketTransfer(c, TMP451_ADDR, data, 2, 0, 0, &done) == STATUS_SUCCESS;
}

static void fan_sensor(void) {
    FAN_STATE s;
    u8_t soc, board;
#define START() (console_sensor(), s.Duty = FAN_DUTY_UNWATCHED, s.Failures = 0, s.Ready = (u8_t)FanSensorSetup(&i2c1))
#define HEAT(c) (bus.soc = ((c) * 2 + 25) * 8) /* 12.5 C more than the offset takes away */
    START();
    // 37 C is less than 3 C below the step at 40 C, so it does not stop yet.
    assert(s.Ready && FanPoll(&i2c1, &s, &soc, &board) == FAN_DUTY_MIN && soc == 37 && board == 37);
    for (int c = 1; c < 114; c++) { // 12.5 C later the sensor itself is at its end
        HEAT(c);
        assert(FanPoll(&i2c1, &s, &soc, &board) >= FanCurve((u32_t)c) && soc == c);
    }
    // The sensor falls asleep at 45 C, or loses power, while the SoC heats up to 80 C.
    for (int reset = 0; reset < 2; reset++) {
        START(); HEAT(45);
        (void)FanPoll(&i2c1, &s, &soc, &board);
        assert(soc == 45);
        bus.chip[3] = reset ? 0 : 0xC0;
        if (reset) bus.chip[0x11] = bus.chip[0x12] = 0;
        HEAT(80);
        (void)FanPoll(&i2c1, &s, &soc, &board);
        assert(!soc && !board);
        assert(FanPoll(&i2c1, &s, &soc, &board) == FAN_DUTY_MAX && soc == 80);
    }
    // A broken diode connection or a dead bus: full speed at the third poll, normal again afterwards.
    for (int kind = NO_ANSWER; kind <= BUS_HANGS + 1; kind++) {
        START();
        assert(FanPoll(&i2c1, &s, &soc, &board) == FAN_DUTY_MIN);
        if (kind > BUS_HANGS) bus.chip[2] = TMP451_STATUS_OPEN;
        else { fail_at = bus_transfers + 1; fail_until = 1 << 30; fail_kind = kind; }
        for (int i = 1; i <= 5; i++) assert(FanPoll(&i2c1, &s, &soc, &board) == (i < 3 ? FAN_DUTY_MIN : FAN_DUTY_MAX) && !soc);
        bus.chip[2] = 0; fail_until = 0;
        for (int i = 0; i < 2; i++) (void)FanPoll(&i2c1, &s, &soc, &board);
        assert(soc == 37 && s.Duty == FAN_DUTY_MIN);
    }
    // One failed transfer anywhere costs one measurement at most and changes no speed.
    for (int i = 1; i <= 4; i++) {
        START(); HEAT(50);
        u8_t duty = FanPoll(&i2c1, &s, &soc, &board);
        fail_at = bus_transfers + i; fail_until = fail_at + 1; fail_kind = i % 3;
        assert(FanPoll(&i2c1, &s, &soc, &board) == duty && !soc);
        assert(FanPoll(&i2c1, &s, &soc, &board) == duty && soc == 50);
    }
}

// The first bytes of all transfers that a start sent, whether they failed or not.
static char start_log[128];

static int start_transfer(UCHAR address, const u8_t *tx, u32_t tx_bytes, u8_t *rx, u32_t rx_bytes) {
    SIZE_T done;
    int length = (int)strlen(start_log);
    assert(length < 100);
    sprintf(start_log + length, "%02x ", tx[0]);
    return -TegraI2cPacketTransfer(&i2c1, address, tx, tx_bytes, rx, rx_bytes, &done);
}

int Max17050Read(void *c, u8_t reg, u16_t *v) {
    u8_t rx[2];
    int status = start_transfer(MAX17050_I2C_ADDR, &reg, 1, rx, 2);
    assert(c == &bus);
    if (!status) *v = (u16_t)(rx[0] | rx[1] << 8);
    return status;
}

int Ftm4Transfer(void *c, const u8_t *tx, u32_t tx_bytes, u8_t *rx, u32_t rx_bytes) {
    assert(c == &bus);
    return start_transfer(FTM4_I2C_ADDR, tx, tx_bytes, rx, rx_bytes);
}

// Transfers from "at" on fail "count" times. An error must be the one of the last failed transfer.
static void start_faults(int at, int count, int kind) {
    start_log[0] = 0;
    fail_at = at; fail_until = at + count; fail_kind = kind;
}
static int start_error(int kind) { return kind == NO_ANSWER ? -STATUS_NO_SUCH_DEVICE : -STATUS_IO_DEVICE_ERROR; }

static u32_t design, full;

static void gauge(u16_t name, u16_t raw_design, u16_t raw_full) {
    const u16_t value[] = { name, raw_design, raw_full };
    static const u8_t reg[] = { MAX17050_REG_DEVNAME, MAX17050_REG_DESIGNCAP, MAX17050_REG_FULLCAP };
    bus_reset(MAX17050_I2C_ADDR);
    design = full = 0;
    // These registers lie apart, so the second byte of each has room behind the first.
    for (int i = 0; i < 3; i++) { bus.chip[reg[i]] = (UCHAR)value[i]; bus.chip[reg[i] + 1] = (UCHAR)(value[i] >> 8); }
}

static void battery_start(void) {
    // Raw capacities as read on HAD-001 (4667 mAh design) and a smaller full one.
    enum { DESIGN = 0x2476, FULL = 8800, DESIGN_MWH = 17267, FULL_MWH = 16280 };
    gauge(0xAC, DESIGN, FULL); start_faults(0, 0, 0);
    assert(!Max17050Start(&bus, &design, &full) && design == DESIGN_MWH && full == FULL_MWH);
    assert(!strcmp(start_log, "21 18 10 "));
    for (int kind = NO_ANSWER; kind <= BUS_HANGS; kind++) {
        // One or two failures in a row at any read change nothing in the result.
        for (int at = 1; at <= 3; at++) for (int count = 1; count <= 2; count++) {
            gauge(0xAC, DESIGN, FULL); start_faults(at, count, kind);
            assert(!Max17050Start(&bus, &design, &full) && design == DESIGN_MWH && full == FULL_MWH);
            assert(bus_transfers == 3 + count);
        }
        // No answer at all: three tries, the error of the bus, and no capacities.
        gauge(0xAC, DESIGN, FULL); start_faults(1, 1 << 20, kind);
        design = full = 7;
        assert(Max17050Start(&bus, &design, &full) == start_error(kind) && design == 7 && full == 7);
        assert(!strcmp(start_log, "21 21 21 ") && bus_us < 200000);
        // The same start works once the bus does.
        start_faults(0, 0, 0);
        assert(!Max17050Start(&bus, &design, &full) && full == FULL_MWH);
        // Only the capacities fail: the battery still starts, and they stay unknown.
        gauge(0xAC, DESIGN, FULL); start_faults(2, 3, kind);
        assert(!Max17050Start(&bus, &design, &full) && design == 0 && full == FULL_MWH);
        gauge(0xAC, DESIGN, FULL); start_faults(3, 3, kind);
        assert(!Max17050Start(&bus, &design, &full) && design == DESIGN_MWH && full == 0);
        gauge(0xAC, DESIGN, FULL); start_faults(2, 1 << 20, kind);
        assert(!Max17050Start(&bus, &design, &full) && design == 0 && full == 0);
        assert(!strcmp(start_log, "21 18 18 18 10 10 10 ") && bus_us < 400000);
    }
    // Another chip answers: an answer is not repeated, and nothing else is read. Capacity 0 is not believed.
    gauge(0xAD, DESIGN, FULL); start_faults(0, 0, 0);
    assert(Max17050Start(&bus, &design, &full) == MAX17050_OTHER_CHIP && !strcmp(start_log, "21 "));
    gauge(0xAC, 0, 0); start_faults(0, 0, 0);
    assert(!Max17050Start(&bus, &design, &full) && design == 0 && full == 0);
}

static void touch(u16_t id) {
    bus_reset(FTM4_I2C_ADDR);
    // The simulated chip takes b6 as the address of 00 04, and goes on reading behind them.
    bus.chip[0xB9] = (UCHAR)(id >> 8); bus.chip[0xBA] = (UCHAR)id;
}

static void touch_start(void) {
    static const char *const order[] = { "b6 ", "a1 ", "c3 ", "93 " };
    int mode = 99;
    touch(FTM4_CHIP_ID_EXPECTED); start_faults(0, 0, 0);
    assert(!Ftm4Start(&bus, &mode) && !mode && !strcmp(start_log, "b6 a1 c3 93 ") && bus.chip[0xC3] == FTM4_SENSE_MODE_FINGER);
    for (int kind = NO_ANSWER; kind <= BUS_HANGS; kind++) for (int at = 1; at <= 4; at++) {
        for (int count = 1; count <= 3; count++) {
            char want[64] = "";
            int lost = count == 3;
            for (int i = 1; i <= 4 && !(lost && at == 1 && i > 1); i++)
                for (int n = i == at ? count + !lost : 1; n; n--) strcat(want, order[i - 1]);
            touch(FTM4_CHIP_ID_EXPECTED); start_faults(at, count, kind);
            // Three failures in a row end the start only at the chip's name and at the last command.
            assert(Ftm4Start(&bus, &mode) == (lost && (at == 1 || at == 4) ? start_error(kind) : 0));
            assert(!strcmp(start_log, want));
            // Finger mode that got through at the second or third try is no error, one that never did is.
            assert(mode == (lost && at == 3 ? start_error(kind) : lost && at == 1 ? FTM4_MODE_NOT_SENT : 0));
            assert((bus.chip[0xC3] == FTM4_SENSE_MODE_FINGER) == !(lost && (at == 1 || at == 3)));
        }
        // The bus never works again from here on: always an error, after three tries of each.
        touch(FTM4_CHIP_ID_EXPECTED); start_faults(at, 1 << 20, kind);
        assert(Ftm4Start(&bus, &mode) == start_error(kind));
        assert(mode == (at == 1 ? FTM4_MODE_NOT_SENT : at == 4 ? 0 : start_error(kind)));
        assert(bus_transfers == (at == 1 ? 3 : at - 1 + 3 * (5 - at)) && bus_us < 600000);
        start_faults(0, 0, 0);
        assert(!Ftm4Start(&bus, &mode) && !mode && !strcmp(start_log, "b6 a1 c3 93 "));
    }
    // Another chip gets no commands.
    touch(0x3671); start_faults(0, 0, 0);
    assert(Ftm4Start(&bus, &mode) == FTM4_OTHER_CHIP && mode == FTM4_MODE_NOT_SENT && !strcmp(start_log, "b6 "));
}

int main(void) {
    uart(); bluetooth(); joycon(); battery(); fan(); gpio(); rails(); audio(); i2c(); sensors(); fan_sensor(); battery_start(); touch_start(); crash_log();
    puts("ok");
}
