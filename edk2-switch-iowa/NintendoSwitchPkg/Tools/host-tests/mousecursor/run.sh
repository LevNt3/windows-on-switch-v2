#!/bin/bash
# Host test of Drivers/MouseCursorDxe/MouseCursorDxe.c against a fake GOP framebuffer and fake pointer.
set -e
cd "$(dirname "$0")"
binary=$(mktemp)
trap 'rm -f "$binary"' EXIT
gcc -I shim -I ../../../Include -o "$binary" t.c
"$binary"
