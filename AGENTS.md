# AGENTS.md — Windows 11 ARM64 on Nintendo Switch V2 (`Iowa` / `T210b01`)

> Agent handoff guide for bare-metal **Windows 11 on ARM64** bring-up on Nintendo Switch V2 (`HAD-001`, mainboard `HAD-CPU-10`, Switchroot codename **Iowa**). Read this file first before modifying firmware, ACPI tables, drivers, or provisioning scripts.

---

## 1. Project Mission & Strict Constraints

- **Target Hardware:** Nintendo Switch V2 (`HAD-001` / `HAD-CPU-10` / **Iowa**), powered by **NVIDIA Tegra X1+ (`T210b01` "Mariko", 16nm TSMC)** with **4 GiB LPDDR4X** (`0x80000000`–`0x17FFFFFFF`). `Fusée Gelée` RCM is patched in hardware; bare-metal entry assumes a modchip glitching into `hekate`.
- **Hard Rule 1 — No Virtualization:** Boot path is strictly bare-metal:
  `hekate` → EL3 TF-A `bl31.bin` → EDK2 `bl33.bin` (UEFI + ACPI 6.x) → `bootmgfw.efi` → `winload.efi` → `ntoskrnl.exe`.
  **Never** propose Linux + KVM + QEMU virtualization.
