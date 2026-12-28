#!/usr/bin/env python3
"""Judge the log.txt of a WinPE test on the console: check_log.py LOG [version.txt of the image], or --self-check.

The first step in the log names the test: "battery test", "regression test" (battery and touch) or
"temperature test". Prints one line per check. Exit code: 0 all passed, 1 something failed.
"""
import re, sys


def section(log, start, end):
    """The text between two numbered steps."""
    found = re.search(rf"^\[{start}\](.*?)(?=^\[{end}\]|\Z)", log, re.S | re.M)
    return found[1] if found else ""


def started(log, device):
    """True if the device was started every time it was looked at."""
    lines = re.findall(rf"^{re.escape(device)}\n(.*)", log, re.M)
    return bool(lines) and all(re.match(r"Status:\s+Started", line) for line in lines)


def battery(log, reads):
    yield "I2C1 started", started(log, r"SWOA0201\1")
    yield "battery driver started", started(log, r"IOWA0301\0")
    info = re.findall(r"^battery: design (\d+) mWh, full (\d+) mWh, (\d+) cycles", log, re.M)
    yield f"battery answered {reads} times", len(info) == reads
    # 4310 mAh is what the driver uses when it could not read a capacity.
    yield "capacities come from the chip", bool(info) and all("15947" not in i[:2] for i in info)
    yield "capacities are the same every time", len(set(info)) == 1
    status = [tuple(map(int, s)) for s in re.findall(r"^battery: (\d+) mWh, (\d+) mV, (-?\d+) mW, state", log, re.M)]
    yield f"{3 * reads} readings", len(status) == 3 * reads
    yield "voltage and charge are possible", bool(status and info) and all(
        3000 <= mv <= 4400 and 0 < mwh <= int(info[0][1]) * 1.05 for mwh, mv, _ in status)
    yield "no battery error", not re.search(r"^battery: .*(error|no device)", log, re.M)


def touch(log):
    yield "I2C3 started", started(log, r"SWOA0201\3")
    yield "touch driver started", started(log, r"IOWA0501\0")
    mode = re.search(r"^\s+ModeStatus\s+REG_DWORD\s+0x([0-9a-f]+)", log, re.M)
    what = "missing" if not mode else {0: "0"}.get(int(mode[1], 16)) or (
        "1, start ended before it" if int(mode[1], 16) == 1 else f"error {mode[1]}")
    yield f"finger mode got through (ModeStatus: {what})", what == "0"
    screen = section(log, 5, 6)
    yield "Windows has the touch screen (VHF)", bool(re.search(
        r"^Instance ID:\s+(?:HID\\)?VHF\\.*\n(?:.+\n)*?Status:\s+Started", screen, re.M))


def temperature(log):
    yield "sensor answered at the start", "sensor as found:" in log and not re.search(r"as found:.*no answer", log)
    samples = [tuple(map(float, s)) for s in re.findall(r"^\[t=([\d.]+)\] SoC ([\d.]+) board ([\d.]+)", log, re.M)]
    yield f"{len(samples)} readings, at least 50", len(samples) >= 50
    yield "no gap over 3 s", all(b[0] - a[0] <= 3 for a, b in zip(samples, samples[1:]))
    hot = max((s[1] for s in samples), default=0)
    yield f"SoC stays between 15 and 60 C (highest {hot})", bool(samples) and all(15 <= s[1] <= 60 for s in samples)
    yield "no failed reading", not re.search(r"^\[t=.*(no answer| status )", log, re.M)
    yield "sensor settings put back", bool(re.search(r"sensor: settings are as found again\s*\Z", log))


def judge(log, version=None):
    name = re.search(r"^\[1\] (battery|regression|temperature) test", log, re.M)
    if not name:
        return [("the log contains a known test", False)]
    name = name[1]
    log = log.replace("\r", "")
    checks = [("Windows did not crash", "*** WINDOWS CRASH" not in log),
              ("the last step was reached", bool(re.search(
                  r"^\[2\] waiting for the time limit" if name == "temperature" else r"^\[\d\] done", log, re.M))),
              ("no driver was refused", "Unable to load" not in log)]
    if version is not None:
        lines = set(version.split("\n")[:-1])
        checks.append(("the log is from this image", bool(lines) and {x.strip() for x in lines} <= set(log.split("\n"))))
    if name == "temperature":
        checks += temperature(log)
    else:
        checks += battery(log, 2)
    if name == "regression":
        checks += touch(log)
    return checks


