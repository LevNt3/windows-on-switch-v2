// gcc -std=gnu11 -fshort-wchar -Wall -Wextra -Werror -Wno-unused-parameter -DEFIAPI= -DNO_MSABI_VA_FUNCS -Iedk2-switch-iowa/edk2/MdePkg/Include/X64 -Iedk2-switch-iowa/edk2/MdePkg/Include -Iedk2-switch-iowa/edk2/MdeModulePkg/Include tools/test_usb_drives.c -o /tmp/test_usb_drives && /tmp/test_usb_drives
// SPDX-License-Identifier: GPL-2.0-only
// Runs the wait for USB drives in UEFI against made-up devices that appear after a while.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#undef NULL
#include <Uefi.h>
#include <Library/NonDiscoverableDeviceRegistrationLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/UsbIo.h>

EFI_GUID gEfiUsbIoProtocolGuid, gEfiBlockIoProtocolGuid;
static UINTN now, deviceAt, driveAt, connected, registered, lists;  // times in tenths of a second
static EFI_STATUS connectStatus;
static EFI_BOOT_SERVICES services, *gBS = &services;

EFI_STATUS EFIAPI RegisterNonDiscoverableMmioDevice (NON_DISCOVERABLE_DEVICE_TYPE Type, NON_DISCOVERABLE_DEVICE_DMA_TYPE Dma,
  NON_DISCOVERABLE_DEVICE_INIT Init, EFI_HANDLE *Handle, UINTN Count, ...)
{
  VA_LIST Args;
  VA_START (Args, Count);
  assert (Type == NonDiscoverableDeviceTypeXhci && Dma == NonDiscoverableDeviceDmaTypeNonCoherent && Count == 1 && *Handle == NULL);
  assert (VA_ARG (Args, UINTN) == 0x70090000 && VA_ARG (Args, UINTN) == 0x8000);
  VA_END (Args);
  *Handle = &registered;
  registered++;
  return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI Connect (EFI_HANDLE Handle, EFI_HANDLE *Driver, EFI_DEVICE_PATH_PROTOCOL *Path, BOOLEAN Recursive)
{
  assert (Handle == &registered && Recursive);
  connected++;
  return connectStatus;
}

static EFI_STATUS EFIAPI Locate (EFI_LOCATE_SEARCH_TYPE Type, EFI_GUID *Guid, VOID *Key, UINTN *Count, EFI_HANDLE **Handles)
{
  assert (Guid == &gEfiUsbIoProtocolGuid);
  if (now < deviceAt) return EFI_NOT_FOUND;
  *Handles = calloc (1, sizeof **Handles);
  *Count = 1;
  lists++;
  return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI Handle (EFI_HANDLE Device, EFI_GUID *Guid, VOID **Interface)
{
  assert (Guid == &gEfiBlockIoProtocolGuid);
  return now < driveAt ? EFI_UNSUPPORTED : EFI_SUCCESS;
}

static EFI_STATUS EFIAPI Wait (UINTN Microseconds)
{
  assert (Microseconds == 100000);
  now++;
  return EFI_SUCCESS;
}

static void FreePool (void *Buffer) { lists--; free (Buffer); }
#define Print(...) ((void)0)
#include "../edk2-switch-iowa/NintendoSwitchPkg/Library/PlatformBootManagerLib/IowaUsbDrives.h"

static void Case (UINTN Device, UINTN Drive, EFI_STATUS Status, UINTN Expected)
{
  now = connected = 0;
  deviceAt = Device;
  driveAt = Drive;
  connectStatus = Status;
  assert (IowaUsbDrives () == Status && connected == 1 && now == Expected && lists == 0);
}

int main (void)
{
  services.ConnectController = Connect;
  services.LocateHandleBuffer = Locate;
  services.HandleProtocol = Handle;
  services.Stall = Wait;
  Case (1000, 1000, EFI_SUCCESS, 20);       // empty port: 2 s
  Case (0, 0, EFI_SUCCESS, 0);              // there at once
  Case (5, 40, EFI_SUCCESS, 40);            // a slow drive
  Case (5, 1000, EFI_SUCCESS, 100);         // a keyboard, or a drive that never starts: 10 s
  Case (0, 0, EFI_NOT_FOUND, 0);            // no driver took the controller
  puts ("PASS");
}
