// Runs the whole Wi-Fi start-up of the Iowa firmware (WifiPrepare.efi, only built with -D SWITCH_WIFI_IOWA) and then the
// clock part of the USB one on one simulated board: rail, clocks, PCIe and a BCM4356. Built and started by
// test_usb_clocks.sh, which compiles this file twice, because both applications define the same helpers.
#include <assert.h>
#define SWITCH_BOARD_IOWA 1
#ifdef USB_PART
#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/IoLib.h>
#include <Library/I2cLib.h>
#define CAR_BASE 0x60006000
#include "Drivers/UsbPowerAuditDxe/t214/iowa-clocks.h"
int usb_starts(void) { return IowaUsbPrepareClocks() == EFI_SUCCESS; }
#else
#define WIFI_AUTO_PROBE 1
#define WIFI_PREPARE 1
#include "Drivers/WifiBtApp/WifiBt.c"
int printf(const char *, ...);
int usb_starts(void);

enum { NONE, NO_RAIL, NO_PARTITION, NO_PLLE, NO_CALIBRATION, NO_LINK, NO_CHIP, OTHER_CHIP, BAD_CORES, NO_BANKS, NO_ASID, NO_ROUTE, FAULTS };
static int fault;
static UINT8 pmic[256];
static UINTN now, reset_low_since, chip_on_since;

// Registers that only keep what is written, by page
static struct { UINTN base; UINT32 r[1024]; } pages[] = {
    {0x60006000}, {0x7000E000}, {0x70003000}, {0x6000D000}, {0x7009F000}, {0x60004000}, {0x70019000}, {0x70000000},
    {0x7000F000}, {0x01000000}, {0x01001000}, {0x01002000}, {0x01003000}, {0x02000000} };
static UINT32 *reg(UINTN a) {
    for (unsigned i = 0; i < ARRAY_SIZE(pages); i++) if (pages[i].base == (a & ~0xFFFul)) return &pages[i].r[(a & 0xFFF) / 4];
    printf("unknown address %lx\n", (unsigned long)a);
    assert(0);
}
#define CAR(o) (*reg(CAR_BASE + (o)))
#define PAD(o) (*reg(PX_PADCTL + (o)))
#define GPIOH(o) (*reg(GPIO_BASE + (o)))
#define AFI(o) (*reg(PEX_AFI + (o)))

static int pin(UINT32 p) { return (GPIOH(GPIO_H_CNF) & GPIOH(GPIO_H_OE) & p) ? !!(GPIOH(GPIO_H_OUT) & p) : -1; }
static int rail(void) { return (pmic[0x25] & 0xC0) == 0xC0 && fault != NO_RAIL; }
static int link(void) {
    return fault != NO_LINK && rail() && (pmic[0x40] & 0x10) && pin(H0) == 0 && pin(H1) == 1 && now - chip_on_since >= 100000 &&
           !(CAR(CAR_RST_U) & (PX_U_PEX | PX_U_AFI | PX_U_PCIEX)) && (CAR(PX_CAR_PLLE_MISC) & BIT11) &&
           (PAD(PAD_UPHY_PLL_P0_1) & BIT15) && (PAD(PAD_USB3_PAD_MUX) & BIT1) && !(PAD(PAD_USB3_PAD_MUX) & (3u << 12)) &&
           !(PAD(PAD_ELPG_PROGRAM1) >> 29) && (AFI(AFI_PEX1_CTRL) & (BIT0 | BIT3)) == (BIT0 | BIT3);
}

// The chip: configuration space, and its inner bus behind BAR0
static UINT32 config[64], inner[2048];
static UINT32 *cell(UINT32 a) { // the few addresses inside the chip that are used
    static UINT32 keys[2048];
    for (unsigned i = 0; i < 2048; i++) {
        if (!keys[i]) keys[i] = a;
        if (keys[i] == a) return &inner[i];
    }
    assert(0);
}
static UINT32 cores[] = { 0x4bf83e01, 0x2a004211, 3, 0x18002005, 0x18100085, 0x181020c5, 0x4bf81201, 0x07080201, 0x18001005, 0x18101085,
                          0x4bf83c01, 0x05004211, 3, 0x18003005, 0x181030c5, 0xf };
