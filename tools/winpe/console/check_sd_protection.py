#!/usr/bin/env python3
"""Can this UEFI, or the Windows that it starts, write to the SD card? Read the answer from a finished bl33.bin. Offline.

Usage: check_sd_protection.py BL33.BIN...

The user's games and saves are on that card, partly outside of any file system. A protected firmware
  - hides the SD card (SDM1) and the console's own storage (SDM4) from Windows: _STA is 0 in the ACPI tables. SDM3 too,
    where Windows would hang because its clock is off. Nothing else in the tables or in UEFI describes an SD controller
  - refuses every write of UEFI: WriteBlocks of SdMmcDxe just returns EFI_WRITE_PROTECTED, and no other file in the
    firmware has the address of an SD controller
Anything unknown or unreadable counts as not protected. make-bl33.py and petest.sh refuse such a file.

What this does NOT cover:
  - bl31.bin. The one of the test firmware writes its log into /switchroot/nx-capture.bin on the card
  - whatever runs later and uses the controller's registers itself: a Windows driver made for that, a UEFI program from the
    card or from USB, the mm command of the UEFI Shell, or a loader that adds its own ACPI table (SDLOADAA64.EFI)
  - Hekate, Atmosphere and nx-connect, which write to the card as usual
  - a file that hides an address on purpose. This finds mistakes, not attacks
Exit codes: 0 all files are protected, 1 one is not, 2 wrong use or unreadable file
"""
import lzma, struct, sys, uuid

LZMA = uuid.UUID("ee4e5898-3914-4259-9d6e-dc7bd79403cf").bytes_le
CRC32 = uuid.UUID("fc1bcdb0-7d31-49aa-936a-a4600d9dd083").bytes_le
READ_ONLY = {0xD2800100, 0xF2F00000}, 0xD65F03C0  # mov x0, #8; movk x0, #0x8000, lsl #48 (either order); ret

CONTROLLERS = [struct.pack("<I", 0x700B0000 + n) for n in (0, 0x200, 0x400, 0x600)]
SIGNS = [b"PNP0D40", b"NVD0D40", b"NVDA0101", b"\x0c\x41\xd0\x0d\x40", *CONTROLLERS]  # how a table can describe an SD controller


def sections(data):
    """(type, content) of all sections of a firmware file, also inside compressed ones."""
    at, found = 0, []
    while at + 4 <= len(data):
        size, kind, head = int.from_bytes(data[at:at + 3], "little"), data[at + 3], 4
        if size == 0xFFFFFF:
            size, head = struct.unpack_from("<I", data, at + 4)[0], 8
        if size < head or at + size > len(data):
            raise ValueError("damaged section")
        body = data[at + head:at + size]
        if kind == 2:  # with a GUID
            if body[:16] not in (LZMA, CRC32):
                raise ValueError("a section in an unknown format")
            inner = data[at + struct.unpack_from("<H", body, 16)[0]:at + size]
            found += sections(lzma.decompress(inner, lzma.FORMAT_ALONE) if body[:16] == LZMA else inner)
        elif kind == 0x17:
            found += volume(body)
        elif kind == 1:
            raise ValueError("a section in an unknown compression")
        else:
            found.append((kind, body))
        at += size + 3 & ~3
    return found


def volumes(firmware):
    """The same for a whole image."""
    at, found = firmware.find(b"_FVH"), []
    if at < 40:
        raise ValueError("no firmware volume")
    while at >= 40:
        found += volume(firmware[at - 40:])
        at = firmware.find(b"_FVH", at - 40 + struct.unpack_from("<Q", firmware, at - 8)[0])
    return found


def volume(data):
    """The same for all files of a firmware volume."""
    length, = struct.unpack_from("<Q", data, 32)
    at, extra = struct.unpack_from("<H", data, 48)[0], struct.unpack_from("<H", data, 52)[0]
    if data[40:44] != b"_FVH" or length > len(data):
        raise ValueError("damaged firmware volume")
    if extra:
        at = extra + struct.unpack_from("<I", data, extra + 16)[0]
    files = []
    at = at + 7 & ~7
    while at + 24 <= length and data[at:at + 24] != b"\xff" * 24:
        size, head = int.from_bytes(data[at + 20:at + 23], "little"), 24
        if data[at + 19] & 1:
            size, head = struct.unpack_from("<Q", data, at + 24)[0], 32
        if size < head or at + size > length:
            raise ValueError("damaged firmware file")
        if data[at + 18] not in (1, 0xF0):  # raw data and padding have no sections and do not run
            files += sections(data[at + head:at + size])
        at = at + size + 7 & ~7
    return files


