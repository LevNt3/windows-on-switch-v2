# Unattended WinPE tests on the console

These scripts put a test image on the SD card over USB, run it, and put the original boot files back. The Switch stays in Atmosphere before and after. Only one of them runs at a time. `test_mock.py` tests them without a console.

| File | Job |
|---|---|
| `stage.sh <wim> <name> [WifiPrepare.efi]` | Copies the image to `/sources/<name>` and reads it back. Stops if the card does not have its original `BCD`. |
| `petest.sh <test BCD> <firmware folder>` | Checks the firmware against the approved list and that it protects the SD card, swaps the `BCD`, then runs `port-test.py` and passes on its exit code. |
| `perestore.sh [--wifi] [name ...]` | Puts the original `BCD`, `bl31.bin` and `bl33.bin` back, compares them with known-good checksums, deletes the named images, and leaves a report. |
| `verify_backups.py <checksums> <place ...>` | Checks every saved copy of the three originals. Changes nothing. |
| `verify_firmware.py <approved list> <firmware folder>` | Compares the test firmware with the list. `petest.sh` runs it, and you can run it before staging. Changes nothing. |
| `check_sd_protection.py <bl33.bin>` | Reads from a finished `bl33.bin` whether Windows or UEFI could write to the SD card. `petest.sh` and the build run it. |
| `make_test_bcd.py <BCD> <new file>` | Makes the test `BCD`: starts `\sources\gpio.wim`, `testsigning` on. |
| `check_kit.sh [folder] [nx-connect]` | Checks, without running them, that the scripts, `nx-connect` and saved boot files fit together. |
| `common.sh` | Shared by the first three. Keep it, `verify_backups.py`, `verify_firmware.py` and them in one folder. |

## Test the scripts

This works in a clean checkout and takes one to two minutes on up to 8 processors. It needs Linux with bash, Python 3.8 or later, `flock` and `setpriv` (util-linux), `strings` (binutils) and `pgrep` (procps). It makes its own files in a temporary folder and always uses a pretend `nx-connect`, once behaving like 0.3.3 and once like the later host.

```bash
python3 tools/winpe/console/test_mock.py
```

Run it after every change to the scripts. If a part fails, `test_mock.py new stop0` runs only that one (host and part, as printed).

[`test_dry_run.py`](../test_dry_run.py) goes through all steps once, from building the images of the last commit to the restore, with a made-up `boot.wim`, `BCD`, firmware, approved list and signing key. It needs the build tools of [`make_regression.py`](../make_regression.py) (Python 3.11, `IOWA_WDK`). It does not show that a real WinPE starts with the drivers, and its approved list approves nothing.

## Set up for a real console

None of these files are in the repository. Keep them, and everything made from them, outside it.

