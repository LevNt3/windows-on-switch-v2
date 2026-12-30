#!/usr/bin/env python3
"""Dry run of the whole WinPE test in a clean checkout: build the images, copy them, "run" them, judge the log, restore.

Usage: test_dry_run.py   Tests the last commit, not uncommitted changes. Takes about a minute.

Only the build tools come from IOWA_WDK (see make_regression.py), and nothing in that folder is changed. Everything
that has to be trusted or belongs to Microsoft is made here for one run: boot.wim, BCD, firmware, the list of approved
firmware, saved originals and signing key. nx-connect and port-test.py are the pretend ones of console/test_mock.py.
So it shows that the steps fit together, not that the drivers work or that a real WinPE or nx-connect accepts them.
"""
import hashlib, importlib.util, os, re, shutil, struct, subprocess, sys, tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
KIT = Path(os.environ.get("IOWA_WDK", Path.home() / ".cache/iowa-wdk"))
SYSTEM32 = "Windows/System32"
# Programs of a real WinPE that the start scripts may call. It has no findstr.exe and no certutil.exe.
PROGRAMS = ["drvload.exe", "find.exe", "ping.exe", "pnputil.exe", "reg.exe", "wpeinit.exe"]

# Instead of restarting a Switch: find the image that the BCD on the card starts, and write the log that it would leave.
PORT_TEST = r'''
import os, re, subprocess, sys
from pathlib import Path
a, sd = dict(zip(sys.argv[1::2], sys.argv[2::2])), Path(os.environ["MOCK_SD"])
for name in "bl31", "bl33":
    subprocess.run(["nx-connect", "replace", "--yes", a["--" + name], f"/switchroot/{a['--folder']}/{name}.bin"], check=True)
    assert (sd / f"switchroot/iowa-pe/{name}.bin").read_bytes().startswith(b"PRETEND TEST " + name.encode())
names = set(re.findall(r"\\sources\\(\w+\.wim)", (sd / "EFI/Microsoft/Boot/BCD").read_bytes().decode("utf-16le", "ignore")))
assert names == {"gpio.wim"}, names
subprocess.run([os.environ["WIMLIB"], "extract", sd / "sources/gpio.wim", "1", "/Windows/iowa/version.txt",
                f"--dest-dir={os.environ['TMPDIR']}", "--no-acls"], check=True, capture_output=True)
version = Path(os.environ["TMPDIR"], "version.txt").read_text()
kind = {"regress": "regression", "heat": "temperature"}[version.split()[2]]
log = Path(os.environ["TESTDATA"], f"{kind}.txt").read_text()
start = log.index("\nbuild ") + 1
log = log[:start] + version + log[log.index("[2]"):]
if kind == "regression":
    log = re.sub(r"(Driver Version: +).*", lambda m: m[1] + " ".join(version.splitlines()[0].split()[3:]), log)
Path(os.environ["RESULTS"]).write_text(log)
print("pretend result")
'''


