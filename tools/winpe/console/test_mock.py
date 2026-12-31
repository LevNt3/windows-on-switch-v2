#!/usr/bin/env python3
"""Test stage.sh, petest.sh and perestore.sh against a pretend console. Takes one to two minutes.

Usage: test_mock.py [0.3.3 | new [PART]]   Without an argument it tests against both versions of nx-connect: 0.3.3, and the
later host with its own exit codes, longer status and the command in every error.

Needs Linux, bash, Python 3.8+, flock and setpriv (util-linux), strings (binutils) and pgrep (procps). It makes all
files itself in a temporary folder: no console, no nx-connect, no Windows files and no firmware are needed, and none are
touched if they are there.
"""
import fcntl, hashlib, itertools, json, os, re, shutil, signal, subprocess, sys, tempfile, threading, time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(HERE))
from test_sd_protection import pretend_firmware
WIM = "regress.wim"
LOCK = ".local/state/iowa-console.lock"
TEST_BL33 = pretend_firmware()
TEST_BCD = b"regf" + "\\sources\\gpio.wim\0".encode("utf-16le")

# The parts of port-test.py that petest.sh relies on: its arguments, what it changes and its exit code.
FAKE_PORT_TEST = """import json, os, subprocess, sys
a = dict(zip(sys.argv[1::2], sys.argv[2::2]))
assert sorted(a) == ["--bl31", "--bl33", "--entry", "--folder"], a
for name in "bl31", "bl33":
    subprocess.run(["nx-connect", "replace", "--yes", a["--" + name], f"/switchroot/{a['--folder']}/{name}.bin"], check=True)
subprocess.run(["nx-connect", "reboot", "--yes", a["--entry"]], check=True)
print("pretend result")
sys.exit(json.load(open(os.environ["MOCK_STATE"])).get("port_test_exit", 0))
"""


