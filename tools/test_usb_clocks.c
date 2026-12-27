#include <assert.h>
#include <string.h>
#undef NULL
#define SWITCH_BOARD_IOWA 1
#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/IoLib.h>
#define CAR_BASE 0x60006000
static void Print(const CHAR16 *fmt, ...) { (void)fmt; }
#define ZeroMem(p,n) memset(p,0,n)
#define MmioRead32 read_reg
#define MmioWrite32 write_reg
static UINT32 read_reg(UINTN);
static void write_reg(UINTN, UINT32);
static void delay(UINTN us) { (void)us; }
static struct { void (*Stall)(UINTN); } services = {delay}, *gBS = &services;
enum { I2C_5 = 4 };
static UINT8 pmic[256];
static BOOLEAN rail = TRUE;
static int i2c_recv_buf_small(UINT8 *buf, UINT32 size, UINT32 bus, UINT32 dev, UINT32 reg) {
    assert(size == 1 && bus == I2C_5 && dev == 0x3C);
    *buf = pmic[reg];
    return 1;
}
static UINT32 i2c_send_byte(UINT32 bus, UINT32 dev, UINT32 reg, UINT8 v) {
    // LDO1 is the only register this code may change.
    assert(bus == I2C_5 && dev == 0x3C && reg == 0x25);
    pmic[reg] = v;
    pmic[0x26] = (v >= 0xC0 && rail) ? 0xCB : 0xC3;
    return 1;
}
#include "Drivers/UsbPowerAuditDxe/t214/iowa-clocks.h"

static UINT32 car[512], pad[256], board, writes;
static BOOLEAN lock, gate, calibrate;
static UINT32 read_reg(UINTN addr) {
    if (addr == WINX_APB_MISC_GP_HIDREV) return 0x2120;
    if (addr == WINX_FUSE_BASE + WINX_FUSE_RESERVED_ODM4) return board << 16;
    if (addr >= CAR_BASE && addr < CAR_BASE + sizeof car) return car[(addr - CAR_BASE)/4];
    assert(addr >= PX_PADCTL && addr < PX_PADCTL + sizeof pad);
    assert(car[PX_CAR_ENB_W/4] & PX_W_XUSB);
    return pad[(addr - PX_PADCTL)/4];
}

static void write_reg(UINTN addr, UINT32 v) {
    writes++;
    if (addr >= CAR_BASE && addr < CAR_BASE + sizeof car) {
        UINTN off = addr - CAR_BASE;
        car[off/4] = v;
        if (off == PX_CAR_PLLE_BASE && (v & BIT31) && lock) car[PX_CAR_PLLE_MISC/4] |= BIT11;
        if (off == PX_CAR_ENB_W_SET && gate) car[PX_CAR_ENB_W/4] |= v;
        if (off == PX_CAR_RST_W_SET) car[PX_CAR_RST_W/4] |= v;
        if (off == PX_CAR_RST_W_CLR) car[PX_CAR_RST_W/4] &= ~v;
        if (off == PX_CAR_RST_Y_CLR) car[PX_CAR_RST_Y/4] &= ~v;
        return;
    }
    // Shared clock init must leave lane muxes, PCIe lane 0 and USB power alone.
    assert(addr >= PX_PADCTL + 0x360 && addr <= PX_PADCTL + 0x384);
    UINTN off = addr - PX_PADCTL;
    if (off == PAD_UPHY_PLL_P0_2 && calibrate) v = (v & ~BIT1) | ((v & BIT0) ? BIT1 : 0);
    if (off == PAD_UPHY_PLL_P0_8) v = (v & ~BIT31) | ((v & BIT12) ? BIT31 : 0);
    if (off == PAD_UPHY_PLL_P0_1 && (v & BIT3)) v |= BIT15;
    pad[off/4] = v;
}

int main(void) {
    board = 2;
    car[PX_CAR_OSC_CTRL/4] = 5u << 28;
    assert(IowaUsbPrepareClocks() == EFI_UNSUPPORTED && writes == 0);
    board = 1;
    car[PX_CAR_PLLE_MISC/4] = MAX_UINT32;
    assert(IowaUsbPrepareClocks() == EFI_NOT_READY && writes == 0);
    car[PX_CAR_PLLE_MISC/4] = 0;
    pmic[0x25] = 0x0A; pmic[0x26] = 0xC3; pmic[0x47] = 0xC0; pmic[0x19] = 0x60;
    assert(!IowaUsbSupply());                       // I2C5 clock gated
    car[0x14/4] = BIT15;
    pmic[0x25] = 0x08;
    assert(!IowaUsbSupply() && pmic[0x25] == 0x08); // unexpected voltage is never switched on
    pmic[0x25] = 0x0A;
    rail = FALSE;
    assert(IowaUsbPrepareClocks() == EFI_NOT_READY && writes == 0 && pmic[0x25] == 0x0A);
    rail = TRUE;
    assert(IowaUsbSupply() && pmic[0x25] == 0xCA);
    assert(IowaUsbSupply());                        // already on
    car[PX_CAR_PLLE_AUX/4] = BIT24;
    assert(IowaUsbPrepareClocks() == EFI_NOT_READY && writes == 0);
    car[PX_CAR_PLLE_AUX/4] = 0;
    assert(IowaUsbPrepareClocks() == EFI_NOT_READY);
    assert(!car[PX_CAR_ENB_W/4]);
    car[PX_CAR_PLLE_BASE/4] = 0;
    car[PX_CAR_RST_W/4] = PX_W_PADCTL;
    car[PX_CAR_RST_Y/4] = PX_Y_UPHY;
    lock = TRUE;
    assert(IowaUsbPrepareClocks() == EFI_NOT_READY);
    assert(car[PX_CAR_RST_W/4] == PX_W_PADCTL);
    gate = TRUE;
    assert(IowaUsbPrepareClocks() == EFI_NOT_READY);
    assert(!(pad[PAD_UPHY_PLL_P0_1/4] & BIT3));
    calibrate = TRUE;
    assert(IowaUsbPrepareClocks() == EFI_SUCCESS);
    assert(!(car[PX_CAR_XUSBIO_PLL/4] & BIT24));
    assert(!(car[PX_CAR_PLLE_AUX/4] & BIT24));
    car[PX_CAR_XUSBIO_PLL/4] |= BIT24;
    assert(IowaUsbPrepareClocks() == EFI_SUCCESS);
    for (unsigned i = 0; i < 4; ++i) {
        car[PX_CAR_RST_W/4] = (i & 1) ? BIT14 : 0;
        car[PX_CAR_RST_Y/4] = (i & 2) ? BIT13 : 0;
        assert(IowaUsbCheckClocks() == (i ? EFI_NOT_READY : EFI_SUCCESS));
    }
}