def load(path):
    spec = importlib.util.spec_from_file_location(path.stem, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def run(want, *args, **more):
    done = subprocess.run([*map(str, args)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, **more)
    if done.returncode != want:
        sys.exit(f"FAILED: exit code {done.returncode}, not {want}: {' '.join(map(str, args))}\n{done.stdout[-3000:]}")
    return done.stdout


def library(names):
    """An ARM64 file that exports these names and does nothing."""
    text, places = b"", []
    base, tables = 0x1000, 40 + 4 * len(names)
    for name in sorted(names):
        places.append(base + tables + len(text))
        text += name.encode() + b"\0"
    export = struct.pack("<IIHHIIIIIII", 0, 0, 0, 0, 0, 1, 0, len(names), 0, base + 40, 0)
    section = export + struct.pack(f"<{len(names)}I", *places) + text
    head = b"MZ".ljust(60, b"\0") + struct.pack("<I", 64) + b"PE\0\0" + struct.pack("<HHIIIHH", 0xAA64, 1, 0, 0, 0, 240, 0x2022)
    head += b"\x0b\x02".ljust(112, b"\0") + struct.pack("<II", base, len(section)) + bytes(120)
    return (head + b".rdata\0\0" + struct.pack("<IIII", len(section), base, len(section), 0x400)).ljust(0x400, b"\0") + section


def hive(hivex, path, tree):
    """A registry file with these keys: a dict is a key, anything else is (type, data)."""
    root = struct.pack("<2sHQIIIIIIIIIIIIIIIHH", b"nk", 0x2C, 0, 0, 0xFFFFFFFF, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0, 0xFFFFFFFF,
                       0x80, 0xFFFFFFFF, 0, 0, 0, 0, 0, 4, 0) + b"root"
    root = struct.pack("<i", -0x60) + root.ljust(0x5C, b"\0")
    security = struct.pack("<i2sHIIII", -0x30, b"sk", 0, 0x80, 0x80, 1, 20) + bytes([1, 0, 4, 0x80])
    cells = root + security.ljust(0x30, b"\0")
    page = struct.pack("<4sII", b"hbin", 0, 0x1000).ljust(32, b"\0") + cells
    page += struct.pack("<i", 0x1000 - len(page))
    head = struct.pack("<4sIIQIIIIIII", b"regf", 1, 1, 0, 1, 5, 0, 1, 0x20, 0x1000, 1).ljust(0x1FC, b"\0")
    checksum = 0
    for word in struct.unpack("<127I", head):
        checksum ^= word
    path.write_bytes((head + struct.pack("<I", checksum)).ljust(0x1000, b"\0") + page.ljust(0x1000, b"\0"))
    file = hivex.Hivex(str(path), write=True)

    def fill(node, keys):
        for name, value in keys.items():
            if isinstance(value, dict):
                fill(file.node_add_child(node, name), value)
            else:
                file.node_set_value(node, {"key": name, "t": value[0], "value": value[1]})
    fill(file.root(), tree)
    file.commit(None)


def make_wim(wimlib, folder, files, new):
    for name, data in files.items():
        (folder / name).parent.mkdir(parents=True, exist_ok=True)
        (folder / name).write_bytes(data)
    run(0, wimlib, "capture", folder, new, "--compress=none", "--no-acls")
    (new.parent / "SHA256SUMS").write_text(f"{hashlib.sha256(new.read_bytes()).hexdigest()}  {new.name}\n")


def dry_run(root):
    kit, first, second = root / "kit", root / "first", root / "another folder" / "checkout"
    kit.mkdir()
    for name in "wdk", "sdk", "tools", "hivex":
        (kit / name).symlink_to(KIT / name)
    os.environ["LD_LIBRARY_PATH"] = ":".join(str(next(KIT.glob(lib)).parent) for lib in
                                             ("tools/**/libwim.so*", "hivex/**/libhivex.so.0"))
    wimlib = KIT / "tools/usr/bin/wimlib-imagex"
    env = {**{k: v for k, v in os.environ.items() if not k.startswith(("NX_", "IOWA_", "XDG_", "GIT_"))},
           "HOME": str(root / "home"), "IOWA_WDK": str(kit), "WINPE": str(root / "pe/boot.wim"), "PYTHONDONTWRITEBYTECODE": "1"}
    (root / "home").mkdir()
    for checkout in first, second:
        run(0, "git", "clone", "-q", "--no-hardlinks", HERE.parents[1], checkout)
    commit = run(0, "git", "-C", first, "rev-parse", "--short=7", "HEAD").strip()

    # Its drivers would have a lower version than older ones.
    run(0, "git", "clone", "-q", "--depth=1", first.as_uri(), root / "shallow")
    assert "shallow clone" in run(1, root / "shallow/drivers-iowa/build_drivers_linux.sh", env=env)
    print("ok     a clone without the history is refused")

    # A WinPE without the system libraries: the build must refuse it, and leaves the programs that tell what they need.
    make = load(second / "tools/winpe/make_regression.py")
    packages = str(next(KIT.glob("hivex/**/site-packages")))
    sys.path.insert(0, packages)
    make.ctypes.CDLL(str(next(KIT.glob("hivex/**/libhivex.so.0"))), make.ctypes.RTLD_GLOBAL)
    import hivex
    (root / "pe").mkdir()
    hive(hivex, root / "SYSTEM", {"ControlSet001": {"Control": {"CrashControl": {}}, "Services": {}}})
    files = {f"{SYSTEM32}/{name}": name.encode() for name in PROGRAMS} | {
        f"{SYSTEM32}/startnet.cmd": b"wpeinit", f"{SYSTEM32}/config/SYSTEM": (root / "SYSTEM").read_bytes()}
    make_wim(wimlib, root / "empty", files, root / "pe/boot.wim")
    out = run(1, sys.executable, first / "tools/winpe/make_regression.py", env=env)
    assert "AssertionError: not in this WinPE: [(" in out, out[-3000:]
    built, need = kit / f"regress/{commit}.partial", {}
    assert built.is_dir() and not built.with_suffix("").exists()
    for file in [*built.glob("*/*.sys"), *built.glob("*/*.exe")]:
        for dll, name in make.PE(file).imports():
            need.setdefault("ucrtbase.dll" if dll.startswith("api-ms-win-crt-") else dll, set()).add(name)
    print(f"ok     a WinPE without the {sum(map(len, need.values()))} functions they need is refused")

    # One library is where drivers are that Windows has not installed yet.
    for dll, names in need.items():
        folder = "DriverStore/FileRepository/battery" if dll == "battc.sys" else "drivers" if dll.endswith(".sys") else ""
        files[f"{SYSTEM32}/{folder}/{dll}"] = library(names)
    make_wim(wimlib, root / "full", files, root / "pe/boot.wim")
    before = {f.name: f.read_bytes() for f in built.glob("*.txt")}
    run(0, sys.executable, second / "tools/winpe/make_regression.py", env=env)
    images = built.with_suffix("")
    assert before and before == {name: (images / name).read_bytes() for name in before}, "another folder gives other files"
    print(f"ok     both images of {commit} built, with the same files in two checkouts")
    for image in "regress", "heat":
        run(0, wimlib, "extract", images / f"{image}.wim", 1, f"/{SYSTEM32}/config/SYSTEM", f"--dest-dir={root / image}", "--no-acls")
        registry = hivex.Hivex(str(root / image / "SYSTEM"))
        control = registry.node_get_child(registry.root(), "ControlSet001")
        crash = registry.node_get_child(registry.node_get_child(control, "Control"), "CrashControl")
        assert registry.value_dword(registry.node_get_value(crash, "DisplayParameters")) == 1
        service = registry.node_get_child(registry.node_get_child(control, "Services"), "IowaCrashLog")
        assert bool(service) == (image == "heat")
        assert not service or registry.value_dword(registry.node_get_value(service, "Start")) == 1  # with Windows
    print("ok     only the temperature log starts with Windows")

    # The card, the originals and the approved list are made up too.
    console = second / "tools/winpe/console"
    mock = load(console / "test_mock.py")
    home, sd, _, env = mock.setup_sandbox(root / "console", "0.3.3")
    boot = lambda signs: {"Elements": {"21000001": {"Element": (3, b"device" + "\\sources\\boot.wim\0".encode("utf-16le"))}} if signs
                          else {"11000001": {"Element": (3, "\\sources\\boot.wim\0".encode("utf-16le"))}}}
    hive(hivex, home / "orig/BCD", {"Objects": {"{windows}": boot(True), "{ramdisk}": boot(False)}})
    shutil.copy(home / "orig/BCD", sd / "EFI/Microsoft/Boot/BCD")
    for name in "bl31", "bl33":
        (home / f"fw/{name}.bin").write_bytes(b"PRETEND TEST " + name.encode() + (mock.TEST_BL33 if name == "bl33" else b""))
    for folder, names, sums in ("orig", ("BCD", "bl31.bin", "bl33.bin"), home / "orig/SHA256SUMS"), \
                               ("fw", ("bl31.bin", "bl33.bin"), home / "approved.txt"):
        sums.write_text("".join(f"{hashlib.sha256((home / folder / n).read_bytes()).hexdigest()}  {n}\n" for n in names))
    (home / "port-test.py").write_text(PORT_TEST)
    env |= {"WIMLIB": str(wimlib), "TESTDATA": str(second / "tools/winpe/testdata"), "RESULTS": str(root / "log.txt"),
            "PYTHONPATH": packages}
    (home / "BCD.gpio").unlink()
    run(0, sys.executable, console / "make_test_bcd.py", home / "orig/BCD", home / "BCD.gpio", env=env)
    card = lambda: {f.relative_to(sd): f.read_bytes() for f in sd.rglob("*") if f.is_file()}
    start = card()
    more = {"env": env, "cwd": home}
    for image, other in ("regress", "heat"), ("heat", "regress"):
        run(0, sys.executable, console / "verify_firmware.py", home / "approved.txt", home / "fw", **more)
        run(0, console / "stage.sh", images / f"{image}.wim", "gpio.wim", **more)
        assert "RESULT CAPTURED" in run(0, console / "petest.sh", "BCD.gpio", "fw", **more)
        assert card() != start
        judge = sys.executable, second / "tools/winpe/check_log.py", root / "log.txt"
        run(0, *judge, images / f"{image}.txt", **more)
        assert "FAILED the log is from this image" in run(1, *judge, images / f"{other}.txt", **more)
        assert "RESULT PASS" in run(0, console / "perestore.sh", "gpio.wim", **more)
        assert card() == start, "the card is not as before"
        (root / "log.txt").unlink()
        print(f"ok     {image}.wim: copied, run, log judged, card as before")
    reports = sorted(f.name.split("-")[0] for f in (home / ".local/state/iowa-console").iterdir())
    assert reports == ["restore"] * 2 + ["stage"] * 2 + ["test"] * 2, reports
    assert {f.name for f in kit.iterdir()} == {"wdk", "sdk", "tools", "hivex", "cert", "regress"}
    for checkout in first, second:
        assert not run(0, "git", "-C", checkout, "status", "--porcelain"), "a checkout was changed"
    print("DRY RUN PASSED")


if __name__ == "__main__":
    if len(sys.argv) > 1:
        sys.exit(__doc__)
    sys.dont_write_bytecode = True
    with tempfile.TemporaryDirectory(prefix="iowa-dry-run-") as folder:
        dry_run(Path(folder))
