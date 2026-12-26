"""Compare regular and diagnostic RELEASE_GCC5 build directories."""
from pathlib import Path
import sys

regular, diagnostic = map(Path, sys.argv[1:])
message = "Iowa test: UEFI Shell starts in 10 seconds".encode("utf-16le")
dsdt = "AARCH64/NintendoSwitchPkg/AcpiTables/AcpiTables/OUTPUT/Dsdt/Dsdt.aml"

for build in (regular, diagnostic):
    manager = (build / "AARCH64/BdsDxe.efi").read_bytes()
    shell = (build / "AARCH64/Shell.efi").read_bytes()
    volume = (build / "FV/FVMAIN.Fv").read_bytes()
    assert manager and manager in volume, f"Missing boot manager in {build}"
    assert shell and shell in volume, f"Missing embedded Shell in {build}"
    assert (message in manager) == (build == diagnostic), f"Wrong boot profile in {build}"

assert regular != diagnostic
assert (regular / dsdt).read_bytes() == (diagnostic / dsdt).read_bytes(), "DSDT changed"
