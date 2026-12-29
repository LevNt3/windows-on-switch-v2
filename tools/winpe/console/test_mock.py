#!/usr/bin/env python3
"""Test stage.sh, petest.sh and perestore.sh against a pretend console. Takes about a minute.

Usage: test_mock.py [0.3.3 | new]   Without an argument it tests against both versions of nx-connect: 0.3.3, and the
later host with its own exit codes, longer status and the command in every error.

Needs bash, Python 3.8+ and strings (binutils). It makes all files itself in a temporary folder: no console,
no nx-connect, no Windows files and no firmware are needed, and none are touched if they are there.
"""
import json, os, re, shutil, signal, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
WIM = "regress.wim"
TEST_BCD = b"regf" + "\\sources\\gpio.wim\0".encode("utf-16le")

# The parts of port-test.py that petest.sh relies on: its arguments, what it changes and its exit code.
FAKE_PORT_TEST = """import json, os, subprocess, sys
a = dict(zip(sys.argv[1::2], sys.argv[2::2]))
assert sorted(a) == ["--bl31", "--bl33", "--entry", "--folder"], a
for name in "bl31", "bl33":
    subprocess.run(["nx-connect", "replace", "--yes", a["--" + name], f"/switchroot/{a['--folder']}/{name}.bin"], check=True)
subprocess.run(["nx-connect", "reboot", "--yes", a["--entry"]], check=True)
sys.exit(json.load(open(os.environ["MOCK_STATE"])).get("port_test_exit", 0))
"""


