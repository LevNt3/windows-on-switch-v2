# Next session on the console: one run, Joy-Cons and then audio

**Approved by the owner on 31 December 2026**, for one run with everything in the table below. The captain's agent passed the approval on. It still needs a turn on the console.

**Fixed rule: no firmware goes on the Switch unless that exact file has passed `check_sd_protection.py`** ([what it covers and what not](README.md#the-sd-card-must-be-protected)). `petest.sh` refuses it otherwise, also when the file is approved. The only exception is [putting the original `bl33.bin` back](README.md#the-one-exception), never to start a Windows test.

**Use the scripts in this folder, not the older copies in the test kit on the laptop.** The kit's `petest.sh` does not make this check, and its `sd-read-only.patch` does not hide the card from Windows.

## Run 4

| | |
|---|---|
| **Question 1** | Do both Joy-Cons answer now that `RTS` has the right polarity? |
| **Question 2** | Does the audio driver start now that its speaker pin has a data range? |
| **Firmware** | The pair of run 3, unchanged, with the same `WifiPrepare.efi`. All its parts worked on 31 December. |
| **New** | Only the Windows image: `python3 tools/winpe/make_regression.py --both` makes `run4.wim` |
| **Time** | About 10 minutes with copying and restoring, 180 seconds of it in the test |

**How the two results stay apart:** the Joy-Cons go first. Their second reading is in the log before the audio driver is loaded, and `check_log.py` judges them only by what comes before that point. If audio then hangs or crashes Windows, the Joy-Con result is already there. If the Joy-Cons stay silent, audio is still tested, because it does not use their ports or pins. After audio has started, the Joy-Cons are read once more, as a check of its own. Only a hang or crash in the Joy-Con part would leave audio untested.

**If a Joy-Con stays silent**, the log now shows how far it got: whether the port can hear itself, whether any bytes arrived, line errors, `CTS` and the last step ([table](../../../drivers-iowa/SwitchJoyConRail/SPEC.md#unattended-winpe-run)).

### What it switches on

| Part | Switched on | Switched on before? |
|---|---|---|
| Firmware | Fan at 43 % with its 5 V (`PA5`) and speed input (`PS7`), Wi-Fi chip and PCIe, USB controller, sound unit and codec, muted | Yes, run 3 |
| Joy-Cons | 5 V on both rails (`PCC3`, `PK3`), both serial ports | Yes, run 2 |
| Joy-Cons, **new** | `RTS` inverted and controlled by the port. Once per side, the port sends 24 bytes to itself. | No |
| Audio, **new** | The part of the driver after the point where it failed: it registers with Windows. Nothing plays, and the speaker amplifier stays off. | No |

Not part of it: Bluetooth, sound from the speaker, a Wi-Fi connection, and the check for an attached Joy-Con that would change `PE6`/`PH6`. That check needs its own approval and is only worth it if this run hears nothing at all.

### What could go wrong

- **A Joy-Con still does not answer.** Harmless. The log narrows down why.
- **The audio driver hangs or crashes Windows.** The restart after 180 seconds should end that, but it has never had to end a real hang. If the console does not come back, hold POWER for about 12 seconds, then start it again through Hekate.
- **The audio driver starts, but Windows sees no playback device.** Possible, because it has no topology filter. The log lists its audio interfaces.
- **The time runs out before audio.** Unlikely: by adding up the waits it should end about 40 seconds before the limit. The log now has the time at each step.
- **The fan stops.** Intended below 40 °C. Above 85 °C Windows should shut down, and then POWER is needed.

### Does the owner have to be there?

**No, if both Joy-Cons are attached before it starts.** No button has to be pressed. Somebody has to be able to reach the console later, in case it hangs. Button mapping is not tested, that would need a person.

### What the owner approved

1. This run, with everything in the table above. Speaker and Bluetooth stay off.
2. Using the run 3 firmware again. `approved-run3.txt` covers run 4 too, for exactly that `bl31.bin` and `bl33.bin`, with the same `WifiPrepare.efi`. The list itself is unchanged, and nobody else may fill it in or change it ([why](README.md#the-approved-firmware-list)).

### Procedure

Verify the pair with `verify_firmware.py`, then follow [the steps with the Wi-Fi helper](README.md#wi-fi-helper), with `run4.wim` instead of `run3.wim`. Always end with `perestore.sh --wifi gpio.wim`, also after a failed test: the report must end in `RESULT PASS`. Then judge the log with `python3 ../check_log.py /path/to/log.txt /path/to/run4.txt`. A failed run is not repeated.

## Results of 31 December 2026

All three runs ended at the 180 second limit and came back to Atmosphère by themselves. The restores passed, and the test files are gone from the card.

| Run | Result |
|---|---|
| **1. Fan, battery, touch** (`fbf29b4`) | **Passed.** 6,550 RPM at duty 102, assuming two pulses per turn. SoC and board 34 °C, then the driver stopped the fan. Six battery readings, 4,201 to 4,205 mV. Windows found the touch screen. Nobody touched it. |
| **2. Joy-Cons** (`94e761c`) | **Failed.** Both serial ports and both rail drivers started, so both 5 V requests were accepted (the voltage was not measured). No valid report from either side. 6,580 RPM, 33 to 34 °C. |
| **3. Wi-Fi start-up, silent audio** (`c847fed`) | **Partly.** Wi-Fi chip, USB controller and codec started in the firmware, and Windows saw the Wi-Fi device (code 28: no driver in the image). The audio driver stopped with code 10, `0xC000028C`. 6,669 RPM, SoC 34 °C, board 35 °C. |

- **The missing first fan entry of runs 2 and 3:** the log has an empty line there, which is what `reg query` leaves for a key without values. So the driver had probably not measured yet. The scripts now wait for it.