- **Hard Rule 2 — OS Build Ceiling (`ARMv8.0-A`):** Target **Windows 11 23H2 ARM64 (Build 22631)** or **22H2 (Build 22621)** only. **Windows 11 24H2+ (Build 26100+)** is strictly incompatible because its kernel requires `ARMv8.1-A` LSE atomics (`CAS`/`LDADD`) absent on Cortex-A57 (`ARMv8.0-A`).
- **Hard Rule 3 — Strict `Iowa` (`T210b01`) vs. `Erista` (`T210`) / `Lite` (`Hoag`) Isolation:**
  - **Never** apply `T210` (*Erista*) DVFS/EMC tables, `I2C5` `0x1B` (`MAX77621`) probes, or `PCC4` (`GPIO 228`) USB VBUS toggles to `Iowa`.
  - **PMIC (`I2C5` @ `0x7000D000`):** `MAX77620HEWJ` (`0x3C`, `SD0 = 1.05V`, `SD2 = 1.325V`) + `MAX77812EWB` multi-phase buck (`0x31` Phase-31 or `0x33` Phase-211).
  - **CPU Topology:** 4× Cortex-A57 only (`MPIDR` `0x0..0x3`, `CNTFRQ_EL0 = 19200000`, `CNTVOFF_EL2 = 0`; no A53 cluster, no `0x100..0x103`).
  - **Panel & Touch:** `720×1280` linear GOP framebuffer (`0xF5A00000`, rotated to `1280×720` in UEFI console via `-D SWITCH_FB_ROTATE=2`); **`6.2"`** STMicroelectronics `FTM4` (`I2C3` `0x49`, `PX1 = GPIO 185`, `77.0 × 137.0 mm`) — **never** Lite's `5.5"` (`68.5 × 121.8 mm`) descriptor.
  - **Battery & Audio:** `4310 mAh` / `~16.0 Wh` (`HAC-003`) cell via `MAX17050` (`I2C1` `0x36`); `ALC5639` (`I2C1` `0x1C`, `PZ4 = GPIO 204` 400 ms settle, `PV6 = GPIO 174` jack detect, `MmWriteCombined` WaveRT DMA).
  - **Serial & Wireless:** `UART-A` (`0x70006000`, `115200 8N1`) is the Cluster C debug console (`UART-B`/`C` are Joy-Con rails; `UART-D` is BT HCI). Retail `BCM4356A3` connects Bluetooth over `UART-D` (`PH4`/`PH3`/`PH5`) and Wi-Fi over **`AFI` PCIe0** (`0x01003000`, `MAX77620` `LDO1 = 1.05V`, shared with USB; the Lite's 1.0 V would keep USB off; `PH0 = RF_DISABLE`). `SDM3` (`0x700B0400`) in `Dsdt.asl` is only for the `SwitchWifiNet` scaffold.
- **Hard Rule 4 — License Hygiene & Proprietary Blobs:**
  - Project-owned drivers, tools and documentation are GPL-2.0-only. Keep `refs/` read-only. Check each file against [the import rules](CONTRIBUTING.md#licensing) before adapting external code. Preserve notices and record the source repository, commit and files in `NOTICE.md`.
  - **Never** commit proprietary firmware binaries (`tegra210b01_xusb_firmware`, `BCM4356A3.hcd`, `bpmpfw_b01.bin`, `mtc_tbl_b01.bin`).
- **Hard Rule 5 — SD card:** no firmware goes on the Switch unless that exact file has passed `tools/winpe/console/check_sd_protection.py`. One exception, only to restore the original `bl33.bin` (SHA-256 `2d4b7ef9...41b2`), never to start a Windows test: `tools/winpe/console/README.md`. The user's games and saves are on the card. By default `SDM1` is hidden from Windows and UEFI refuses to write; only `-D SWITCH_UNPROTECTED_SD=TRUE` plus `make-bl33.py --unprotected-sd` turns that off (`=1` does not), for Windows on a card of its own. Never do that for a test. What it does not cover: `tools/winpe/console/README.md`.

---

## 2. Workspace Directory Map & Code Graph

### Finding code with graphify (`./graphify-out/`)

- "Where is it" and "who calls it": `graphify explain <name>` and `graphify affected <name> --depth 1` (if it says ambiguous: `<file>::<name>`). Then open the file for the real lines.
- **An empty or short answer proves nothing.** Direct calls in `drivers-iowa/` are complete, but about 6 % of those in the firmware are missing, and callbacks that are handed to Windows or UEFI by name are not shown at all. Use `grep` before you change or remove a function.
- After your own code changes run `graphify update .` (no model). A timer on the user's laptop also does it every day at 05:00 and never commits: put changed `graphify-out/` files into your next normal commit, after checking them for private paths such as the home folder. `.graphifyignore` lists what is left out.

### Repository Layout

| Path | Role & Status | Key Contents |
|---|---|---|
| [`edk2-switch-iowa/`](edk2-switch-iowa/) | Working `Iowa` firmware tree (`edk2-stable202402` + TF-A) | `NintendoSwitchPkg/NintendoSwitch.dsc`, `.fdf`, `AcpiTables/`, `Include/Device/MemoryMap.h`, `atf/` |
| [`edk2-switch-iowa/out/`](edk2-switch-iowa/out/) | Compiled & statically verified firmware outputs | `bl31.bin` (`53,851` B, sha256 `48adc4b8...d74a7`), `bl33.bin` (`1,048,576` B), `TEGRA210_EFI.fd` (`1,044,480` B), `UsbPrepare.efi` (`36,864` B; the checksums change with the code and the build folder), `hekate_ipl_iowa.ini` (`844` B) |
| [`drivers-iowa/`](drivers-iowa/) | GPL-2.0-only WDK driver templates + build scripts | `SwitchIowaDrivers.sln` (10 `.vcxproj` projects), `build_drivers_arm64.ps1`, `inject_drivers_offline.ps1`, `README.md`, `LICENSE` |
| [`tools/`](tools/) | Offline Windows 11 23H2 ARM64 media provisioning | `prepare_win11_23h2_iowa.sh` (Linux), `prepare_win11_23h2_iowa.ps1` (Windows Admin) |
| [`refs/`](refs/) | Read-only upstream references (**do not modify**) | `winx`, `windows-switch`, `hekate`, `hayato41200-Windows-for-Switch-Drivers`, `steck0714-Windows-for-Switch-Drivers` |
| [`.agent/skills/`](.agent/skills/) | Workspace hardware/porting rules for AI agents | `tegra-t210b01-hardware-reference/SKILL.md`, `woa-edk2-acpi-porting/SKILL.md`, `deep-repo-auditor/SKILL.md` |

### Drivers in `drivers-iowa/` (`SwitchIowaDrivers.sln`)

| Driver Project | Framework | Hardware Target (`Iowa`) | Verified ACPI Binding (`Dsdt.aml`) |
|---|---|---|---|
| `TegraI2cSpb` | KMDF 1.15 + `SpbCx` | `I2C1` (`0x7000C000`), `I2C3` (`0x7000C500`), `I2C5` (`0x7000D000`) | `ACPI\IOWA0201` / `ACPI\SWOA0201` |
| `TegraGpio` | KMDF 1.15 + `GpioClx` | GPIO controller (`0x6000D000`), 13 allowed pins, refuses the rest ([SPEC](drivers-iowa/TegraGpio/SPEC.md)) | `ACPI\IOWA0101` (`GPI0`) |
| `SwitchBattery` | KMDF 1.15 + `battc.sys` | `MAX17050` fuel gauge (`I2C1` `0x36`, 4310 mAh) | `ACPI\IOWA0301` / `ACPI\SWOA0301` |
| `SwitchFan` | KMDF 1.15 | `TMP451` (`I2C1` `0x4C`) and `PWM1`; only measures unless built with `SWITCH_FAN_DUTY` ([SPEC](drivers-iowa/SwitchFan/SPEC.md)) | `ACPI\IOWA0401` (`FAN0`) |
| `SwitchTouchFtm4` | KMDF 1.15 + `VHF` | `FTM4` multitouch (`I2C3` `0x49`, polled every 10 ms, 6.2") | `ACPI\IOWA0501` / `ACPI\SWOA0501` |
| `TegraUartSerCx` | KMDF 1.15 + `SerCx2` | `UART-B` (`0x70006040`), `UART-C` (`0x70006200`), `UART-D` (`0x70006300`) | `ACPI\IOWA0100` (`UAR2`..`UAR4`; not `NVDA0100`, which is also `UAR1`, the debug console) |
| `SwitchJoyConRail` | KMDF 1.15 + `VHF` | `NWCP` rails (`JCNL` `UAR3` + `PE6`/`PCC3`, `JCNR` `UAR2` + `PH6`/`PK3`, shared `PA5`) | `ACPI\IOWA0A01` (`JCNL`), `ACPI\IOWA0A02` (`JCNR`) |
| `SwitchBtHci` | KMDF 1.15 + `SerialHCI` | `BCM4356A3` BT on `\_SB.UAR4` (`PH4`/`PH3`/`PH5`) | `ACPI\IOWA0B01` / `ACPI\SWOA0B01` (`BTH0`) |
| `SwitchWifiNet` | KMDF 1.31 + `NetAdapterCx 2.0` | `SDMMC3` (`0x700B0400`, `PH0`..`PH2`) SDIO scaffold, wrong bus: see task 4 in section 4 | `ACPI\IOWA0D03` (`SDM3`) |
| `SwitchAudio` | WDM + `PortCls` (`WaveRT`) | `AHUB` (`0x702D0000`) + `ADMA` (`0x702E2000`) + `ALC5639` (`I2C1` `0x1C`); silent unless built with `SWITCH_AUDIO_SPEAKER` ([SPEC](drivers-iowa/SwitchAudio/SPEC.md)) | `ACPI\IOWA0C01` / `ACPI\SWOA0C01` (`AUD0`) |

---

## 3. Exact Build, Packaging & Verification Commands

### Linux Host (Fedora / Arch / Ubuntu)

1. **Install cross-build toolchain packages:**
   - **Fedora:** `sudo dnf install gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu acpica-tools nasm dtc gcc-c++ libuuid-devel python3`
   - **Arch:** `sudo pacman -S aarch64-linux-gnu-gcc aarch64-linux-gnu-binutils acpica nasm dtc gcc util-linux python`
   - **Ubuntu/Debian:** `sudo apt install gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu acpica-tools nasm device-tree-compiler g++ uuid-dev python3`

2. **Build EDK2 `BaseTools` (first time or after clean):**
   ```bash
   make -C edk2-switch-iowa/edk2/BaseTools BUILD_CFLAGS="-std=gnu17 -Wno-error"
   ```

3. **Build EL3 TF-A `bl31.bin`:**
   ```bash
   python3 edk2-switch-iowa/NintendoSwitchPkg/Tools/build-t214-atf.py \
     edk2-switch-iowa/atf edk2-switch-iowa/out \
     --cross-prefix aarch64-linux-gnu-
   ```

4. **Build EDK2 `TEGRA210_EFI.fd`, `UsbPrepare.efi`, and package/verify `bl33.bin`:**
   ```bash
   cd edk2-switch-iowa
   export WORKSPACE="$PWD/edk2"
   export PACKAGES_PATH="$PWD/edk2:$PWD"
   export GCC5_AARCH64_PREFIX=aarch64-linux-gnu-
   source edk2/edksetup.sh BaseTools

   build -n "$(nproc)" -a AARCH64 -p NintendoSwitchPkg/NintendoSwitch.dsc \
     -t GCC5 -b RELEASE \
     -D SWITCH_BOARD_MARIKO=TRUE -D SWITCH_HEKATE=TRUE \
     -D SWITCH_BIGFD=TRUE -D SWITCH_FB_ROTATE=2

   build -n "$(nproc)" -a AARCH64 -p NintendoSwitchPkg/NintendoSwitch.dsc \
     -t GCC5 -b RELEASE \
     -D SWITCH_BOARD_MARIKO=TRUE -D SWITCH_HEKATE=TRUE \
     -D SWITCH_BIGFD=TRUE -D SWITCH_FB_ROTATE=2 \
     -m NintendoSwitchPkg/Drivers/UsbPowerAuditDxe/LiteUsbPrepare.inf

   cp edk2/Build/NintendoSwitch-AARCH64/RELEASE_GCC5/FV/TEGRA210_EFI.fd out/TEGRA210_EFI.fd
   cp edk2/Build/NintendoSwitch-AARCH64/RELEASE_GCC5/AARCH64/UsbPrepare.efi out/UsbPrepare.efi

   python3 NintendoSwitchPkg/Tools/make-bl33.py \
     --fd out/TEGRA210_EFI.fd \
     --map edk2/Build/NintendoSwitch-AARCH64/RELEASE_GCC5/FV/FVMAIN_COMPACT.Fv.map \
     -o out/bl33.bin

   python3 NintendoSwitchPkg/Tools/make-bl33.py \
     --verify out/bl33.bin \
     --map edk2/Build/NintendoSwitch-AARCH64/RELEASE_GCC5/FV/FVMAIN_COMPACT.Fv.map
   ```

5. **Disassemble compiled `Dsdt.aml` via ACPICA:**
   ```bash
   mkdir -p /tmp/iowa_acpi_check
   iasl -d -p /tmp/iowa_acpi_check/Dsdt \
     edk2-switch-iowa/edk2/Build/NintendoSwitch-AARCH64/RELEASE_GCC5/AARCH64/NintendoSwitchPkg/AcpiTables/AcpiTables/OUTPUT/Dsdt/Dsdt.aml
   ```

6. **Compile-check all 9 driver headers on Linux (`C11`):**
   ```bash
   gcc -std=c11 -Wall -Wextra -Werror -Idrivers-iowa -fsyntax-only \
     drivers-iowa/TegraI2cSpb/TegraI2cHw.h \
     drivers-iowa/TegraGpio/TegraGpioHw.h \
     drivers-iowa/SwitchBattery/Max17050Regs.h \
     drivers-iowa/SwitchTouchFtm4/Ftm4Protocol.h \
     drivers-iowa/SwitchFan/FanControl.h \
     drivers-iowa/TegraUartSerCx/TegraUartHw.h \
     drivers-iowa/SwitchJoyConRail/JoyConNwcp.h \
     drivers-iowa/SwitchWireless/Bcm4356Proto.h \
     drivers-iowa/SwitchAudio/Alc5639Ahub.h
   ```

7. **Dry-run / provision Windows 11 23H2 ARM64 media on Linux (`wimlib-imagex`, `parted`, `mkfs.fat`, `mkntfs`, `hivexregedit`):**
   ```bash
   ./tools/prepare_win11_23h2_iowa.sh \
     --disk /dev/sdX \
     --image /path/to/install.wim \
     --firmware-out ./edk2-switch-iowa/out \
     --media usb \
     --dry-run
   ```

### Windows 10/11 WDK Host (Visual Studio 2022 + Windows 11 WDK ARM64)

Run from an Administrator Developer PowerShell prompt inside the repo:

```powershell
# 1. Compile all 10 ARM64 drivers (.sys), generate 10_VB_ARM64 catalogs (.cat), and test-sign
cd drivers-iowa
.\build_drivers_arm64.ps1 -Configuration Release -OutputDir .\out\ARM64

# 2. Deploy Windows 11 23H2 ARM64 (Build 22631) to target USB-C SSD / microSD + offline BCD/SYSTEM tuning
cd ..
.\tools\prepare_win11_23h2_iowa.ps1 `
  -DiskNumber <N> `
  -ImagePath D:\sources\install.wim `
  -FirmwareOutDir .\edk2-switch-iowa\out `
  -DriverDir .\drivers-iowa\out\ARM64 `
  -TargetMedia USB

# 3. Or inject/refresh drivers + optional console-extracted BT HCD firmware on an already-mounted volume
cd drivers-iowa
.\inject_drivers_offline.ps1 `
  -WindowsRoot W:\ `
  -DriverDir .\out\ARM64 `
  -EspRoot S:\ `
  -BcmFirmwareHcd path\to\BCM4356A3.hcd
```

### SD Card / `hekate` Deployment

Stage these exact paths on the microSD card (from [`edk2-switch-iowa/out/hekate_ipl_iowa.ini`](edk2-switch-iowa/out/hekate_ipl_iowa.ini)):
- `sdmc:/bootloader/hekate_ipl.ini` *(append the stanza below)*
- `sdmc:/bootloader/sys/l4t/bpmpfw_b01.bin` *(from standard Switchroot/Hekate L4T sys pack)*
- `sdmc:/bootloader/sys/l4t/mtc_tbl_b01.bin` *(from standard Switchroot/Hekate L4T sys pack)*
- `sdmc:/switchroot/winx-iowa/bl31.bin` *(copy from `edk2-switch-iowa/out/bl31.bin`)*
- `sdmc:/switchroot/winx-iowa/bl33.bin` *(copy from `edk2-switch-iowa/out/bl33.bin`)*
- `sdmc:/EFI/BOOT/BOOTAA64.EFI` *(Windows Boot Manager / UEFI Shell on FAT32 ESP)*

`hekate` boot stanza (`uart_port=1` enables **`UART-A` at `0x70006000`**, `115200 8N1`):

```ini
[Windows 11 ARM64 UEFI (Iowa / T210b01 - UART-A)]
l4t=1
boot_prefixes=switchroot/winx-iowa/
id=W11IOWA
ram_oc=1600000
uart_port=1
sld_type=1
```

---

## 4. Current Status & Immediate Next Milestones (Handoff State)

### Completed & Verified on Linux Host
- **Milestone 1 (`T210b01` EDK2 / BL31):** Decoupled `SWITCH_SOC_T210B01` from `Lite`, configured `MAX77620` + `MAX77812` power/reset support, fixed MPIDR `0x0..0x3` and `CNTVOFF_EL2` zeroing, switched serial console & `DBG2` to `UART-A` (`0x70006000`), and built verified `bl31.bin` + `bl33.bin`.
- **Milestones 2 & 3 (ACPI / GOP / XUSB / Media Scripts):** Hardened `MADT`, `GTDT`, `FADT`, `DBG2`, `PPTT`, and `DSDT` (`SDM1` microSD and `SDM4` eMMC hidden, `XHC0` `XSTA` Falcon safety gate, `PWRB` `_DEP { I2C5 }`); verified `720×1280` linear GOP (`0xF5A00000`) handoff; built `UsbPrepare.efi`; authored `tools/prepare_win11_23h2_iowa.{sh,ps1}`.
- **Milestones 4A & 4B (Drivers & WDK Pipeline):** Audited GPL-2.0 references (`./refs/` untouched); scaffolded all 8 driver modules + specs under `drivers-iowa/`, enabled `UAR2..UAR4`, `SDM3`, `JCNL`, `JCNR`, `BTH0`, and `AUD0` in `Dsdt.asl` / `SwitchExtensions.asl`, rebuilt & verified `bl33.bin` (`iasl -d` confirmed), generated `SwitchIowaDrivers.sln` + 8 `.vcxproj` files + `.ps1` build/injection scripts, and passed `gcc -std=c11 -Wall -Wextra -Werror` tests on all 7 headers + XML/SLN checks.

### Immediate Next Tasks (Windows WDK Laptop & Console Hardware)
1. **Compile & Test-Sign Drivers on Windows 10/11 WDK:** Run `drivers-iowa\build_drivers_arm64.ps1`, fix any MSVC/WDK ARM64 SAL or header compatibility issues across the 10 `.sys` targets. On Linux `drivers-iowa/build_drivers_linux.sh` builds and test-signs all 10 including their `.cat`, `tools/test_drivers.c` checks the hardware-independent parts, and `tools/test_touch_driver.c`, `tools/test_battery_driver.c`, `tools/test_joycon_driver.c`, `tools/test_uart_driver.c`, `tools/test_bt_driver.c` and `tools/test_audio_driver.c` run those six driver files unchanged on a pretend Windows (`tools/host-wdk/`, `tools/host-portcls/`), with sleep and failed reads. `tools/test_all.sh` runs every offline check. `TegraI2cSpb`, `SwitchTouchFtm4`, `SwitchBattery` (99.96 % at 4185 mV while Horizon showed 100 %), `SwitchFan`, `TegraGpio` and `TegraUartSerCx` have run on `HAD-001` (WinPE, `drvload`). On 2026-12-31 `SwitchAudio` started silently (run 4, playback untested; its topology filter, position, pause and clean-up of 1 January 2027 have not run there), and `SwitchJoyConRail` got input reports from both Joy-Cons (run 6; needs firmware from `ffbb206` or later; button mapping untested, a test for it is ready: `make_regression.py --buttons`, its `SPEC.md`). `SwitchBtHci` and `SwitchWifiNet` (no radio code) have only been compiled, and no driver has run in an installed Windows. `SwitchAudio` stays silent by default and needs firmware built with `-D SWITCH_LITE_AUDIO=1`. No further run is approved (`tools/winpe/console/NEXT_SESSION.md`). `JCNL`/`JCNR`, `BTH0` and `AUD0` need `TegraGpio`. `SwitchJoyConRail` switches its 5 V itself; `SwitchBtHci` switches its chip on itself, and its 32 kHz clock was already on when read (`SwitchWireless/SPEC.md`). Running `SwitchJoyConRail` on the console switches real 5 V and needs the user's approval first. Keep the WDK/SDK files outside the repository.
2. **Deploy Windows 11 23H2 ARM64 (Build 22631) Media:** Not possible yet. Plan with testable steps: `tools/WINDOWS_INSTALL.md` (first a microSD of its own with the Lite's `nvtsdhc` driver, later USB, which UEFI on Iowa reads only with `-D SWITCH_USB_DRIVES=TRUE`, never run). Then provision microSD or USB-C SSD via `prepare_win11_23h2_iowa.ps1` + `inject_drivers_offline.ps1`, stage `bl31.bin`/`bl33.bin`/`hekate_ipl_iowa.ini`, and (if using `XHC0` USB3 host) supply user-extracted `tegra210b01_xusb_firmware` (version `0x51`) for `UsbPrepare.efi` and optional `BCM4356A3.hcd`.
3. **First Hardware Boot & Serial Telemetry (`Iowa` `HAD-001`):** Connect a 1.8V UART adapter to the Cluster C `UART-A` (`0x70006000`) pads, boot via `hekate`, and capture UEFI Shell (`memmap`), `winload.efi`, and WinDbg (`kd`) logs to validate 4-core bring-up, `BasicDisplay.sys`, `sdbus.sys`/`USBXHCI.SYS`, and PnP driver attach.
4. **Wi-Fi:** use the Switch Lite's PCIe driver in the firmware tree (GPL, stays there; `build_drivers_linux.sh switchwifi`) and the firmware flag `-D SWITCH_WIFI_IOWA=TRUE` (off by default). The firmware part worked on the console on 2026-12-31 (PCIe link up, chip ID read, device visible to Windows, USB still starts). The driver needs an installed Windows and two Broadcom files from the user. Plan and licences: [SPEC](drivers-iowa/SwitchWireless/SPEC.md).

---

## 5. Consolidated `T210b01` (`Iowa`) Hardware, ACPI & Bring-Up Traps

*(Distilled from the removed milestone audit & research dossiers; `CLAUDE.md` and `.cursorrules` symlink here.)*

### PMIC, Clocks & UEFI Memory Map
- **`MAX77812EWB` (`I2C5` `0x31` vs `0x33`):** Selected by `FUSE_RESERVED_ODM28_B01 & 1` (`0` = `0x31` Phase-31: 3-phase `M1` GPU + 1-phase `M4` CPU; `1` = `0x33` Phase-211: 2-phase `M1` + `M3` DRAM + `M4` CPU) or probed safely via `M4_VOUT` (`0x26`). Registers: `EN_CTRL = 0x06`, `M1_VOUT = 0x23`, `M3_VOUT = 0x25`, `M4_VOUT = 0x26`; voltage = `250 + reg * 5` mV.
- **`MAX77620HEWJ` (`I2C5` `0x3C`):** `SD0_VOLT_MASK = 0x7F` (not Erista `0x3F`), `SD0 = 1.05V`, `SD2 = 1.325V` (`SD_CFG1_FSRADE_SD_ENABLE`), `LDO2` (`1.8V`/`3.3V`) for `SDMMC1` I/O, `LDO6` (`2.9V`) for `FTM4` touch; no `Hoag` `LDO8` `I2C1` pad quirk.
- **`MemoryMap.h` Carveouts (4 GiB `0x80000000`–`0x17FFFFFFF`):** Always mark permanent carveouts `EfiReservedMemoryType` (never `EfiMaxMemoryType`): `0xA0000000` (1 MiB MTC), `0xA9FB0000` (320 KiB BPMP/BL33 env), `0xF5A00000`–`0xF69FFFFF` (16 MiB `hekate` FBs, `WRITE_THROUGH`), `0xFFE00000` (1 MiB BPMP mailbox, `Device`). Keep the Bank 0 cutoff at `0xFE000000` to stay clear of `NVDEC/TSEC` (`0xFE600000`) and `TZDRAM` (`0xFFF00000`); Bank 1 currently maps `0x100000000`–`0x16FFFFFFF` (top 256 MiB unmapped).
- **Early Boot / Toolchain Caveats:** On `T210b01`, BPMP DRAM training can still be finishing briefly after `hekate` handoff (keep a delay guard in mind if early SEC hangs occur). Keep `DXE_RUNTIME_DRIVER` bound to `BaseSerialPortLibNull` to prevent physical UART writes after `SetVirtualAddressMap()`. Stay on `edk2-stable202402` (Python 3.12+ breaks older `edk2-stable202102` `BaseTools`).

### ACPI 6.x, Display & XUSB Handoff
- **Core Tables:** `MADT` GIC-400 (`GICD 0x50041000`, `GICC 0x50042000`, `GICH 0x50044000`, `GICV 0x50046000`, VGIC `25`, PMU `176..179`); `GTDT` system-register timers (`0xFFFFFFFFFFFFFFFF`, PPIs Sec EL1 `29`, NS EL1 `30`, Virt `27`, NS EL2 `26`, level active-low flags `0x2`); `FADT` `HW_REDUCED_ACPI` + `LOW_POWER_S0_IDLE` + `ARM_PSCI_COMPLIANT` (`SMC`); `DBG2` GAS `Bit Width = 32`, `Access Width = 3` (`DWord`), subtype `0x0005`, `UART-A` (`0x70006000`, `\_SB.UAR1`). GIC `GICD_IGROUPRn` must route SPIs/PPIs to Group 1 (Non-Secure) before EL1.
- **Display & Graphics:** `SimpleFbDxe` Mode `0` is `1280×720` `PixelBltOnly` (UEFI console), Mode `1` is `720×1280` `BGRA` linear at `0xF5A00000` (`0x384000` B); `HookedStartImage()` auto-switches to Mode `1` before `bootmgfw.efi`/`winload.efi`. No ARM64 WDDM driver exists for `GM20B` Maxwell (ARM32 Tegra 3/4 RT drivers cannot load); post-`BasicDisplay.sys` target is a custom KMDOD (`DC_A 0x54200000` + `DSI_A 0x54300000` + PWM backlight).
- **Mariko `XUSB` (`0x70090000`):** `_CRS` covers xHCI (`0x70090000/0x8000`), FPCI (`0x70098000/0x1000`), IPFS (`0x70099000/0x1000`), SPIs `39`/`40`/`49`, `_CCA = 0`. Requires `tegra210b01_xusb_firmware` header version `0x51` (`(ReadLe32(Data + 72) >> 24) == 0x51`, **not** Erista `0x50`); `B01` USB3 `pcie-5` shares UPHY/PLLE with `pcie-0`. `UsbPrepare.efi` allocates `<= 4 GiB` `EfiReservedMemoryType`; BL33 (`PrepareWindowsDevice.c`) runs it from `\SwitchWOA\Usb\` on any FAT volume and patches `XHC0.XSTA` from `0x10` to `0x0F` on success. Hekate hands over with `MAX77620` `LDO1` off (`0x25 = 0x0A`; write `0xCA` for 1.05 V or UPHY calibration times out) and `UTMIPLL` in IDDQ (`0x6000652C |= 3`; clear it or the PLL never locks). Verified in WinPE on `HAD-001`: `USB\ROOT_HUB30` with `USBHUB3`, code 0. Port power (`t214/iowa-vbus.h`): `PX3` enables the 5.3 V rail, `PK5` VCONN, `BM92T36` `CONFIG1` 15:14 = 0 lets its switches close, and `BQ24193` must be in boost mode or it charges from this rail. It is set once per boot, for a sink partner without VBUS only; a later unplug or plug needs a Windows driver, and until a restart (Hekate re-enables charging) the console does not charge. Not tested with a real device yet.

### Peripheral, Bus & OS Constraints
- **GPIO / I2C (`GPI0` `0x6000D000`):** 8 banks × 4 ports × 8 pins = 256 GPIOs (`GPIO = port * 8 + pin`, `GSIV = SPI + 32`), requiring 8 separate per-bank GIC SPIs (`0x40..0x9D`) for `GpioClx`. `I2C1` (`0x7000C000`) hosts `BM92T36` (`0x18`), `ALC5639` (`0x1C`), `MAX17050` (`0x36`, `DevName 0x21 = 0x00AC`, `RSENSE 5 mΩ × CGAIN 2 = 10 mΩ`), `BQ24193` (`0x6B`).
- **SpbCx / driver traps (seen in WinPE on `HAD-001`):** call `SpbControllerSetTargetAttributes` after `SpbDeviceInitialize` (before it, it silently does nothing and the first transfer bugchecks); do not connect the I2C interrupt while transfers are polled (interrupt storm); wait 20 us after a transfer before leaving packet mode, or the stop signal is cut short and a transfer right after it gets no answer (`tools/test_drivers.c` simulates this, faults at every byte and a stuck bus, so run it after any change to `TegraI2cXfer.h`); drivers linked with lld need `NOT_PAGED` section flags or fail with code 39 / `C0000018`. `TegraI2cSpb`, `SwitchTouchFtm4` and the VHF touch screen start with code 0 (`SM_DIGITIZER = 0xC1`) and typing with a finger on the on-screen keyboard works. With `testsigning on`, `drvload` accepted the signed `TegraI2cSpb` catalog before the test certificate was trusted. WinPE has no `MsHidKmdf.inf` and `drvload` refuses an INF without a `.cat`, so `tools/winpe/touch-keys.c` binds the drivers by hand there and shows an on-screen keyboard. `tools/winpe/crash-log.c` (built by `build_drivers_linux.sh IowaCrashLog`) and `log.c` put test output, the crash code and the drivers on the crash stack into the RAM log of the unattended-test firmware. The output part works on the console; the crash part has not been needed yet. `IowaSensorLog` is the same driver plus `sensor-log.h`: it logs the `TMP451` temperature every 2 s without a firmware change, and puts the sensor's settings back from 174 s on, with repeated tries. Do not load it together with `TegraI2cSpb`: both would drive `I2C1`. As a system-start service in the image it begins before `startnet.cmd` (on the console 53.7 s after the reset). `tools/winpe/make_regression.py` builds and checks two test images of the current commit: `regress.wim` (battery and touch, `regression.cmd`) and `heat.wim` (temperature, `temperature.cmd`); `tools/winpe/check_log.py` judges the `log.txt` they leave (its `--self-check` uses cleaned logs from the console in `tools/winpe/testdata/`). Both images of `f1ee144` passed every check on the console on 2026-12-28, unattended; no transfer failed, so the retry code has only run in simulation. Later images also log `pnputil /enum-drivers`, and the checker compares the installed `DriverVer` with the image's; `regress.wim` of `b5fc6a2` passed that and every other check on 2026-12-29. `tools/winpe/console/` holds the scripts that put such an image on the card, run it and restore the card, with their setup and a mock test (`test_mock.py`, no console needed). Only one of them runs at a time (another ends with exit code 5, `BUSY`). They refuse to start if the saved original boot files do not match their checksums. `petest.sh` also refuses firmware that does not pass `check_sd_protection.py` (Hard Rule 5). `petest.sh` also needs a list of approved firmware checksums (`IOWA_FIRMWARE_MANIFEST`). On 31 Dec 2026 the user let the coordinating agent approve test firmware and an agent write the list: only for an approved run, for the exact files it names, with the approver named in it, and never by changing an older list. Without that approval, do not write one. The user's own approval is still needed for anything that writes to the eMMC or `BOOT0`/`BOOT1`, or changes fuses, `PRODINFO`, keys, regulator voltages, charger or battery limits, clocks above stock, fan or heat protection, or Atmosphère or Hekate files. Games and saves are never touched. Each leaves a report with checksums of what it used; the last line of a restore's must be `RESULT PASS`. `tools/winpe/test_dry_run.py` builds both images in clean checkouts and takes them through the console scripts with made-up inputs. `build_drivers_linux.sh` is reproducible (but refuses a shallow clone, where the version would be too low): `DriverVer` and all timestamps come from the last commit in `drivers-iowa/`, so a rebuilt image of the same commit has the same `<image>.txt` with the file hashes. WinPE has no `findstr.exe` and no `certutil.exe`, and `ping` does not wait until its network is up: use `log wait <seconds>`. In an idle WinPE the SoC stayed between 36.1 and 37.5 C in both tests (`SwitchFan/SPEC.md`).
- **More driver traps (from the docs and the compiler, not yet seen on hardware):** `battc.sys` completes IRPs itself, so pass them on from a WDM preprocess callback, not a WDF queue; with `BATTERY_CLASS_MINOR_VERSION_1` it also needs `Fdo` in the miniport info, or its first work item stops Windows with `0x50` at `0xFFFFFFFFFFFFFFD0`; a failed fuel gauge read must return an error, never 0 % (Windows would shut down); `SerCx2` wants exactly one Ready call per enabled notification; UART registers hang the CPU while the clock is gated (Hekate gates `UART-B`/`UART-C` and never enables `UART-D`); passive-level WDF timers must have period 0; serial reads need `IOCTL_SERIAL_SET_TIMEOUTS` to return short answers; `BTHX` IOCTLs are internal, `METHOD_NEITHER`; `NetAdapterCx 2.0` needs KMDF 1.31.
- **GPIO:** `PA5` feeds the fan as well as both Joy-Con rails, so never drive it low. The fan does not run by default: `-D SWITCH_FAN_DUTY=102` starts it in the firmware and adds an 85 C shutdown. On 2026-12-31 it turned at about 6,600 RPM and the driver stopped it at 34 C, as intended; the shutdown has never triggered there. `Include/Device/PinMux.h`: the second half of the pin table is commented out, so a line there does nothing (this kept the left Joy-Con port off up to run 5; `UART4_*`, `PH3`..`PH5` and `PV6` need `-D SWITCH_IOWA_BT_PINS=TRUE`, off by default because they have never run on the console; why the rest must not simply be switched on: `TegraGpio/SPEC.md`). No SoC heat limit is set up (`SwitchFan/SPEC.md`), so do not run long sessions without it. `SDM3` stays hidden (`_STA` 0): with a GPIO driver the inbox `sdbus.sys` would start on it while its clock is off.
- **Volume buttons:** `-D SWITCH_IOWA_BUTTONS=TRUE` (off by default, never run) describes `PX6`/`PX7` as `ACPI0011`, which Windows' own `hidinterrupt.sys` reads through `TegraGpio`.
- **Clock:** by default Windows starts with the build date of the firmware. `-D SWITCH_RTC=1` (off, never run on Iowa) reads the power chip's clock once in UEFI and never changes it on Iowa, because Horizon keeps its time as an offset to it. For the same reason the time can be off. `tools/test_rtc.c` tests it.
- **Joy-Con rails:** a Joy-Con can miss the first packets after the change to 3 Mbaud, so repeat `HID_DISC` like Hekate, and it answers `SET_HIDRATE` only after about 350 ms. It sends only while its `RTS` line is high, so `UART-B`/`UART-C` need `IRDA_CSR` `INVERT_TXD` and `INVERT_RTS` (`UART-D` neither).
- **APB UARTs & Wireless:** `UART-A` (`0x70006000`) uses `PLLP 408 MHz`, `CLK_SOURCE_UARTA` (`0x60006178`), `CLK_ENB_L`/`RST_DEV_L` bit 6, divisor `221` (`0xDD`), `RegShift = 2`. APB UARTs require **`2 STOP` bits above 1 Mbaud** and **<= 16 B PIO TX burst** per `THRE` (32 B overflows FIFO). `UART-D` 3 Mbaud uses `CLK_SOURCE_UARTD` (`0x600061C0`) `BIT(24)` with `N = 15` (`48 MHz`, `DLL = 1`) and must revert to `115200` on `D0Exit`. `BCM4356A3` BT needs `MAX77620` `GPIO4` `32.768 kHz` LPO clock and `PH4` (`>= 150 ms` settle); retail Wi-Fi is on `AFI` PCIe0 (`0x01003000`, SPI `98`/GSIV `130`), not `SDM3` (zero `CMD5` reply on retail boards).
- **Audio (`AUD0`):** Un-gate `PMC_PG_AUD` (`BIT(27)`), `d_audio` (`CAR_V BIT(10)`), `APE` (`CAR_Y BIT(6)`), and `i2s0` (`CAR_L BIT(30)`), and clear `T210b01` `PMC` `AUDIO`/`AUDIO_HV` DPD (`0x1B8..0x1C4`, `1.8V`) before reading APE or the CPU hangs. Map WaveRT DMA **`MmWriteCombined`** (never `MmNonCached` — faults `audiodg.exe` `DC ZVA`/unaligned stores). `ALC5639` IDs `0x10EC`/`0x6231`, `PBB4` (`GPIO 220`) IRQ. Every PortCls pin, also the bridge pin to the speaker, needs a data range, or `portcls` fails the start with `0xC000028C`. On Iowa the firmware never writes `ADMA_GLOBAL_CMD` (only its test tone does), so the driver must. Without `-D SWITCH_WIFI_IOWA=TRUE` the firmware prepares audio earlier in the boot and logs no result; that path has never run.
- **Windows BCD / Security / Memory:** Require `testsigning on`, `nointegritychecks on`, `hypervisorlaunchtype off`, and VBS/HVCI disabled; never patch `ntoskrnl.exe` (PatchGuard `0x109`; ARMv8.0-A EL2 cannot trap EL1 undefined LSE opcodes). On 4 GiB RAM, keep Memory Compression enabled, provision a 2–4 GiB fixed `pagefile.sys` on the USB-C SSD (or on a microSD of its own, Hard Rule 5), and keep `SDM4` eMMC hidden by default to protect `PRODINFO`/`BOOT0`/`BOOT1`/Horizon.
