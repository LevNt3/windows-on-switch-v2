#!/usr/bin/env python3
"""Build the two WinPE test images from the current commit and check them. Nothing is sent to a console.

  regress.wim  regression.cmd: I2C, battery and touch drivers, crash log
  heat.wim     temperature.cmd: only the temperature log (it uses the same I2C controller as the drivers)

With --fan build only run1.wim (fan, battery, touch) under $IOWA_WDK/session/<commit>.
With --joycon build run6.wim (fan and both Joy-Cons, no Bluetooth; run 2 used an older one).
With --buttons build run7.wim (the same drivers, and a screen that asks for one Joy-Con button at a time).
With --silent build run3.wim (fan and silent audio, Wi-Fi starts in UEFI).
With --card build card.wim (reads the SD card, for a card of its own: tools/WINDOWS_INSTALL.md).
With --setup build setup.wim (finishes a Windows card on the console) and media/, the folder for --setup-media.
With --both build run4.wim (the same as --joycon, then silent audio; needs firmware with SWITCH_LITE_AUDIO, SWITCH_WIFI_IOWA and SWITCH_IOWA_BT_PINS).
The default images contain only drivers that have already run on the console. IOWA_WDK is the folder that
build_drivers_linux.sh uses, plus wimlib in tools/ and hivex/ there; WINPE is the unchanged boot.wim.
The result is a new folder $IOWA_WDK/regress/<commit>; an existing one is never overwritten. It is called
<commit>.partial until every check has passed. Building a commit again gives the same <image>.txt (file hashes);
the .wim files themselves always differ.
Judge the logs from the console with check_log.py LOG <folder>/<image>.txt.
"""
import array, base64, ctypes, hashlib, os, re, shutil, struct, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE / "console"))
import make_test_bcd
DRIVERS = HERE.parents[1] / "drivers-iowa"
KIT = Path(os.environ.get("IOWA_WDK", Path.home() / ".cache/iowa-wdk"))
BASE = Path(os.environ.get("WINPE", Path.home() / "Downloads/WinPE_ARM64_22621/Diagnostics-v2/boot.wim"))
MEDIA = Path(os.environ.get("WINPE_MEDIA", BASE.parents[1] / "Media"))  # the unchanged WinPE start files
NO_LANGUAGES = shutil.ignore_patterns("??-*", "*.mui")
ZIG = os.environ.get("ZIG") or shutil.which("zig") or str(KIT / "tools/cc/ziglang/zig")
TOOLS = {"touch-keys.exe": "cfgmgr32 user32 gdi32 advapi32", "battery-info.exe": "cfgmgr32 advapi32", "log.exe": "advapi32",
         "play-silence.exe": "cfgmgr32 ntdll"}
PACKAGES = ["TegraI2cSpb", "SwitchBattery", "SwitchTouchFtm4"]
SYSTEM32 = "/Windows/System32/"
STARTNET, SYSTEM = SYSTEM32 + "startnet.cmd", SYSTEM32 + "config/SYSTEM"
BUILTIN = {"@echo", "rem", "cd", "echo", "echo.", "type", "goto", "call", "start", "set"}


def run(*args, **more):
    done = subprocess.run(["nice", "-n", "19", *map(str, args)], capture_output=True, text=True, **more)
    if done.returncode:
        sys.exit(f"{' '.join(map(str, args))[:200]}\nfailed: {(done.stdout + done.stderr)[-1500:]}")
    return done.stdout


def wim(*args, **more):
    lib = next(KIT.glob("tools/**/libwim.so*")).parent
    return run(KIT / "tools/usr/bin/wimlib-imagex", *args, env={**os.environ, "LD_LIBRARY_PATH": str(lib)}, **more)


def listing(image):
    """Path -> SHA-1 of every file in the image."""
    entries = wim("dir", image, 1, "--detailed").split("-" * 76 + "\n")[1:]
    return {re.search(r'^Full Path += "(.*)"$', e, re.M)[1]: re.search(r"^Hash +=(.*)", e, re.M)[1]
            for e in entries}