MOCK_NX = r"""#!/usr/bin/python3 -ISB
import json, os, sys, time
from pathlib import Path

sd = Path(os.environ["MOCK_SD"])
state_file = Path(os.environ["MOCK_STATE"])
cfg = json.loads(state_file.read_text()) if state_file.exists() else {}
cfg.setdefault("calls", [])
args = sys.argv[1:]
cmd = args[0] if args else ""
cfg["calls"].append(args)

new = os.environ["MOCK_CLI"] == "new"  # the host after 0.3.3: exit codes 1 to 5, the command in every error, more status

def save():
    state_file.write_text(json.dumps(cfg))

def rp(p):
    return sd / p.lstrip("/")

def fail(kind, text):
    save()
    codes = {"general": 1, "usage": 2, "disconnected": 3, "not found": 4, "refused": 5}
    target = {"push": " -> ".join(args[1:]), "pull": " -> ".join(args[1:])}.get(cmd, args[-1] if len(args) > 1 else "")
    print("Error: " + (f"{cmd} {target}".strip() + ": " if new else "") + text, file=sys.stderr)
    sys.exit(codes[kind] if new else 1)

def lost():
    fail("disconnected", "No such device (it may have been disconnected)")

# Only the calls that both versions understand.
usage = {"status": [], "input": ["HOME"], "unlock": ["--yes", "--wait"], "screenshot": [None], "ls": [None], "push": [None] * 2,
         "pull": [None] * 2, "replace": ["--yes", None, None], "rm": ["--yes", None], "reboot": ["--yes", None]}.get(cmd)
if usage is None or len(usage) != len(args) - 1 or any(want not in (None, got) for want, got in zip(usage, args[1:])):
    fail("usage", "unknown command or missing arguments")

# Only the later host knows these limits. Every file counts as 1 MiB; a replace reads, writes and reads back.
if new and cmd in ("push", "replace", "rm") and os.environ.get("NX_ALLOW_DIR"):
    if not args[-1].startswith(os.environ["NX_ALLOW_DIR"] + "/"):
        fail("refused", f"SD path {args[-1]} is outside allowed write folder {os.environ['NX_ALLOW_DIR']}")
if new and cmd in ("push", "replace", "pull") and os.environ.get("NX_LIMIT_RATE"):
    if (3 if cmd == "replace" else 1) * 1024 / int(os.environ["NX_LIMIT_RATE"].rstrip("K")) >= int(os.environ["MOCK_LIMIT"]):
        save(); sys.exit(124)

# The connection is lost during call number lose_at: before it did anything, after it did everything, or halfway.
if cfg.get("lose_at") == len(cfg["calls"]) and not cfg.get("offline_polls"):
    if cfg["lose_how"] == "done":
        save()
        import subprocess
        plain = Path(str(state_file) + ".plain")
        plain.write_text("{}")
        subprocess.run([sys.executable, "-ISB", __file__, *args], env={**os.environ, "MOCK_STATE": str(plain)})
    if cfg["lose_how"] == "half":
        rp(args[-1]).write_bytes(b"HALF") if cmd == "push" else rp(args[-1]).unlink()
    cfg["offline_polls"] = 999999 if cfg.get("lose_forever") else 2
    lost()
if cmd != "status" and cfg.get("offline_polls", 0) > 0:
    lost()

if cmd == "status":
    off = cfg.get("offline_polls", 0)
    if off > 0:
        cfg["offline_polls"] = off - 1
        if off % 2:  # still plugged in, but it does not answer
            fail("disconnected", "the Switch is not answering. It may be asleep or busy. Wake it and try again")
        save()
        print('{"connected":false,"transport":"none"}')
        sys.exit(0)
    save()
    more = {"file_hash": True, "sys_info": True, "replace_set": True, "home_ready": False, "sd_free_bytes": 5 << 30,
            "sd_total_bytes": 9 << 30, "running_title_id": "none"} if new else {}
    print(json.dumps({"connected": True, "file_management": True, "transfer_version": 2, "transport": "usb", **more},
                     separators=(",", ":")))
    sys.exit(0)

if cmd == "unlock" and cfg.get("no_lock_screen"):
    # Waits 25 s in 0.3.3 and 60 s after it, and up to 5 s more for its last look at the screen.
    if int(os.environ["MOCK_LIMIT"]) <= (65 if new else 30):
        save(); sys.exit(124)
    fail("general", "lock screen not detected before timeout. Nothing was pressed.")

if cmd in ("input", "unlock", "screenshot"):
    if cmd == "screenshot" and len(args) > 1:
        Path(args[1]).write_bytes(b"MOCKJPG")
    save()
    sys.exit(0)

if cmd == "ls":
    p = rp(args[1])
    save()
    if not p.exists():
        fail("not found", "SD path not found")
    if "ls_junk" in cfg and args[1] == "/sources":
        print(cfg["ls_junk"])
        sys.exit(0)
    names = sorted(x.name for x in p.iterdir())
    print(json.dumps({"entries": [{"bytes": (p / n).stat().st_size, "name": n, "type": "file"} for n in names],
                      "path": args[1]}))
    sys.exit(0)

if cmd == "push":
    src, dst = Path(args[1]), rp(args[2])
    if not src.exists():
        fail("not found", "No such file or directory (os error 2)")
    if dst.exists():
        fail("refused", "SD destination already exists")
    if cfg.get("hang_push"):
        dst.write_bytes(b"PARTIAL_INTERRUPTED")
        save()
        time.sleep(30)
        sys.exit(1)
    fails = cfg.get("fail_push_count", 0)
    if fails > 0:
        cfg["fail_push_count"] = fails - 1
        dst.write_bytes(b"PARTIAL_DATA")
        fail("general", "file size or SHA-256 mismatch")
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(src.read_bytes())
    save(); sys.exit(0)

if cmd == "replace":
    src, dst = Path(args[2]), rp(args[3])
    if cfg.get("fail_replace_target") == args[3]:
        fail("refused", f"SD path {args[3]} is outside allowed write folder /switch/test")
    fails = cfg.get("fail_replace_count", 0)
    if fails > 0:
        cfg["fail_replace_count"] = fails - 1
        fail("refused", "an application, transfer or startup unlock is active. Close it or wait, then retry")
    if not src.exists() or not dst.exists():
        fail("not found", "SD path not found")
    if cfg.get("wrong_replaces", 0) > 0:  # says it worked, but the card holds something else
        cfg["wrong_replaces"] -= 1
        dst.write_bytes(src.read_bytes()[:-1] + b"?")
        save(); sys.exit(0)
    dst.write_bytes(src.read_bytes())
    save(); sys.exit(0)

if cmd == "pull":
    src, dst = rp(args[1]), Path(args[2])
    if dst.exists():
        fail("refused", "local destination already exists")
    if not src.exists():
        fail("not found", "SD path not found")
    if cfg.get("corrupt_wim_pull") and args[1].endswith(".wim"):
        dst.write_bytes(b"CORRUPT_WIM_READBACK")
        save(); sys.exit(0)
    dst.write_bytes(src.read_bytes())
    save(); sys.exit(0)

if cmd == "rm":
    p = rp(args[2])
    if not p.exists():
        fail("not found", "SD path not found")
    p.unlink()
    save(); sys.exit(0)

if cmd == "reboot":
    save(); sys.exit(0)

save(); sys.exit(1)
"""


