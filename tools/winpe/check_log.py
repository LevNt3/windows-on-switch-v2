#!/usr/bin/env python3
"""Judge the log.txt of a WinPE test on the console: check_log.py LOG [version.txt of the image], or --self-check.

The first step in the log names the test: "battery test", "regression test" (battery and touch) or
"temperature test". Prints one line per check. Exit code: 0 all passed, 1 something failed,
2 nothing failed, but the log cannot prove everything ("UNPROVEN", an older image recorded less).

--self-check uses testdata/: logs from the console (b5fc6a2 of 2026-12-29 and f1ee144 of 2026-12-28), without most firmware lines and with
the numbers in the VHF device names set to 0; the steps of run 6 (f7c074f) without its binary records, and the audio step of run 4 (0c7209d),
both of 2026-12-31. No real log has a passing combined run yet: that one is put together from these two
and silence.txt and silence-stuck.txt (the DMA never moves), from the simulation in tools/test_audio_driver.c (the registry part is written by hand).
"""
import contextlib, io, pathlib, re, struct, sys


RAIL_DETAILS = "AttachOff AttachOn LoopStatus LoopBytes LoopSame LoopErrors RxBytes Rejected LineErrors Modem Attempts Step Operation Status".split()


# What JcRegisters in SwitchJoyConRail.c reads; for a register shared by many pins, the bit of this side (left, right).
RAIL_REGISTERS = [(f"{pin} pinmux", None) for pin in ("TX", "RX", "RTS", "CTS", "5V", "attach", "PA5")] + [
    (f"{pin} {reg}", bits) for pin, bits in (("TX", (1, 0)), ("attach", (6, 6)), ("5V", (3, 3)), ("PA5", (5, 5)))
    for reg in ("cnf", "oe", "out", "in")] + [
    ("NO_IOPOWER", None), ("PWR_DET", None), ("DPD", None), ("DPD2", None), ("clock source", None), ("clock on", (23, 7)),
    ("in reset", (23, 7)), ("LCR", None), ("MCR", None), ("MSR", None), ("IRDA_CSR", None)]


def rail_bytes(log, name):
    found = re.findall(rf"^ +{name} +REG_BINARY +([0-9a-fA-F]+)\s*$", log, re.M)
    return bytes.fromhex(found[-1]) if found else b""


def rail_registers(log, name, right):
    values = rail_bytes(log, name)
    return {} if len(values) < 4 * len(RAIL_REGISTERS) else {
        key: value if bits is None else value >> bits[right] & 1
        for (key, bits), (value,) in zip(RAIL_REGISTERS, struct.iter_unpack("<I", values[:len(values) & ~3]))}


# Bluetooth and headphone pins: what the firmware sets, see drivers-iowa/TegraGpio/SPEC.md. The driver reads them after the others.
PADS = {"UART4_TX": 0x00, "UART4_RX": 0x54, "UART4_RTS": 0x00, "UART4_CTS": 0x54, "PH3": 0x04, "PH4": 0x04, "PH5": 0x50, "PV6": 0x50}


def new_pins(log):
    left, right = (rail_bytes(log, f"{side}PowerOn")[4 * len(RAIL_REGISTERS):] for side in ("Left", "Right"))
    if len(left) != 32 or len(right) != 32:
        yield "Bluetooth and headphone pins were read", False
        return
    values = [v for pair in zip(struct.unpack("<8I", left), struct.unpack("<8I", right)) for v in pair]
    wrong = {pin: hex(v) for (pin, want), v in zip(PADS.items(), values) if v & 0x5F != want}  # bit 5 may be left over
    yield f"Bluetooth and headphone pads are set{f', but not {wrong}' if wrong else ''}", not wrong
    cnf, oe, out, level, v_cnf, v_oe, v_level, _ = values[8:]
    yield "Bluetooth chip is off, PH3 low, PH5 an input", cnf & 0x38 == 0x38 and oe & 0x38 == 0x18 and not (out | level) & 0x18
    yield f"PV6 is an input (level {v_level >> 6 & 1}, 0 = headphones)", bool(v_cnf & 0x40) and not v_oe & 0x40