MOCK_NX = r"""#!/usr/bin/python3 -ISB
import os, sys, time
from pathlib import Path

def dumps(x):  # importing json takes as long as all the rest, and this runs thousands of times
    if isinstance(x, dict):
        return "{" + ",".join(f"{dumps(k)}:{dumps(v)}" for k, v in x.items()) + "}"
    if isinstance(x, list):
        return "[" + ",".join(map(dumps, x)) + "]"
    if isinstance(x, str):
        return '"' + x.replace("\\", "\\\\").replace('"', '\\"') + '"'
    return {None: "null", True: "true", False: "false"}[x] if x is None or isinstance(x, bool) else str(x)

sd = Path(os.environ["MOCK_SD"])
state_file = Path(os.environ["MOCK_STATE"])
cfg = eval(state_file.read_text(), {"true": True, "false": False, "null": None}) if state_file.exists() else {}
cfg.setdefault("calls", [])
args = sys.argv[1:]
cmd = args[0] if args else ""
cfg["calls"].append(args)
if "MOCK_LOG" in os.environ:
    with open(os.environ["MOCK_LOG"], "a") as log:
        log.write(state_file.name + "\n")

new = os.environ["MOCK_CLI"] == "new"  # the host after 0.3.3: exit codes 1 to 5, the command in every error, more status

def save():
    state_file.write_text(dumps(cfg))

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
usage = {"status": [], "input": ["HOME"], "unlock": ["--yes", "--wait"], "screenshot": [None], "ls": [None], "push": [None] * 2, "mkdir": [None],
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
def really_do_it():
    save()
    import subprocess
    plain = Path(str(state_file) + ".plain")
    plain.write_text("{}")
    subprocess.run([sys.executable, "-ISB", __file__, *args], env={**os.environ, "MOCK_STATE": str(plain)})

# Call number hang_at does nothing or everything, and then never ends.
if cfg.get("hang_at") == len(cfg["calls"]):
    if cfg["hang_done"]:
        really_do_it()
    if cfg.get("stubborn"):
        import signal
        signal.signal(signal.SIGTERM, signal.SIG_IGN)
    cfg["hanging"] = True
    save()
    for _ in range(600):  # or until the test lets it go on
        if Path(str(state_file) + ".go").exists():
            break
        time.sleep(0.1)
if cfg.get("damage_backups"):  # somebody changes the originals while the restore runs
    for name in "BCD", "bl31.bin", "bl33.bin":
        Path(os.environ["IOWA_ORIG"], name).write_bytes(b"CHANGED")

if cfg.get("lose_at") == len(cfg["calls"]) and not cfg.get("offline_polls"):
    if cfg["lose_how"] == "done":
        really_do_it()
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
    print(dumps({"connected": True, "file_management": True, "transfer_version": 2, "transport": "usb", **more}))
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
    print(dumps({"entries": [{"bytes": (p / n).stat().st_size, "name": n, "type": "file"} for n in names],
                      "path": args[1]}))
    sys.exit(0)

if cmd == "push":
    src, dst = Path(args[1]), rp(args[2])
    if not src.exists():
        fail("not found", "No such file or directory (os error 2)")
    if dst.exists():
        fail("refused", "SD destination already exists")
    if not dst.parent.is_dir():  # the real one creates no folders
        fail("not found", "SD path not found")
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
    dst.write_bytes(src.read_bytes())
    save(); sys.exit(0)

if cmd == "mkdir":
    rp(args[1]).mkdir()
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


FILES = {"EFI/Microsoft/Boot/BCD": b"ORIG_BCD_BYTES", "switchroot/iowa-pe/bl31.bin": b"ORIG_BL31_BYTES",
         "switchroot/iowa-pe/bl33.bin": b"ORIG_BL33_BYTES"}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def setup_sandbox(root: Path, cli):
    home = root / "home"
    for name, data in {"orig/BCD": b"ORIG_BCD_BYTES", "orig/bl31.bin": b"ORIG_BL31_BYTES", "orig/bl33.bin": b"ORIG_BL33_BYTES",
                       "orig/SHA256SUMS": "".join(f"{sha(data)}  {Path(name).name}\n" for name, data in FILES.items()).encode(),
                       "BCD.gpio": TEST_BCD, "fw/bl31.bin": b"TEST_BL31", "fw/bl33.bin": TEST_BL33,
                       "regress.wim": b"REGRESS_WIM_PAYLOAD_123456", "heat.wim": b"HEAT_WIM_PAYLOAD_654321",
                       "port-test.py": FAKE_PORT_TEST.encode()}.items():
        (home / name).parent.mkdir(parents=True, exist_ok=True)
        (home / name).write_bytes(data)
    (home / "approved.txt").write_text(f"{sha(b'TEST_BL31')}  bl31.bin\n{sha(TEST_BL33)}  bl33.bin\n")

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
        **{k: v for k, v in os.environ.items() if not k.startswith(("NX_", "IOWA_", "XDG_"))},
        "HOME": str(home),
        "PATH": f"{mockbin}:{os.environ['PATH']}",
        "MOCK_CLI": cli,
        "MOCK_SD": str(sd),
        "MOCK_STATE": str(state),
        "IOWA_ORIG": str(home / "orig"),
        "PORT_TEST": str(home / "port-test.py"),
        "IOWA_FIRMWARE_MANIFEST": str(home / "approved.txt"),
        "PYTHONDONTWRITEBYTECODE": "1",
    }
    assert shutil.which("nx-connect", path=env["PATH"]) == str(mockbin / "nx-connect")  # never the real one
    return home, sd, state, env


def run(cmd, env, state, cfg=None, **more):
    state.write_text(json.dumps(cfg or {}))
    return subprocess.run(cmd, env=env, cwd=env["HOME"], capture_output=True, text=True, **more)


def read_report(out):
    """The lines of the report without their times, or [] if there is none."""
    named = re.search("^Report: (.*)$", out, re.M)
    lines = Path(named[1]).read_text().splitlines() if named and Path(named[1]).exists() else []
    assert all(re.match(r"\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ ", line) for line in lines), lines
    return [line.split(" ", 1)[1] for line in lines]


def report_problems(out, code):
    """The report must end like the script did and must have every result that was on the screen."""
    lines, state = read_report(out), {0: "PASS", 1: "FAILED", 4: "UNPROVEN"}[code]
    results = [line for line in out.splitlines() if re.match("RESTORED|FAILED|REMOVED|ABSENT|RESULT", line)]
    problems = [f"not in the report: {line}" for line in results if line not in lines]
    if not lines or lines[-1].split(":")[0] != f"RESULT {state}":
        problems.append(f"exit {code}, but the report ends with {lines[-1:]}")
    return problems


def helpers_left(root):
    """The processes that still have the lock open or are nx-connect. They get 2 s to end."""
    for _ in range(100):
        left = set(subprocess.run(["pgrep", "-f", str(root / "bin/nx-connect")], capture_output=True, text=True).stdout.split())
        left |= {fd.parts[2] for fd in Path("/proc").glob("[0-9]*/fd/*") if links_to(fd, f"{root / 'home' / LOCK}")}
        if not left:
            break
        time.sleep(0.02)
    return left


def links_to(fd, lock):
    try:
        return os.readlink(fd) in (lock, lock + ".run")
    except OSError:  # it has just ended
        return False


def interrupt(root, cli, step, steps, wrong):
    """Stop each script while each of its calls hangs, before or after the call did its work."""
    home, sd, state, env = setup_sandbox(root, cli)
    (root / "tmp").mkdir()
    env["TMPDIR"] = str(root / "tmp")
    wim = sd / "sources/gpio.wim"
    restore = [str(HERE / "perestore.sh"), "gpio.wim"]
    number = 0
    for command in restore, [str(HERE / "stage.sh"), WIM, "gpio.wim"], [str(HERE / "petest.sh"), "BCD.gpio", "fw"]:
        name = Path(command[0]).name

        def start_state():
            for file, data in FILES.items():
                (sd / file).write_bytes(b"TEST" if command is restore else data)
            wim.write_bytes(b"STAGED")
        start_state()
        assert run(command, env, state).returncode == 0
        calls = json.loads(state.read_text())["calls"]
        for at, call in enumerate(calls, 1):
            for done in (False, True) if call[0] in ("replace", "push", "rm") else (False,):
                number += 1
                if number % steps != step:
                    continue
                sig, code = [(signal.SIGINT, 130), (signal.SIGTERM, 143), (signal.SIGHUP, 129), (signal.SIGKILL, -9)][number // steps % 4]
                where = f"{name} call {at} ({call[0]}{' done' if done else ''}), {sig.name}: "
                start_state()
                state.write_text(json.dumps({"hang_at": at, "hang_done": done}))
                with open(root / "out", "w+") as file:
                    script = subprocess.Popen(command, env=env, cwd=home, stdout=file, stderr=file, start_new_session=True)
                    for _ in range(400):
                        try:
                            if json.loads(state.read_text()).get("hanging"):
                                break
                        except ValueError:
                            pass  # it is being written
                        time.sleep(0.02)
                    else:
                        wrong.append(where + "it never got there")
                    script.send_signal(sig)
                    try:
                        actual = script.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        actual = "none within 5 s"
                    # Nothing that it started may go on, not even after SIGKILL, and the lock must be free.
                    left = helpers_left(root)
                    if subprocess.run(["flock", "-n", home / LOCK, "true"]).returncode:
                        wrong.append(where + "the lock is not free")
                    if subprocess.run(["flock", "-n", f"{home / LOCK}.run", "true"]).returncode:
                        wrong.append(where + "the lock of the script is not free")
                    for pid in left:
                        os.kill(int(pid), signal.SIGKILL)
                    if actual != code:
                        script.kill()
                        wrong.append(where + f"exit {actual}")
                    out = Path(root / "out").read_text()
                if left:
                    wrong.append(where + "nx-connect still runs")
                if sig != signal.SIGKILL:
                    if list((root / "tmp").iterdir()):
                        wrong.append(where + "temporary files left")
                    if "nterrupted" not in out and "INTERRUPTED" not in out:
                        wrong.append(where + "it does not say so")
                lines = [line.split(" ", 1)[1] for line in max((home / ".local/state/iowa-console").iterdir(),
                         key=lambda f: f.stat().st_mtime_ns).read_text().splitlines()]
                ending = lines[-1].startswith("RESULT INTERRUPTED: ")
                if ending == (sig == signal.SIGKILL) or any(line.startswith("RESULT") for line in lines[:-1]):
                    wrong.append(where + f"the report ends with {lines[-1]}")
                for line in lines:
                    if line.startswith("RESTORED ") and (sd / line.split()[1][1:]).read_bytes() != FILES[line.split()[1][1:]]:
                        wrong.append(where + f"wrong in the report: {line}")
                r = run(restore, env, state)  # whatever happened, this puts everything back
                if r.returncode or wim.exists() or any((sd / f).read_bytes() != data for f, data in FILES.items()) \
                        or report_problems(r.stdout, r.returncode):
                    wrong.append(where + f"the restore after it: exit {r.returncode}")
                shutil.rmtree(root / "tmp")  # what SIGKILL left
                (root / "tmp").mkdir()
    return number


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
        if script == "perestore.sh":
            problems += report_problems(out, code)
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


def basics(cli):
    # 0. Syntax
    for s in ("common.sh", "stage.sh", "petest.sh", "perestore.sh"):
        r = subprocess.run(["bash", "-n", str(HERE / s)], capture_output=True, text=True)
        assert r.returncode == 0, f"syntax error in {s}: {r.stderr}"

    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        home, sd, state, env = setup_sandbox(root, cli)
        bad_tmp = str(root / "deleted-tmpdir-does-not-exist")

        # 1. TMPDIR points to a missing folder: normal end-to-end stage -> petest -> perestore
        env_badtmp = {**env, "TMPDIR": bad_tmp}
        r = run([str(HERE / "stage.sh"), WIM, "gpio.wim"], env_badtmp, state)
        assert r.returncode == 0 and "WIM verified" in r.stdout and "RESULT PASS" in r.stdout, r.stdout
        assert (sd / "sources/gpio.wim").read_bytes() == b"REGRESS_WIM_PAYLOAD_123456"

        r = run([str(HERE / "petest.sh"), "BCD.gpio", "fw"], env_badtmp, state)
        assert r.returncode == 0 and "RESULT CAPTURED" in r.stdout and "PORT-TEST pretend result" in read_report(r.stdout), r.stdout
        assert (sd / "EFI/Microsoft/Boot/BCD").read_bytes() == TEST_BCD
        assert (sd / "switchroot/iowa-pe/bl31.bin").read_bytes() == b"TEST_BL31"
        assert (sd / "switchroot/iowa-pe/bl33.bin").read_bytes() == TEST_BL33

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
        for bad in ("boot.wim", "BoOt.WIM", "../evil.wim", "a/b.wim", ""):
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
        assert r.returncode == 2 and "RESULT FAILED: the Switch came back without" in r.stdout, r.stdout
        r = run([str(HERE / "petest.sh"), "BCD.gpio", "fw"], env, state, {"port_test_exit": 3})
        assert r.returncode == 3 and "RESULT FAILED: the Switch did not come back" in r.stdout, r.stdout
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
        for script, args, unset in (("stage.sh", [WIM, "gpio.wim"], "IOWA_ORIG"), ("perestore.sh", [], "IOWA_ORIG"), ("petest.sh", ["BCD.gpio", "fw"], "IOWA_ORIG"),
                                    ("petest.sh", ["BCD.gpio", "fw"], "PORT_TEST"), ("petest.sh", ["BCD.gpio", "fw"], "IOWA_FIRMWARE_MANIFEST"), ("petest.sh", ["BCD.empty", "fw"], None),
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


def reports(cli):
    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        home, sd, state, env = setup_sandbox(root, cli)

        def card():
            return {f: f.read_bytes() for f in sd.rglob("*") if f.is_file()}

        # 14. The report of a restore, and originals or checksums that cannot be trusted
        restore, swapped = [str(HERE / "perestore.sh"), "gpio.wim"], b"SWAPPED"

        def swap():
            for file in FILES:
                (sd / file).write_bytes(swapped)
            (sd / "sources/gpio.wim").write_bytes(b"STAGED")

        def back():
            return all((sd / file).read_bytes() == data for file, data in FILES.items()) and not (sd / "sources/gpio.wim").exists()

        swap()
        r = run(restore, env, state)
        lines = read_report(r.stdout)
        assert r.returncode == 0 and back() and not report_problems(r.stdout, 0), r.stdout
        for file, data in FILES.items():
            assert f"RESTORED /{file} sha256 {sha(data)} try 1" in lines and f"BACKUP EXPECTED {sha(data)} {Path(file).name}" in lines, lines
        assert lines[0].startswith("START ") and "REMOVED /sources/gpio.wim" in lines and lines[-1] == "RESULT PASS", lines
        report = Path(re.search("^Report: (.*)$", r.stdout, re.M)[1])
        assert report.stat().st_mode & 0o777 == 0o600 and report.parent.stat().st_mode & 0o777 == 0o700
        again = run(restore, env, state)
        assert again.returncode == 0 and str(report) not in again.stdout and report.exists()  # never overwritten

        sums = home / "orig/SHA256SUMS"
        good_sums = sums.read_text()
        flat = {Path(file).name: data for file, data in FILES.items()}

        def refused(what):
            """Nobody touches the card: neither a test nor a restore."""
            swap()
            seen = card()
            for command in restore, [str(HERE / "stage.sh"), WIM, "new.wim"], [str(HERE / "petest.sh"), "BCD.gpio", "fw"]:
                r = run(command, env, state)
                assert r.returncode == 1 and "Nothing was changed" in r.stdout, (what, r.returncode, r.stdout)
                assert json.loads(state.read_text()).get("calls", []) == [] and card() == seen, (what, command)
                if command is restore:
                    assert not report_problems(r.stdout, 1), (what, r.stdout)

        for name, data in flat.items():
            for damaged in data[:-1] + b"?", data[:-1], b"":
                (home / "orig" / name).write_bytes(damaged)
                refused(f"{name} is {damaged}")
            (home / "orig" / name).unlink()
            refused(f"{name} is missing")
            (home / "orig" / name).write_bytes(data)
        for text in "", good_sums.replace("bl31", "bl30"), good_sums + good_sums.replace(sha(flat["BCD"]), "0" * 64), good_sums[:-20]:
            sums.write_text(text)
            refused(f"checksums {text}")
        sums.unlink()
        refused("no checksums")

        # Without checksums only on request, and never as a success. A list with the paths of the card works as well.
        for manifest, code in ("none", 4), (str(home / "manifest"), 0):
            (home / "manifest").write_text("".join(f"{sha(data)}  ./{file}\n" for file, data in FILES.items()) + "0" * 64 + "  ./other\n")
            swap()
            r = run(restore, {**env, "IOWA_MANIFEST": manifest}, state)
            assert r.returncode == code and back() and not report_problems(r.stdout, code), r.stdout
        sums.write_text(good_sums)

        # Originals that change during the restore do not reach the card
        swap()
        r = run(restore, env, state, {"damage_backups": True})
        assert r.returncode == 0 and back() and not report_problems(r.stdout, 0), r.stdout
        for name, data in flat.items():
            (home / "orig" / name).write_bytes(data)

        # No report: everything is put back, but it is no success
        (home / "file").write_text("")
        swap()
        r = run(restore, {**env, "IOWA_REPORTS": str(home / "file/reports")}, state)
        assert r.returncode == 4 and back() and "RESULT UNPROVEN: no complete report" in r.stdout, r.stdout
        for good_syncs in 1, 4, 9:  # the disk fails later
            (root / "bin/sync").write_text(f"#!/bin/sh\necho x >>{root}/syncs\n[ $(wc -l <{root}/syncs) -le {good_syncs} ]\n")
            (root / "bin/sync").chmod(0o755)
            swap()
            r = run(restore, env, state)
            assert r.returncode == 4 and back() and "RESULT UNPROVEN: no complete report" in r.stdout, r.stdout
            (root / "syncs").unlink()
        (root / "bin/sync").unlink()

        # Nobody reads the output any more
        swap()
        state.write_text("{}")
        reports = set(report.parent.iterdir())
        proc = subprocess.Popen(restore, env=env, cwd=home, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        proc.stdout.readline()
        proc.stdout.close()
        assert proc.wait(timeout=30) == 0 and back()
        assert (set(report.parent.iterdir()) - reports).pop().read_text().endswith(" RESULT PASS\n")
        print("PASS 14: every restore leaves a true report; damaged originals or checksums stop it before it changes anything")


def locks(cli):
    """Only one script at a time, from any folder and any copy, and the lock never outlives its last helper."""
    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        home, sd, state, env = setup_sandbox(root, cli)
        (root / "tmp").mkdir()
        other = root / "other copy"  # another checkout, used from another folder
        shutil.copytree(HERE, other)
        go = Path(f"{state}.go")
        scripts = {"stage.sh": [str(home / WIM), "gpio.wim"], "petest.sh": [str(home / "BCD.gpio"), str(home / "fw")], "perestore.sh": ["gpio.wim"]}
        reports = home / ".local/state/iowa-console"

        def seen():
            return ({f: f.read_bytes() for f in sd.rglob("*") if f.is_file()}, sorted(reports.glob("*")), sorted((root / "tmp").iterdir()))

        def start(command, cfg, **more):
            go.unlink(missing_ok=True)
            state.write_text(json.dumps(cfg))
            return subprocess.Popen(command, env=env, cwd=home, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True, **more)

        def hangs():
            for _ in range(400):
                try:
                    if json.loads(state.read_text()).get("hanging"):
                        return
                except ValueError:
                    pass  # it is being written
                time.sleep(0.02)
            raise AssertionError("it never got there")

        def refused(holder, **more):
            before = seen()

            def attempt(name):
                own = root / f"refused-{name}.json"
                own.write_text("{}")
                r = subprocess.run([str(other / name), *scripts[name]], cwd=other, capture_output=True, text=True, timeout=10,
                                   env={**env, "MOCK_STATE": str(own), "TMPDIR": str(root / "tmp")}, **more)
                assert r.returncode == 5 and r.stdout.startswith("BUSY: ") and holder in r.stdout and not r.stderr, (name, r)
                assert own.read_text() == "{}", f"{name} called nx-connect"

            with ThreadPoolExecutor(3) as pool:
                list(pool.map(attempt, scripts))
            assert seen() == before, "a refused script did something"

        def restore():
            r = run([str(HERE / "perestore.sh"), "gpio.wim"], env, state)
            assert r.returncode == 0 and not report_problems(r.stdout, 0), r.stdout
            assert all((sd / f).read_bytes() == data for f, data in FILES.items()) and not (sd / "sources/gpio.wim").exists()

        # 16. While one runs, at its first call or in the middle of its work, all are refused, and it finishes undisturbed
        for name, args in scripts.items():
            for at in 1, 6, 9:
                if name == "petest.sh":
                    (sd / "sources/gpio.wim").write_bytes(b"STAGED")
                holder = start([str(HERE / name), *args], {"hang_at": at, "hang_done": False})
                hangs()
                refused(str(HERE / name))
                go.touch()
                out, _ = holder.communicate(timeout=30)
                assert holder.returncode == 0, (name, at, out)
                restore()

        # Many at the same moment: exactly one gets it
        many = [start([str(HERE / "perestore.sh")], {"hang_at": 1, "hang_done": False}) for _ in range(8)]
        hangs()
        for _ in range(400):
            if sum(p.poll() is not None for p in many) == 7:
                break
            time.sleep(0.02)
        assert sorted(str(p.poll()) for p in many) == ["5"] * 7 + ["None"], [p.poll() for p in many]
        go.touch()
        assert sorted(p.wait(timeout=30) for p in many) == [0] + [5] * 7
        for p in many:
            p.stdout.close()

        # The script is killed and its nx-connect does not end: still refused. Then free.
        for name in "stage.sh", "perestore.sh":
            holder = start([str(HERE / name), *scripts[name]], {"hang_at": 6, "hang_done": False, "stubborn": True})
            hangs()
            pid = int(subprocess.run(["pgrep", "-f", f"python3 -ISB {root}/bin/nx-connect"], capture_output=True, text=True).stdout)
            holder.kill()
            holder.wait()
            refused(f"{root}/bin/nx-connect")
            os.kill(pid, signal.SIGKILL)
            assert not helpers_left(root)
            restore()
            holder.stdout.close()
        # petest.sh is killed while port-test.py works: that ends too, and cannot restart the Switch later
        (sd / "sources/gpio.wim").write_bytes(b"STAGED")
        petest = [str(HERE / "petest.sh"), *scripts["petest.sh"]]
        assert run(petest, env, state).returncode == 0
        calls = json.loads(state.read_text())["calls"]
        assert calls[-1][0] == "reboot"
        holder = start(petest, {"hang_at": len(calls) - 1, "hang_done": False})
        hangs()
        holder.kill()
        holder.communicate()
        assert not helpers_left(root) and len(json.loads(state.read_text())["calls"]) == len(calls) - 1
        restore()
        print("PASS 16: one script at a time, from any folder or copy; refused before any call, free again when the last helper ends")

        # 17. A caller with the lock can run the scripts one after another, and nobody gets between them
        (home / "all.sh").write_text(f'''set -eu
"{HERE}/stage.sh" {WIM} gpio.wim
rc=0; (for f in /proc/$BASHPID/fd/*; do [ ! "$f" -ef {LOCK} ] || {{ n=${{f##*/}}; exec {{n}}<&-; }}; done; exec "{HERE}/perestore.sh" gpio.wim) || rc=$?
[ "$rc" = 5 ]
"{HERE}/petest.sh" BCD.gpio fw
"{HERE}/perestore.sh" gpio.wim
''')
        r = run(["flock", "-n", "-E", "5", LOCK, "bash", "all.sh"], env, state)
        assert r.returncode == 0 and r.stdout.count("BUSY: ") == 1 and "RESULT PASS" in r.stdout, r.stdout + r.stderr
        restore()
        print("PASS 17: scripts under the lock of their caller run, others are refused between them")

        # 18. Scripts that a caller with the lock starts at once cannot overlap: one works, the others are refused
        with open(home / LOCK) as turn:
            fcntl.flock(turn, fcntl.LOCK_EX | fcntl.LOCK_NB)
            inherit = {"pass_fds": [turn.fileno()]}
            for name, args in scripts.items():
                if name == "petest.sh":
                    (sd / "sources/gpio.wim").write_bytes(b"STAGED")
                holder = start([str(HERE / name), *args], {"hang_at": 6, "hang_done": False}, **inherit)
                hangs()
                refused(str(HERE / name), **inherit)
                go.touch()
                out, _ = holder.communicate(timeout=30)
                assert holder.returncode == 0, (name, out)
                r = run([str(HERE / "perestore.sh"), "gpio.wim"], env, state, **inherit)
                assert r.returncode == 0, r.stdout

            # A script that is killed keeps the next one waiting as long as its nx-connect lives, also under the lock of a caller
            holder = start([str(HERE / "stage.sh"), *scripts["stage.sh"]], {"hang_at": 6, "hang_done": False, "stubborn": True}, **inherit)
            hangs()
            pid = int(subprocess.run(["pgrep", "-f", f"python3 -ISB {root}/bin/nx-connect"], capture_output=True, text=True).stdout)
            holder.kill()
            holder.wait()
            refused(f"{root}/bin/nx-connect", **inherit)
            threading.Timer(0.7, os.kill, (pid, signal.SIGKILL)).start()  # a helper that is about to end is waited for
            r = run([str(HERE / "perestore.sh"), "gpio.wim"], env, state, **inherit)
            assert r.returncode == 0, r.stdout
            holder.stdout.close()

            # Six at the same moment, never held: the calls of two scripts are never mixed
            log = root / "calls.log"
            many = []
            for n in range(6):
                (root / f"many{n}.json").write_text("{}")
                many.append(subprocess.Popen([str(HERE / "perestore.sh"), "gpio.wim"], cwd=home, stdout=subprocess.DEVNULL, **inherit,
                                             env={**env, "MOCK_STATE": str(root / f"many{n}.json"), "MOCK_LOG": str(log)}))
            codes = [p.wait(timeout=30) for p in many]
            order = [who for who, _ in itertools.groupby(log.read_text().splitlines())]
            assert set(codes) <= {0, 5} and len(order) == len(set(order)) == codes.count(0) > 0, (codes, order)

        # A script that port-test.py starts is refused too: petest.sh is still at work
        (home / "nested.py").write_text(f"""import subprocess, sys