def extract(image, folder, *paths):
    wim("extract", image, 1, *paths, f"--dest-dir={folder}", "--no-acls", "--no-attributes")


def write_hive(path, service):
    """Show the numbers of a crash on the screen, and for the temperature log start its driver with Windows."""
    ctypes.CDLL(str(next(KIT.glob("hivex/**/libhivex.so.0"))), ctypes.RTLD_GLOBAL)
    sys.path.insert(0, str(next(KIT.glob("hivex/**/site-packages"))))
    import hivex
    number = lambda key, value: {"key": key, "t": 4, "value": struct.pack("<I", value)}
    hive = hivex.Hivex(str(path), write=True)
    child = hive.node_get_child
    control = child(hive.root(), "ControlSet001")
    hive.node_set_value(child(child(control, "Control"), "CrashControl"), number("DisplayParameters", 1))
    if service:
        node = hive.node_add_child(child(control, "Services"), "IowaCrashLog")
        hive.node_set_values(node, [number("Type", 1), number("Start", 1), number("ErrorControl", 1), {
            "key": "ImagePath", "t": 2, "value": "\\SystemRoot\\iowa\\IowaCrashLog.sys\0".encode("utf-16le")}])
    hive.commit(None)


def trust(certificate):
    """A .reg file that trusts the test certificate, for drvload."""
    blob = b"".join(struct.pack("<III", kind, 1, len(data)) + data
                    for kind, data in ((3, hashlib.sha1(certificate).digest()), (32, certificate)))
    name, text = hashlib.sha1(certificate).hexdigest().upper(), ",".join(f"{b:02x}" for b in blob)
    return "Windows Registry Editor Version 5.00\r\n" + "".join(
        f"\r\n[HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\SystemCertificates\\{store}\\Certificates\\{name}]\r\n"
        f"\"Blob\"=hex:{text}\r\n" for store in ("ROOT", "TrustedPublisher"))


class PE:
    def __init__(self, path):
        self.data = path.read_bytes()
        pe = struct.unpack_from("<I", self.data, 60)[0]
        self.machine, count = struct.unpack_from("<HH", self.data, pe + 4)
        optional = pe + 24
        self.sections = [struct.unpack_from("<IIII", self.data, optional + struct.unpack_from("<H", self.data, pe + 20)[0]
                                            + 40 * i + 8) for i in range(count)]
        self.export_rva, _, self.import_rva = struct.unpack_from("<III", self.data, optional + 112)

    def at(self, rva):
        for size, start, raw_size, raw in self.sections:
            if start <= rva < start + max(size, raw_size):
                return rva - start + raw
        raise ValueError("address outside the file")

    def text(self, rva):
        start = self.at(rva)
        return self.data[start:self.data.index(b"\0", start)].decode()

    def imports(self):
        entry = self.at(self.import_rva) if self.import_rva else None
        while entry:
            names, _, _, dll, table = struct.unpack_from("<IIIII", self.data, entry)
            if not dll:
                return
            thunk = self.at(names or table)
            while value := struct.unpack_from("<Q", self.data, thunk)[0]:
                yield self.text(dll).lower(), f"#{value & 0xFFFF}" if value >> 63 else self.text(value + 2)
                thunk += 8
            entry += 20

    def exports(self):
        count, _, names = struct.unpack_from("<III", self.data, self.at(self.export_rva) + 24)
        return {self.text(rva) for rva in struct.unpack_from(f"<{count}I", self.data, self.at(names))}