1. **[`nx-connect`](https://github.com/LevNt3/nx-connect)** in `PATH`, with its module running on the Switch. The scripts work with 0.3.3 and are written for the later host with its own exit codes too (tested only against a pretend one). `NX_ALLOW_DIR` and `NX_LIMIT_RATE` must be unset: the first makes the later host refuse the restore, the second can make copying an image take longer than the 400 s it gets. `stage.sh` and `petest.sh` stop before they change anything if one of them is set.
2. **`port-test.py`**, a separate local tool (SHA-256 `0796bef16548…`). `petest.sh` calls it with `--bl31 --bl33 --folder iowa-pe --entry "Iowa WinPE RAM test"`. It copies both files to the card, restarts into that entry, waits and saves the screen and log. Exit codes: 0 captured, 2 came back without a capture, 3 did not come back.
3. **A WinPE card**: the ARM64 22621 or 22631 WinPE files, firmware in `/switchroot/iowa-pe/`, and this Hekate entry:
   ```ini
   [Iowa WinPE RAM test]
   l4t=1
   boot_prefixes=switchroot/iowa-pe/
   id=IOWAPE
   ram_oc=1600000
   uart_port=1
   sld_type=1
   nx_return=1
   ```
4. **Test firmware**: a folder with a matching `bl31.bin` and `bl33.bin`. Build it from an isolated copy of this repository with two of the patches that come with `port-test.py`: `port-return-test.patch` (`nx_return`, restart after 180 s) and `port-capture.patch`. The normal firmware of this repository has neither and must not be used here. **`sd-read-only.patch` is no longer used:** in spite of its name it only stopped UEFI from writing, and Windows still got the card. The code itself now protects the card from both (below), and the patch no longer applies. The other two were made for older code and need merging by hand. `petest.sh` runs only a pair that is on an approved list, see below.
5. **The originals**, saved once before the first test, while the card is known to be good:
   ```bash
   mkdir orig
   nx-connect pull /EFI/Microsoft/Boot/BCD orig/BCD
   nx-connect pull /switchroot/iowa-pe/bl31.bin orig/bl31.bin
   nx-connect pull /switchroot/iowa-pe/bl33.bin orig/bl33.bin
   (cd orig && sha256sum BCD bl31.bin bl33.bin | tee SHA256SUMS)
   ```
   Keep a second copy on another disk. All three scripts refuse to start if a file in this folder does not match `SHA256SUMS`. If your list of known-good checksums is somewhere else, set `IOWA_MANIFEST` to it. It may use the paths of the card and have other lines.
6. **The test `BCD`** (needs the `hivex` Python module, `python3-hivex` on Fedora): `make_test_bcd.py orig/BCD BCD.gpio`
7. **The images**, from [`make_regression.py`](../make_regression.py).

## Run a test

```bash
export IOWA_ORIG=/path/to/orig PORT_TEST=/path/to/port-test.py IOWA_FIRMWARE_MANIFEST=/path/to/approved-firmware.txt
./verify_firmware.py "$IOWA_FIRMWARE_MANIFEST" /path/to/firmware &&
./stage.sh /path/to/regress.wim gpio.wim && ./petest.sh /path/to/BCD.gpio /path/to/firmware
./perestore.sh gpio.wim
```

Always run `perestore.sh`, also after a failed test, and look at its exit code or the last line of its report. Then judge the log with [`check_log.py`](../check_log.py).

### Wi-Fi helper

For firmware with Wi-Fi (runs 3 and 4), check that the destination is unused and no other FAT volume carries the same helper path. Firmware can search multiple volumes. Under the same [lock](#one-at-a-time), use these commands after verifying the owner's firmware pair.

```bash
./stage.sh /path/to/run3.wim gpio.wim /path/to/run3/WifiPrepare.efi &&
    ./petest.sh /path/to/BCD.gpio /path/to/run3
./perestore.sh --wifi gpio.wim
```

`check_wifi.py` checks the finished app separately from BL33. It rejects possible controller accesses, known UEFI storage and shell protocol identifiers, and any digest other than the reviewed build. The PCIe app omits SDIO, file logging and shell code. The reviewed binary's indirect calls cover pool allocation and release, formatting, CPU protocol lookup and console output. These scans alone cannot certify a new binary. Review the code and disassembly again before changing the pin. The app is separate from the owner's two-line list.

Staging checks a private copy before any transfer and reads back `/SwitchWOA/Wifi/WifiPrepare.efi`. For a BL33 with WSTA, the test checks it again before swapping BCD. Always include `--wifi` when restoring this run, including retries. Restore refuses to delete different bytes and requires a directory listing proving absence. Staging creates `/SwitchWOA/Wifi` when it is missing; restore leaves the empty folder.

### The approved firmware list

`petest.sh` needs `IOWA_FIRMWARE_MANIFEST`, a text file with exactly these two records (lines that start with `#` are ignored):

```
# which build this is, who approved it and when
<64 hex digits>  bl31.bin
<64 hex digits>  bl33.bin
```

If a file does not match, the two are swapped, or a record is missing, double or damaged, it stops before it calls `nx-connect`. The files that were checked are the ones that `port-test.py` gets, even if the folder changes meanwhile. The report has the checksums of the list and of both files.

What this relies on:

- **Somebody other than the builder approves the firmware:** the owner, or since 31 December 2026 the agent that the owner let decide this. The list names who it was. An agent may write it after that approval, for exactly those files, and the owner still decides alone about [what can do lasting harm](NEXT_SESSION.md#what-only-the-owner-can-approve). No script writes this list, looks for one or has a default. A list inside the firmware folder is refused, because files cannot approve themselves. Moving such a list elsewhere does not make it an approval.
- **The checksums must come from the build that was reviewed**, not from the folder that is about to be tested. Otherwise the check only compares the files with themselves.
- **A match means "these are the approved files", nothing more.** It does not show what they do. For the SD card there is a separate check, see below.
- **Whoever can change the list can approve anything.** It is not signed. Keep it apart from the build output and look at it when it changes.
- **`port-test.py` started by hand does not check anything.**

### The SD card must be protected

**Fixed rule: no firmware goes on the Switch unless that exact file has passed `check_sd_protection.py`.** The user's games and saves are on the card, partly outside of any file system, where one wrong write destroys them. The rule also holds for `port-test.py` and copies made by hand, which check nothing.

<a id="the-one-exception"></a>**The one exception:** putting the original `bl33.bin` back after a test. It applies only to the file with this SHA-256, and only for restoring:

```text
2d4b7ef9e4f38345fc04217ec273029ee2c2935c0a26bb8b06325e7fe12741b2
```

`check_sd_protection.py` refuses this file because its `SDM3` (the Wi-Fi scaffold) is visible to Windows. It is allowed because it is the known way back, the SD card is hidden in it, and its UEFI cannot write to the card. **Never start a Windows test with it.**

```bash
./check_sd_protection.py /path/to/firmware/bl33.bin
```

- **It must say `SD PROTECTED`:** Windows cannot see the card or the console's own storage, and UEFI refuses to write. If the file is unreadable or has anything unknown in it, that counts as not protected.
- **`petest.sh` runs it by itself** on the bytes that it is about to send, after the list of approved files. An approved file that fails is refused too. There is no option to skip this.
- **`make-bl33.py` runs it too**, so a normal build cannot make an unprotected `bl33.bin`. Only `-D SWITCH_UNPROTECTED_SD=TRUE` for the build together with `--unprotected-sd` for `make-bl33.py` can. That is for Windows on a card of its own, never for these tests.

**Not covered:**

- **Our own log:** the `bl31.bin` of the test firmware writes to `/switchroot/nx-capture.bin` on the card. It checks its marker in every sector first, but the check here does not look at `bl31.bin` at all. Only the approved list covers that file. The run 1 build of BL31 is byte-identical to the saved test kit used in December. The 28 and 29 December capture records show the time limit at 180 seconds. Those records contain no firmware hashes. Check the actual Hekate entry for `nx_return=1` and no `nx_timeout` override before starting. The checker cannot certify BL31.
- **Programs that use the SD controller directly:** a Windows driver made for that, a UEFI program from the card or USB, the `mm` command of the UEFI Shell, or a loader that adds its own ACPI table (`SDLOADAA64.EFI`). Hiding the card only keeps Windows' own SD drivers away from it. None of our drivers does this.
- **Hekate, Atmosphere and nx-connect:** they write to the card as usual, also when these scripts copy files.
- **Intent:** the check finds mistakes. It does not stop somebody who hides an address on purpose.
- **Proof on the console:** it reads the file. The build that ran on 28 and 29 December passes, but no test has tried to write to a card.

What the next run switches on, and what has to be decided: [NEXT_SESSION.md](NEXT_SESSION.md).

### One at a time

`stage.sh`, `petest.sh` and `perestore.sh` share a lock, `~/.local/state/iowa-console.lock`, from every folder and every copy of these scripts. If one is running, another ends with exit code 5 and `BUSY`, names the processes that have the lock, and calls nothing on the Switch. It leaves no report. Run it again when the other one has ended.

The lock is free as soon as the script and everything it started have ended, also after Ctrl-C, `kill -9` or a crash. There is nothing to clean up: the empty files stay, and they must not be deleted while a script runs. If an `nx-connect` hangs after its script was killed, the lock stays taken until that process ends, because it may still write to the card.

To let nobody in between the steps, hold the lock around all of them:

```bash
flock -n -E 5 ~/.local/state/iowa-console.lock bash -c '
    ./stage.sh /path/to/regress.wim gpio.wim && ./petest.sh /path/to/BCD.gpio /path/to/firmware
    ./perestore.sh gpio.wim'
```

Scripts started like this run under the lock of their caller, one after another. If the caller starts two at once, or a script is started from inside another one, a second lock (`iowa-console.lock.run`) lets only one work. The other waits up to 2 s and then ends with `BUSY`. A Python caller must pass the open file on (`pass_fds`), or its scripts are refused.

The locks do not know about `nx-connect` or `port-test.py` started by hand, copies of the scripts from before them (`check_kit.sh` finds those), or another user account.

### Reports

Every script that gets the lock writes a new `stage-`, `test-` or `restore-<UTC time>-<process>.txt` in `~/.local/state/iowa-console/` (`IOWA_REPORTS` changes the folder). Each line has its time and is saved to disk at once. Reports are never overwritten or deleted. They have:

- the checksums of the script and of `nx-connect`, and every failed `nx-connect` call, also if a retry repaired it
- `stage-`: the checksum of the image
- `test-`: the checksums of the test `BCD`, the approved list, the firmware and `port-test.py`, and the output of `port-test.py` with its results folder, which has no checksums itself
- `restore-`: the backups and what was read back from the card (see below)

The last line is `RESULT` and the state. `RESULT CAPTURED` of `petest.sh` only means that there is a log to judge, not that the test passed. If the report cannot be saved, a test goes on with a warning.

## Check the backups and read the restore report

`verify_backups.py` compares all copies with one list, in as many places as you name. A place is a folder or a file. In a folder it finds the three names, the paths of the card, and nx-connect's automatic backups (`~/.local/state/nx-connect/backups/<checksum>.bin`):

```bash
./verify_backups.py --report ~/.local/state/iowa-console /path/to/orig/SHA256SUMS /path/to/orig /path/to/second-copy
```

It exits with 0 only if every copy it found is good, every place has at least one, and each file has at least one. Links to the same file count as one copy. It cannot know whether two copies are on the same disk.

The last line of a `restore-` report is the state:

| Last line | Exit code | Meaning |
|---|---|---|
| `RESULT PASS` | 0 | All three files were read back from the card and match the known-good checksums. The named images are gone. |
| `RESULT FAILED: ...` | 1 | Something is not back, or nothing was started because a backup is damaged. The `FAILED` lines say what and why. |
| `RESULT UNPROVEN: ...` | 4 | Everything is back, but there were no known-good checksums or the report is incomplete. |
| `BUSY` on the screen, no report | 5 | Another script is running. Nothing was done. |
| `RESULT INTERRUPTED: ...` | 129, 130, 143 | Stopped by a signal (closed terminal, Ctrl-C, `kill`). Run it again. |
| no `RESULT` line | any | Killed, or the computer lost power. Run it again. |

To use the state in another script, use the exit code, or `tail -n 1 <report>`.

## Move an older copy of these scripts to the later nx-connect

Copies made before `bbfdf14` stop `unlock` after 60 s and do not know `NX_ALLOW_DIR` and `NX_LIMIT_RATE`. They work with 0.3.3, not safely with the later host. Both hosts call themselves 0.3.3, so do not go by the version number. Do not patch the old copy. Leave it as it is, for the way back, and use these scripts with its files.

Do steps 1 to 4 before the new host is installed. They need no Switch.

1. **Finish first.** No test image may be on the card and the original boot files must be back: the last `perestore.sh` ended with exit code 0.
2. **Keep the old program and the old scripts** (`old-kit` and `kit-backup` stand for your own folders):
   ```bash
   mkdir kit-backup
   cp -p "$(command -v nx-connect)" kit-backup/nx-connect-old
   cp -a old-kit kit-backup/scripts
   diff -r old-kit kit-backup/scripts && cmp "$(command -v nx-connect)" kit-backup/nx-connect-old && echo saved
   ```
3. **Collect the originals** in one new folder, as copies. An older copy may take the `BCD` and the firmware from two places: look at `ORIG_BCD=` and `r=` in its `perestore.sh`. If there is a list of checksums from when they were saved, check the originals and the new folder with it: `./verify_backups.py old-list new-folder folder-with-BCD folder-with-firmware`. Then write `SHA256SUMS` as in step 5 of the setup. The test `BCD`, test firmware and images can stay where they are: `petest.sh` and `stage.sh` now take their full paths. `petest.sh` also needs the approved firmware list, which no older copy had.
4. **Dry run:**
   ```bash
   export IOWA_ORIG=/path/to/orig
   ./check_kit.sh old-kit              # shows what is old
   ./check_kit.sh . /path/to/new/nx-connect   # must end with "Safe together."
   ./test_mock.py                      # both hosts, pretend console
   ```
5. **Install the new host**, then run `./check_kit.sh` once more. It now checks the installed program. The module on the Switch does not have to change at the same time.
6. **First real run:** one image that has passed before, with somebody near the console.

**Way back:** run `perestore.sh` of this folder first if a test was started. It works with both hosts. Then copy `kit-backup/nx-connect-old` over the installed program and run `./check_kit.sh old-kit`. Only then use the old scripts again.

## If something goes wrong

- **The connection drops:** the scripts wait for it and try again. If they give up, connect the Switch and run `perestore.sh gpio.wim` again. It can be repeated as often as needed, and only exit code 0 means that everything is proven to be back.
- **The saved originals do not match their checksums:** nothing was changed. Find a good copy with `verify_backups.py` and put it in the folder. If the checksums are lost and the card must be restored, `IOWA_MANIFEST=none ./perestore.sh gpio.wim` writes the files as they are and ends with `UNPROVEN`. If the checksums exist and do not match, do not do that.
- **`NX_ALLOW_DIR` or `NX_LIMIT_RATE` is set after an image was staged:** `perestore.sh` still tries, and gives slow transfers up to 400 s. If `nx-connect` refuses the files, only lifting the limit helps: `unset NX_ALLOW_DIR`, if you may do that, then run it again.
- **`stage.sh` says that the `BCD` does not match:** an earlier test was not cleaned up. Run `perestore.sh gpio.wim`.
- **The Switch does not come back (exit code 3):** hold POWER until it is off, turn it on, start Atmosphere from Hekate, then run `perestore.sh gpio.wim`.
- **The Switch cannot start Atmosphere:** put the card in a computer and copy the three files from `orig/` to the places in step 5.