def setup_sandbox(root: Path, cli):
    home = root / "home"
    for name, data in {"orig/BCD": b"ORIG_BCD_BYTES", "orig/bl31.bin": b"ORIG_BL31_BYTES", "orig/bl33.bin": b"ORIG_BL33_BYTES",
                       "BCD.gpio": TEST_BCD, "fw/bl31.bin": b"TEST_BL31", "fw/bl33.bin": b"TEST_BL33",
                       "regress.wim": b"REGRESS_WIM_PAYLOAD_123456", "heat.wim": b"HEAT_WIM_PAYLOAD_654321",
                       "port-test.py": FAKE_PORT_TEST.encode()}.items():
        (home / name).parent.mkdir(parents=True, exist_ok=True)
        (home / name).write_bytes(data)

    sd = root / "sd"
    (sd / "sources").mkdir(parents=True)
    (sd / "sources/boot.wim").write_bytes(b"ORIG_BOOT_WIM")
    (sd / "EFI/Microsoft/Boot").mkdir(parents=True)
    (sd / "EFI/Microsoft/Boot/BCD").write_bytes(b"ORIG_BCD_BYTES")
    (sd / "switchroot/iowa-pe").mkdir(parents=True)
    (sd / "switchroot/iowa-pe/bl31.bin").write_bytes(b"ORIG_BL31_BYTES")
    (sd / "switchroot/iowa-pe/bl33.bin").write_bytes(b"ORIG_BL33_BYTES")

    mockbin = root / "bin"
    mockbin.mkdir()
    (mockbin / "sleep").write_text("#!/bin/sh\nexit 0\n")
    (mockbin / "sleep").chmod(0o755)
    # The real one, but it tells the pretend nx-connect how long it may take.
    (mockbin / "timeout").write_text(f'#!/bin/sh\nMOCK_LIMIT=$1 exec {shutil.which("timeout")} "$@"\n')
    (mockbin / "timeout").chmod(0o755)
    (mockbin / "nx-connect").write_text(MOCK_NX)
    (mockbin / "nx-connect").chmod(0o755)

    state = root / "state.json"
    env = {
        **{k: v for k, v in os.environ.items() if not k.startswith("NX_")},
        "HOME": str(home),
        "PATH": f"{mockbin}:{os.environ['PATH']}",
        "MOCK_CLI": cli,
        "MOCK_SD": str(sd),
        "MOCK_STATE": str(state),
        "IOWA_ORIG": str(home / "orig"),
        "PORT_TEST": str(home / "port-test.py"),
        "PYTHONDONTWRITEBYTECODE": "1",
    }
    assert shutil.which("nx-connect", path=env["PATH"]) == str(mockbin / "nx-connect")  # never the real one
    return home, sd, state, env


def run(cmd, env, state, cfg=None):
    state.write_text(json.dumps(cfg or {}))
    return subprocess.run(cmd, env=env, cwd=env["HOME"], capture_output=True, text=True)


FILES = {"EFI/Microsoft/Boot/BCD": b"ORIG_BCD_BYTES", "switchroot/iowa-pe/bl31.bin": b"ORIG_BL31_BYTES",
         "switchroot/iowa-pe/bl33.bin": b"ORIG_BL33_BYTES"}