def missing_imports(files, base, folder):
    """Functions that our files need and that the libraries of this WinPE do not have."""
    folder.mkdir()
    by_name, need = {p.lower(): p for p in base}, {}
    for file in files:
        assert PE(file).machine == 0xAA64, f"{file} is not ARM64"
        for dll, name in PE(file).imports():
            need.setdefault("ucrtbase.dll" if dll.startswith("api-ms-win-crt-") else dll, set()).add((file.name, name))
    where = {}
    for dll in need:
        store = [p for p in by_name.values() if "/driverstore/" in p.lower() and p.lower().endswith("/" + dll)]
        where[dll] = by_name.get((SYSTEM32 + dll).lower()) or by_name.get((SYSTEM32 + "drivers/" + dll).lower()) or \
            (store or [None])[0]
    extract(BASE, folder, *filter(None, where.values()))
    exports = {dll: PE(folder / Path(p).name).exports() if p else set() for dll, p in where.items()}
    total = sum(map(len, need.values()))
    return total, sorted((f, dll, n) for dll, names in need.items() for f, n in names if n not in exports[dll])


def missing_commands(script, available):
    """Programs that a start script calls and that are neither in System32 nor in our folder."""
    lost = set()
    for line in script.splitlines():
        if line.startswith((":", "rem ")):
            continue
        line = re.sub(r"^(if errorlevel 1 |if (not )?(exist|defined) \S+ |if (not )?%\w+%==0 |for (/l )?%%\w in \([^)]*\) do |call :do |%\* .*)+", "", line)
        for part in line.split("|"):
            words = part.replace('start "" /b', "").split()
            word = words[0].lower() if words else "rem"
            word += "" if word in BUILTIN or word.endswith(".exe") else ".exe"
            if word not in BUILTIN and word not in available:
                lost.add(word)
    return lost


def build(name, script, files, service, out, base):
    parts = out / name
    parts.mkdir()
    for target, source in files.items():
        shutil.copyfile(source, parts / target)
    (parts / "trust.reg").write_bytes(trust(base64.b64decode("".join(
        (KIT / "cert/test.crt").read_text().split("-----")[2].split()))).encode("utf-16"))
    # The version that the build script gave all drivers, for check_log.py.
    version = next((re.search(r"^DriverVer *= *(\S+)", f.read_text(), re.M)[1].replace(",", " ")
                    for f in parts.glob("*.inf")), "")
    lines = [f"build {out.stem} {name} {version}".rstrip()] + [f"{f} {hashlib.sha256((parts / f).read_bytes()).hexdigest()[:16]}"
                                            for f in sorted(files)]
    (parts / "version.txt").write_bytes("".join(line + "\r\n" for line in lines).encode())
    shutil.copyfile(parts / "version.txt", out / f"{name}.txt")
    (parts / "startnet.cmd").write_bytes((HERE / script).read_text().replace("\n", "\r\n").encode())
    extract(BASE, parts, SYSTEM)
    write_hive(parts / "SYSTEM", service)

    image = out / f"{name}.wim"
    subprocess.run(["cp", "--reflink=auto", BASE, image], check=True)
    inside = {f.name: {"startnet.cmd": STARTNET, "SYSTEM": SYSTEM}.get(f.name, f"/Windows/iowa/{f.name}")
              for f in parts.iterdir()}
    wim("update", image, 1, "--threads=2", input="".join(f"add '{parts / f}' {p}\n" for f, p in inside.items()))
    return check(image, parts, inside, base)


