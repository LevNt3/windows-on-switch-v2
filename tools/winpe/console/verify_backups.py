#!/usr/bin/env python3
"""Compare every saved copy of the three original boot files with known-good checksums. It never changes them.

Usage: verify_backups.py [--report FOLDER] CHECKSUMS PLACE [PLACE ...]

CHECKSUMS is a list made by sha256sum. It must have exactly one checksum for each of BCD, bl31.bin and bl33.bin, under
that name or under its path on the card (./EFI/Microsoft/Boot/BCD, ./switchroot/iowa-pe/bl31.bin). Other lines are ignored.
PLACE is a folder or one file. In a folder it looks for those names, those paths and <checksum>.bin, the name that
nx-connect gives its automatic backups.

One line per copy: OK, WRONG or UNREADABLE. NOTHING is a place without any copy, NONE a file without a good copy.
Exit codes: 0 every copy is good and each file has one, 1 not so, 2 wrong use or unusable checksums, 4 all good but the
report could not be saved. With --report the same lines go into a new backups-<UTC time>-<process>.txt in that folder.
A report whose last line is not RESULT was interrupted and proves nothing.
"""
import hashlib, os, re, stat, sys, time
from pathlib import Path

FILES = {"BCD": "EFI/Microsoft/Boot/BCD", "bl31.bin": "switchroot/iowa-pe/bl31.bin", "bl33.bin": "switchroot/iowa-pe/bl33.bin"}


def known_good(path):
    found = {name: set() for name in FILES}
    for line in Path(path).read_text(errors="surrogateescape").splitlines():
        entry = re.fullmatch(r"([0-9a-fA-F]{64}) [ *](?:\./)?(.+)", line)
        for name, card in FILES.items():
            if entry and entry[2] in (name, card):
                found[name].add(entry[1].lower())
    for name, sums in found.items():
        if len(sums) != 1:
            raise ValueError(f"{path} has {len(sums)} different checksums for {name}, it needs one")
    return {name: sums.pop() for name, sums in found.items()}


def candidates(place, good):
    """Pairs of (which boot file, where a copy of it should be)."""
    names = [(name, alias) for name, card in FILES.items() for alias in (name, card, good[name] + ".bin")]
    if place.is_dir():
        return [(name, place / alias) for name, alias in names if os.path.lexists(place / alias)]
    return [(name, place) for name, alias in names if place.name == alias and os.path.lexists(place)]


def sha256(path):
    info = os.stat(path)
    if not stat.S_ISREG(info.st_mode):  # a pipe would wait forever
        raise OSError("not a file")
    digest = hashlib.sha256()
    with open(path, "rb") as file:
        for block in iter(lambda: file.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest(), (info.st_dev, info.st_ino)


def check(sums, places, say):
    good, problems = known_good(sums), 0
    say(f"CHECKSUMS {sums}")
    for name in FILES:
        say(f"EXPECTED {good[name]} {name}")
    copies = {name: set() for name in FILES}  # links to the same file are one copy
    for place in places:
        found = candidates(Path(place), good)
        if not found:
            problems += 1
            say(f"NOTHING {place}")
        for name, path in found:
            try:
                actual, identity = sha256(path)
            except OSError as error:
                problems += 1
                say(f"UNREADABLE {name} {path}: {error.strerror or error}")
                continue
            if actual == good[name]:
                copies[name].add(identity)
                say(f"OK {actual} {name} {path}")
            else:
                problems += 1
                say(f"WRONG {actual} {name} {path}")
    for name, where in copies.items():
        if not where:
            problems += 1
            say(f"NONE {name}")
    count = ", ".join(f"{name} {len(where)}" for name, where in copies.items())
    say(f"RESULT {'FAILED' if problems else 'PASS'}: {problems} problems, good copies: {count}")
    return 1 if problems else 0


def main(args):
    folder = None
    if args[:1] == ["--report"]:
        folder, args = (args[1:2] or [""])[0], args[2:]
    if len(args) < 2 or folder == "" or any(arg.startswith("-") for arg in args):
        print(__doc__, file=sys.stderr)
        return 2
    report, lost = None, None
    if folder:
        try:
            os.makedirs(folder, mode=0o700, exist_ok=True)
            name = time.strftime("backups-%Y%m%dT%H%M%SZ-", time.gmtime()) + f"{os.getpid()}.txt"
            report = os.open(os.path.join(folder, name), os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        except OSError as error:
            lost = error

    def say(line):
        nonlocal lost
        print(line)
        if report is not None and not lost:
            try:
                stamp = time.strftime("%Y-%m-%dT%H:%M:%SZ ", time.gmtime())
                data = (stamp + line + "\n").encode(errors="surrogateescape")
                if os.write(report, data) != len(data):
                    raise OSError("the disk is full")
                os.fsync(report)
            except OSError as error:
                lost = error

    try:
        code = check(args[0], args[1:], say)
    except (OSError, ValueError) as error:
        say(f"RESULT FAILED: unusable checksums: {error}")
        code = 2
    if folder and not lost:
        try:  # the new name in the folder must survive a power loss too
            parent = os.open(folder, os.O_RDONLY)
            os.fsync(parent)
            os.close(parent)
            print(f"Report: {os.path.join(folder, name)}")
        except OSError as error:
            lost = error
    if lost:
        print(f"The report could not be saved: {lost}")
        code = code or 4
    return code


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
