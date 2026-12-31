// SPDX-License-Identifier: BSD-2-Clause-Patent
// Lets UEFI read USB drives (-D SWITCH_USB_DRIVES=TRUE). UsbPrepare.efi has started the xHCI controller and left it stopped,
// so EDK2's own drivers only have to be told about it. They stop it again when Windows takes over.
STATIC UINTN IowaUsbCount (BOOLEAN DrivesOnly)
{
  EFI_HANDLE *Handles;
  UINTN Count, Index, Found = 0;
  VOID *BlockIo;
  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiUsbIoProtocolGuid, NULL, &Count, &Handles))) return 0;
  for (Index = 0; Index < Count; ++Index) {
    if (!DrivesOnly || !EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiBlockIoProtocolGuid, &BlockIo))) Found++;
  }
  FreePool (Handles);
  return Found;
}

STATIC EFI_STATUS IowaUsbDrives (VOID)
{
  EFI_HANDLE Controller = NULL;
  EFI_STATUS Status = RegisterNonDiscoverableMmioDevice (
                        NonDiscoverableDeviceTypeXhci, NonDiscoverableDeviceDmaTypeNonCoherent,
                        NULL, &Controller, 1, (UINTN)0x70090000, (UINTN)0x8000);
  if (!EFI_ERROR (Status)) Status = gBS->ConnectController (Controller, NULL, NULL, TRUE);
  if (EFI_ERROR (Status)) return Status;
  // A timer looks for devices, and a drive needs seconds to start. Nothing at all after 2 s: the port is empty.
  for (UINTN Tenths = 0; Tenths < 100 && IowaUsbCount (TRUE) == 0; ++Tenths) {
    if (Tenths >= 20 && IowaUsbCount (FALSE) == 0) break;
    gBS->Stall (100000);
  }
  Print (L"USB in UEFI: %u devices, %u drives\r\n", (UINT32)IowaUsbCount (FALSE), (UINT32)IowaUsbCount (TRUE));
  return EFI_SUCCESS;
}