def check(image, parts, inside, base):
    """Check the finished image, not the files that went into it."""
    wim("verify", image)
    now, notes = listing(image), []
    changed = {p for p in now.keys() | base.keys() if now.get(p) != base.get(p)}
    expected = set(inside.values()) | ({"/Windows/iowa"} - base.keys())
    assert changed == expected, f"unexpected change: {sorted(changed ^ expected)[:20]}"
    notes.append(f"{len(now)} entries, only the {len(inside)} intended files differ from the unchanged image")
    back = parts / "back"
    back.mkdir()
    extract(image, back, *inside.values())
    for file in inside:
        assert (back / file).read_bytes() == (parts / file).read_bytes(), f"{file} differs"

    sign, certificate = KIT / "tools/usr/bin/osslsigncode", KIT / "cert/test.crt"
    for driver in sorted(back.glob("*.sys")):
        run(sign, "verify", "-CAfile", certificate, driver)
        catalog, inf = driver.with_suffix(".cat"), driver.with_suffix(".inf")
        if inf.exists():
            run(sign, "verify", "-CAfile", certificate, "-catalog", catalog, driver)
            entries = run("openssl", "asn1parse", "-inform", "DER", "-in", catalog).lower()
            assert hashlib.sha256(inf.read_bytes()).hexdigest() in entries, f"{catalog.name} does not list {inf.name}"
            notes.append(f"{driver.name}: signed, in its catalog, {re.search('DriverVer.*', inf.read_text())[0].split()[-1]}")
        else:
            notes.append(f"{driver.name}: signed, no INF")
    for line in (back / "version.txt").read_text().splitlines()[1:]:
        file, digest = line.split()
        assert hashlib.sha256((back / file).read_bytes()).hexdigest().startswith(digest), f"{file}: wrong version.txt"

    total, lost = missing_imports([f for f in back.iterdir() if f.suffix in (".sys", ".exe")], base, parts / "needs")
    assert not lost, f"not in this WinPE: {lost}"
    notes.append(f"all {total} imported functions exist in this WinPE")
    available = {p[len(SYSTEM32):].lower() for p in now if p.startswith(SYSTEM32)} | {f.name for f in back.iterdir()}
    lost = missing_commands((back / "startnet.cmd").read_text(), available)
    assert not lost, f"commands not in this WinPE: {lost}"
    notes.append("all commands of the start script exist")
    shutil.rmtree(back)
    shutil.rmtree(parts / "needs")
    return notes


