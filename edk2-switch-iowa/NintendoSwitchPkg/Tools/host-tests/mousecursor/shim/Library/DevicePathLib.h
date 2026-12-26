#pragma once
#include <Protocol/DevicePath.h>
static inline EFI_DEVICE_PATH_PROTOCOL *NextDevicePathNode(EFI_DEVICE_PATH_PROTOCOL *node) {
  return (EFI_DEVICE_PATH_PROTOCOL *)((UINT8 *)node + node->Length[0] + (node->Length[1] << 8));
}