static void chip_reset(void) {
    ZeroMem(config, sizeof config); ZeroMem(inner, sizeof inner);
    config[0] = 0x43EC14E4; config[4] = config[6] = 4; // two 64 bit BARs: 32 KiB and 4 MiB
    *cell(0x18000000) = fault == OTHER_CHIP ? 0x00024354 : 0x00024356;
    *cell(0x180000FC) = 0x18109000;
    for (unsigned i = 0; i < ARRAY_SIZE(cores); i++) *cell(0x18109000 + 4 * i) = cores[i];
    if (fault == BAD_CORES) *cell(0x18109000) = 0xf;
    *cell(0x18002004) = fault == NO_BANKS ? 0 : 0x24; *cell(0x18002044) = 15; // six times 128 KiB
    *cell(0x18003000 + 0x4C) = 0xFF;
}
static UINT32 *config_of(UINTN a) {
    UINT32 to = (AFI(AFI_FPCI_BAR0) - 0xFE100000u) << 8;
    if (to != 1u << 16 || !link() || fault == NO_CHIP || (a & 0xF00)) return NULL; // only 01:00.0 is there
    return &config[(a & 0xFF) / 4];
}
static UINT32 *memory_of(UINTN a) {
    UINT32 bar0 = config[4] & ~15u;
    UINT32 window = *reg(PEX_RP_BASE + PEX_PORT * 0x1000 + 0x20);
    assert(link() && (config[1] & 2) && bar0 && a >= bar0 && a < bar0 + 0x1000); // anything else is a bus error
    assert((UINT32)a >> 16 >= (window & 0xFFF0) && (a >> 16) <= (window >> 16 | 15));
    return cell(config[32] + (UINT32)(a & 0xFFF));
}