def self_check():
    status = "Status:                     Started\nDriver Name:                oem0.inf\n"
    bat = "battery: design 17267 mWh, full 16786 mWh, 96 cycles\nbattery: 35.9 C\n" + \
          "battery: 16779 mWh, 4185 mV, -4 mW, state 1\n" * 3
    show = lambda d: d + "\n" + status
    good = ("Starting Windows Boot Manager\n\n[1] regression test, Windows is up\nbuild abc\nTegraI2cSpb.sys 12\n"
            "[2] loading the I2C driver\nDrvLoad: Successfully loaded TegraI2cSpb.inf.\n\n" +
            show(r"SWOA0201\1") + show(r"SWOA0201\3") + "[3] loading the battery driver\n" + show(r"IOWA0301\0") + bat +
            "[4] loading the touch driver\n" + show(r"IOWA0501\0") +
            "\nHKEY_LOCAL_MACHINE\\HARDWARE\\DEVICEMAP\\IowaTouch\n    ModeStatus    REG_DWORD    0x0\n\n"
            "[5] starting the touch keyboard, then waiting 15 seconds\n" +
            "Microsoft PnP Utility\n\nInstance ID:                ACPI\\IOWA0501\\0\n" + status + "\n"
            "Instance ID:                VHF\\HID_DEVICE_SYSTEM_VHF\\1&0&0\nClass Name:                 HIDClass\n" + status + "\n[6] reading both again\n" + bat +
            show(r"IOWA0501\0") + "[7] done, still running\n")
    version = "build abc\r\nTegraI2cSpb.sys 12\r\n"
    failed = lambda log, v=version: [n for n, ok in judge(log, v) if not ok]
    assert failed(good) == [] == failed(good.replace("\n", "\r\n"))
    stopped = "Status:                     Started\nDriver Name"
    problem = "Status:                     Problem\nProblem Code:               10 (0xA)\nDriver Name"

    def break_device(name):
        head, tail = good.split(f"\n{name}\n", 1)
        return head + f"\n{name}\n" + tail.replace(stopped, problem, 1)
    for log, want in [
        (break_device(r"SWOA0201\1"), ["I2C1 started"]), (break_device(r"SWOA0201\3"), ["I2C3 started"]),
        (break_device(r"IOWA0301\0"), ["battery driver started"]), (break_device(r"IOWA0501\0"), ["touch driver started"]),
        (good.replace("0x0\n", "0xc0000185\n"), ["finger mode got through (ModeStatus: error c0000185)"]),
        (good.replace("0x0\n", "0x1\n"), ["finger mode got through (ModeStatus: 1, start ended before it)"]),
        (re.sub(r"    ModeStatus.*\n", "ERROR: The system was unable to find the specified registry key or value.\n", good),
         ["finger mode got through (ModeStatus: missing)"]),
        (good.replace("design 17267", "design 15947"), ["capacities come from the chip"]),
        (good.replace("4185 mV", "0 mV", 1), ["voltage and charge are possible"]),
        (good.replace("VHF\\HID", "ACPI\\X"), ["Windows has the touch screen (VHF)"]),
        (good.replace("HIDClass\n" + status, "HIDClass\n" + status.replace("Started", "Problem")),
         ["Windows has the touch screen (VHF)"]),
        (good.replace("[7] done, still running\n", ""), ["the last step was reached"]),
        (good + "\n*** WINDOWS CRASH d1 0 0 0 0\n*** END\n", ["Windows did not crash"]),
        (good.replace("build abc", "build abd"), ["the log is from this image"]),
        (good.replace("Successfully loaded", "Unable to load"), ["no driver was refused"]),
    ]:
        assert log != good and failed(log) == want, (want, failed(log))
    assert failed("nothing") and failed(good.split("[4]")[0])

    heat = "[t=53.7] sensor log starts\nsensor as found: fe=55 1=31\n[1] temperature test, Windows is up\n" + version + \
           "[2] waiting for the time limit\n"
    samples = "".join(f"[t={55 + 2 * i}.0] SoC 37.1 board 37.1\n" for i in range(60))
    end = "[t=175.0] sensor: settings are as found again\n"
    assert failed(heat + samples + end) == []
    assert failed(heat + samples) == ["sensor settings put back"]
    assert "no failed reading" in failed(heat + samples + "[t=174.0]  no answer, error c0000185\n" + end)
    assert failed(heat + samples.replace("[t=71.0] SoC 37.1 board 37.1\n", "") + end) == ["no gap over 3 s"]
    assert len(failed(heat.replace("1=31", "no answer, error c000000e"))) >= 4
    print("ok")


if __name__ == "__main__":
    if sys.argv[1:] == ["--self-check"]:
        sys.exit(self_check())
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    results = judge(*(open(f, encoding="utf-8", errors="replace").read() for f in sys.argv[1:]))
    for name, ok in results:
        print("ok    " if ok else "FAILED", name)
    sys.exit(not all(ok for _, ok in results))