def main(mode=None):
    assert missing_commands('rem x\necho a| log\nfindstr b | log\nstart "" /b c.exe\nfor /l %%i in (1,1,9) do d || log wait 1', {"log.exe"}) == {"findstr.exe", "c.exe", "d.exe"}
    want = re.search(rf"(\w+)\s+{BASE.name}", (BASE.parent / "SHA256SUMS").read_text())[1]
    assert hashlib.file_digest(BASE.open("rb"), "sha256").hexdigest() == want, "the unchanged image is damaged"
    commit = run("git", "-C", HERE, "rev-parse", "--short=7", "HEAD").strip()
    if run("git", "-C", HERE, "status", "--porcelain", "--", ":/", ":(top,exclude)graphify-out"):  # the daily graph update
        commit += "-dirty"
    suffix = {"--joycon": "-rails", "--buttons": "-buttons", "--silent": "-silent", "--both": "-both", "--card": "-card", "--setup": "-setup"}.get(mode, "")
    done = KIT / ("session" if mode else "regress") / (commit + suffix)
    out = done.with_name(commit + ".partial")
    if done.exists():
        sys.exit(f"{done} already exists")
    shutil.rmtree(out, ignore_errors=True)  # left by an interrupted run
    out.mkdir(parents=True)
    packages = PACKAGES.copy()
    programs = {t: TOOLS[t] for t in ("touch-keys.exe", "battery-info.exe", "log.exe")}
    name, script = "regress", "regression.cmd"
    if mode == "--card":
        packages, programs, name, script = ["nvtsdhcReadOnly"], {"log.exe": TOOLS["log.exe"], "card-check.exe": ""}, "card", "card.cmd"
    elif mode == "--setup":  # the drivers for the installed Windows. All but nvtsdhc have run on the console
        packages += ["nvtsdhc", "SwitchFan", "TegraGpio"]
        programs, name, script = {"log.exe": TOOLS["log.exe"]}, "setup", "setup.cmd"
    elif mode:
        packages += ["SwitchFan", "TegraGpio"]
        name = "run1"
    if mode in ("--joycon", "--buttons", "--silent", "--both"):
        programs = {"log.exe": TOOLS["log.exe"]}
        packages = ["TegraI2cSpb", "SwitchFan", "TegraGpio"]
        name, script = {"--joycon": ("run6", "rails.cmd"), "--buttons": ("run7", "buttons.cmd"),
                        "--silent": ("run3", "silent.cmd"), "--both": ("run4", "rails.cmd")}[mode]
        if mode != "--silent":
            packages[1:2] = ["SwitchBattery", "SwitchFanWinPE"]
            packages += ["TegraUartSerCxWinPE", "SwitchJoyConRailWinPE"]
            programs["battery-info.exe"] = TOOLS["battery-info.exe"]
        if mode == "--buttons":
            programs["buttons.exe"] = TOOLS["touch-keys.exe"]
        if mode in ("--silent", "--both"):
            packages.append("SwitchAudioWinPE")
            programs["play-silence.exe"] = TOOLS["play-silence.exe"]
    run(DRIVERS / "build_drivers_linux.sh", *packages, "IowaCrashLog", *([] if mode else ["IowaSensorLog"]))
    (out / "tools").mkdir()
    for tool, libraries in programs.items():
        run(ZIG, "cc", "-target", "aarch64-windows-gnu", "-Os", HERE / Path(tool).with_suffix(".c"),
            *(f"-l{x}" for x in libraries.split()), "-s", "-o", out / "tools" / tool)
    built = DRIVERS / "out/ARM64"
    files = {t: out / "tools" / t for t in programs}
    files["IowaCrashLog.sys"] = built / "IowaCrashLog/IowaCrashLog.sys"
    for package in packages:
        for ext in ("sys", "cat", "inf"):
            target = f"{package.removesuffix('WinPE').removesuffix('ReadOnly')}.{ext}"
            files[target] = built / package / target
    if mode == "--card":  # to copy onto the card; card-check.c knows what it must contain
        words = array.array("I", (i * 0x9E3779B1 & 0xFFFFFFFF for i in range(8 << 20)))
        (out / "iowa-pattern.bin").write_bytes(words.tobytes())
    base = listing(BASE)
    if "SwitchAudio.inf" in files:
        assert "/Windows/INF/wdmaudio.inf" in base and "/Windows/System32/drivers/ks.sys" in base
        inf = files["SwitchAudio.inf"].read_text()
        assert "ks.inf" not in inf.lower() and "WDMAUDIO.Registration" in inf
    jobs = [(name, script, files, False)]
    if not mode:
        jobs.append(("heat", "temperature.cmd", {"log.exe": files["log.exe"],
                                                "IowaCrashLog.sys": built / "IowaSensorLog/IowaSensorLog.sys"}, True))
    with ThreadPoolExecutor(2) as pool:
        notes = list(pool.map(lambda job: build(*job, out, base), jobs))
    sums = "".join(f"{hashlib.file_digest((out / f'{j[0]}.wim').open('rb'), 'sha256').hexdigest()}  {j[0]}.wim\n" for j in jobs)
    (out / "SHA256SUMS").write_text(sums)
    report = "\n".join(f"{job[0]}.wim\n  " + "\n  ".join(n) for job, n in zip(jobs, notes)) + "\n"
    (out / "report.txt").write_text(report + sums)
    if mode == "--setup":  # everything for prepare_win11_23h2_iowa.sh --setup-media
        shutil.copytree(MEDIA / "EFI/Boot", out / "media/EFI/BOOT", ignore=NO_LANGUAGES)
        shutil.copytree(MEDIA / "EFI/Microsoft", out / "media/EFI/Microsoft", ignore=NO_LANGUAGES)
        (out / "media/Boot").mkdir()
        shutil.copyfile(MEDIA / "Boot/boot.sdi", out / "media/Boot/boot.sdi")
        (out / "media/sources").mkdir()
        os.link(out / "setup.wim", out / "media/sources/boot.wim")
        store = out / "media/EFI/Microsoft/Boot/BCD"
        store.unlink()
        make_test_bcd.main(str(MEDIA / "EFI/Microsoft/Boot/BCD"), str(store), "boot.wim")
    out.rename(done)
    print(f"{done}\n{report}{sums}", end="")


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]) if sys.argv[1:] in ([], ["--fan"], ["--joycon"], ["--buttons"], ["--silent"], ["--both"], ["--card"], ["--setup"]) else __doc__)