r = subprocess.run(["{HERE}/perestore.sh"], close_fds=False, capture_output=True, text=True)
print(r.stdout)
sys.exit(0 if r.returncode == 5 else 9)
""")
        (sd / "sources/gpio.wim").write_bytes(b"STAGED")
        r = run([str(HERE / "petest.sh"), *scripts["petest.sh"]], {**env, "PORT_TEST": str(home / "nested.py")}, state)
        assert r.returncode == 0 and "PORT-TEST BUSY: " in r.stdout, r.stdout
        restore()
        print("PASS 18: scripts that a caller with the lock starts at once never overlap")

        # 19. The reports of a test tell what was used, and errors that a retry repaired
        r = run([str(HERE / "stage.sh"), *scripts["stage.sh"]], env, state, {"fail_push_count": 1})
        lines = read_report(r.stdout)
        assert r.returncode == 0 and lines[-1] == "RESULT PASS" and any(line.startswith("nx-connect push failed (") for line in lines), r.stdout
        assert f"IMAGE {home / WIM} sha256 {sha((home / WIM).read_bytes())} for /sources/gpio.wim" in lines, lines
        r = run([str(HERE / "petest.sh"), *scripts["petest.sh"]], env, state)
        lines = read_report(r.stdout)
        assert r.returncode == 0 and lines[-1].startswith("RESULT CAPTURED: ") and "WIM /sources/gpio.wim" in lines, r.stdout
        for what, file in ("USED", "BCD.gpio"), ("USED", "port-test.py"), ("FIRMWARE OK", "fw/bl31.bin"), ("FIRMWARE OK", "fw/bl33.bin"), \
                ("FIRMWARE LIST", "approved.txt"):
            assert f"{what} {home / file} sha256 {sha((home / file).read_bytes())}" in lines, lines
        # No report does not stop a test
        (home / "file").write_text("")
        for name, args in ("petest.sh", scripts["petest.sh"]), ("perestore.sh", ["gpio.wim"]), ("stage.sh", scripts["stage.sh"]):
            r = run([str(HERE / name), *args], {**env, "IOWA_REPORTS": str(home / "file/reports")}, state)
            assert r.returncode == (4 if name == "perestore.sh" else 0) and "WARNING: cannot save a report" in r.stdout, r.stdout
        restore()
        print("PASS 19: every step leaves a report of what was used and what went wrong")

        # 20. No lock, no work. A file that can only be read is enough.
        lock = home / LOCK
        lock.unlink()
        lock.symlink_to(root / "missing/lock")
        before = seen()
        for name, args in scripts.items():
            r = run([str(HERE / name), *args], env, state)
            assert r.returncode == 1 and "Nothing was changed" in r.stdout and state.read_text() == "{}" and seen() == before, r.stdout
        lock.unlink()
        (root / "bin/flock").write_text("#!/bin/sh\nexit 1\n")  # it fails for another reason than a lock that is taken
        (root / "bin/flock").chmod(0o755)
        r = run([str(HERE / "perestore.sh")], env, state)
        assert r.returncode == 1 and "cannot lock" in r.stdout and state.read_text() == "{}", r.stdout
        (root / "bin/flock").unlink()
        lock.unlink()
        lock.touch(0o400)
        restore()
        print("PASS 20: without a lock nothing starts")


def firmware(cli):
    """petest.sh runs only the firmware pair of the list that it was given, and calls nothing before that is proven."""
    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        home, sd, state, env = setup_sandbox(root, cli)
        (sd / "sources/gpio.wim").write_bytes(b"STAGED")  # so that only the firmware can stop petest.sh
        fw, good_list = home / "fw", home / "approved.txt"
        good, one, two = good_list.read_text(), *good_list.read_text().splitlines(keepends=True)
        a, b = b"TEST_BL31", TEST_BL33

        def card():
            return {f: f.read_bytes() for f in sd.rglob("*") if f.is_file()}

        def petest(files=(a, b), text=good, manifest=good_list):
            for name, data in zip(("bl31.bin", "bl33.bin"), files):
                (fw / name).write_bytes(data)
            good_list.write_bytes(text if isinstance(text, bytes) else text.encode())
            return run([str(HERE / "petest.sh"), "BCD.gpio", "fw"], {**env, "IOWA_FIRMWARE_MANIFEST": str(manifest)}, state)

        def refused(say, **how):
            before = card()
            r = petest(**how)
            lines = read_report(r.stdout)
            assert r.returncode == 1 and re.search(say, "\n".join(lines), re.M), (how, say, r.stdout + r.stderr)
            assert lines[-1].startswith("RESULT FAILED: ") and "Nothing was changed" in lines[-1], (how, lines)
            assert state.read_text() == "{}" and card() == before, f"{how}: the Switch was used"

        # The wrong files: swapped, one of another build, damaged, twice the same
        refused("WRONG .*/?bl31.bin .* This is bl33.bin\n.*WRONG .*This is bl31.bin$", files=(b, a))
        for files in (b"OTHER", b), (a, b"OTHER"), (a[:-1], b), (a, b + b"x"), (b"", b), (a, a), (b, b):
            refused("^FIRMWARE WRONG ", files=files)
        # A list with one record missing, twice, contradicting, or damaged, or for something else
        for text in one, two, "", "# nothing yet\n":
            refused("UNUSABLE .*no record for", text=text)
        for text in good + one, good + two.replace(sha(b), sha(b"OTHER")):
            refused("UNUSABLE .*second record", text=text)
        for text in (good[1:], good[:-6], good.replace("  ", " "), good.replace("bl33.bin", "fw/bl33.bin"), good.replace("bl33", "BL33"), good + "approved\n",
                     good + sha(b"x") + "  BCD\n", good.replace(sha(a), sha(a)[:-1] + "g"), " " + good):
            refused("UNUSABLE .*line . is not", text=text)
        refused("UNUSABLE .*same checksum", files=(a, a), text=one + one.replace("bl31", "bl33"))
        refused("UNUSABLE", text=b"\xff\xfe\0")
        # A list that is not there, or that came with the firmware, whatever it says and however it is reached
        refused("UNUSABLE", manifest=home / "nowhere")
        refused("UNUSABLE", manifest=home)
        (fw / "SHA256SUMS").write_text(good)
        (home / "link").symlink_to(fw / "SHA256SUMS")
        for manifest in fw / "SHA256SUMS", home / "link", Path("fw/../fw/SHA256SUMS"):
            refused("UNUSABLE .*lies in the folder", manifest=manifest)
        r = run([str(HERE / "petest.sh"), "BCD.gpio", "fw"], {k: v for k, v in env.items() if k != "IOWA_FIRMWARE_MANIFEST"}, state)
        assert r.returncode and "IOWA_FIRMWARE_MANIFEST" in r.stdout and state.read_text() == "{}", r.stdout  # the one in fw is not found

        # An approved bl33.bin that shows the card, or where that cannot be read
        for bad, say in (pretend_firmware("SDM1"), "^NOT PROTECTED .*\n  Windows can see SDM1$"), (pretend_firmware("write"), "UEFI can write"), \
                (b[:-9], "^UNREADABLE "), (b"TEST_BL33", "^UNREADABLE "):
            refused(say, files=(a, bad), text=one + f"{sha(bad)}  bl33.bin\n")

        # The approved pair runs, and it is the checked copy even if the files change afterwards
        r = petest(text="# approved by a test\r\n\n" + good.replace("  ", " *").upper().replace("BL3", "bl3").replace(".BIN", ".bin"))
        assert r.returncode == 0 and (sd / "switchroot/iowa-pe/bl31.bin").read_bytes() == a, r.stdout
        (root / "bin/python3").write_text(f"""#!/bin/sh
