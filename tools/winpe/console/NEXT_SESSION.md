# Next session on the console: run 6, only the Joy-Cons

**A proposal, not approved.** It needs the owner's approval, an approved list for the new firmware, and a turn on the console.

**Fixed rule: no firmware goes on the Switch unless that exact file has passed `check_sd_protection.py`** ([what it covers and what not](README.md#the-sd-card-must-be-protected)). `petest.sh` refuses it otherwise, also when the file is approved. The only exception is [putting the original `bl33.bin` back](README.md#the-one-exception), never to start a Windows test.

**Use the scripts in this folder, not the older copies in the test kit on the laptop.** The kit's `petest.sh` does not make this check, and its `sd-read-only.patch` does not hide the card from Windows.

## Run 6

| | |
|---|---|
| **Question 1** | Does the right Joy-Con send its buttons now that the driver waits up to 1.8 s for the last answer? |
| **Question 2** | Does the left one answer now that the firmware switches its port pins on? |
| **Firmware** | **New.** The build of runs 3 to 5 plus one change, the pin table below. `bl31.bin` and `WifiPrepare.efi` stay the same. |
| **Image** | `python3 tools/winpe/make_regression.py --joycon`, like run 5, with the new driver |
| **Time** | About 10 minutes with copying and restoring, 180 seconds of it in the test |

### What is new on the pins

| Pin | Until now | New | Hekate |
|---|---|---|---|
| `PD3`, left `RTS` | not driven | driven, like the right side | driven |
| `PD2`, `PD4`, left `RX` and `CTS` | reset values | inputs with pull-up, like the right side | inputs without pull-up |
| `PD1`, left `TX` | driven | the same | driven |
| `PCC3`, `PK3`, 5 V left and right | not driven | driven, low until Windows asks | the same setting |

**The 5 V may really reach the Joy-Cons for the first time.** Runs 2 to 5 asked for it, but the pads were not driven. Hekate's menu does the same every time it is open.

Everything else is as in run 5: fan at 43 %, Wi-Fi chip and PCIe, USB controller, sound unit muted, the attach check. Bluetooth, the audio driver and sound are not part of it.

### What could go wrong

- **The left one still does not answer.** Then the pins were not the only cause. The log shows their real values again.
- **The new firmware does not start.** Hold POWER for about 12 seconds, start Atmosphère through Hekate, then restore. The change is seven lines in a table that already sets the right port the same way.
- **The fan stops.** Intended below 40 °C. Above 85 °C Windows should shut down, and then POWER is needed.

### Does the owner have to be there?

**No, if both Joy-Cons are attached and charged before it starts.** Somebody has to be able to reach the console later, in case it hangs. If somebody is there, pressing buttons during the test does no harm, but the log only counts reports.

### What the owner has to approve

1. This run, with the pin changes above, the 5 V included.
2. The new `bl33.bin`. Its checksum has to be in a new approved list that the owner fills in personally ([why](README.md#the-approved-firmware-list)). `approved-run3.txt` does not cover it.

### Procedure

Build the test firmware, check it with `check_sd_protection.py` and give its checksums to the owner. Once the list exists, verify the pair with `verify_firmware.py`, then follow [the steps with the Wi-Fi helper](README.md#wi-fi-helper), with `run6.wim` instead of `run3.wim`. Always end with `perestore.sh --wifi gpio.wim`, also after a failed test: the report must end in `RESULT PASS`. Then judge the log with `python3 ../check_log.py /path/to/log.txt /path/to/run6.txt`. A failed run is not repeated.

## Results of 31 December 2026

All five runs ended at the 180 second limit and came back to Atmosphère by themselves. The restores passed, and the test files are gone from the card.

| Run | Result |
|---|---|
| **1. Fan, battery, touch** (`fbf29b4`) | **Passed.** 6,550 RPM at duty 102, assuming two pulses per turn. SoC and board 34 °C, then the driver stopped the fan. Six battery readings, 4,201 to 4,205 mV. Windows found the touch screen. Nobody touched it. |
| **2. Joy-Cons** (`94e761c`) | **Failed.** Both serial ports and both rail drivers started, so both 5 V requests were accepted (the voltage was not measured). No valid report from either side. 6,580 RPM, 33 to 34 °C. |
| **3. Wi-Fi start-up, silent audio** (`c847fed`) | **Partly.** Wi-Fi chip, USB controller and codec started in the firmware, and Windows saw the Wi-Fi device (code 28: no driver in the image). The audio driver stopped with code 10, `0xC000028C`. 6,669 RPM, SoC 34 °C, board 35 °C. |
| **4. Joy-Cons, then silent audio** (`0c7209d`) | **Partly.** The audio driver started, with one audio interface; nothing was played. The right Joy-Con completed 12 connections at 1 Mbaud and never answered at 3 Mbaud. The left one sent nothing. No input report. 6,521 RPM, SoC and board 34 °C. |
| **5. Joy-Cons, detailed log** (`935e710`) | **Failed, both causes found.** Both sides attached. Right: connected at 3 Mbaud three times up to the last command, whose answer the driver did not wait for. Left: nothing received, its port pins were not switched on by the firmware. No input report. 6,570 RPM, SoC and board 34 °C. |

- **Run 4 needed two starts of the copying:** the first stopped because `/SwitchWOA/Wifi` was missing on the card, before anything was booted. `stage.sh` now creates that folder.
- **The missing first fan entry of runs 2 to 4:** the scripts looked before the driver had measured. `ping` returns at once until WinPE has a network, so its waits did not wait. The scripts now use `log wait`.
