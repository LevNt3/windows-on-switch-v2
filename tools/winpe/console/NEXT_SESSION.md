# Next session on the console: three runs

**Fixed rule: no firmware goes on the Switch unless that exact file has passed `check_sd_protection.py`** ([what it covers and what not](README.md#the-sd-card-must-be-protected)). `petest.sh` refuses it otherwise, also when the file is approved. The only exception is [putting the original `bl33.bin` back](README.md#the-one-exception), never to start a Windows test.

**Use the scripts in this folder, not the older copies in the test kit on the laptop.** The kit's `petest.sh` does not make this check.

**Do not build the test firmware from the `README.txt` in the laptop's port-test folder alone.** It recommends `sd-read-only.patch` against writes to the card. That patch only stops UEFI. It does not hide the card from Windows.

On 31 December 2026 the owner approved the three unattended runs below, including PS7 as a fan tachometer input and both Joy-Con rail switches. Bluetooth, a speaker test and any Wi-Fi wake pin change are excluded. Firmware checksum approval and a console turn are still required.

## Console results, 31 December 2026

Both runs ended at the 180 s limit, returned automatically to Atmosphère and finished with verified originals, no staged WIM and HOME connected. No repeat attempts. Run 3 remains on hold.

- **Run 1, `fbf29b4`, passed.** Startup tachometer estimate 6,550 RPM at duty 102 assuming two pulses per revolution. SoC and board both 34 °C with subsequent duty 0. Both queries read the same stored startup estimate. Six battery readings at 4,201–4,205 mV. Windows enumerated the touchscreen and accepted finger mode. No physical touch was tested.
- **Run 2, `94e761c`, incomplete.** Startup 6,580 RPM at duty 102 and 34 °C. The later SoC reading of 33 °C proves the driver polled again. Board 34 °C and duty 0. Only the second registry query produced output. The first preceded UART loading, after a nominal four-second wait compared with five seconds plus a device query in run 1. Neither log timestamps individual queries. Capture reached the last step. Early query or lost output remains possible. Continuous polling through reset is unproven.
- Both UARTs and both rail drivers started. Neither side published a valid report count or battery field. Successful power requests do not measure rail voltage. No attachment reading or handshake trace was recorded.

## Procedure

Build run 1 with `python3 tools/winpe/make_regression.py --fan`. Use the resulting `run1.wim` under `$IOWA_WDK/session/<commit>` as `gpio.wim` on the card. Check the captured log against `run1.txt` with `check_log.py`. Firmware uses `SWITCH_FAN_DUTY=102` and `SWITCH_FAN_TACH=TRUE`. Windows records the startup RPM at that duty, the SoC temperature and subsequent temperature-controlled duty. **Stop if RPM is missing, the fan fails to turn or the temperatures look wrong.** A lost tachometer signal is indistinguishable from a stalled fan.

Build run 2 with `python3 tools/winpe/make_regression.py --joycon`. Use the same firmware pair as run 1. Check `run2.txt` against the log with `check_log.py`. Each side must have an increasing report count and raw battery data in both snapshots. Missing or silent controllers produce no reports. UART-D is purposefully refused by this test driver.

Build run 3 with `python3 tools/winpe/make_regression.py --silent`. Use the separate pair with Wi-Fi and silent audio enabled. Start Wi-Fi on PCIe without configuring PH2, then USB, then muted audio at ReadyToBoot. Check the captured log against `run3.txt`. Require all three firmware success messages, the Wi-Fi device and a started audio driver. The speaker stays off.

For each run, first verify the owner's matching two-line list and use the [locked sequence](README.md#one-at-a-time) with the selected WIM as `gpio.wim` and `BCD.gpio`. For run 3 follow the [extra copy and cleanup steps](README.md#wi-fi-helper). Save the capture folder reported by `petest.sh`. Always restore before deciding whether to continue. Run `python3 ../check_log.py /path/to/log.txt /path/to/runN.txt` from this folder. Require a passing log, automatic return and verified restore for every run. Do not retry a failed run.

All runs start Windows from memory (WinPE), with a 180-second firmware restart timer. Verify the Hekate entry has `nx_return=1` and no `nx_timeout` override. A power-off can still require manual recovery. Nothing is installed. Allow about 10 minutes for each, including copying, saving the log and putting the original boot files back.

| Run | Switched on | Switched off again by | What could go wrong | Owner there? |
|---|---|---|---|---|
| **1. Fan**, with battery and touch again | 5 V supply for the fan (`PA5`, also feeds the Joy-Con rails) and the fan at 43 %. In Windows the fan driver sets the speed by temperature, and stops the fan below 40 C. Windows shuts down at 85 C. | The restart. After it the Switch's own system runs the fan. | The fan stays still or is loud. A wrong reading shuts Windows down: then the POWER button is needed. | No. PS7 measures startup speed. The fan may stop later on a cool console |
| **2. Joy-Cons** | 5 V on both rails (`PCC3`, `PK3`), with inverted serial `TXD`. Check left and right handshakes, reports and battery fields. | Driver stop and restart | A controller fails to answer or Windows hangs until restart. | No button presses. Both Joy-Cons must already be attached. |
| **3. Wi-Fi start-up, then sound without a speaker** | Wi-Fi chip: 1.05 V supply (`LDO1`), 32 kHz clock, PCIe, `PH0` and `PH1`. Sound unit and sound chip with their clocks. The speaker amplifier stays off. | Wi-Fi: its own code after a failure, except `LDO1`, which USB uses. The rest: the restart. | The start-up hangs before Windows, or USB does not start after Wi-Fi. | No |

- **Order:** the fan first, because it protects the later runs. Wi-Fi last, because it changes the most and has the least history on this model.
- **A run that hangs is not repeated** in the same session, and the runs after it only go ahead if the console came back by itself and the original boot files are back and verified by a restore report ending in `RESULT PASS`.
- **Not in this session:** a sound from the speaker, because this WinPE has no Windows audio service, and a Wi-Fi connection, because it has no `wificx.sys`. Both need an installed Windows. The serial ports are not tested alone any more: their driver now inverts `TXD` when it starts, which belongs to run 2.
- **After run 3** use `perestore.sh --wifi gpio.wim` even after a failed test. It verifies removal of the reviewed Wi-Fi helper. Treat a changed helper as a failed restore.

## The firmware that has to be approved

Two builds are needed: one for runs 1 and 2, one with Wi-Fi and silent audio for run 3. Each is a pair of files, `bl31.bin` and `bl33.bin`. `petest.sh` refuses to start without a text file that has the SHA-256 checksums of the pair, one line for each file. A checksum is a fingerprint: it proves that the files on the card are the ones that were approved. It does not say that they are safe.

By writing down the four checksums the owner agrees to this:

1. The console may start with these files instead of the normal ones, for these runs only.
2. They switch on what the table says, and nothing else that is new.
3. They restart the console after 180 seconds.
4. Windows cannot see the SD card, where the games and saves are, and UEFI refuses to write to it. `check_sd_protection.py` reads this from the finished `bl33.bin`. It cannot promise more than that: `bl31.bin` does write, it saves the log into `/switchroot/nx-capture.bin` after it has checked that the place belongs to that file. A program that uses the SD controller directly would not be stopped either, but none is part of these runs.

The checksums are not in this file on purpose. They exist only after the final build, and a person has to copy them into the list ([README](README.md#the-approved-firmware-list)).
