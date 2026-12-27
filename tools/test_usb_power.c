#include <assert.h>
#include <string.h>
#include <stdio.h>
#undef NULL
#include <Uefi.h>
#include "regs.h" // register names, taken from UsbPowerAudit.c by test_usb_clocks.sh
#define CAR_BASE 0x60006000
#define I2C_1 0
static void Print(const CHAR16 *fmt, ...) { (void)fmt; }

static enum { EMPTY, DEVICE, CHARGER, POWERED_DEVICE, SHORTED, DEAD_RAIL } port;
static UINT16 bm[256];
static UINT8 bq[256];
static UINT32 pins[2], calls, fail_at, i2c_regs[64], car_enb = BIT12;
static BOOLEAN powered; // the 5 V rail was switched on at some point

static UINT32 *pin(UINTN off) {
    static UINT32 other[0x800];
    if (off == 0x52C) return &pins[0];
    if (off == 0x228) return &pins[1];
    return &other[off / 4];
}
static BOOLEAN armed(void) { return !(bm[BM_CONFIG1] & BM_SPDSRC_MASK); }
static void check(void) {
    if (!(pins[0] & BIT3)) return;
    powered = TRUE;
    // The rail is only on for a device without power, with protection on and the charger not charging.
    assert(port == DEVICE || port == SHORTED || port == DEAD_RAIL);
    assert(!(bm[BM_VENDOR_CONFIG] & BM_OCP_DISABLE));
    assert((bq[BQ_PWR_ON] & BQ_CHARGE_MODE_MASK) == BQ_VBUS_MODE || !armed());
}
static UINT32 Rd(UINTN b, UINTN o) {
    if (b == CAR_BASE) return o == 0x10 ? car_enb : 0;
    return *pin(o);
}
static void Wr(UINTN b, UINTN o, UINT32 v) {
    if (b == 0x70003000) assert((o == 0x228 && v == 4) || (o == 0x268 && v == 5));
    else { assert(b == GPIO_BASE); *pin(o) = v; check(); }
}
static void Rm(UINTN b, UINTN o, UINT32 clear, UINT32 set) { Wr(b, o, (Rd(b, o) & ~clear) | set); }
static void Us(UINTN n) { (void)n; }

static BOOLEAN ok(void) { return ++calls != fail_at; }
static BOOLEAN R288Read16(UINT8 r, UINT16 *v, UINT32 *s) {
    *s = 0;
    BOOLEAN rail = (pins[0] & BIT3) && armed();
    bm[BM_STATUS1] = bm[BM_STATUS2] = 0;
    if (port == CHARGER) bm[BM_STATUS1] = BM_INSERT | BM_VSAFE;
    else if (port != EMPTY && armed()) {
        bm[BM_STATUS1] = BM_INSERT | BM_SRC_MODE;
        bm[BM_STATUS2] = BM_OTG_INSERT;
        if (port == POWERED_DEVICE) bm[BM_STATUS1] |= BM_VSAFE;
        if (rail && port == DEVICE) bm[BM_STATUS1] |= BM_VSAFE | BIT15;
        if (rail && port == SHORTED) bm[BM_STATUS1] |= 1;
    }
    *v = bm[r];
    return ok();
}
static BOOLEAN R288Write16(UINT8 r, UINT16 v, UINT32 *s) {
    *s = 0;
    assert(r == BM_CONFIG1 || r == BM_VENDOR_CONFIG);
    if (!ok()) return FALSE;
    bm[r] = v; check();
    return TRUE;
}
static BOOLEAN R288Read8(UINT8 a, UINT8 r, UINT8 *v, UINT32 *s) {
    *s = 0;
    assert(a == BQ_ADDR);
    bq[BQ_SYS_STAT] = port == CHARGER ? 0x44 : 0;
    *v = bq[r];
    return ok();
}
static BOOLEAN R288Write8(UINT8 a, UINT8 r, UINT8 v, UINT32 *s) {
    *s = 0;
    assert(a == BQ_ADDR && (r == BQ_PWR_ON || r == BQ_TERM_TIMER));
    if (!ok()) return FALSE;
    bq[r] = v; check();
    return TRUE;
}
#undef BASE_ADDR
#define BASE_ADDR i2c_regs
#define CNFG 0
static void R288SaveI2cController(volatile UINT32 *b) { (void)b; }
static void R288RestoreI2cController(void) {}
static BOOLEAN R288LoadI2cConfig(void) { return TRUE; }
static void i2c_init(UINT32 bus) { assert(bus == I2C_1 && car_enb); }
#include "Drivers/UsbPowerAuditDxe/t214/iowa-vbus.h"

static void reset(int p) {
    port = p; calls = 0; powered = FALSE;
    memset(pins, 0, sizeof pins);
    bm[BM_FW_TYPE] = 0x0603; bm[BM_FW_REV] = 0x0D7C;
    bm[BM_CONFIG1] = BM_SPDSRC_MASK | 0x21; bm[BM_VENDOR_CONFIG] = BM_OCP_DISABLE;
    bq[BQ_REVISION] = 0x2F; bq[BQ_PWR_ON] = 0x1B; bq[BQ_TERM_TIMER] = 0x9A; bq[BQ_FAULT] = 0;
}
static BOOLEAN is_on(void) { return (pins[0] & BIT3) && (pins[1] & BIT5); }
static BOOLEAN is_off(void) { return !(pins[0] & BIT3) && !(pins[1] & BIT5); }
static BOOLEAN charging(void) { return (bq[BQ_PWR_ON] & BQ_CHARGE_MODE_MASK) == BQ_CHARGE_MODE; }

int main(void) {
    reset(DEVICE);
    IowaPortPower();
    assert(is_on() && armed() && bq[BQ_PWR_ON] == 0x2B && !(bq[BQ_TERM_TIMER] & BQ_WATCHDOG_MASK));
    unsigned total = calls;

    for (int p = EMPTY; p <= DEAD_RAIL; p++) {
        if (p == DEVICE) continue;
        reset(p);
        bq[BQ_PWR_ON] = 0x2B; // boost left on by an earlier boot
        IowaPortPower();
        assert(is_off() && charging() && bm[BM_CONFIG1] == (BM_SPDSRC_MASK | 0x21));
        assert(powered == (p == SHORTED || p == DEAD_RAIL));
    }

    reset(DEVICE); bm[BM_FW_TYPE] = 1; IowaPortPower(); assert(!powered && calls == 4);
    reset(DEVICE); bq[BQ_REVISION] = 0; IowaPortPower(); assert(!powered && calls == 4);
    reset(DEVICE); bq[BQ_FAULT] = BIT6; IowaPortPower(); assert(is_off() && charging());
    reset(DEVICE); car_enb = 0; IowaPortPower(); assert(!powered && !calls); car_enb = BIT12;

    // One failed transfer at any point must end with the port fully on or fully off.
    for (fail_at = 1; fail_at <= total; fail_at++) {
        reset(DEVICE);
        IowaPortPower();
        assert(is_off() && charging());
    }
    puts("USB port power: PASS");
}
