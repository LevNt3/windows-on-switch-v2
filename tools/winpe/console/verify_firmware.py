#!/usr/bin/env python3
"""Is this the test firmware that somebody approved? Compare a bl31.bin and bl33.bin with a list of checksums. Offline.

Usage: verify_firmware.py CHECKSUMS FOLDER [COPY]

CHECKSUMS has one line like those of sha256sum for bl31.bin and one for bl33.bin, exactly those names. Empty lines and lines
that start with # are ignored, anything else makes the list unusable. The list must be named, it is never searched for, and
one that lies in FOLDER is refused: files cannot approve themselves.
COPY is an existing folder that gets the bytes that were checked, so a later change in FOLDER does not matter.

A match only means that these are the approved files. It does not show what the firmware does: whether it leaves the SD card
read-only is up to whoever approved the list.
Exit codes: 0 both match, 1 not so, 2 wrong use or unusable list
"""
import hashlib, re, sys
from pathlib import Path

NAMES = "bl31.bin", "bl33.bin"


def approved(path, folder):
    if folder.resolve() in path.resolve().parents:
        raise ValueError("it lies in the folder of the firmware")
    data, found = path.read_bytes(), {}
    for number, line in enumerate(data.decode().splitlines(), 1):
        if not line.strip() or line.startswith("#"):
            continue
        entry = re.fullmatch(r"([0-9a-fA-F]{64}) [ *](bl31\.bin|bl33\.bin)", line)
        if not entry:
            raise ValueError(f"line {number} is not a checksum of bl31.bin or bl33.bin")
        if entry[2] in found:
            raise ValueError(f"line {number} is a second record for {entry[2]}")
        found[entry[2]] = entry[1].lower()
    for name in NAMES:
        if name not in found:
            raise ValueError(f"no record for {name}")
    if found[NAMES[0]] == found[NAMES[1]]:
        raise ValueError("the same checksum for both files")
    print(f"FIRMWARE LIST {path} sha256 {hashlib.sha256(data).hexdigest()}")
    return found


def main(args):
    if len(args) not in (2, 3) or "" in args or args[0].startswith("-"):
        print(__doc__, file=sys.stderr)
        return 2
    folder, good, bad = Path(args[1]), {}, 0
    try:
        want = approved(Path(args[0]), folder)
    except (OSError, ValueError) as error:
        print(f"FIRMWARE LIST UNUSABLE {args[0]}: {error}")
        return 2
    for name in NAMES:
        try:
            if not (folder / name).is_file():
                raise OSError("missing or not a file")
            good[name] = (folder / name).read_bytes()
        except OSError as error:
            print(f"FIRMWARE UNREADABLE {folder / name}: {error}")
            bad = 1
            continue
        actual = hashlib.sha256(good[name]).hexdigest()
        if actual == want[name]:
            print(f"FIRMWARE OK {folder / name} sha256 {actual}")
            continue
        bad = 1
        other = [n for n in NAMES if want[n] == actual]
        print(f"FIRMWARE WRONG {folder / name} sha256 {actual}, approved {want[name]}" + (f". This is {other[0]}" if other else ""))
    if not bad and args[2:]:
        try:
            for name, data in good.items():
                (Path(args[2]) / name).write_bytes(data)
        except OSError as error:
            print(f"FIRMWARE NOT COPIED: {error}")
            bad = 1
    return bad


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
