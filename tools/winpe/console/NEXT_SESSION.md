# Next session on the console: three runs

**Fixed rule: no firmware goes on the Switch unless that exact file has passed `check_sd_protection.py`** ([what it covers and what not](README.md#the-sd-card-must-be-protected)). `petest.sh` refuses it otherwise, also when the file is approved. The only exception is [putting the original `bl33.bin` back](README.md#the-one-exception), never to start a Windows test.

**Use the scripts in this folder, not the older copies in the test kit on the laptop.** The kit's `petest.sh` does not make this check.

**Do not build the test firmware from the `README.txt` in the laptop's port-test folder alone.** It recommends `sd-read-only.patch` against writes to the card. That patch only stops UEFI. It does not hide the card from Windows.

On 31 December 2026 the owner approved the three unattended runs below, including PS7 as a fan tachometer input and both Joy-Con rail switches. Bluetooth, a speaker test and any Wi-Fi wake pin change are excluded. Firmware checksum approval and a console turn are still required.

Build run 1 with `python3 tools/winpe/make_regression.py --fan`. Use the resulting `run1.wim` under `$IOWA_WDK/session/<commit>` as `gpio.wim` on the card. Check the captured log against `run1.txt` with `check_log.py`. Firmware uses `SWITCH_FAN_DUTY=102` and `SWITCH_FAN_TACH=TRUE`. Windows records the startup RPM at that duty, the SoC temperature and subsequent temperature-controlled duty. **Stop if RPM is missing, the fan fails to turn or the temperatures look wrong.** A lost tachometer signal is indistinguishable from a stalled fan.

Build run 2 with `python3 tools/winpe/make_regression.py --joycon`. Use the same firmware pair as run 1. Check `run2.txt` against the log with `check_log.py`. Each side must have an increasing report count and raw battery data in both snapshots. Missing or silent controllers produce no reports. UART-D is purposefully refused by this test driver.

All runs start Windows from memory (WinPE), and all three restart by themselves after 180 seconds, even when Windows hangs. Nothing is installed. Allow about 10 minutes for each, including copying, saving the log and putting the original boot files back.

| Run | Switched on | Switched off again by | What could go wrong | Owner there? |
|---|---|---|---|---|
| **1. Fan**, with battery and touch again | 5 V supply for the fan (`PA5`, also feeds the Joy-Con rails) and the fan at 43 %. In Windows the fan driver sets the speed by temperature, and stops the fan below 40 C. Windows shuts down at 85 C. | The restart. After it the Switch's own system runs the fan. | The fan stays still or is loud. A wrong reading shuts Windows down: then the POWER button is needed. | No. PS7 measures startup speed. The fan may stop later on a cool console |
| **2. Joy-Cons** | 5 V on both rails (`PCC3`, `PK3`), with inverted serial `TXD`. Check left and right handshakes, reports and battery fields. | Driver stop and restart | A controller fails to answer or Windows hangs until restart. | No button presses. Both Joy-Cons must already be attached. |
| **3. Wi-Fi start-up, then sound without a speaker** | Wi-Fi chip: 1.05 V supply (`LDO1`), 32 kHz clock, PCIe, `PH0` and `PH1`. Sound unit and sound chip with their clocks. The speaker amplifier stays off. | Wi-Fi: its own code after a failure, except `LDO1`, which USB uses. The rest: the restart. | The start-up hangs before Windows, or USB does not start after Wi-Fi. | No |

- **Order:** the fan first, because it protects the later runs. Wi-Fi last, because it changes the most and has the least history on this model.
- **A run that hangs is not repeated** in the same session, and the runs after it only go ahead if the console came back by itself and the original boot files are back and verified by a restore report ending in `RESULT PASS`.
- **Not in this session:** a sound from the speaker, because this WinPE has no Windows audio service, and a Wi-Fi connection, because it has no `wificx.sys`. Both need an installed Windows. The serial ports are not tested alone any more: their driver now inverts `TXD` when it starts, which belongs to run 2.
- **After run 3**, `WifiPrepare.efi` has to be deleted from the card by hand. `perestore.sh` does not know it.

## The firmware that has to be approved

Two builds are needed: one for runs 1 and 2, one with sound for run 3. Each is a pair of files, `bl31.bin` and `bl33.bin`. `petest.sh` refuses to start without a text file that has the SHA-256 checksums of the pair, one line for each file. A checksum is a fingerprint: it proves that the files on the card are the ones that were approved. It does not say that they are safe.

By writing down the four checksums the owner agrees to this:

1. The console may start with these files instead of the normal ones, for these runs only.
2. They switch on what the table says, and nothing else that is new.
3. They restart the console after 180 seconds.
4. Windows cannot see the SD card, where the games and saves are, and UEFI refuses to write to it. `check_sd_protection.py` reads this from the finished `bl33.bin`. It cannot promise more than that: `bl31.bin` does write, it saves the log into `/switchroot/nx-capture.bin` after it has checked that the place belongs to that file. A program that uses the SD controller directly would not be stopped either, but none is part of these runs.

The checksums are not in this file on purpose. They exist only after the final build, and a person has to copy them into the list ([README](README.md#the-approved-firmware-list)).
