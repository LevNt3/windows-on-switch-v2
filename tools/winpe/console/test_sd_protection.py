#!/usr/bin/env python3
"""Does check_sd_protection.py notice each missing protection, and does make-bl33.py refuse such a file? On made-up firmware."""
import importlib.util, lzma, struct, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(HERE))
import check_sd_protection as check

REFUSE, ACCEPT = (0xD503245F, 0xD2800100, 0xF2F00000, 0xD65F03C0), (0xD503245F, 0xD2800000, 0xD65F03C0, 0)


def section(kind, body):
    return ((len(body) + 4).to_bytes(3, "little") + bytes([kind]) + body).ljust(len(body) + 7 & ~3, b"\0")


def volume(*files):
    data = b""
    for kind, body in files:
        data += (bytes(18) + bytes([kind, 0]) + (len(body) + 24).to_bytes(3, "little") + b"\xf8" + body).ljust(len(body) + 31 & ~7, b"\xff")
    return struct.pack("<32xQ4sIHHHBB16x", len(data) + 72, b"_FVH", 0, 72, 0, 0, 0, 2) + data


def device(name, visible, more=b""):
    body = name + b"\x08_CID\x0dPNP0D40\0" + (b"\x14\x09_STA\0\xa4\x0a\x0f" if visible else b"\x14\x08_STA\0\xa4\0") + more
    return b"\x5b\x82" + bytes([len(body) + 1]) + body


def driver(name, code, more=b""):
    program = bytearray(0x300)
    struct.pack_into("<6Q", program, 0x100, 0x20001, 0, 0x200, 0x210, 0x220, 0x230)
    struct.pack_into("<4I", program, 0x220, *code)
    return section(0x10, bytes(program) + more) + section(0x15, (name + "\0").encode("utf-16le"))


def pretend_firmware(*without, table=b"", files=(), pack=check.LZMA, after=b""):
    """A bl33.bin with every protection, except what is named."""
    tables = b"DSDT" + bytes(32) + b"".join(device(n.encode(), n in without) for n in ("SDM1", "SDM3", "SDM4") if "no " + n not in without)
    parts = [(2, section(0x19, tables) + section(0x19, b"SSDT" + bytes(32) + table)), *files]
    if "driver" not in without:
        parts.append((7, driver("SdMmcDxe", ACCEPT if "write" in without else REFUSE)))
    inner = lzma.compress(section(0x17, volume(*parts)), lzma.FORMAT_ALONE)
    return bytes(0x1000) + volume((11, section(2, pack + struct.pack("<HH", 24, 1) + inner))) + after


def main():
    judge = lambda *a, **k: check.problems(pretend_firmware(*a, **k))
    assert judge() == [], judge()
    for name in "SDM1", "SDM3", "SDM4":
        assert f"Windows can see {name}" in judge(name) and f"{name} was not found" in judge("no " + name)
    assert judge("write") == ["UEFI can write to the SD card"]
    assert judge("driver") == ["0 files called SdMmcDxe, not 1"]
    # A second description of a controller, by name or by address, or inside of a UEFI program
    seen = ["Windows can see an SD controller"]
    for sign in b"\x0dPNP0D40\0", b"\x0dNVDA0101\0", b"\x0c\x41\xd0\x0d\x40", b"\x0c\0\0\x0b\x70", b"\x0c\0\x06\x0b\x70":
        assert judge(table=sign) == seen, sign
        assert judge(files=[(7, driver("Loader", REFUSE, sign))]) == ["Loader could use the SD card too"], sign
    assert judge(table=device(b"SDMX", True)) == ["Windows can see SDMX"] + seen
    for code in 0x52AE0161, 0xF2AE0168:  # movz w1 / movk x8, #0x700b, lsl #16
        assert judge(files=[(9, driver("Other", REFUSE, struct.pack("<I", code)))]) == ["Other could use the SD card too"]
    assert judge(files=[(7, driver("Other", REFUSE, struct.pack("<I", 0x528E0161)))]) == []  # the same number without the shift
    assert judge(files=[(7, driver("SdMmcDxe", REFUSE))]) == ["2 files called SdMmcDxe, not 1"]
    # A second volume counts too, and what cannot be read is no proof
    assert judge(after=volume((7, driver("Late", REFUSE, struct.pack("<I", 0x700B0000))))) == ["Late could use the SD card too"]
    for part in section(1, bytes(8)), section(2, bytes(16) + struct.pack("<HH", 24, 1) + section(0x19, b"hidden")):
        try:
            raise AssertionError(judge(files=[(7, part)]))
        except ValueError as error:
            assert "unknown" in str(error)
    good = pretend_firmware()
    for bad in b"", good[:0x1000], good[:-9], pretend_firmware(pack=bytes(16)), bytes(0x1000) + volume((7, section(1, b"")), ):
        try:
            assert check.problems(bad), "no protection found missing"
        except (ValueError, struct.error, lzma.LZMAError, EOFError):
            pass

    path = HERE.parents[2] / "edk2-switch-iowa/NintendoSwitchPkg/Tools/make-bl33.py"
    spec = importlib.util.spec_from_file_location("make_bl33", path)
    make = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(make)
    make.check_sd(good)
    for bad, say in (pretend_firmware("SDM1"), "Windows can see SDM1"), (good[:-9], "cannot check it"), (b"", "cannot check it"):
        try:
            make.check_sd(bad)
        except SystemExit as stop:
            assert "NOT PROTECTED" in str(stop) and say in str(stop), stop
        else:
            raise AssertionError(f"make-bl33.py accepted it: {say}")
    print("PASS")


if __name__ == "__main__":
    main()