def lose_connection(root, cli, step, steps, wrong):
    """Lose the connection at every call of perestore.sh and stage.sh (this worker: every steps-th case)."""
    home, sd, state, env = setup_sandbox(root, cli)
    (root / "bin/seq").write_text("#!/bin/sh\necho 1 2 3 4 5\n")  # 5 tries to reconnect instead of 400
    (root / "bin/seq").chmod(0o755)
    local = {f: f.read_bytes() for f in home.rglob("*") if f.is_file()}
    wim, restore = sd / "sources/gpio.wim", [str(HERE / "perestore.sh"), "gpio.wim"]
    stage = [str(HERE / "stage.sh"), WIM, "gpio.wim"]

    def test_state(staged=True):
        for name, data in FILES.items():
            (sd / name).write_bytes(b"TEST" if staged else data)
        wim.write_bytes(b"STAGED")

    def truth(out, code, script):
        """What the script says must be true on the card."""
        good = {f"/{n}": (sd / n).exists() and (sd / n).read_bytes() == d for n, d in FILES.items()}
        said = [line.split()[1] for line in out.splitlines() if line.startswith("RESTORED ")]
        problems = [f"said restored: {n}" for n in said if not good[n]]
        if re.search("^(REMOVED|ABSENT) ", out, re.M) and wim.exists():
            problems.append("said the image is gone")
        if script == "perestore.sh" and code == 0 and (wim.exists() or not all(good.values())):
            problems.append("exit 0")
        if script == "stage.sh" and code == 0 and wim.read_bytes() != b"REGRESS_WIM_PAYLOAD_123456":
            problems.append("exit 0")
        if (sd / "sources/boot.wim").read_bytes() != b"ORIG_BOOT_WIM":
            problems.append("boot.wim changed")
        if any(f.read_bytes() != data for f, data in local.items()):
            problems.append("a local backup changed")
        return problems

    number = 0
    for command in restore, stage:
        name = Path(command[0]).name
        test_state(command is restore)
        assert run(command, env, state).returncode == 0
        calls = json.loads(state.read_text())["calls"]
        for at, call in enumerate(calls, 1):
            for how in ("nothing", "done", "half") if call[0] in ("replace", "push", "rm") else ("nothing",):
                for forever in False, True:
                    number += 1
                    if number % steps != step:
                        continue
                    test_state(command is restore)
                    r = run(command, env, state, {"lose_at": at, "lose_how": how, "lose_forever": forever})
                    where = f"{name} call {at} ({call[0]}), {how}, {'for good' if forever else 'for a moment'}: "
                    wrong += [where + p for p in truth(r.stdout, r.returncode, name)]
                    # stage.sh may give up before it has changed anything; perestore.sh must get through.
                    if command is restore and (r.returncode != 0) != forever:
                        wrong.append(where + f"exit {r.returncode}")
                    if f"nx-connect {call[0]} failed" not in r.stdout and call[0] not in ("status", "screenshot"):
                        wrong.append(where + "the failed call is not named")
                    polls = sum(c[0] == "status" for c in json.loads(state.read_text())["calls"][at:])
                    if forever and polls > 7:
                        wrong.append(where + f"waited again for every file ({polls} polls)")
                    if forever and command is restore:  # plugged in again: the same command finishes the job
                        r = run(command, env, state)
                        wrong += [where + "second run: " + p for p in truth(r.stdout, r.returncode, name)]
                        if r.returncode:
                            wrong.append(where + "the second run fails")
    if step == 0:
        # A replace that says it worked is not believed: once wrong is repaired, always wrong is a failure.
        for count, code in (1, 0), (4, 0), (999, 1):
            test_state()
            r = run(restore, env, state, {"wrong_replaces": count})
            wrong += [f"{count} wrong replaces: {p}" for p in truth(r.stdout, r.returncode, "perestore.sh")]
            if r.returncode != code or (code and "FAILED /EFI/Microsoft/Boot/BCD" not in r.stdout):
                wrong.append(f"{count} wrong replaces: exit {r.returncode}")
        # A listing that makes no sense is not an empty folder.
        for junk in "", "busy", "{}", '{"error": "busy"}', '{"entries": null}', '{"entries": [{}]}', "[]":
            test_state()
            r = run(restore, env, state, {"ls_junk": junk})
            wrong += [f"listing {junk!r}: {p}" for p in truth(r.stdout, r.returncode, "perestore.sh")]
    return number


