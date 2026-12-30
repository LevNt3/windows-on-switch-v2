#!/usr/bin/env python3
"""Does check_sd_protection.py notice each missing protection? Uses the normal firmware in edk2-switch-iowa/out/, which has none."""
import struct, sys
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_sd_protection as check

FIRMWARE = (Path(__file__).resolve().parents[3] / "edk2-switch-iowa/out/bl33.bin").read_bytes()
VISIBLE, HIDDEN = b"\x14\x09_STA\0\xa4\x0a\x0f", b"\x14\x08_STA\0\xa4\0\xa3"
REFUSE = struct.pack("<3I", 0xD2800100, 0xF2F00000, 0xD65F03C0)
unpacked = check.volume(FIRMWARE[FIRMWARE.find(b"_FVH") - 40:])
TABLE = next(i for i, (kind, body) in enumerate(unpacked) if kind == 0x19 and body[:4] == b"DSDT")
DRIVER = next(i for i, (kind, body) in enumerate(unpacked) if kind == 0x15 and body.startswith("SdMmcDxe\0".encode("utf-16le"))) - 1


def swap(parts, index, at, new):
    kind, body = parts[index]
    parts[index] = kind, body[:at] + new + body[at + len(new):]


def judge(*without, extra=()):
    """Protect the firmware, except for what is named, and ask the checker."""
    parts = list(unpacked)
    for name in b"SDM1", b"SDM3", b"SDM4":
        table = parts[TABLE][1]
        device = table.index(name)
        at = min(i for i in (table.find(VISIBLE, device), table.find(HIDDEN[:-1], device)) if i >= 0)
        if name in without:
            swap(parts, TABLE, at, VISIBLE)
        elif table[at + 1] == 9:
            swap(parts, TABLE, at, HIDDEN)
    if "write" not in without:
        swap(parts, DRIVER, next(check.write_functions(parts[DRIVER][1])), REFUSE)
    if "driver" in without:
        del parts[DRIVER:DRIVER + 2]
    original, check.volume = check.volume, lambda data: parts + list(extra)
    try:
        return check.problems(FIRMWARE)
    finally:
        check.volume = original


assert judge() == [], judge()
assert "Windows can see SDM1" in judge(b"SDM1") and "Windows can see SDM3" in judge(b"SDM3")
assert judge("write") == ["UEFI can write to the SD card"]
assert judge("driver") == ["0 files called SdMmcDxe, not 1"]
for name in b"PNP0D40\0", b"\x0c\x41\xd0\x0d\x40":  # a second description of the controller, in another table
    assert judge(extra=[(0x19, b"SSDT" + bytes(32) + b"\x5b\x82\x12SDX1\x08_CID" + name)]) == ["Windows can see an SD controller"]
assert len(check.problems(FIRMWARE)) >= 3
for damaged in FIRMWARE[:0x50000], FIRMWARE[:0x1000]:
    try:
        check.problems(damaged)
    except ValueError:
        continue
    raise AssertionError("damaged firmware was judged")
print("PASS")