def show_rails(log):
    """Everything the Joy-Con driver recorded, for people."""
    def differences(what, a, b):
        if a and b:
            print(f"      {what}:", ", ".join(f"{k} {a[k]:#x} -> {b[k]:#x}" for k in a if a[k] != b[k]) or "the same")
    sides = [{when: rail_registers(log, side + when, right) for when in ("PowerOff", "PowerOn", "Before3M", "After3M")}
             for right, side in enumerate(("Left", "Right"))]
    for side, taken in zip(("Left", "Right"), sides):
        if taken["PowerOn"]:
            print(f"      {side} with 5 V requested:", ", ".join(f"{k} {v:#x}" for k, v in taken["PowerOn"].items()))
        differences(f"{side}, 5 V off -> on", taken["PowerOff"], taken["PowerOn"])
        differences(f"{side}, 1 -> 3 Mbaud", taken["Before3M"], taken["After3M"])
    differences("Left -> Right, 5 V on", sides[0]["PowerOn"], sides[1]["PowerOn"])
    for side in ("Left", "Right"):
        for ms, count, mbaud, cmd, sub, got, errors, modem, rx in struct.iter_unpack("<HH6B13sx", rail_bytes(log, side + "Trace")):
            print(f"      {side} {ms:5} ms {mbaud} Mbaud sent {cmd:02x} {sub:02x} x{count}: {got} bytes {rx[:got].hex(' ')}"
                  f" errors {errors:#x} CTS {modem >> 4 & 1}")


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
    # The parent (VHF\...) can be started while the touch screen itself (HID\...) is not.
    screen = [d for d in section(log, 5, 6).split("\n\n")
              if re.match(r"Instance ID:\s+(HID|VHF)\\HID_DEVICE_SYSTEM_VHF", d)]
    yield "Windows has the touch screen (VHF)", any("HID-compliant touch screen" in d for d in screen) and all(
        re.search(r"^Status:\s+Started", d, re.M) for d in screen)


def installed(log, version):
    """Windows can keep an older driver, so look at what each of our devices really uses."""
    store = {name: found.split() for name, found in re.findall(
        r"^Published Name:\s+(oem\d+\.inf)\n(?:.+\n)*?Driver Version:\s+(.+)", log, re.M)}
    used = set(re.findall(r"^Driver Name:\s+(oem\d+\.inf)", log, re.M))
    yield f"Windows uses the drivers of this image ({version})", bool(used) and all(
        store.get(name) == version.split() for name in used)


def temperature(log):
    yield "sensor answered at the start", "sensor as found:" in log and not re.search(r"as found:.*no answer", log)
    # Otherwise an earlier test left its offset behind, and "as found again" only means still wrong.
    found = re.findall(r"sensor as found: fe=.* 1=.*", log)
    yield "sensor was found with offset 0", bool(found) and all(" 11=0 12=0 " in line for line in found)
    samples = [tuple(map(float, s)) for s in re.findall(r"^\[t=([\d.]+)\] SoC ([\d.]+) board ([\d.]+)", log, re.M)]
    yield f"{len(samples)} readings, at least 50", len(samples) >= 50
    yield "no gap over 3 s", all(b[0] - a[0] <= 3 for a, b in zip(samples, samples[1:]))
    hot = max((s[1] for s in samples), default=0)
    yield f"SoC stays between 15 and 60 C (highest {hot})", bool(samples) and all(15 <= s[1] <= 60 for s in samples)
    yield "no failed reading", not re.search(r"^\[t=.*(no answer| status )", log, re.M)
    yield "sensor settings put back", bool(re.search(r"sensor: settings are as found again\s*\Z", log))