static void check_powered(UINTN a) { // a PCIe register without power, clock or out of reset hangs the CPU
    if (a >> 14 != 0x01000000 >> 14 && a >> 12 != 0x02000) return;
    assert(*reg(PX_PMC + PX_PMC_PG_STATUS) & 1u << PX_PG_PCIE);
    assert(!(CAR(CAR_RST_U) & PX_U_AFI) && (CAR(CAR_ENB_U) & PX_U_AFI));
    if (a < PEX_AFI) assert(!(CAR(CAR_RST_U) & PX_U_PEX) && (CAR(CAR_ENB_U) & PX_U_PEX));
}
UINT32 EFIAPI MmioRead32(UINTN a) {
    assert(a >> 16 != 0x700B && a != PINMUX_BASE + PM_WIFI_WAKE);
    check_powered(a);
    if (a >= PEX_MEM_BASE && a < PEX_MEM_BASE + PEX_MEM_SIZE) return *memory_of(a);
    if (a >> 12 == PEX_CS >> 12) return config_of(a) ? *config_of(a) : MAX_UINT32;
    if (a >= PX_PADCTL && a < PX_PADCTL + 0x1000) assert((CAR(PX_CAR_ENB_W) & PX_W_XUSB) && !(CAR(PX_CAR_RST_W) & PX_W_PADCTL));
    UINT32 v = *reg(a);
    if (a == PEX_RP_BASE + PEX_PORT * 0x1000 + RP_VEND_XP && link()) v |= BIT30;
    if (a == PEX_RP_BASE + PEX_PORT * 0x1000 + RP_LINK_CTL_STATUS && link()) v |= 0x20000000;
    return v;
}
UINT32 EFIAPI MmioWrite32(UINTN a, UINT32 v) {
    assert(a >> 16 != 0x700B && a != PINMUX_BASE + PM_WIFI_WAKE);
    check_powered(a);
    if (a >= PEX_MEM_BASE && a < PEX_MEM_BASE + PEX_MEM_SIZE) return *memory_of(a) = v;
    if (a >> 12 == PEX_CS >> 12) {
        UINT32 *c = config_of(a);
        if (!c || c == config) return v;
        if (c == &config[1]) assert(!(v & 4)); // the chip must not write to memory before Windows is ready for it
        if (c == &config[4]) v = (v & ~0x7FFFu) | 4;
        if (c == &config[6]) v = (v & ~0x3FFFFFu) | 4;
        return *c = v;
    }
    if (a >> 12 == PINMUX_BASE >> 12) assert(a >= PINMUX_BASE + PM_WIFI_EN && a <= PINMUX_BASE + PM_WIFI_RST);
    if (a >> 12 == GPIO_BASE >> 12) {
        assert(a == GPIO_BASE + GPIO_H_CNF || a == GPIO_BASE + GPIO_H_OUT || a == GPIO_BASE + GPIO_H_OE);
        assert(!((*reg(a) ^ v) & ~(UINT32)(H0 | H1))); // Bluetooth has the next pins
        int was = pin(H1);
        *reg(a) = v;
        if (was != 0 && pin(H1) == 0) { reset_low_since = now; chip_reset(); }
        if (was == 0 && pin(H1) == 1) { assert(now - reset_low_since >= 10000); chip_on_since = now; }
        return v;
    }
    if (a == PX_PMC + PX_PMC_PG_TOGGLE) { if (fault != NO_PARTITION) *reg(PX_PMC + PX_PMC_PG_STATUS) ^= 1u << (v & 31); return v; }
    if (a == 0x70019238 && fault == NO_ASID && !v) return v;
    if (a >> 12 == SWIFI_LIC_BASE >> 12) {
        assert(v == SWIFI_LIC_MASK || a == SWIFI_LIC_BASE + 0x2C); // no other interrupt may change
        if (a == SWIFI_LIC_BASE + 0x24 && fault != NO_ROUTE) *reg(SWIFI_LIC_BASE + 0x20) |= v;
        if (a == SWIFI_LIC_BASE + 0x28) *reg(SWIFI_LIC_BASE + 0x20) &= ~v;
        if (a == SWIFI_LIC_BASE + 0x2C) assert(!((*reg(a) ^ v) & ~(UINT32)SWIFI_LIC_MASK));
    }
    if (a == PX_PADCTL + PAD_UPHY_PLL_P0_1) v = (v & ~BIT15) | ((v & BIT3) && rail() ? BIT15 : 0);
    if (a == PX_PADCTL + PAD_UPHY_PLL_P0_2) v = (v & ~BIT1) | ((v & BIT0) && rail() && fault != NO_CALIBRATION ? BIT1 : 0);
    if (a == PX_PADCTL + PAD_UPHY_PLL_P0_8) v = (v & ~BIT31) | ((v & BIT12) ? BIT31 : 0);
    *reg(a) = v;
    if (a >> 12 == CAR_BASE >> 12) {
        static const struct { UINT32 set, clear, state; } gates[] = {
            { CAR_ENB_U_SET, 0x334, CAR_ENB_U }, { CAR_RST_U_SET, CAR_RST_U_CLR, CAR_RST_U }, { PEX_CAR_ENB_V_SET, 0x444, 0x360 },
            { PX_CAR_ENB_W_SET, 0x44C, PX_CAR_ENB_W }, { PX_CAR_RST_W_SET, PX_CAR_RST_W_CLR, PX_CAR_RST_W }, { 0x2A8, PX_CAR_RST_Y_CLR, PX_CAR_RST_Y } };
        for (unsigned i = 0; i < ARRAY_SIZE(gates); i++) {
            if (a == CAR_BASE + gates[i].set) CAR(gates[i].state) |= v;
            if (a == CAR_BASE + gates[i].clear) CAR(gates[i].state) &= ~v;
        }
        if (a == CAR_BASE + PX_CAR_PLLE_BASE && (v & BIT31) && fault != NO_PLLE) CAR(PX_CAR_PLLE_MISC) |= BIT11;
    }
    return v;
}
int i2c_recv_buf_small(UINT8 *p, UINT32 n, UINT32 bus, UINT32 chip, UINT32 r) {
    assert(n == 1 && bus == I2C_5 && chip == 0x3C);
    pmic[0x26] = rail() ? 0xCB : 0xC3;
    *p = pmic[r];
    return 1;
}
UINT8 i2c_recv_byte(UINT32 bus, UINT32 chip, UINT32 r) { UINT8 v; i2c_recv_buf_small(&v, 1, bus, chip, r); return v; }
UINT32 i2c_send_byte(UINT32 bus, UINT32 chip, UINT32 r, UINT8 v) {
    assert(bus == I2C_5 && chip == 0x3C && (r == 0x25 || r == 0x47 || r == 0x40)); // LDO1 and the 32 kHz clock
    if (r == 0x25) assert((v & 0x3F) == 0x0A);                                     // never another voltage
    if (r == 0x47) assert(v == pmic[r]);
    if (r == 0x40) assert(v == (pmic[r] | 0x10));
    pmic[r] = v;
    if (!rail()) PAD(PAD_UPHY_PLL_P0_1) &= ~BIT15; // the PHY loses its lock
    return 1;
}
VOID i2c_init(UINT32 bus) { assert(bus == I2C_5); }

