# Contributing to Windows on Switch V2 (`Iowa` / `T210b01`)

Thanks for helping bring bare-metal **Windows 11 ARM64** to the Nintendo Switch V2 (`HAD-001` / `T210b01`). Because firmware and kernel-mode drivers operate directly on console hardware, please follow the technical and licensing rules below before opening a pull request.

---

## Hard Technical Rules

1. **Bare-Metal Only:** Keep the boot chain strictly bare-metal (`hekate` -> `bl31.bin` -> `bl33.bin` -> `bootmgfw.efi` -> `ntoskrnl.exe`). Do not submit Linux/KVM/QEMU virtualization workarounds.
2. **Windows 11 Build Ceiling (`ARMv8.0-A`):** Target **Windows 11 23H2 ARM64 (Build 22631)** or **22H2 (Build 22621)**. `T210b01` Cortex-A57 cores lack `ARMv8.1-A` LSE atomics required by Windows 11 24H2+.
3. **Strict `Iowa` (`T210b01`) Hardware Isolation:**
   - Do **not** re-introduce `Erista` (`T210`) assumptions: `MAX77621` (`I2C5` `0x1B`), `T210` EMC/DVFS tables, or `PCC4` (`GPIO 228`) USB VBUS toggles.
   - Do **not** mix in Switch Lite (`Hoag`) panel/touch geometry (`5.5"` `68.5 x 121.8 mm`); `Iowa` uses a `6.2"` `FTM4` touch panel (`77.0 x 137.0 mm`, `I2C3` `0x49`, `PX1 = GPIO 185`).
   - Preserve `Iowa` PMIC (`MAX77620` `0x3C` + `MAX77812` `0x31`/`0x33`), 4x A57 `MPIDR 0x0..0x3` topology, `UART-A` (`0x70006000`) debug console, and hidden eMMC (`SDM4`) protection.

---

## Licensing

- Project code, drivers, tools and docs use **GPL-2.0-only**. Check each external file, including its headers and applicable directory notices, before copying or adapting it. Keep `refs/` read-only.
- Accept GPL-2.0-only, GPL-2.0-or-later (under version 2), MIT, BSD-2-Clause, BSD-3-Clause, BSD-2-Clause-Patent and ISC. Preserve copyright, license and attribution notices. Record the repository URL, exact commit, source and destination files, license, changes and date in `NOTICE.md`.
- Exclude GPL-3.0-only, GPL-3.0-or-later, Apache-2.0, MS-PL, unlicensed, proprietary or leaked code. Leave out uncertain or unlisted terms and flag them for review.
- **Firmware Package (`edk2-switch-iowa/NintendoSwitchPkg/`):** Retains its upstream **GPL-2.0** license (`edk2-switch-iowa/NintendoSwitchPkg/LICENSE`). Keep license headers intact.
- **No Proprietary Firmware or OS Binaries:** Never commit console-extracted or copyrighted blobs (`tegra210b01_xusb_firmware`, `BCM4356A3.hcd`, `bpmpfw_b01.bin`, `mtc_tbl_b01.bin`, Windows WIMs, or signed vendor drivers).

---

## Verification Before Opening a PR

Run the checks relevant to the files you touched:

### Firmware & ACPI (`edk2-switch-iowa/`)
- Build `TEGRA210_EFI.fd`, `UsbPrepare.efi`, and `bl33.bin` using the commands in [`README.md`](README.md).
- Verify the packaged `bl33.bin` image:
  ```bash
  python3 edk2-switch-iowa/NintendoSwitchPkg/Tools/make-bl33.py \
    --verify edk2-switch-iowa/out/bl33.bin \
    --map edk2-switch-iowa/edk2/Build/NintendoSwitch-AARCH64/RELEASE_GCC5/FV/FVMAIN_COMPACT.Fv.map
  ```
- If you edited ASL/ACPI tables, confirm clean disassembly with `iasl -d` on the built `Dsdt.aml`.

### Drivers (`drivers-iowa/`)
- **Linux header syntax check (C11, warnings as errors):**
  ```bash
  gcc -std=c11 -Wall -Wextra -Werror -Idrivers-iowa -fsyntax-only \
    drivers-iowa/TegraI2cSpb/TegraI2cHw.h \
    drivers-iowa/SwitchBattery/Max17050Regs.h \
    drivers-iowa/SwitchTouchFtm4/Ftm4Protocol.h \
    drivers-iowa/TegraUartSerCx/TegraUartHw.h \
    drivers-iowa/SwitchJoyConRail/JoyConNwcp.h \
    drivers-iowa/SwitchWireless/Bcm4356Proto.h \
    drivers-iowa/SwitchAudio/Alc5639Ahub.h
  ```
- **Windows WDK ARM64 build (when available):**
  ```powershell
  cd drivers-iowa
  .\build_drivers_arm64.ps1 -Configuration Release -OutputDir .\out\ARM64
  ```

### Provisioning Scripts (`tools/`)
- Run `tools/test_all.sh` for everything below at once, except the firmware build. It takes one to two minutes and names what it had to skip.
- Run `tools/test_media_preflight.sh` with wimlib installed to check supported and rejected images using synthetic WIMs without a target disk.
- Run `tools/test_usb_clocks.sh` with GCC to check the Iowa USB clock, reset and port power code without hardware access.
- Run the command at the top of `tools/test_touch.c` to check touch event decoding and HID reports, and those at the top of `tools/test_touch_driver.c`, `tools/test_battery_driver.c`, `tools/test_joycon_driver.c` and `tools/test_uart_driver.c` to run these whole drivers on a pretend Windows (`tools/host-wdk/`): lost events, failed reads, a Joy-Con pulled off, sleep.
- Run `tools/test_rotated_blt.sh` with GCC to check overlapping UEFI framebuffer moves in both rotations.
- Run `python3 tools/winpe/console/test_mock.py` to check the scripts that stage and restore console tests ([README](tools/winpe/console/README.md)) against a pretend console. It takes one to two minutes.
- Run `python3 tools/winpe/test_dry_run.py` after a commit that touches the test images: it builds them in clean checkouts and takes them through copying, a pretend run, `check_log.py` and the restore. It needs the build tools in `IOWA_WDK`, Python 3.11 and about 20 seconds on 20 processors, but no Windows files, signing key, firmware or console.

---

## Pull Request Guidelines

1. Branch from `main` and keep each PR focused on a single subsystem or fix.
2. In your PR description, clearly state your **verification level**:
   - Build-only (Linux cross-build / header check)
   - Windows WDK ARM64 compiled & catalog-signed
   - Hardware-tested on `HAD-001` (`Iowa`) — attach 1.8V `UART-A` (`115200 8N1`) or WinDbg logs when possible.
3. Update the relevant `SPEC.md` or audit doc if you change hardware register addresses, ACPI `_HID`s, or GPIO mappings.

---

## High-Priority Areas

- Compiling, fixing WDK ARM64 SAL/header warnings, and test-signing all 10 drivers in `SwitchIowaDrivers.sln` on Windows.
- Capturing first `HAD-001` bare-metal boot logs over `UART-A` (UEFI Shell `memmap`, `winload.efi`, and WinDbg `kd`).
- Porting `SwitchWifiNet` from the `SDM3` SDIO scaffold to retail `T210b01` `AFI` PCIe0 (`0x01003000`, `MAX77620` `LDO1 = 1.0V`, `PH0 = RF_DISABLE`) with a matching `Dsdt.asl` PCIe root complex node.
