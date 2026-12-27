/* SPDX-License-Identifier: GPL-2.0-only */
#include "../../../Platforms/Switch/SwitchBoardDetect.h"
STATIC UINT32 Rd (UINTN B, UINTN O) { return MmioRead32 (B + O); }
STATIC VOID Wr (UINTN B, UINTN O, UINT32 V) { MmioWrite32 (B + O, V); }
STATIC VOID Us (UINTN N) { gBS->Stall (N); }
#define Log(...) do { Print (__VA_ARGS__); Print (L"\r\n"); } while (0)
#include "../../WifiBtApp/TegraUphy.h"
#undef Log

STATIC EFI_STATUS IowaUsbCheckClocks (VOID)
{
  // Never touch the USB pads if their clock or reset state is invalid.
  UINT32 Plle = MmioRead32 (CAR_BASE + 0xEC);
  UINT32 ResetW = MmioRead32 (CAR_BASE + 0x35C);
  UINT32 ResetY = MmioRead32 (CAR_BASE + 0x2A4);
  if (Plle == MAX_UINT32 || !(Plle & BIT11) || (ResetW & BIT14) || (ResetY & BIT13)) {
    Print (L"XUSB needs shared clock setup: PLLE_MISC=%08x RST_W=%08x RST_Y=%08x\r\n",
           Plle, ResetW, ResetY);
    return EFI_NOT_READY;
  }
  return EFI_SUCCESS;
}

STATIC BOOLEAN IowaPmicRead (UINT32 Register, UINT8 *Value)
{
  return i2c_recv_buf_small (Value, 1, I2C_5, 0x3C, Register) != 0;
}

// MAX77620 LDO1 (1.05 V) feeds the UPHY and USB pads. Hekate leaves it off, and calibration then times out.
STATIC BOOLEAN IowaUsbSupply (VOID)
{
  UINT8 Config, Power, Fps, Sd3;
  // The I2C library waits forever on a gated controller.
  if (!(Rd (CAR_BASE, 0x14) & BIT15) || (Rd (CAR_BASE, 0x08) & BIT15)) return FALSE;
  if (!IowaPmicRead (0x25, &Config) || !IowaPmicRead (0x26, &Power) ||
      !IowaPmicRead (0x47, &Fps) || !IowaPmicRead (0x19, &Sd3)) return FALSE;
  // Only switch on a rail already set to 1.05 V and under software control, with shared SD3 at 1.8 V.
  if ((Config & 0x3F) != 0x0A || (Fps & 0xC0) != 0xC0 || Sd3 != 0x60) return FALSE;
  if ((Config & 0xC0) == 0xC0) return (Power & BIT3) != 0;
  if (i2c_send_byte (I2C_5, 0x3C, 0x25, 0xCA)) {
    Us (2000);
    if (IowaPmicRead (0x26, &Power) && (Power & BIT3)) return TRUE;
  }
  i2c_send_byte (I2C_5, 0x3C, 0x25, Config);
  return FALSE;
}

STATIC EFI_STATUS IowaUsbPrepareClocks (VOID)
{
  if (!PexIsB01 () || WinxSwitchDetectBoard ().Board != WinxSwitchBoardIowa ||
      (Rd (CAR_BASE, PX_CAR_OSC_CTRL) >> 28) != 5) return EFI_UNSUPPORTED;
  UINT32 Misc = Rd (CAR_BASE, PX_CAR_PLLE_MISC);
  if (Misc == MAX_UINT32) return EFI_NOT_READY;
  if (!IowaUsbSupply ()) {
    Print (L"XUSB supply LDO1 is off or has unexpected settings.\r\n");
    return EFI_NOT_READY;
  }
  // With no PCIe client, keep PLLE driven while the USB host is still gated.
  if (!(Misc & BIT11)) {
    if ((Rd (CAR_BASE, PX_CAR_PLLE_AUX) & BIT24) ||
        (Rd (CAR_BASE, PX_CAR_PLLE_BASE) & BIT31)) return EFI_NOT_READY;
    Rm (CAR_BASE, PX_CAR_PLLE_AUX, 0, BIT4 | BIT6);
    Us (1);
    if (!PlleEnable () || !(Rd (CAR_BASE, PX_CAR_PLLE_MISC) & BIT11)) return EFI_NOT_READY;
    Rm (CAR_BASE, PX_CAR_PLLE_AUX, 0, BIT3);
  }
  if ((Rd (CAR_BASE, PX_CAR_XUSBIO_PLL) & BIT24) &&
      ((Rd (CAR_BASE, PX_CAR_RST_W) & (PX_W_XUSB | PX_W_PADCTL)) ||
       !(Rd (CAR_BASE, PX_CAR_ENB_W) & PX_W_XUSB))) return EFI_NOT_READY;
  if (!UphyCalibrate (FALSE) || EFI_ERROR (IowaUsbCheckClocks ())) return EFI_NOT_READY;
  UINT32 Pll = Rd (PX_PADCTL, PAD_UPHY_PLL_P0_1);
  if (Pll == MAX_UINT32 || !(Pll & BIT15)) return EFI_NOT_READY;
  return EFI_SUCCESS;
}
