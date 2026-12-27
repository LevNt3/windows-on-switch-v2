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
    assert(b->Invert == 2 && c->Invert == 2 && !d->Invert);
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
struct pad { u32_t baud; int silent, step; };
#define PKT(s) { sizeof(s) - 1, s }
static const struct { u32_t len; const char *data; } console[] = {
    PKT("\xa1\xa2\xa3\xa4\x19\x01\x03\x07\x00\xa5\x02\x01\x7e\x00\x00\x00"),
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
    int i = j->step++;
    assert(i < 6 && len == console[i].len && !memcmp(tx, console[i].data, len) && answers[i].len <= size);
    assert(j->baud == (i < 3 ? 1000000u : 3000000u));
    if (i == j->silent) return 0;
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
        struct pad j = { 0, step, 0 };
        assert(JcHandshake(&j) == (step < 6 ? 0 : NWCP_SIDE_LEFT));
        // An unanswered packet ends the handshake; the speed changes only after the Joy-Con agreed to it.
        assert(j.step == (step < 6 ? step + 1 : 6) && j.baud == (step < 3 ? 1000000u : 3000000u));
    }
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
    static const u8_t outputs[] = { 5, 59, 60, 83, 204, 227 }, inputs[] = { 38, 61, 62, 174 };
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
    FAN_STATE s = { FAN_DUTY_UNWATCHED, 0 };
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
    assert(FanTempValid(0, 45) && !FanTempValid(TMP451_STATUS_OPEN, 45) && !FanTempValid(0, 0) && !FanTempValid(0, 128));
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

// Simulated I2C controller with the sensor. Switched off within 20 us of the last byte, it cuts the stop
// signal short and the next transfer fails (seen on the console on 2026-12-27).
static struct {
    _Alignas(4) UCHAR regs[0x100];
    UCHAR address, chip[256], point, rx[4];
    ULONG header[3], rx_ready, status, left;
    int headers, first, broken;
    unsigned long long stop;
    char sent[4096]; // every data byte that went to a chip, as text
} bus[1];
static int bus_transfers, bus_fail_at, bus_fail_until;

static int bus_of(volatile ULONG *reg, unsigned *offset) {
    int n = 0;
    *offset = (unsigned)((volatile UCHAR *)reg - bus[n].regs);
    assert(*offset < 0x100);
    return n;
}

static ULONG bus_read(volatile ULONG *reg) {
    unsigned offset;
    int n = bus_of(reg, &offset);
    ULONG word;
    switch (offset) {
    case TEGRA_I2C_FIFO_STATUS: return 8u << 4 | bus[n].rx_ready;
    case TEGRA_I2C_INT_STATUS: return bus[n].status;
    case TEGRA_I2C_RX_FIFO: bus[n].rx_ready = 0; memcpy(&word, bus[n].rx, 4); return word;
    default: return 0; // flush, configuration load and bus clear are done at once
    }
}

static void bus_data(int n, UCHAR byte) {
    sprintf(bus[n].sent + strlen(bus[n].sent), "%s%02x", bus[n].first ? " " : "", byte);
    if (bus[n].first) bus[n].point = byte;
    else {
        // The TMP451 has other numbers for writing: 09 -> 03, 0A -> 04. The rest of ours are the same.
        assert(n == 0);
        bus[n].chip[bus[n].point == 0x09 ? 0x03 : bus[n].point == 0x0A ? 0x04 : bus[n].point] = byte;
    }
    bus[n].first = 0;
}

static void bus_write(volatile ULONG *reg, ULONG value) {
    unsigned offset;
    int n = bus_of(reg, &offset);
    if (offset == TEGRA_I2C_INT_STATUS) bus[n].status &= ~value;
    if (offset == TEGRA_I2C_FIFO_CONTROL) bus[n].headers = bus[n].left = 0;
    if (offset == TEGRA_I2C_CNFG && !(value & I2C_CNFG_PACKET_MODE_GO) && bus_us < bus[n].stop) bus[n].broken = 1;
    if (offset != TEGRA_I2C_TX_FIFO || (bus[n].status & I2C_INT_NO_ACK)) return; // nothing goes out after an error
    if (bus[n].left) {
        for (int i = 0; i < 4 && bus[n].left; i++, bus[n].left--) bus_data(n, (UCHAR)(value >> 8 * i));
        if (!bus[n].left) bus[n].status |= I2C_INT_PACKET_COMPLETE;
        bus[n].stop = bus_us + 20;
        return;
    }
    bus[n].header[bus[n].headers++] = value;
    if (bus[n].headers < 3) return;
    bus[n].headers = 0;
    assert(bus[n].header[0] == I2C_PKT_HDR0_PROTO_I2C);
    if (!(value & I2C_PKT_HDR2_READ)) bus_transfers++;
    if (((value >> 1) & 0x7F) != bus[n].address || (bus_transfers >= bus_fail_at && bus_transfers < bus_fail_until) || bus[n].broken) { bus[n].broken = 0; bus[n].status |= I2C_INT_NO_ACK; return; }
    if (value & I2C_PKT_HDR2_READ) {
        assert(bus[n].header[1] == 0);
        strcat(bus[n].sent, "r");
        bus[n].rx[0] = bus[n].chip[bus[n].point];
        bus[n].rx_ready = 1;
        bus[n].stop = bus_us + 20;
        bus[n].status |= I2C_INT_PACKET_COMPLETE;
    } else {
        bus[n].left = bus[n].header[1] + 1;
        bus[n].first = 1;
    }
}

