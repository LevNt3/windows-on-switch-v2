// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef WINX_SWITCH_BOOT_MENU_H
#define WINX_SWITCH_BOOT_MENU_H

#include <Uefi.h>
#include <Library/UefiBootManagerLib.h>

typedef EFI_STATUS (EFIAPI *WINX_SWITCH_MENU_ACTION)(IN VOID *Context);

EFI_STATUS
SwitchBootMenuRun (
  IN CONST CHAR16             *ExtraEntryName OPTIONAL,
  IN WINX_SWITCH_MENU_ACTION  ExtraEntryAction OPTIONAL,
  IN VOID                     *ExtraEntryContext OPTIONAL
  );

EFI_STATUS PrepareWindowsDevice (EFI_HANDLE Volume, CHAR16 *FileName, CONST CHAR8 Name[4]);

#ifdef SWITCH_IOWA_DIAGNOSTICS
VOID IowaBootDiagnosticShell (IN EFI_BOOT_MANAGER_LOAD_OPTION *Shell, IN UINTN OptionCount);
#endif

#endif