def packages(table, start, end):
    """(start, end, name) of every device in this part of an ACPI table."""
    at = table.find(b"\x5b\x82", start, end)
    while at >= 0:
        lead = table[at + 2]
        more = lead >> 6
        size = lead & 0x3F if not more else lead & 15 | int.from_bytes(table[at + 3:at + 3 + more], "little") << 4
        name = table[at + 3 + more:at + 7 + more]
        if at + 2 + size <= end and name.isalnum():
            yield at + 7 + more, at + 2 + size, name
        at = table.find(b"\x5b\x82", at + 2, end)


def windows_sees(tables):
    """Why Windows could use an SD controller, for each one. Anything unexpected counts as visible."""
    hidden, problems = set(), []
    for table in tables:
        safe = []
        for start, end, name in packages(table, 0, len(table)):
            if name[:3] != b"SDM":
                continue
            inner = next(packages(table, start, end), (end,))[0]
            state = table.find(b"_STA", start, inner)
            if table[state - 2:state + 7] == b"\x14\x08_STA\0\xa4\0":  # Method (_STA) { Return (Zero) }
                hidden.add(name.decode())
                safe.append((start, end))
            else:
                problems.append(f"Windows can see {name.decode()}")
        for sign in SIGNS:
            at = table.find(sign)
            while at >= 0:
                if not any(start <= at < end for start, end in safe):
                    problems.append("Windows can see an SD controller")
                at = table.find(sign, at + 1)
    return sorted(set(problems)) + [f"{name} was not found" for name in ("SDM1", "SDM3", "SDM4") if name not in hidden
                                    and f"Windows can see {name}" not in problems]


def write_functions(driver):
    """Where WriteBlocks starts, for every EFI_BLOCK_IO_PROTOCOL in the data of a UEFI driver."""
    for at in range(0, len(driver) - 48, 8):
        revision, media, *calls = struct.unpack_from("<6Q", driver, at)
        if revision in (0x10000, 0x20001, 0x2001F) and not media and all(0x200 <= c < len(driver) - 16 and not c & 3 for c in calls):
            yield calls[2]


def uefi_writes(driver):
    """Why the SD driver of UEFI could write."""
    found = list(write_functions(driver))
    for start in found:
        code = struct.unpack_from("<4I", driver, start)
        code = code[1:] if code[0] == 0xD503245F else code[:3]  # bti c
        if set(code[:2]) != READ_ONLY[0] or code[2] != READ_ONLY[1]:
            return ["UEFI can write to the SD card"]
    return [] if len(found) == 1 else [f"{len(found)} SD drivers found in UEFI's SdMmcDxe, not 1"]


def uses_controller(program):
    """Does it have the address of an SD controller, or could it describe one to Windows?"""
    return any(sign in program for sign in SIGNS) or any(
        word & 0x1F800000 == 0x12800000 and word >> 5 & 0x3FFFF == 0x1700B  # movz or movk with #0x700b, lsl #16
        for word, in struct.iter_unpack("<I", program[:len(program) & ~3]))


def problems(firmware):
    found, programs = volumes(firmware), []
    for kind, body in found:
        if kind in (0x10, 0x11, 0x12):  # PE32, PIC, TE
            programs.append(["a UEFI file without a name", body])
        elif kind == 0x15 and programs:
            programs[-1][0] = body.decode("utf-16le").rstrip("\0")
    result = windows_sees([body for kind, body in found if kind == 0x19 and body[:4] in (b"DSDT", b"SSDT")])
    drivers = [body for name, body in programs if name == "SdMmcDxe"]
    result += uefi_writes(drivers[0]) if len(drivers) == 1 else [f"{len(drivers)} files called SdMmcDxe, not 1"]
    return result + [f"{name} could use the SD card too" for name, body in programs if name != "SdMmcDxe" and uses_controller(body)]


def main(args):
    if not args or args[0].startswith("-"):
        print(__doc__, file=sys.stderr)
        return 2
    worst = 0
    for name in args:
        try:
            with open(name, "rb") as file:
                data = file.read()
                bad = problems(data)
                if not bad and any(k == 0x19 and b"WSTA" in body for k, body in volumes(data)):
                    print("REQUIRES WifiPrepare.efi")
        except Exception as error:  # whatever it is, nothing is proven
            print(f"UNREADABLE {name}: {error!r}")
            worst = 2
            continue
        print(f"{'NOT PROTECTED' if bad else 'SD PROTECTED'} {name}" + "".join(f"\n  {line}" for line in bad))
        worst = max(worst, bool(bad))
    return worst


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
