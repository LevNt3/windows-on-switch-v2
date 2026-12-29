#!/usr/bin/env python3
"""Make the test boot settings: make_test_bcd.py <original BCD> <new file> [name of the WIM on /sources]

The copy starts \\sources\\gpio.wim instead of \\sources\\boot.wim and turns on testsigning. The original is not
changed. Needs the hivex Python module. The result comes from a Microsoft file: do not commit it.
"""
import sys
from pathlib import Path


def main(original, new, name="gpio.wim"):
    import hivex
    old, wim = ("\\sources\\{}\0".format(n).encode("utf-16le") for n in ("boot.wim", name))
    if len(old) != len(wim):  # the settings hold the length of the path in several places
        sys.exit("the name must be as long as boot.wim")
    data = Path(original).read_bytes()
    if data.count(old) != 2:
        sys.exit(f"expected \\sources\\boot.wim twice in {original}, found it {data.count(old)} times")
    # Replaced in place: hivex would leave the old path in unused space, where petest.sh would find it.
    with open(new, "xb") as file:
        file.write(data.replace(old, wim))
    hive = hivex.Hivex(new, write=True)
    child, signed = hive.node_get_child, 0
    for entry in hive.node_children(child(hive.root(), "Objects")):
        elements = child(entry, "Elements")
        device = elements and child(elements, "21000001")  # osdevice
        if device and wim in hive.value_value(hive.node_get_value(device, "Element"))[1]:
            node = child(elements, "16000049") or hive.node_add_child(elements, "16000049")
            hive.node_set_value(node, {"key": "Element", "t": 3, "value": b"\1"})  # testsigning on
            signed += 1
    if signed != 1:
        Path(new).unlink()
        sys.exit(f"expected one entry that starts Windows, found {signed}")
    hive.commit(None)


if __name__ == "__main__":
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    main(*sys.argv[1:])