UINTN EFIAPI MicroSecondDelay(UINTN us) { now += us; return us; }
static EFI_STATUS EFIAPI stall(UINTN us) { now += us; return EFI_SUCCESS; }
static EFI_BOOT_SERVICES services = { .Stall = stall };
EFI_BOOT_SERVICES *gBS = &services;
UINTN EFIAPI Print(const CHAR16 *f, ...) { (void)f; return 0; }
UINTN EFIAPI UnicodeVSPrint(CHAR16 *b, UINTN n, const CHAR16 *f, VA_LIST l) { (void)n; (void)f; (void)l; *b = 0; return 0; }
UINTN EFIAPI AsciiSPrint(CHAR8 *b, UINTN n, const CHAR8 *f, ...) { (void)n; (void)f; *b = 0; return 0; }
EFI_STATUS EFIAPI FileHandleWrite(EFI_FILE_HANDLE f, UINTN *n, VOID *p) { (void)f; (void)n; (void)p; return EFI_SUCCESS; }
EFI_STATUS EFIAPI FileHandleFlush(EFI_FILE_HANDLE f) { (void)f; return EFI_SUCCESS; }
VOID EFIAPI MemoryFence(VOID) {}
VOID *EFIAPI ZeroMem(VOID *p, UINTN n) { return __builtin_memset(p, 0, n); }
VOID *EFIAPI CopyMem(VOID *to, const VOID *from, UINTN n) { return __builtin_memmove(to, from, n); }
static UINT32 pool[1024]; static int pool_used;
VOID *EFIAPI AllocatePool(UINTN n) { assert(n <= sizeof pool && !pool_used); pool_used = 1; return pool; }
VOID EFIAPI FreePool(VOID *p) { assert(p == pool && pool_used); pool_used = 0; }

static void board(int f, int number) { // as Hekate hands it over
    for (unsigned i = 0; i < ARRAY_SIZE(pages); i++) ZeroMem(pages[i].r, sizeof pages[i].r);
    ZeroMem(pmic, sizeof pmic);
    pmic[0x25] = 0x0A; pmic[0x47] = 0xF8; pmic[0x19] = 0x60; pmic[0x40] = 0x1E & ~0x10;
    fault = f; now = 1000000; pool_used = 0;
    *reg(WINX_APB_MISC_GP_HIDREV) = 0x2120;
    *reg(WINX_FUSE_BASE + WINX_FUSE_RESERVED_ODM4) = (UINT32)number << 16;
    CAR(0x14) = BIT15; CAR(PX_CAR_OSC_CTRL) = 5u << 28;
    CAR(CAR_RST_U) = PX_U_PEX | PX_U_AFI | PX_U_PCIEX; CAR(PX_CAR_RST_W) = PX_W_PADCTL | PX_W_XUSB; CAR(PX_CAR_RST_Y) = PX_Y_UPHY;
    PAD(PAD_ELPG_PROGRAM1) = 7u << 29; PAD(PAD_UPHY_PLL_P0_1) = BIT0 | 3u << 1;
    *reg(0x70019238) = 0x80000005; *reg(SWIFI_LIC_BASE + 0x2C) = 0xFF; *reg(SWIFI_LIC_BASE + 0x20) = 0x30;
    chip_reset();
}

int main(void) {
    board(NONE, 2); // another model: hands off
    assert(WifiPrepareMain(NULL, NULL) == EFI_UNSUPPORTED && pmic[0x25] == 0x0A && !GPIOH(GPIO_H_CNF));

    board(NONE, 1);
    GPIOH(GPIO_H_OE) = H2; // Must preserve the existing PH2 direction, even when it is an output.
    assert(WifiPrepareMain(NULL, NULL) == EFI_SUCCESS);
    assert(link() && pmic[0x25] == 0xCA && (config[1] & 6) == 2);
    assert(*cell(0x18102408) & 0x20 && !*cell(0x18102800)); // its processor waits
    assert(*cell(0x18101800) == 1 && !*cell(0x1800304C));   // radio core in reset, no interrupts
    assert(!*reg(0x70019238) && !(*reg(SWIFI_LIC_BASE + 0x2C) & 4) && *reg(SWIFI_LIC_BASE + 0x20) == 0x34);
    assert(usb_starts() && link() && pmic[0x25] == 0xCA);   // both, and USB does not disturb Wi-Fi

    for (int f = NO_RAIL; f < FAULTS; f++) {
        board(f, 1);
        assert(WifiPrepareMain(NULL, NULL) == EFI_DEVICE_ERROR && !pool_used);
        assert(pin(H0) != 1 && pin(H1) != 1 && (CAR(CAR_RST_U) & PX_U_PCIEX) && !(config[1] & 4)); // chip off
        assert(*reg(0x70019238) == 0x80000005 && *reg(SWIFI_LIC_BASE + 0x2C) == 0xFF && *reg(SWIFI_LIC_BASE + 0x20) == 0x30);
        if (f == NO_RAIL) assert(pmic[0x25] == 0x0A);
        if (f == NO_PLLE || f == NO_CALIBRATION) continue; // USB needs the same clock and calibration
        if (f == NO_RAIL) fault = NONE;
        assert(usb_starts());
    }
    printf("Wi-Fi start-up: PASS\n");
    return 0;
}
#endif