def silence(log):
    """What play-silence.exe and the test build of the audio driver wrote."""
    for name in ("first run", "after the pause", "second stream"):
        found = re.findall(rf"^audio: {name}: (-?\d+) bytes per second, (\d+) looks, (\d+) backwards, \d+ late, longest stop (\d+) ms$", log, re.M)
        rate, looks, backwards, stop = map(int, found[0]) if len(found) == 1 else (0, 0, 0, 0)
        yield f"audio, {name}: {rate} bytes per second, 192000 expected", 188000 <= rate <= 196000
        yield f"audio, {name}: the position never goes back and never stands still (longest {stop} ms)", looks >= 50 and not backwards and stop <= 50
    paused = re.findall(r"^audio: paused at \d+, (-?\d+) bytes further.*\naudio: went on (\d+) bytes later$", log, re.M)
    yield f"audio: a pause keeps the position {paused}", len(paused) == 1 and paused[0][0] == "0" and int(paused[0][1]) < 4000
    yield "audio: the program finished", bool(re.search(r"^audio: finished$", log, re.M))
    record = {key: int(value, 16) for key, value in re.findall(r"^ +(\w+) +REG_DWORD +0x([0-9a-f]+)$", section(
        log.replace("HKEY_LOCAL_MACHINE\\HARDWARE\\DEVICEMAP\\IowaAudio\n", "[a]", 1), "a", "a").split("\n\n")[0], re.M)}
    # The positions above are partly reckoned from the clock. This is the counter of the DMA itself, 8 periods per buffer.
    size = re.findall(r"^audio: buffer of (\d+) bytes$", log, re.M)
    def counted(key, stream):
        return (record.get(key, 0) & 0xFFFF) * (int(size[stream]) // 8 if len(size) == 2 else 0)
    last = counted("DmaPeriods", -1)
    yield f"audio: the DMA itself counted {last} bytes in the last stream, 384000 expected", 370000 <= last <= 460000
    if "Stop1Periods" in record or "Stop2Periods" in record:
        for stream, name, want in (0, "first", 768000), (1, "second", 384000):  # the first one runs twice as long
            got = counted(f"Stop{stream + 1}Periods", stream)
            yield f"audio: the DMA's own count of the {name} stream: {got} bytes, {want} expected", want * 0.963 <= got <= want * 1.2
        yield f"audio: two streams were recorded ({record.get('Stops')})", record.get("Stops") == 2
    else:  # each stop overwrote DmaPeriods, so that one says nothing about the first stream
        yield "audio: the DMA's own count of the first stream: this image did not record it", None
    print("      audio at the last stop:", ", ".join(f"{k} {v:#x}" for k, v in record.items()) or "nothing recorded")
    yield "audio: the codec was muted while it played", all(
        record.get(key, 0) & 0xFFFF8080 == 0x8080 for key in ("SpeakerVolume", "HeadphoneVolume")) and record.get("Power", 1) & 1 == 0


def buttons(log):
    asked = re.findall(r'\("(\w+)", "([^"]+)"', (pathlib.Path(__file__).parent / "buttons.h").read_text())
    prompts = [f"{side}, {what}" for side, what in asked]
    found = {name: (driver, int(pad), rest) for name, driver, pad, rest in
             re.findall(r"^button (.+?): driver (yes|no), gamepad (\d), (.*)$", log, re.M)}
    missing = [name for name in prompts if name not in found]
    yield f"all {len(prompts)} buttons and stick directions were asked for{f', but not {missing}' if missing else ''}", list(found) == prompts
    bad = [f"{name} ({rest})" for name, (driver, _, rest) in found.items() if driver == "no"]
    yield f"each arrived from the driver{', but not ' if bad else ''}{'; '.join(bad)}", bool(found) and not bad
    pads = {side: {pad for name, (_, pad, _) in found.items() if name.startswith(side)} for side in ("Left", "Right")}
    yield f"each arrived in a program, one gamepad per side {pads}", all(
        len(p) == 1 for p in pads.values()) and {1, 2} == pads["Left"] | pads["Right"]
    rates = [int(r) for r in re.findall(r"^rate \w+: (\d+) reports", log, re.M)]
    yield f"at least 50 reports per second and side {rates}", len(rates) == 2 and min(rates) >= 50


def judge(log, version=None):
    name = re.search(r"^\[1\] (battery|regression|temperature|rails|silent) test", log, re.M)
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
    build = re.search(r"^build \S+ \w+ (\S+ [\d.]+)$", log, re.M)  # images up to f1ee144 do not say it
    if build:
        checks += installed(log, build[1])
    both = re.search(r"^build \S+ run4 ", log, re.M)  # the Joy-Cons, then silent audio: judged separately
    if name == "silent" or both:
        for step in ("Wi-Fi for Windows", "USB host for Windows", "Iowa silent audio"):
            checks.append((step, f"{step}: Success" in log))
        if not both:
            checks.append(("Wi-Fi endpoint visible", r"ACPI\SWOA0D01\0" in log))
        ours = [entry for entry in log.split("\n\n") if re.search(r"^Device Instance ID: +ACPI\\IOWA0C01\\0$", entry, re.M)]
        for end in ("WaveSpeaker", "TopologySpeaker"):  # both halves of the way to the speaker; real logs of 2026 have only the first
            checks.append((f"audio interface {end}", any(
                re.search(rf"^Reference String: +{end}\n(?:.+\n)*Interface Status: +Enabled$", entry, re.M) for entry in ours)))
        checks.append(("silent audio driver started", bool(re.search(
            r"Instance ID: +ACPI\\IOWA0C01\\0\n(?:.+\n)*?Status: +Started", log))))
        if re.search(r"^play-silence\.exe ", log, re.M):  # images up to e1a65d6 do not have it
            checks += silence(log)
    if name == "rails":
        rails, _, later = log.partition("\n[4] The Joy-Con result")  # audio must not change this result
        run7 = re.search(r"^build \S+ run7 ", log, re.M)
        show_rails(rails)
        checks.append(("the 5 V was not switched off early", "POWER CHECK FAILED" not in log))
        for side in ("Left", "Right"):
            def readings(field, part=rails):
                return [int(v, 16) for v in re.findall(rf"^ +{side}{field} +REG_DWORD +0x([0-9a-fA-F]+)\s*$", part, re.M)]
            if any(map(readings, RAIL_DETAILS)):  # what they mean: drivers-iowa/SwitchJoyConRail/SPEC.md
                print(f"      {side}:", ", ".join(f"{f} {readings(f)[-1]:#x}" if readings(f) else f"{f} -" for f in RAIL_DETAILS))
            counts, battery_raw = readings("Reports"), readings("BatteryRaw")
            after = readings("Reports", later)
            if counts:  # at 1 Mbaud only the test build works, to compare
                bauds = readings("Baud", log)
                checks.append((f"{side} stays at 3 Mbaud {bauds}", len(bauds) == len(counts + after) and set(bauds) == {3000000}))
            checks.append((f"{side} reports {counts or 'missing or unresponsive'}", len(counts) == 2 and 0 < counts[0] < counts[1]))
            checks.append((f"{side} raw battery {battery_raw}", len(battery_raw) == 2 and max(battery_raw) <= 15))
            # The script waits 12 s between the readings and 5 s after audio. The driver counts in steps of 32, so up to 31 can be missing.
            # The driver of run 6 managed only 27 a second. Run 7 measures the rate itself.
            if len(counts) == 2 and not run7:
                rate = (counts[1] - counts[0]) / 12
                checks.append((f"{side} sends at least 50 reports per second ({rate:.0f})", rate >= 50))
            if both:
                checks.append((f"{side} reports as fast after audio was loaded {after}",
                               len(counts) == 2 and len(after) == 1 and after[0] - counts[1] >= 5 * 50))
        if run7:
            checks += [*buttons(log), *new_pins(log)]
        elif both:
            checks += new_pins(log)
    elif name == "temperature":
        checks += temperature(log)
    elif name != "silent":
        checks += battery(log, 2)
    if name == "regression":
        checks += touch(log)
    if re.search(r"^build \S+ run1 ", log, re.M):
        checks.append(("fan driver started", started(log, r"IOWA0401\0")))
        checks.append(("GPIO driver started", started(log, r"SWOA0101\0")))
    if name in ("silent", "rails") or re.search(r"^build \S+ run1 ", log, re.M):
        for key, low, high in (("SocC", 15, 60), ("BoardC", 15, 60), ("Duty", 0, 235),
                               ("StartupDuty", 102, 102), ("StartupSocC", 15, 60), ("StartupRPM", 500, 12000)):
            values = re.findall(rf"^ +{key} +REG_DWORD +0x([0-9a-fA-F]+)\s*$", log, re.M)
            readings = [int(value, 16) for value in values]
            result = str(readings) if readings else "not measured"
            checks.append((f"{key} {result}", len(values) == 2 and
                           all(low <= value <= high for value in readings)))
    return checks


def exit_code(results):
    return 1 if any(ok is False for _, ok in results) else 2 if any(ok is None for _, ok in results) else 0


def self_check():
    data = pathlib.Path(__file__).parent / "testdata"
    good, heat, joycon, audio = ((data / f"{name}.txt").read_text() for name in ("regression", "temperature", "joycon", "audio"))

    def failed(log, version=None):
        return [name for name, ok in judge(log, version) if not ok]

    def change(log, old, new, count=-1):
        assert old in log, old
        return log.replace(old, new, count)

    def broken(name, last=False):
        """The log with this device not started, the first or the last time it is shown."""
        head, name, tail = (good.rpartition if last else good.partition)(name)
        assert name
        return head + name + re.sub(r"Status:( +)Started", r"Status:\1Problem\nProblem Code:\1 10 (0xA)", tail, count=1)

    for log in good, heat:
        version = log[log.index("\nbuild ") + 1:log.index("[2]")].replace("\n", "\r\n")
        assert failed(log, version) == [] == failed(log.replace("\n", "\r\n"), version)
        assert failed(log, version.replace("build ", "build 0")) == ["the log is from this image"]
        assert failed(log, change(version, "log.exe 39", "log.exe 40")) == ["the log is from this image"]
        assert failed(log + "\n*** WINDOWS CRASH d1 0 0 0 0\n*** END\n")[0] == "Windows did not crash"
    readings = "".join(f"    {key}    REG_DWORD    {hex(value)}\n" for key, value in
                       (("StartupDuty", 102), ("StartupSocC", 37), ("StartupRPM", 4096),
                        ("SocC", 36), ("BoardC", 37), ("Duty", 0))) * 2
    silent = readings + ("Wi-Fi for Windows: Success\nUSB host for Windows: Success\nIowa silent audio: Success\n"
              "[1] silent test\nInstance ID: ACPI\\SWOA0D01\\0\n\nInstance ID: ACPI\\IOWA0C01\\0\nStatus: Started\n\n"
              + "".join(f"Reference String:       {end}\nDevice Instance ID:     ACPI\\IOWA0C01\\0\nInterface Status:       Enabled\n\n"
                        for end in ("WaveSpeaker", "TopologySpeaker")) + "[2] done\n")
    assert not failed(silent) and failed(silent.replace("Started", "Problem")) and failed(silent.replace("Success", "Error"))
    assert failed(silent.replace("StartupRPM", "Missing"))
    assert failed(silent.replace("TopologySpeaker", "Other")) == ["audio interface TopologySpeaker"]
    assert failed(joycon) == [f"{side} sends at least 50 reports per second (27)" for side in ("Left", "Right")]  # the driver of that day
    count = {("Left", 1): "0x2a0", ("Left", 2): "0x5a0", ("Left", 3): "0x6e0", ("Right", 1): "0x160", ("Right", 2): "0x460", ("Right", 3): "0x5a0"}
    def reports(side, reading):
        return f"{side}Reports    REG_DWORD    {count[side, reading]}\n"
    rails = change(change(joycon, "LeftReports    REG_DWORD    0x3e0\n", reports("Left", 2)), "RightReports    REG_DWORD    0x2a0\n", reports("Right", 2))
    assert not failed(rails) and failed(rails.replace("Left", "Right"))
    assert failed(change(rails, "LeftBaud    REG_DWORD    0x2dc6c0", "LeftBaud    REG_DWORD    0xf4240")) == ["Left stays at 3 Mbaud [1000000, 1000000]"]
    assert failed(change(rails, reports("Left", 2), reports("Left", 1))) == [
        "Left reports [672, 672]", "Left sends at least 50 reports per second (0)"]
    # The records of the driver. Bit 23 is the clock of the left port, bit 7 the right one.
    registers = "".join(struct.pack("<I", 1 << 23 if key == "clock on" else 0).hex() for key, _ in RAIL_REGISTERS)
    recorded = f"    LeftPowerOn    REG_BINARY    {registers}\n    RightPowerOn    REG_BINARY    {registers}\n"
    assert [rail_registers(recorded, f"{side}PowerOn", right)["clock on"] for right, side in enumerate(("Left", "Right"))] == [1, 0]
    assert rail_registers(recorded[:-3] + "\n", "RightPowerOn", 1) == {} == rail_registers("", "RightPowerOn", 1)
    # In run 4 neither half may hide the other one.
    pins = [struct.pack("<8I", *values).hex() for values in ((0x20, 0, 4, 0x50, 0xFF, 0x40, 0x40, 0x40), (0x54, 0x54, 4, 0x50, 0x58, 0x40, 0, 0x40))]
    with_pins = "".join(f"    {side}PowerOn    REG_BINARY    {registers}{pins[i]}\n" for i, side in enumerate(("Left", "Right")))
    wave = audio[audio.index("Interface Path"):]
    third = "HKEY_LOCAL_MACHINE\\HARDWARE\\DEVICEMAP\\IowaRails\n" + "".join(
        f"    {reports(side, 3)}    {side}Baud    REG_DWORD    0x2dc6c0\n" for side in ("Left", "Right")) + "\n"
    fan = rails.rindex("HKEY_LOCAL_MACHINE\\HARDWARE\\DEVICEMAP\\IowaFan")
    run4 = silent[silent.index("Wi-Fi for"):silent.index("[1]")] + (rails[:fan] + with_pins + "\n" + audio + wave.replace(
        "WaveSpeaker", "TopologySpeaker") + third + rails[fan:]).replace(" run6 ", " run4 ")
    assert not failed(run4), failed(run4)
    slow = "Left reports as fast after audio was loaded"
    for log, want in [
        (change(run4, registers + pins[1], registers), ["Bluetooth and headphone pins were read"]),
        (change(run4, "TopologySpeaker", "Other"), ["audio interface TopologySpeaker"]),
        (change(run4, wave, ""), ["audio interface WaveSpeaker"]),
        (change(run4, "Enabled\n", "Disabled\n"), ["audio interface WaveSpeaker", "audio interface TopologySpeaker"]),
        (change(run4, "Device Instance ID:     ACPI\\IOWA0C01\\0", "Device Instance ID:     USB\\OTHER\\0", 1), ["audio interface WaveSpeaker"]),
        (change(run4, audio, re.sub(r"Status:( +)Started", r"Status:\1Problem\nProblem Code:\1 10 (0xA)", audio)), ["silent audio driver started"]),
        (change(run4, "Successfully loaded SwitchAudio", "Unable to load SwitchAudio"), ["no driver was refused"]),
        (change(run4, "Iowa silent audio: Success", "Iowa silent audio: Device Error"), ["Iowa silent audio"]),
        (change(run4, reports("Left", 3), reports("Left", 2)), [f"{slow} [1440]"]),  # stopped
        (change(run4, reports("Left", 3), reports("Left", 1)), [f"{slow} [672]"]),  # started again from 0
        (change(run4, reports("Left", 3), "LeftReports    REG_DWORD    0x620\n"), [f"{slow} [1568]"]),  # 128 in at least 5 s
        (change(run4, third, third.replace("LeftBaud    REG_DWORD    0x2dc6c0", "LeftBaud    REG_DWORD    0xf4240")),
         ["Left stays at 3 Mbaud [3000000, 3000000, 1000000]"]),
    ]:
        assert failed(log) == want, (want, failed(log))
    lines = run4.splitlines(True)
    for end in range(len(lines)):  # the log is cut off when the console restarts early
        assert failed("".join(lines[:end])), end
    for i, line in enumerate(lines):
        if re.search(r"(Reports|BatteryRaw|Baud|SocC|Duty) |: Success$|(Reference String|Device Instance ID|Interface Status): ", line):
            assert failed("".join(lines[:i] + lines[i + 1:])), ("missing", line)
            assert ": " in line or failed("".join(lines[:i] + [line] + lines[i:])), ("twice", line)
    # Playing. The lines are from the simulation in tools/test_audio_driver.c, not from a console.
    sound = (data / "silence.txt").read_text()
    played = change(run4, "log.exe ", "play-silence.exe 0\nlog.exe ").replace(third, third + sound)
    assert not failed(played), failed(played)
    first, moving = "audio, first run: ", "the position never goes back and never stands still (longest "
    counted = "audio: the DMA itself counted {} bytes in the last stream, 384000 expected"
    alone = "audio: the DMA's own count of the {} stream: {} bytes, {} expected"
    for log, want in [
        (change(played, "first run: 191999", "first run: 1183"), [first + "1183 bytes per second, 192000 expected"]),
        (change(played, "0 backwards", "1 backwards", 1), [first + moving + "0 ms)"]),
        (change(played, "longest stop 0 ms", "longest stop 2000 ms", 1), [first + moving + "2000 ms)"]),
        (change(played, " 0 bytes further", " 2368 bytes further"), ["audio: a pause keeps the position [('2368', '200')]"]),
        (change(played, "audio: finished\n", "audio: run failed, error 1f\n"), ["audio: the program finished"]),
        (change(played, "HeadphoneVolume    REG_DWORD    0x8080", "HeadphoneVolume    REG_DWORD    0x0"), ["audio: the codec was muted while it played"]),
        (change(played, "SpeakerVolume    REG_DWORD    0x8080", "SpeakerVolume    REG_DWORD    0xffffffff"), ["audio: the codec was muted while it played"]),
        (change(played, "    Power ", "    Other "), ["audio: the codec was muted while it played"]),
        (change(played, "0x9800", "0x9801"), ["audio: the codec was muted while it played"]),
        # Only the clock moves, the DMA never does or stops on the way. Every position looks perfect.
        (change(played, "DmaPeriods    REG_DWORD    0xabc000a2", "DmaPeriods    REG_DWORD    0xabc00000"), [counted.format(0)]),
        (change(played, "DmaPeriods    REG_DWORD    0xabc000a2", "DmaPeriods    REG_DWORD    0xabc00051"), [counted.format(81 * 2368)]),
        (change(played, "    DmaPeriods ", "    Other "), [counted.format(0)]),
        # The same in one of the streams: never, or only until the pause. The other one is healthy.
        (change(played, "0xabc00144", "0xabc00000"), [alone.format("first", 0, 768000)]),
        (change(played, "0xabc00144", "0xabc000a2"), [alone.format("first", 162 * 2368, 768000)]),
        (change(played, "Stop2Periods    REG_DWORD    0xabc000a2", "Stop2Periods    REG_DWORD    0xabc00000"), [alone.format("second", 0, 384000)]),
        (change(played, "    Stop1Periods ", "    Other "), [alone.format("first", 0, 768000)]),
        (change(played, "    Stop2Periods ", "    Other "), [alone.format("second", 0, 384000)]),
        (change(played, "Stops    REG_DWORD    0x2", "Stops    REG_DWORD    0x3"), ["audio: two streams were recorded (3)"]),
    ]:
        assert failed(log) == want, (want, failed(log))
    # The images before Stop1Periods: a healthy log is neither passed nor failed, whatever the first stream really did.
    older = re.sub(r"    Stop\dPeriods .*\n", "", played)
    unproven = "audio: the DMA's own count of the first stream: this image did not record it"
    assert [(name, ok) for name, ok in judge(older) if not ok] == [(unproven, None)]
    assert [exit_code(judge(log)) for log in (played, older, change(older, "0xabc000a2", "0xabc00000"), good, heat)] == [0, 2, 1, 0, 0]
    # But a first stream that hangs shows in the lines of the program, also there. Only the last stream is healthy.
    hangs = (data / "silence-stuck.txt").read_text()
    hangs = hangs[:hangs.rindex("audio: buffer")] + sound[sound.rindex("audio: buffer"):]
    for log, more in (played.replace(sound, hangs.replace("0xabc00144", "0xabc00000")), [alone.format("first", 0, 768000)]), (
            re.sub(r"    Stop\dPeriods .*\n", "", played.replace(sound, hangs)), [unproven]):
        assert exit_code(judge(log)) == 1 and len(failed(log)) == 4 + len(more) and set(more) < set(failed(log)), failed(log)
    assert len(failed(change(played, sound, ""))) == 11
    stuck = failed(change(played, sound, (data / "silence-stuck.txt").read_text()))
    assert len(stuck) == 9 and counted.format(0) in stuck, stuck  # speed and standing still in all three parts, and every count
    asked = re.findall(r'\("(\w+)", "([^"]+)"', (data.parent / "buttons.h").read_text())
    pressed = rails.replace(" run6 ", " run7 ") + with_pins + "".join(
        f"button {side}, {what}: driver yes, gamepad {2 if side == 'Left' else 1}, seen 0200, stick 0 0, after 1.0 s\n" for side, what in asked
    ) + "rate Left: 61 reports per second\nrate Right: 60 reports per second\n"
    assert len(asked) == 22 and not failed(pressed), failed(pressed)
    assert failed(change(pressed, "ZL: driver yes", "ZL: driver no"))[0].startswith("each arrived from the driver, but not Left, ZL (")
    assert len(failed(change(pressed, "ZL: driver yes, gamepad 2", "ZL: driver yes, gamepad 0"))) == 1
    assert len(failed(change(pressed, "gamepad 2", "gamepad 1"))) == 1 == len(failed(change(pressed, "Left: 61", "Left: 27")))
    assert failed(change(pressed, "button Right, HOME", "x"))[0].startswith("all 22") and len(failed(pressed[:pressed.index("button")])) == 4
    assert failed(pressed.replace(registers + pins[1], registers)) == ["Bluetooth and headphone pins were read"]
    assert "'PH4': '0x74'" in failed(pressed.replace(pins[1], pins[1].replace("04000000", "74000000")))[0]
    fan = good.replace(" regress ", " run1 ") + "IOWA0401\\0\nStatus: Started\n"
    assert failed(fan)
    fan += "SWOA0101\\0\nStatus: Started\n"
    fan += readings
    assert failed(fan.replace("REG_DWORD    0x1000", "REG_SZ    not measured"))
    assert not failed(fan) and failed(fan.replace("0x24", "0x0")) and failed(fan.replace("0x0", "0xff"))
    assert failed(change(good, "[1] regression", "[1] battery")) == []
    head, tail = good.split("oem1.inf\nOriginal")
    for log in (head + "oem1.inf\nOriginal" + change(tail, "1.0.25.0", "1.0.24.0", 1),
                head + "oem7.inf\nOriginal" + tail, good[:good.index("Published")] + "[7] done, still running\n"):
        assert failed(log) == ["Windows uses the drivers of this image (12/29/2026 1.0.25.0)"], failed(log)
    assert failed(change(good, " 12/29/2026 1.0.25.0\nIowa", "\nIowa")) == []  # images up to f1ee144
    assert failed("nothing") and failed(good.split("[4]")[0])

    mode = "    ModeStatus    REG_DWORD    0x0\n"
    screen = "Windows has the touch screen (VHF)"
    for log, want in [
        (broken("\nSWOA0201\\1\n"), "I2C1 started"), (broken("\nSWOA0201\\3\n"), "I2C3 started"),
        (broken("\nIOWA0301\\0\n"), "battery driver started"),
        (broken("\nIOWA0501\\0\n"), "touch driver started"),
        (broken("\nIOWA0501\\0\n", last=True), "touch driver started"),
        (change(good, mode, mode.replace("0x0", "0xc0000185")), "finger mode got through (ModeStatus: error c0000185)"),
        (change(good, mode, mode.replace("0x0", "0x1")), "finger mode got through (ModeStatus: 1, start ended before it)"),
        (change(good, mode, "ERROR: The system was unable to find the specified registry key or value.\n"),
         "finger mode got through (ModeStatus: missing)"),
        (broken("HID-compliant touch screen"), screen), (broken("  VHF\\HID_DEVICE_SYSTEM_VHF"), screen),
        (change(good, "HID-compliant touch screen", "HID-compliant device"), screen),
        (re.sub(r"Instance ID: +(HID|VHF)\\(.+\n)+\n", "", good), screen),
        (change(good, "design 17267", "design 15947"), "capacities come from the chip"),
        (change(good, "full 16738", "full 16000", 1), "capacities are the same every time"),
        (change(good, "battery: design 17267 mWh, full 16738 mWh, 117 cycles\n", "", 1), "battery answered 2 times"),
        (change(good, "battery: 15943 mWh, 4203 mV, 1937 mW, state 5\n", ""), "6 readings"),
        (change(good, "[7]", "battery: error 1f\n[7]"), "no battery error"),
        (change(good, "4202 mV", "0 mV"), "voltage and charge are possible"),
        (change(good, "[7] done, still running\n", ""), "the last step was reached"),
        (change(good, "Successfully loaded SwitchTouch", "Unable to load SwitchTouch"), "no driver was refused"),
    ]:
        assert failed(log) == [want], (want, failed(log))

    restored = "[t=174.5] sensor: settings are as found again\n"
    refused = "[t=174.5] sensor: could not put the settings back\n"
    offset = "sensor was found with offset 0"
    back = "sensor settings put back"
    assert heat.endswith(restored)
    assert failed(change(heat, restored, refused + restored)) == []  # the second try worked
    for log, want in [
        (change(heat, restored, refused * 5), back), (change(heat, restored, ""), back),
        (change(change(heat, restored, ""), "[t=52.2]", "sensor: settings are as found again\n[t=52.2]"), back),
        (heat + "[t=174.6] SoC 36.1 board 36.4\n", back),
        (change(heat, "11=0 12=0", "11=f3 12=80"), offset), (change(heat, "12=0", "12=80"), offset),
        (heat[:heat.index("[t=140")] + restored, "44 readings, at least 50"),
        (change(heat, "[t=100.3] SoC 36.4 board 36.6\n", ""), "no gap over 3 s"),
        (change(heat, "[t=172.5] SoC 36.1 board 36.4", "[t=172.5]  no answer, error c0000185"), "no failed reading"),
        (change(heat, "SoC 37.0", "SoC 61.0"), "SoC stays between 15 and 60 C (highest 61.0)"),
    ]:
        assert failed(log) == [want], (want, failed(log))
    assert len(failed(change(heat, "1=31 10=40", "no answer, error c000000e"))) >= 2
    print("ok")


if __name__ == "__main__":
    if sys.argv[1:] == ["--self-check"]:
        with contextlib.redirect_stdout(io.StringIO()):
            sys.exit(self_check())
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    results = judge(*(open(f, encoding="utf-8", errors="replace").read() for f in sys.argv[1:]))
    for name, ok in results:
        print("UNPROVEN" if ok is None else "ok    " if ok else "FAILED", name)
    sys.exit(exit_code(results))