static void sensors(void) {
    static unsigned char text[4096], found[256];
    volatile unsigned int bytes = 0;
    CRASH_LOG log = { text, &bytes, sizeof text - 1 };
    TEGRA_I2C_CONTROLLER i2c1 = { bus[0].regs };
    SENSOR_SETTING settings[4];
    int transfers;

    bus[0].address = TMP451_ADDR;
    // As Hekate's menu leaves it: asleep, one measurement in 4 s.
    static const UCHAR hekate[][2] = { {3, 0xC0}, {4, 2}, {0x11, 0xF3}, {0x12, 0x80}, {1, 41}, {0x10, 0x40}, {0, 38}, {0x15, 0x80}, {0xFE, 0x55} };
    for (unsigned i = 0; i < sizeof hekate / 2; i++) bus[0].chip[hekate[i][0]] = hekate[i][1];
    memcpy(found, bus[0].chip, 256);

    bus_transfers = 0;
    assert(SensorStart(&log, &i2c1, settings) == 1);
    transfers = bus_transfers;
    assert(bus[0].chip[3] == 0x80 && bus[0].chip[4] == 4 && bus[0].chip[0x11] == 0xF3 && bus[0].chip[0x12] == 0x80);
    assert(strstr((char *)text, "sensor as found: fe=55 2=0 3=c0 4=2 "));
    assert(strstr(bus[0].sent, " 0a04 0980") && !strstr(bus[0].sent, " 11f3")); // only what differs
    bytes = 0; memset(text, 0, sizeof text);
    SensorTime(&log, 19200000ull * 61 + 9600000);
    SensorSample(&log, &i2c1);
    assert(!strcmp((char *)text, "[t=61.5] SoC 41.2 board 38.5\n"));
    SensorRestore(&log, &i2c1, settings);
    assert(!memcmp(found, bus[0].chip, 256) && strstr((char *)text, "as found again"));

    // A single failed transfer is repeated. Three in a row are an error, and the settings end up as found.
    bus_transfers = 0; bus_fail_at = 5; bus_fail_until = 7;
    assert(SensorStart(&log, &i2c1, settings) == 1);
    for (int i = 1; i <= transfers; i++) {
        memcpy(bus[0].chip, found, 256);
        bus_transfers = 0; bus_fail_at = i; bus_fail_until = i + 3; bytes = 0; bus[0].sent[0] = 0;
        assert(SensorStart(&log, &i2c1, settings) == (i > transfers - 2 ? -1 : 0) && !memcmp(found, bus[0].chip, 256));
    }
    bus_fail_at = bus_fail_until = 0;

    // A sensor that already runs as needed is left alone.
    bus[0].chip[3] = 0x80; bus[0].chip[4] = 8; bus[0].sent[0] = 0; bytes = 0; memset(text, 0, sizeof text);
    assert(SensorStart(&log, &i2c1, settings) == 1 && !strstr((char *)text, "set to"));
    for (char *p = bus[0].sent; *p; p += 4) assert(p[0] == ' ' && p[3] == 'r'); // reads only
    bus[0].address = 0;
    assert(!SensorStart(&log, &i2c1, settings) && strstr((char *)text, "no answer"));

    assert(SensorEnd(50 * TICKS) == 176 * TICKS && SensorEnd(139 * TICKS) == 176 * TICKS);
    assert(SensorEnd(140 * TICKS) == 240 * TICKS && SensorEnd(9000 * TICKS) == 9100 * TICKS);
}

int main(void) {
    uart(); bluetooth(); joycon(); battery(); fan(); gpio(); rails(); audio(); sensors(); crash_log();
    puts("ok");
}