case "$*" in *port-test.py*) echo CHANGED >"{fw}/bl31.bin"; echo CHANGED >"{fw}/bl33.bin" ;; esac
exec {shutil.which("python3")} "$@"
""")
        (root / "bin/python3").chmod(0o755)
        r = petest()
        assert r.returncode == 0 and (fw / "bl31.bin").read_text() == "CHANGED\n", r.stdout
        assert [(sd / f"switchroot/iowa-pe/{n}.bin").read_bytes() for n in ("bl31", "bl33")] == [a, b]
        (root / "bin/python3").unlink()

        # By hand, before staging: the same answer without petest.sh
        for files, text, code in ((a, b), good, 0), ((b, a), good, 1), ((a, b), one, 2):
            petest(files, text)
            r = subprocess.run([str(HERE / "verify_firmware.py"), good_list, fw], capture_output=True, text=True)
            assert r.returncode == code and not r.stderr, r
        (fw / "bl33.bin").unlink()
        good_list.write_text(good)
        r = subprocess.run([str(HERE / "verify_firmware.py"), good_list, fw], capture_output=True, text=True)
        assert r.returncode == 1 and "UNREADABLE" in r.stdout and not r.stderr, r
        assert {f.name for f in home.iterdir()} == {"orig", "BCD.gpio", "fw", "regress.wim", "heat.wim", "port-test.py", "approved.txt", "link", ".local"}
        print("PASS 21: only the approved firmware pair runs; anything else is refused before any call")


def wifi(cli):
    import check_wifi
    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        home, sd, state, env = setup_sandbox(root, cli)
        scripts = root / "scripts"
        shutil.copytree(HERE, scripts)
        checker = scripts / "check_wifi.py"
        app = b"fixture Wi-Fi app"
        checker.write_text(checker.read_text().replace(check_wifi.REVIEWED, sha(app)))
        path = home / "WifiPrepare.efi"
        remote = sd / "SwitchWOA/Wifi/WifiPrepare.efi"
        (sd / "SwitchWOA").mkdir()  # like the real card: without the folder Wifi
        fw = pretend_firmware(table=b"WSTA")
        (home / "fw/bl33.bin").write_bytes(fw)
        (home / "approved.txt").write_text(f"{sha(b'TEST_BL31')}  bl31.bin\n{sha(fw)}  bl33.bin\n")
        stage = [scripts / "stage.sh", WIM, "gpio.wim", path]
        boot = [scripts / "petest.sh", "BCD.gpio", "fw"]
        restore = [scripts / "perestore.sh", "--wifi", "gpio.wim"]
        for bad, why in [(app + b"?", "not the reviewed"), (bytes.fromhex("6001aef2"), "controller"),
                         *[(guid, "protocol") for guid in check_wifi.STORAGE]]:
            path.write_bytes(bad)
            r = run(stage, env, state)
            assert r.returncode and why in r.stdout and not json.loads(state.read_text()).get("calls"), r.stdout
        path.write_bytes(app)
        r = run(stage, env, state)
        assert not r.returncode and remote.read_bytes() == app, r.stdout
        remote.unlink()
        assert run(boot, env, state).returncode and (sd / "EFI/Microsoft/Boot/BCD").read_bytes() == FILES["EFI/Microsoft/Boot/BCD"]
        remote.write_bytes(b"other")
        assert run(boot, env, state).returncode and (sd / "EFI/Microsoft/Boot/BCD").read_bytes() == FILES["EFI/Microsoft/Boot/BCD"]
        assert run(restore, env, state).returncode and remote.read_bytes() == b"other"
        remote.unlink()
        assert not run(stage, env, state).returncode
        r = run(boot, env, state)
        assert not r.returncode and "RESULT CAPTURED" in r.stdout, r.stdout
        for _ in range(2):
            r = run(restore, env, state)
            assert not r.returncode and "RESULT PASS" in r.stdout and not remote.exists(), r.stdout
        print("PASS Wi-Fi file pinned before copy and boot, only reviewed bytes removed")


def every_call(cli, suite, step):
    """One third of a suite that breaks something at every call of the scripts."""
    wrong = []
    with tempfile.TemporaryDirectory() as td:
        cases = suite(Path(td), cli, step, 3, wrong)
    assert not wrong, f"{len(wrong)} problems:\n" + "\n".join(sorted(wrong))
    if suite is lose_connection:
        print(f"PASS 13.{step + 1}: connection lost in {cases} ways + damaged listings: no false success, local backups untouched")
    else:
        print(f"PASS 15.{step + 1}: stopped in {cases} places: ends at once, says so, and the next restore puts everything back")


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

        shared, source = (HERE / "common.sh").read_text(), '. "$here/common.sh" || exit 1\n'

        def check(want, host, script=None, a="", b="", alone=False, missing=None):
            """The kit as it is, or alone: every script has everything in itself, like the copies before common.sh."""
            kit = root / "kit"
            shutil.rmtree(kit, ignore_errors=True)
            kit.mkdir()
            for name in "stage.sh", "petest.sh", "perestore.sh":
                text = (HERE / name).read_text()
                assert source in text
                if alone:
                    text = text.replace(source, shared)
                assert name != script or a in text
                (kit / name).write_text(text.replace(a, b) if name == script else text)
            if not alone:
                (kit / "common.sh").write_text(shared.replace(a, b) if script == "common.sh" else shared)
                shutil.copy(HERE / "verify_backups.py", kit)
            shutil.copy(HERE / "verify_firmware.py", kit)
            shutil.copy(HERE / "check_sd_protection.py", kit)
            shutil.copy(HERE / "check_wifi.py", kit)
            if missing:
                (kit / missing).unlink()
            r = subprocess.run([str(HERE / "check_kit.sh"), str(kit), str(root / host)], capture_output=True, text=True,
                               env={"PATH": os.environ["PATH"], "IOWA_ORIG": str(root / "orig")})
            assert r.returncode == want and ("OLD " in r.stdout) == (script is not None), r.stdout + r.stderr

        for host, code in ("nx-old", 0), ("nx-new", 1):
            check(0, host)
            check(0, host, alone=True)
            for script in "stage.sh", "petest.sh", "perestore.sh":
                check(code, host, script, "lim=90 nx unlock", "nx unlock", alone=True)
            check(code, host, "petest.sh", "${lim:-60}", "60", alone=True)
            check(code, host, "common.sh", "lim=90 nx unlock", "nx unlock")
            for file in "stage.sh", "verify_backups.py", "verify_firmware.py", "check_sd_protection.py":
                check(1, host, missing=file)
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


def check_backups():
    """verify_backups.py: good and bad copies in several places, unusable lists and reports that cannot be saved."""
    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        data = {Path(file).name: content for file, content in FILES.items()}
        flat, card, auto, link = (root / name for name in ("flat", "card", "auto", "link"))
        for folder in flat, card, auto, link:
            folder.mkdir()
        for file, content in FILES.items():
            (card / file).parent.mkdir(parents=True, exist_ok=True)
            (card / file).write_bytes(content)
            (flat / Path(file).name).write_bytes(content)
            (auto / f"{sha(content)}.bin").write_bytes(content)
            os.link(flat / Path(file).name, link / Path(file).name)
        (auto / f"{'0' * 64}.bin").write_bytes(b"something else")
        sums, lines = root / "sums", [f"{sha(content)}  ./{file}\n" for file, content in FILES.items()]
        sums.write_text("".join(lines) + "a comment\n" + "1" * 64 + "  ./EFI/Microsoft/Boot/BCDTemplate\n")

        def check(want, *args, say=(), never=()):
            r = subprocess.run([sys.executable, "-ISB", str(HERE / "verify_backups.py"), *map(str, args)], capture_output=True, text=True, timeout=10)
            assert r.returncode == want and not r.stderr.startswith("Traceback"), (args, r.returncode, r.stdout + r.stderr)
            for text in say:
                assert re.search(text, r.stdout, re.M), (args, text, r.stdout)
            for text in never:
                assert not re.search(text, r.stdout, re.M), (args, text, r.stdout)
            return r.stdout

        check(0, sums, flat, card, auto, say=["^RESULT PASS: 0 problems, good copies: BCD 3, bl31.bin 3, bl33.bin 3$"])
        check(0, sums, flat, link, say=["good copies: BCD 1, bl31.bin 1, bl33.bin 1$"])  # links are the same copy
        check(0, sums, flat / "BCD", card / "switchroot/iowa-pe/bl31.bin", auto / f"{sha(data['bl33.bin'])}.bin", say=["^RESULT PASS"])
        check(1, sums, flat / "BCD", say=["^NONE bl31.bin$", "^NONE bl33.bin$", "^RESULT FAILED: 2 "])
        for place in root / "missing", root, sums:
            check(1, sums, flat, place, say=[f"^NOTHING {place}$", "^RESULT FAILED: 1 "])
        for folder, file in (flat, "bl33.bin"), (card, "EFI/Microsoft/Boot/BCD"), (auto, f"{sha(data['bl31.bin'])}.bin"):
            content = (folder / file).read_bytes()
            (folder / file).unlink()  # the hard link in the other folder stays good
            (folder / file).write_bytes(content[:-1] + b"?")
            check(1, sums, flat, card, auto, say=["^WRONG [0-9a-f]{64} ", "^RESULT FAILED: 1 problems, .*2"], never=["^NONE"])
            check(1, sums, folder, say=["^WRONG ", "^NONE ", "^RESULT FAILED: 2 "])
            (folder / file).unlink()
            os.symlink(root / "nowhere", folder / file)
            check(1, sums, flat, card, auto, say=["^UNREADABLE ", "^RESULT FAILED: 1 "])
            (folder / file).unlink()
            os.mkfifo(folder / file)  # must not wait for a writer
            check(1, sums, flat, card, auto, say=["^UNREADABLE .*not a file", "^RESULT FAILED: 1 "])
            (folder / file).unlink()
            (folder / file).write_bytes(content)
        for text in "", "".join(lines[:2]), "".join(lines) + "0" * 64 + "  BCD\n", "".join(lines).replace("  ", " "), "".join(lines)[1:]:
            (root / "bad").write_text(text)
            check(2, root / "bad", flat, say=["^RESULT FAILED: unusable checksums"], never=["^OK"])
        (root / "bad").write_text("".join(lines) + "".join(lines).upper().replace("SWITCHROOT/IOWA-PE", "switchroot/iowa-pe")
                                  .replace("BOOT", "Boot").replace("MICROSOFT", "Microsoft").replace(".BIN", ".bin").replace("BL3", "bl3"))
        check(0, root / "bad", flat)  # the same checksum twice is no contradiction
        check(2, root / "missing", flat, say=["^RESULT FAILED: unusable checksums"])
        for args in (), (sums,), ("--report",), ("--report", root), ("--report", "", sums, flat), ("--what", sums, flat):
            check(2, *args, never=["^RESULT"])

        for folder, code, state in (flat, 0, "PASS"), (root, 1, "FAILED"):
            out = check(code, "--report", root / "new/reports", sums, folder)
            saved = Path(re.search("^Report: (.*)$", out, re.M)[1]).read_text().splitlines()
            assert [line.split(" ", 1)[1] for line in saved] == out.splitlines()[:-1] and f" RESULT {state}: " in saved[-1], saved
        check(4, "--report", sums, sums, flat, say=["^RESULT PASS", "could not be saved"], never=["^Report"])
        check(1, "--report", sums, sums, root, say=["^RESULT FAILED", "could not be saved"])
    print("PASS verify_backups.py")


PARTS = {"wifi": wifi, "basics": basics, "reports": reports, "locks": locks, "firmware": firmware,
         **{f"loss{n}": lambda cli, n=n: every_call(cli, lose_connection, n) for n in range(3)},
         **{f"stop{n}": lambda cli, n=n: every_call(cli, interrupt, n) for n in range(3)}}


def main(args):
    if len(args) == 2:
        signal.signal(signal.SIGINT, signal.default_int_handler)  # a background job ignores it, and so would the scripts
        return PARTS[args[1]](args[0])
    before = set(HERE.iterdir())
    check_kit()
    check_backups()
    jobs = [(cli, part) for cli in args or ("0.3.3", "new") for part in sorted(PARTS, key=lambda p: (p != "locks", p))]  # the longest one first

    def job(both):
        return subprocess.run([sys.executable, "-B", __file__, *both], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

    bad = 0
    with ThreadPoolExecutor(min(8, max(2, (os.cpu_count() or 2) // 2))) as pool:
        for (cli, part), done in zip(jobs, pool.map(job, jobs)):
            print(f"--- nx-connect {cli}, {part}\n{done.stdout}", end="", flush=True)
            bad += done.returncode != 0
    left = set(HERE.iterdir()) - before
    if left:
        print(f"files left behind: {left}")
    print("SOME PARTS FAILED" if bad or left else "ALL PARTS PASSED")
    return 1 if bad or left else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
