#!/usr/bin/env python3
"""Verify the reviewed Iowa WifiPrepare.efi before copy, boot or removal.

Usage: check_wifi.py WifiPrepare.efi [private copy]
The exact digest binds the source and indirect-call audit to this build. A new
build requires review even if no controller or storage protocol is detected.
"""
import hashlib, sys, uuid
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from check_sd_protection import uses_controller

REVIEWED = "8f69090a7cfa9c2e88083dce42b98976cd452f1496e726729c7bc05966b9dc7d"
STORAGE = [uuid.UUID(guid).bytes_le for guid in (
    "964e5b22-6459-11d2-8e39-00a0c969723b",  # SimpleFileSystem
    "964e5b21-6459-11d2-8e39-00a0c969723b",  # BlockIo
    "a77b2472-e282-4e9f-a245-c2c0e27bbcc1",  # BlockIo2
    "ce345171-ba0b-11d2-8e4f-00a0c969723b",  # DiskIo
    "151c8eae-7f2c-472c-9e54-9828194f6a88",  # DiskIo2
    "6302d008-7f9b-4f30-87ac-60c9fef5da4e",  # Shell
)]


def check(data):
    if uses_controller(data):
        raise ValueError("possible SD or eMMC controller access")
    if any(protocol in data for protocol in STORAGE):
        raise ValueError("UEFI storage or shell protocol present")
    if hashlib.sha256(data).hexdigest() != REVIEWED:
        raise ValueError("not the reviewed WifiPrepare.efi")


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    try:
        data = Path(sys.argv[1]).read_bytes()
        check(data)
        if len(sys.argv) == 3:
            with open(sys.argv[2], "xb") as copy:
                copy.write(data)
        print(f"WifiPrepare.efi verified sha256 {REVIEWED}")
    except (ValueError, OSError) as exc:
        sys.exit(f"WifiPrepare.efi refused: {exc}")
