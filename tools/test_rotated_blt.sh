#!/usr/bin/env bash
# Run the firmware's rotated GOP copy against a snapshot, including overlapping rectangles.
set -euo pipefail
cd "$(dirname "$0")/../edk2-switch-iowa/NintendoSwitchPkg"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
sed -n '/^\/\* Map a landscape pixel/,/^EFIAPI/{ /^EFIAPI/!p; }' Drivers/SimpleFbDxe/SimpleFbDxe.c |
  head -n -2 > "$tmp/blt.inc"
cat > "$tmp/test.c" <<'C'
#include <assert.h>
#include <Uefi.h>
#include <Protocol/GraphicsOutput.h>
#define FB_BYTES_PER_PIXEL 4
#define CopyMem memmove
static UINTN mNativeWidth = 5, mNativeHeight = 7;
static struct { UINTN FrameBufferBase; } mDisplayMode;
#include "blt.inc"

int main(void) {
    UINT32 fb[35], expected[35];
    mDisplayMode.FrameBufferBase = (UINTN)fb;
    for (unsigned w = 1; w <= 7; ++w)
    for (unsigned h = 1; h <= 5; ++h)
    for (unsigned sx = 0; sx <= 7-w; ++sx)
    for (unsigned sy = 0; sy <= 5-h; ++sy)
    for (unsigned dx = 0; dx <= 7-w; ++dx)
    for (unsigned dy = 0; dy <= 5-h; ++dy) {
        for (unsigned i = 0; i < 35; ++i) expected[i] = fb[i] = i;
        for (unsigned x = 0; x < w; ++x)
        for (unsigned y = 0; y < h; ++y)
            expected[RotatedPixel(dx+x, dy+y)-fb] = *RotatedPixel(sx+x, sy+y);
        assert(DisplayBltRotated(NULL, EfiBltVideoToVideo, sx, sy, dx, dy, w, h, 0) == EFI_SUCCESS);
        assert(!memcmp(fb, expected, sizeof fb));
    }
    assert(DisplayBltRotated(NULL, EfiBltVideoToVideo, SIZE_MAX, 0, 0, 0, 2, 1, 0) == EFI_INVALID_PARAMETER);
}
C
for rotation in 1 2; do
  gcc -O2 -Wall -Wextra -Werror -I Tools/host-tests/mousecursor/shim -DSWITCH_FB_ROTATE="$rotation" "$tmp/test.c" -o "$tmp/test"
  "$tmp/test"
done
