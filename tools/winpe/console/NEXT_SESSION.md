# Next session on the console

**No run is approved.** Each one needs an approval, an approved list for new firmware, and a turn on the console.

**Fixed rule: no firmware goes on the Switch unless that exact file has passed `check_sd_protection.py`** ([what it covers and what not](README.md#the-sd-card-must-be-protected)). `petest.sh` refuses it otherwise, also when the file is approved. The only exception is [putting the original `bl33.bin` back](README.md#the-one-exception), never to start a Windows test.

**Use the scripts in this folder, not the older copies in the test kit on the laptop.** The kit's `petest.sh` does not make this check, and its `sd-read-only.patch` does not hide the card from Windows.

## What could come next

Prepared as one run (`make_regression.py --buttons`, image `run7.wim`):

- **Button test:** somebody holds the console with both Joy-Cons attached. About 20 seconds after Windows starts, the screen names 22 buttons and stick directions, one at a time and upright. Press it, let go, and the next one comes. Each waits up to 6 seconds, and all of it ends by itself. A side without a connected Joy-Con is skipped. SL and SR cannot be pressed on the rail.
- **The time is short:** Windows starts the test script an estimated 65 to 80 seconds into the 180, so about 70 seconds remain for the buttons. In the simulation (`tools/test_buttons.c`) that is enough for all 22 if a person needs up to 2.7 seconds for each, and for 17 at 4 seconds. The unchanged program also ran on Wine with made-up reports: all 22 were recognised, and every text fits on the turned screen. The log names every button that was not asked, and a second run is only useful then. If the program hangs, it ends itself 7 seconds before the restart. Both rails are switched on together, as in runs 2 to 5, to save time.
- **The log says for each button** what the driver sent and whether a program could read it from the gamepad. The second part has never run in WinPE. If it fails, the first part still gives a result.
- **Faster input:** the new driver should give about 60 reports per second and side instead of 27, without rejected answers ([details](../../../drivers-iowa/SwitchJoyConRail/SPEC.md#unattended-winpe-run)). The same image measures it. Works with the firmware of run 6.
- **Bluetooth and headphone pins:** off in the normal firmware. The firmware prepared for run 7 was built on 31 December, when they were still on by default, and has them. A new build needs `-D SWITCH_IOWA_BT_PINS=TRUE` ([risk of each pin](../../../drivers-iowa/TegraGpio/SPEC.md#pads-that-uefi-sets)). The Bluetooth chip itself stays off.

Without a person at the buttons:

- **USB drivers in UEFI, with nothing plugged in:** new firmware with `-D SWITCH_USB_DRIVES=TRUE`. It must print `USB in UEFI: 0 devices, 0 drives`, and Windows must still start the USB controller afterwards. If UEFI hangs, somebody has to hold POWER, because the 180 second limit has never been tried in that state.
- **Joy-Cons and silent audio again:** `make_regression.py --both`, image `run4.wim`, with both Joy-Cons attached. It measures whether the newer Joy-Con driver really gives about 60 reports per second and side, and whether Windows accepts the new half of the audio driver ([details](../../../drivers-iowa/SwitchAudio/SPEC.md)). It also reads back the Bluetooth and headphone pins. It then plays six seconds of silence into the muted codec (`play-silence.exe`, only run in simulation), which shows for the first time whether the audio DMA moves. There is no sound. It needs the firmware and the `WifiPrepare.efi` prepared for run 7.

A third run, for an installed Windows, needs a microSD card without anything important on it: the read test `card.wim` (step A2 of [the plan](../../WINDOWS_INSTALL.md)). It uses firmware that shows Windows the card, so the owner has to allow that first, for that card only.

### What only the owner can approve

The owner let the coordinating agent approve test firmware on 31 December 2026. Still ask the owner first for anything that writes to the eMMC or `BOOT0`/`BOOT1`, or changes fuses, `PRODINFO`, keys, regulator voltages, charger or battery limits, clocks above stock, fan or heat protection, or Atmosphère or Hekate files. Games and saves are never touched.

### Procedure

Build the test firmware, compare its source and parts with the last one that ran, and check it with `check_sd_protection.py`. After the approval write a new list ([rules](README.md#the-approved-firmware-list)), verify the pair with `verify_firmware.py`, then follow [the steps with the Wi-Fi helper](README.md#wi-fi-helper). Always end with `perestore.sh --wifi gpio.wim`, also after a failed test: the report must end in `RESULT PASS`. The screen can be asleep afterwards while `nx-connect status` says `home_ready`: look at a screenshot. Then judge the log with `python3 ../check_log.py /path/to/log.txt /path/to/image.txt`. A failed run is not repeated.

## Results of 31 December 2026

All six runs ended at the 180 second limit and came back to Atmosphère by themselves. The restores passed, and the test files are gone from the card.

| Run | Result |
|---|---|
| **1. Fan, battery, touch** (`fbf29b4`) | **Passed.** 6,550 RPM at duty 102, assuming two pulses per turn. SoC and board 34 °C, then the driver stopped the fan. Six battery readings, 4,201 to 4,205 mV. Windows found the touch screen. Nobody touched it. |
| **2. Joy-Cons** (`94e761c`) | **Failed.** Both serial ports and both rail drivers started, so both 5 V requests were accepted (the voltage was not measured). No valid report from either side. 6,580 RPM, 33 to 34 °C. |
| **3. Wi-Fi start-up, silent audio** (`c847fed`) | **Partly.** Wi-Fi chip, USB controller and codec started in the firmware, and Windows saw the Wi-Fi device (code 28: no driver in the image). The audio driver stopped with code 10, `0xC000028C`. 6,669 RPM, SoC 34 °C, board 35 °C. |
| **4. Joy-Cons, then silent audio** (`0c7209d`) | **Partly.** The audio driver started, with one audio interface; nothing was played. The right Joy-Con completed 12 connections at 1 Mbaud and never answered at 3 Mbaud. The left one sent nothing. No input report. 6,521 RPM, SoC and board 34 °C. |
| **5. Joy-Cons, detailed log** (`935e710`) | **Failed, both causes found.** Both sides attached. Right: connected at 3 Mbaud three times up to the last command, whose answer the driver did not wait for. Left: nothing received, its port pins were not switched on by the firmware. No input report. 6,570 RPM, SoC and board 34 °C. |
| **6. Joy-Cons, new firmware** (`f7c074f`, firmware `ffbb206`) | **Passed.** Both sides connected at 3 Mbaud on the first attempt and sent input reports until the end of the test: left 992, right 672. Both reported charging. The rails were switched on one after the other: battery 4,183 to 4,185 mV, fan 6,605 to 6,660 RPM, SoC 33 to 34 °C, no change that matters. Nobody pressed a button. |

- **Run 4 needed two starts of the copying:** the first stopped because `/SwitchWOA/Wifi` was missing on the card, before anything was booted. `stage.sh` now creates that folder.
- **The missing first fan entry of runs 2 to 4:** the scripts looked before the driver had measured. `ping` returns at once until WinPE has a network, so its waits did not wait. The scripts now use `log wait`.