def suites(cli):
    # 0. Syntax
    for s in ("stage.sh", "petest.sh", "perestore.sh"):
        r = subprocess.run(["bash", "-n", str(HERE / s)], capture_output=True, text=True)
        assert r.returncode == 0, f"syntax error in {s}: {r.stderr}"

    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        home, sd, state, env = setup_sandbox(root, cli)
        before = set(HERE.iterdir())
        bad_tmp = str(root / "deleted-tmpdir-does-not-exist")

        # 1. TMPDIR points to a missing folder: normal end-to-end stage -> petest -> perestore
        env_badtmp = {**env, "TMPDIR": bad_tmp}
        r = run([str(HERE / "stage.sh"), WIM, "gpio.wim"], env_badtmp, state)
        assert r.returncode == 0 and "WIM verified" in r.stdout and "done ok=1" in r.stdout, r.stdout
        assert (sd / "sources/gpio.wim").read_bytes() == b"REGRESS_WIM_PAYLOAD_123456"

        r = run([str(HERE / "petest.sh"), "BCD.gpio", "fw"], env_badtmp, state)
        assert r.returncode == 0 and "exit 0" in r.stdout, r.stdout
        assert (sd / "EFI/Microsoft/Boot/BCD").read_bytes() == TEST_BCD
        assert (sd / "switchroot/iowa-pe/bl31.bin").read_bytes() == b"TEST_BL31"
        assert (sd / "switchroot/iowa-pe/bl33.bin").read_bytes() == b"TEST_BL33"

        r = run([str(HERE / "perestore.sh"), "gpio.wim"], env_badtmp, state)
        assert r.returncode == 0 and "REMOVED /sources/gpio.wim" in r.stdout, r.stdout
        assert not (sd / "sources/gpio.wim").exists()
        assert (sd / "sources/boot.wim").read_bytes() == b"ORIG_BOOT_WIM"
        assert (sd / "EFI/Microsoft/Boot/BCD").read_bytes() == b"ORIG_BCD_BYTES"
        assert (sd / "switchroot/iowa-pe/bl31.bin").read_bytes() == b"ORIG_BL31_BYTES"
        assert (sd / "switchroot/iowa-pe/bl33.bin").read_bytes() == b"ORIG_BL33_BYTES"
        print("PASS 1: normal run with a missing TMPDIR")

        # 2. Two-image unattended sequence (regress then heat)
        for img, payload in [("regress.wim", b"REGRESS_WIM_PAYLOAD_123456"), ("heat.wim", b"HEAT_WIM_PAYLOAD_654321")]:
            r = run([str(HERE / "stage.sh"), img, "gpio.wim"], env, state)
            assert r.returncode == 0 and (sd / "sources/gpio.wim").read_bytes() == payload, r.stdout
            r = run([str(HERE / "petest.sh"), "BCD.gpio", "fw"], env, state)
            assert r.returncode == 0, r.stdout
            r = run([str(HERE / "perestore.sh"), "gpio.wim"], env, state)
            assert r.returncode == 0 and not (sd / "sources/gpio.wim").exists(), r.stdout
        print("PASS 2: two-image unattended sequence with full rollback")

        # 3. Interrupted staging (SIGTERM mid-push) + temp cleanup + recovery on re-run and via perestore.sh
        tmp_watch = root / "tmp_watch"
        tmp_watch.mkdir()
        state.write_text(json.dumps({"hang_push": True}))
        proc = subprocess.Popen([str(HERE / "stage.sh"), WIM, "gpio.wim"],
                                env={**env, "TMPDIR": str(tmp_watch)}, cwd=home, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        for _ in range(50):
            if (sd / "sources/gpio.wim").exists():
                break
            time.sleep(0.05)
        assert (sd / "sources/gpio.wim").exists(), "mock push never started"
        proc.send_signal(signal.SIGTERM)
        out, _ = proc.communicate(timeout=5)
        assert proc.returncode == 143, f"expected 143 after SIGTERM, got {proc.returncode}: {out}"
        assert list(tmp_watch.iterdir()) == [], f"temp dir leaked after SIGTERM: {list(tmp_watch.iterdir())}"
        assert (sd / "sources/gpio.wim").read_bytes() == b"PARTIAL_INTERRUPTED"
        # Recovery path A: re-running stage.sh cleans partial file and succeeds
        r = run([str(HERE / "stage.sh"), WIM, "gpio.wim"], env, state)
        assert r.returncode == 0 and (sd / "sources/gpio.wim").read_bytes() == b"REGRESS_WIM_PAYLOAD_123456", r.stdout
        # Recovery path B: perestore.sh cleans staged WIM too
        r = run([str(HERE / "perestore.sh"), "gpio.wim"], env, state)
        assert r.returncode == 0 and not (sd / "sources/gpio.wim").exists(), r.stdout
        print("PASS 3: SIGTERM mid-push interrupt + recovery via stage.sh and perestore.sh")

        # 4. Transient push failure (partial file left on try 1, succeeds on try 2)
        r = run([str(HERE / "stage.sh"), WIM, "gpio.wim"], env, state, {"fail_push_count": 1})
        assert r.returncode == 0 and "push failed" in r.stdout and "WIM verified" in r.stdout, r.stdout
        r = run([str(HERE / "perestore.sh"), "gpio.wim"], env, state)
        assert r.returncode == 0
        print("PASS 4: transient push failure leaves partial file, auto-cleaned and verified on retry")

        # 5. Persistent corrupt readback: stage.sh deletes unverified remote WIM and exits 1
        r = run([str(HERE / "stage.sh"), WIM, "gpio.wim"], env, state, {"corrupt_wim_pull": True})
        assert r.returncode == 1 and "removed unverified /sources/gpio.wim" in r.stdout, r.stdout
        assert not (sd / "sources/gpio.wim").exists()
        print("PASS 5: persistent verify failure removes unverified remote WIM and exits 1")

        # 6. Unsafe remote name protection & substring collision protection
        for bad in ("boot.wim", "../evil.wim", "a/b.wim", ""):
            r = run([str(HERE / "stage.sh"), WIM, bad], env, state)
            assert r.returncode == 2, (bad, r.returncode, r.stdout)
            r = run([str(HERE / "perestore.sh"), bad], env, state)
            assert r.returncode == 2, (bad, r.returncode, r.stdout)
        assert (sd / "sources/boot.wim").read_bytes() == b"ORIG_BOOT_WIM"
        # Substring collision: old_gpio.wim must NOT fool petest.sh into swapping BCD
        (sd / "sources/old_gpio.wim").write_bytes(b"WRONG")
        r = run([str(HERE / "petest.sh"), "BCD.gpio", "fw"], env, state)
        assert r.returncode == 1 and "not found on SD" in r.stdout, r.stdout
        assert (sd / "EFI/Microsoft/Boot/BCD").read_bytes() == b"ORIG_BCD_BYTES"
        (sd / "sources/old_gpio.wim").unlink()
        print("PASS 6: boot.wim protection, unsafe name rejection, and substring collision guard")

        # 7. Dirty SD BCD detection (from interrupted earlier turn)
        (sd / "EFI/Microsoft/Boot/BCD").write_bytes(b"LEFTOVER_SWAPPED_BCD")
        r = run([str(HERE / "stage.sh"), WIM, "gpio.wim"], env, state)
        assert r.returncode == 1 and "does not match known original" in r.stdout, r.stdout
        assert not (sd / "sources/gpio.wim").exists()
        # Boot file deleted on SD card -> perestore.sh recovers via push and verifies byte-for-byte
        (sd / "switchroot/iowa-pe/bl33.bin").unlink()
        r = run([str(HERE / "perestore.sh"), "gpio.wim"], env, state, {"fail_replace_count": 1})
        assert r.returncode == 0 and "ABSENT /sources/gpio.wim" in r.stdout, r.stdout
        assert (sd / "EFI/Microsoft/Boot/BCD").read_bytes() == b"ORIG_BCD_BYTES"
        assert (sd / "switchroot/iowa-pe/bl33.bin").read_bytes() == b"ORIG_BL33_BYTES"
        print("PASS 7: dirty BCD refused by stage.sh; deleted boot file + transient error recovered by perestore.sh")

        # 8. Partial restore failure must STILL restore other files AND exit 1 (never 0!)
        (sd / "EFI/Microsoft/Boot/BCD").write_bytes(b"SWAPPED")
        (sd / "switchroot/iowa-pe/bl31.bin").write_bytes(b"SWAPPED")
        (sd / "switchroot/iowa-pe/bl33.bin").write_bytes(b"SWAPPED")
        (sd / "sources/gpio.wim").write_bytes(b"STAGED")
        r = run([str(HERE / "perestore.sh"), "gpio.wim"], env, state, {"fail_replace_target": "/switchroot/iowa-pe/bl33.bin"})
        assert r.returncode == 1 and "FAILED /switchroot/iowa-pe/bl33.bin" in r.stdout and "outside allowed" in r.stdout, r.stdout
        assert (sd / "EFI/Microsoft/Boot/BCD").read_bytes() == b"ORIG_BCD_BYTES"
        assert (sd / "switchroot/iowa-pe/bl31.bin").read_bytes() == b"ORIG_BL31_BYTES"
        assert not (sd / "sources/gpio.wim").exists()
        # Clean up bl33.bin
        assert run([str(HERE / "perestore.sh")], env, state).returncode == 0
        print("PASS 8: partial restore failure restores remaining files, deletes WIM, and exits 1")

        # 9. petest.sh propagates port-test.py exit codes 2 and 3, and checks missing files before BCD swap
        r = run([str(HERE / "petest.sh"), "BCD.gpio", "nonexistent-fw"], env, state)
        assert r.returncode == 1 and "missing firmware" in r.stdout, r.stdout
        assert (sd / "EFI/Microsoft/Boot/BCD").read_bytes() == b"ORIG_BCD_BYTES"
        (sd / "sources/gpio.wim").write_bytes(b"REGRESS_WIM_PAYLOAD_123456")
        r = run([str(HERE / "petest.sh"), "BCD.gpio", "fw"], env, state, {"port_test_exit": 2})
        assert r.returncode == 2 and "exit 2" in r.stdout, r.stdout
        r = run([str(HERE / "petest.sh"), "BCD.gpio", "fw"], env, state, {"port_test_exit": 3})
        assert r.returncode == 3 and "exit 3" in r.stdout, r.stdout
        assert run([str(HERE / "perestore.sh"), "gpio.wim"], env, state).returncode == 0
        print("PASS 9: petest.sh preflight checks + exit code 2 and 3 propagation")

        # 10. Missing local backup on perestore.sh fails fast before touching SD
        orig_bcd = home / "orig/BCD"
        orig_bcd.unlink()
        r = run([str(HERE / "perestore.sh")], env, state)
        assert r.returncode == 1 and "missing local backup" in r.stdout, r.stdout
        assert json.loads(state.read_text()).get("calls", []) == []
        # The same without the settings, or when nobody knows which image the test BCD starts
        (home / "BCD.empty").write_bytes(b"regf")
        (home / "BCD.two").write_bytes(TEST_BCD + "\\sources\\boot.wim\0".encode("utf-16le"))  # leftover in unused space
        for script, args, unset in (("stage.sh", [WIM, "gpio.wim"], "IOWA_ORIG"), ("perestore.sh", [], "IOWA_ORIG"),
                                    ("petest.sh", ["BCD.gpio", "fw"], "PORT_TEST"), ("petest.sh", ["BCD.empty", "fw"], None),
                                    ("petest.sh", ["BCD.two", "fw"], None)):
            r = run([str(HERE / script), *args], {k: v for k, v in env.items() if k != unset}, state)
            assert r.returncode and (unset or "cannot tell which WIM") in r.stdout, (script, r.stdout)
            assert json.loads(state.read_text()).get("calls", []) == [], script
        print("PASS 10: missing backup or setting fails fast without calling nx-connect")

        # 11. No lock screen: nx-connect must get the time to give up by itself and say so
        (home / "orig/BCD").write_bytes(b"ORIG_BCD_BYTES")
        for command in [["stage.sh", WIM, "gpio.wim"], ["petest.sh", "BCD.gpio", "fw"], ["perestore.sh", "gpio.wim"]]:
            r = run([str(HERE / command[0]), *command[1:]], env, state, {"no_lock_screen": True})
            assert r.returncode == 0 and "lock screen not detected" in r.stdout, r.stdout
        print("PASS 11: an unlock that finds no lock screen is not cut short")

        # 12. Limits from outside: no test starts with them, but a restore always tries
        card = lambda: {f: f.read_bytes() for f in sd.rglob("*") if f.is_file()}
        limits = {"NX_ALLOW_DIR": "/switch/test", "NX_LIMIT_RATE": "10K"}
        for name, value in limits.items():
            (sd / "sources/gpio.wim").write_bytes(b"STAGED")  # so that only the limit can stop petest.sh
            before_run = card()
            for command in ["stage.sh", WIM, "new.wim"], ["petest.sh", "BCD.gpio", "fw"]:
                r = run([str(HERE / command[0]), *command[1:]], {**env, name: value}, state)
                assert r.returncode == 1 and f"unset {name}" in r.stdout, (command, r.stdout)
                assert json.loads(state.read_text()).get("calls", []) == [] and card() == before_run, command
            for file in FILES:
                (sd / file).write_bytes(b"SWAPPED")
            swapped = card()
            r = run([str(HERE / "perestore.sh"), "gpio.wim"], {**env, name: value}, state)
            if cli == "new" and name == "NX_ALLOW_DIR":  # refused by nx-connect, not worked around
                assert r.returncode == 1 and card() == swapped, r.stdout
                assert "outside allowed write folder" in r.stdout and f"unset {name}" in r.stdout, r.stdout
                r = run([str(HERE / "perestore.sh"), "gpio.wim"], env, state)
            assert r.returncode == 0 and not (sd / "sources/gpio.wim").exists(), r.stdout
            assert all((sd / file).read_bytes() == data for file, data in FILES.items()), name
        print("PASS 12: NX_ALLOW_DIR and NX_LIMIT_RATE stop a test before it changes anything, not a restore")

        # 13. The connection is lost at any point, for a moment or for good, or a listing is damaged
        wrong = []
        for n in range(3):
            (root / f"lose{n}").mkdir()
        with ThreadPoolExecutor(3) as pool:
            cases = list(pool.map(lambda n: lose_connection(root / f"lose{n}", cli, n, 3, wrong), range(3)))[0]
        assert not wrong, f"{len(wrong)} problems:\n" + "\n".join(sorted(wrong))
        print(f"PASS 13: connection lost in {cases} ways + damaged listings: no false success, local backups untouched")

        after = set(HERE.iterdir())
        assert after == before, f"files left behind: {after - before}"
        print("ALL 13 MOCK SUITES PASSED")


def check_kit():
    """check_kit.sh accepts these scripts, finds old ones and never starts nx-connect."""
    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        (root / "orig").mkdir()
        for name, text in ("nx-old", ""), ("nx-new", "NX_ALLOW_DIR"):
            (root / name).write_text(f"#!/bin/sh\ntouch {root}/started\n# {text}\n")
            (root / name).chmod(0o755)
        for name in "BCD", "bl31.bin", "bl33.bin":
            (root / "orig" / name).write_text(name)
        sums = subprocess.run(["sha256sum", "BCD", "bl31.bin", "bl33.bin"], cwd=root / "orig", capture_output=True, text=True).stdout
        (root / "orig/SHA256SUMS").write_text(sums)

        def check(want, host, script=None, a="", b=""):
            kit = root / "kit"
            shutil.rmtree(kit, ignore_errors=True)
            kit.mkdir()
            for name in "stage.sh", "petest.sh", "perestore.sh":
                text = (HERE / name).read_text()
                assert name != script or a in text
                (kit / name).write_text(text.replace(a, b) if name == script else text)
            r = subprocess.run([str(HERE / "check_kit.sh"), str(kit), str(root / host)], capture_output=True, text=True,
                               env={"PATH": os.environ["PATH"], "IOWA_ORIG": str(root / "orig")})
            assert r.returncode == want and ("OLD " in r.stdout) == (script is not None), r.stdout + r.stderr

        for host, code in ("nx-old", 0), ("nx-new", 1):
            check(0, host)
            for script in "stage.sh", "petest.sh", "perestore.sh":
                check(code, host, script, "lim=90 nx unlock", "nx unlock")
            check(code, host, "petest.sh", "${lim:-60}", "60")
            check(code, host, "stage.sh", "for v in NX_ALLOW_DIR", "# for v in NX_ALLOW_DIR")
            check(code, host, "petest.sh", "for v in NX_ALLOW_DIR", "# for v in NX_ALLOW_DIR")
            check(code, host, "perestore.sh", "lim=${NX_LIMIT_RATE", "# lim=${NX_LIMIT_RATE")
        (root / "orig/SHA256SUMS").write_text(sums.splitlines()[0] + "\n")
        check(1, "nx-old")
        (root / "orig/SHA256SUMS").write_text(sums)
        (root / "orig/bl33.bin").write_text("damaged")
        check(1, "nx-old")
        assert not (root / "started").exists(), "nx-connect was started"
    print("PASS check_kit.sh")


def main():
    if len(sys.argv) > 1:
        return suites(sys.argv[1])
    check_kit()
    # Everything against both versions of nx-connect, at the same time.
    both = {cli: subprocess.Popen([sys.executable, "-B", __file__, cli], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            for cli in ("0.3.3", "new")}
    for cli, process in both.items():
        print(f"--- nx-connect {cli}\n{process.communicate()[0]}", end="", flush=True)
    return max(process.returncode != 0 for process in both.values())


if __name__ == "__main__":
    sys.exit(main())
