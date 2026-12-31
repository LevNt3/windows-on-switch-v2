# Next session on the console: run 5, only the Joy-Cons

**Approved by the owner on 31 December 2026**, for one run with everything in the table below, including the attach check. The captain's agent passed the approval on. Nothing else new is approved. It still needs a turn on the console.

**Fixed rule: no firmware goes on the Switch unless that exact file has passed `check_sd_protection.py`** ([what it covers and what not](README.md#the-sd-card-must-be-protected)). `petest.sh` refuses it otherwise, also when the file is approved. The only exception is [putting the original `bl33.bin` back](README.md#the-one-exception), never to start a Windows test.

**Use the scripts in this folder, not the older copies in the test kit on the laptop.** The kit's `petest.sh` does not make this check, and its `sd-read-only.patch` does not hide the card from Windows.

## Run 5

| | |
|---|---|
| **Question 1** | Does the right Joy-Con send its buttons now that the first packet at 3 Mbaud is repeated? If not, at which packet does it stop, and does it work at 1 Mbaud? |
| **Question 2** | Why is the left one silent: no contact, no reaction to the 5 V, or a pin that is set differently from the right side? |
| **Firmware** | The pair of runs 3 and 4, unchanged, with the same `WifiPrepare.efi`. So the drivers are the only thing that differs from run 4. No new firmware is needed. |
| **New** | Only the Windows image, without audio: `python3 tools/winpe/make_regression.py --joycon` makes `run5.wim` |
| **Time** | About 10 minutes with copying and restoring, 180 seconds of it in the test |

The log has every packet with the start of its answer, and the pin, power, clock and port registers before and after the 5 V and before and after 3 Mbaud ([list](../../../drivers-iowa/SwitchJoyConRail/SPEC.md#unattended-winpe-run)). `check_log.py` prints them in words and lists what differs between left and right.

| What the log shows for the left side | What it means |
|---|---|
| `AttachOff` and `AttachOn` are 1 | Windows sees no Joy-Con on that rail: contact, or the attach pin |
| Attached, but `CTS` stays 0 after the 5 V | It has contact, but does not react: 5 V or the Joy-Con itself |
| Attached and `CTS` active, no answer | The serial line: compare the registers with the right side |

### What it switches on

| Part | Switched on | Switched on before? |
|---|---|---|
| Firmware | Fan at 43 % with its 5 V (`PA5`) and speed input (`PS7`), Wi-Fi chip and PCIe, USB controller, sound unit and codec, muted | Yes, runs 3 and 4 |
| Joy-Cons | 5 V on both rails (`PCC3`, `PK3`), both serial ports | Yes, runs 2 and 4 |
| Joy-Cons, **new pin use** | The attach check: twice per side, before the first packet, the driver lets go of its own transmit pin (`PD1` left, `PG0` right) for 20 microseconds and reads `PE6`/`PH6`. Hekate's menu does the same all the time. The owner approved this check. | No |
| Joy-Cons, **new** | The self-test of the port also at 3 Mbaud. After three failed connections at 3 Mbaud, the connection stays at 1 Mbaud. | No |

Not part of it: Bluetooth, the audio driver, sound, a Wi-Fi connection.

### What could go wrong

- **A Joy-Con still does not answer.** Harmless, and the log then shows where it stops.
- **It does not answer at 1 Mbaud either.** Possible: no source shows a Joy-Con doing that.
- **Windows crashes while reading the registers.** Unlikely: they are only read, and our firmware uses the same ones. The restart after 180 seconds should end that, but it has never had to end a real crash. If the console does not come back, hold POWER for about 12 seconds, then start it again through Hekate.
- **The log cannot measure the 5 V itself.** If the left side has contact but does not react, a multimeter on the rail or another left Joy-Con would have to decide.
- **The fan stops.** Intended below 40 °C. Above 85 °C Windows should shut down, and then POWER is needed.

### Does the owner have to be there?

**No, if both Joy-Cons are attached and charged before it starts.** No button has to be pressed. Somebody has to be able to reach the console later, in case it hangs. Button mapping is not tested, that would need a person.

### What the owner approved

1. This run, with everything in the table above, including the attach check.
2. Using the run 3 firmware again. `approved-run3.txt` covers run 5 too, for exactly that `bl31.bin` and `bl33.bin`, with the same `WifiPrepare.efi`. The list itself is unchanged, and nobody else may fill it in or change it ([why](README.md#the-approved-firmware-list)).

### Procedure

Verify the pair with `verify_firmware.py`, then follow [the steps with the Wi-Fi helper](README.md#wi-fi-helper), with `run5.wim` instead of `run3.wim`. Always end with `perestore.sh --wifi gpio.wim`, also after a failed test: the report must end in `RESULT PASS`. Then judge the log with `python3 ../check_log.py /path/to/log.txt /path/to/run5.txt`. A failed run is not repeated.

## Results of 31 December 2026

All four runs ended at the 180 second limit and came back to Atmosphère by themselves. The restores passed, and the test files are gone from the card.

| Run | Result |
|---|---|
| **1. Fan, battery, touch** (`fbf29b4`) | **Passed.** 6,550 RPM at duty 102, assuming two pulses per turn. SoC and board 34 °C, then the driver stopped the fan. Six battery readings, 4,201 to 4,205 mV. Windows found the touch screen. Nobody touched it. |
| **2. Joy-Cons** (`94e761c`) | **Failed.** Both serial ports and both rail drivers started, so both 5 V requests were accepted (the voltage was not measured). No valid report from either side. 6,580 RPM, 33 to 34 °C. |
| **3. Wi-Fi start-up, silent audio** (`c847fed`) | **Partly.** Wi-Fi chip, USB controller and codec started in the firmware, and Windows saw the Wi-Fi device (code 28: no driver in the image). The audio driver stopped with code 10, `0xC000028C`. 6,669 RPM, SoC 34 °C, board 35 °C. |
| **4. Joy-Cons, then silent audio** (`0c7209d`) | **Partly.** The audio driver started, with one audio interface; nothing was played. The right Joy-Con completed 12 connections at 1 Mbaud and never answered at 3 Mbaud. The left one sent nothing. No input report. 6,521 RPM, SoC and board 34 °C. |

- **Run 4 needed two starts of the copying:** the first stopped because `/SwitchWOA/Wifi` was missing on the card, before anything was booted. `stage.sh` now creates that folder.
- **The missing first fan entry of runs 2 to 4:** the scripts looked before the driver had measured. `ping` returns at once until WinPE has a network, so its waits did not wait. The scripts now use `log wait`.
