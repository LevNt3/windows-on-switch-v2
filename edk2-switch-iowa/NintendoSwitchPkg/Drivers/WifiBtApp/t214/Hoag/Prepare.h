/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef WIFI_T214_PREPARE_H
#define WIFI_T214_PREPARE_H
#include "power.h"
#include "../../../../Platforms/Switch/SwitchBoardDetect.h"

#ifndef WINX_BOARD_PROFILE_IOWA
STATIC BOOLEAN
T214RestoreAdapter (VOID *State)
{
  return T214PcieSupplyRestore ((WIFI_PCIE_POWER_STATE *)State);
}
#endif

EFI_STATUS EFIAPI
WifiPrepareMain (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  WIFI_PCIE_POWER_STATE Supply;
  (VOID)ImageHandle;
  (VOID)SystemTable;
  ZeroMem (&Supply, sizeof (Supply));
#ifdef WINX_BOARD_PROFILE_IOWA
  if (WinxSwitchDetectBoard ().Board != WinxSwitchBoardIowa) return EFI_UNSUPPORTED;
#endif
  i2c_init (I2C_5);
  if (!T214PcieSupplyEnable (&Supply)) {
    T214PcieSupplyRestore (&Supply);
    return EFI_DEVICE_ERROR;
  }
#ifdef WINX_BOARD_PROFILE_IOWA
  // UsbPrepare goes on with the PHY calibrated here even if Wi-Fi fails, so the rail of the PHY stays on.
  return WifiPrepareRun (&Supply, NULL);
#else
  return WifiPrepareRun (&Supply, T214RestoreAdapter);
#endif
}
#endif
