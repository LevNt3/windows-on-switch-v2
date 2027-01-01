# Windows 11 ARM64 on Nintendo Switch V2 (`Iowa` / `T210b01`)

Bare-metal **Windows 11 ARM64** firmware, ACPI tables, Windows drivers, and media provisioning tools for the **Nintendo Switch V2** (`HAD-001`, mainboard `HAD-CPU-10`, Switchroot codename **Iowa**, NVIDIA Tegra X1+ `T210b01` "Mariko").

> **Project Status, 1 January 2027:** Windows runs on this console, but only as WinPE, the small Windows of the setup medium, from a RAM disk and for three minutes per test. **No installed Windows has started yet.** Display, touch, battery, fan and both Joy-Cons work there. Sound, Bluetooth and USB devices are untested, and Wi-Fi does not connect yet.

---

## Requirements & Hardware Constraints

- **Target Console:** Nintendo Switch V2 (`HAD-001` / `Iowa` / `T210b01`, 4 GiB LPDDR4X, 4x Cortex-A57). Do **not** use this firmware or driver configuration on Switch V1 (`Erista` / `T210`) or Switch Lite (`Hoag`).
- **Entry Point:** Hardware modchip capable of booting [`hekate`](https://github.com/CTCaer/hekate) (`Fusée Gelée` RCM is patched in `T210b01` silicon).
- **Boot Chain (Bare-Metal Only):**
  `hekate` -> EL3 TF-A (`bl31.bin`) -> EDK2 UEFI + ACPI 6.x (`bl33.bin`) -> `bootmgfw.efi` -> `winload.efi` -> `ntoskrnl.exe`
- **Supported Windows Builds:** **Windows 11 23H2 ARM64 (Build 22631)** or **22H2 (Build 22621)** only.
  Windows 11 **24H2+ (Build 26100+)** is incompatible because its kernel requires `ARMv8.1-A` LSE atomics (`CAS`/`LDADD`), which are absent on `T210b01` Cortex-A57 (`ARMv8.0-A`).
- **No Proprietary Blobs Included:** You must supply your own Windows 11 23H2 ARM64 image, Switchroot/Hekate L4T sys files (`bpmpfw_b01.bin`, `mtc_tbl_b01.bin`), and any console-extracted firmware (`tegra210b01_xusb_firmware`, `BCM4356A3.hcd`).

---

## Current Status

### Works on a real console

Measured in WinPE 10.0.22621.1 on one `HAD-001`. The newest run is run 6 of 31 December 2026 ([all runs](tools/winpe/console/NEXT_SESSION.md#results-of-31-december-2026)).

| Part | What was seen |
|---|---|
| **Start** | Hekate, our firmware and WinPE start without help. Four processor cores, 3787 MiB of RAM |
| **Display** | 720×1280 desktop, drawn by the processor. No graphics acceleration |
| **Joy-Cons on the rails** | **Both connect and send input reports**, about 27 per second each, until the end of the test. Nobody pressed a button, so which button is which is untested ([details](drivers-iowa/SwitchJoyConRail/SPEC.md#unattended-winpe-run)) |
| **5 V for the Joy-Cons** | Our driver switches it on for each side. Both Joy-Cons report that they are charging. Not measured with a meter |
| **Battery** | Voltage, charge, current and temperature are read without errors: 4,183 to 4,185 mV in run 6, steady while both Joy-Cons got power |
| **Fan and temperature** | 6,605 to 6,660 RPM in run 6 (assuming two pulses per turn), chip 33 to 34 °C. Below 40 °C the driver stops the fan, as intended. The fan only runs with firmware built with `-D SWITCH_FAN_DUTY=102` |
| **Touch** | Typing with a finger on the on-screen keyboard worked in December. Later runs only checked the start |
| **USB controller** | Windows starts it with its own driver. Nothing has been plugged in yet |
| **Protection of the SD card** | Windows cannot see the card or the internal storage, and the firmware refuses to write to the card. Read from the finished firmware file before each test; no test has tried to write |

### Does not work yet, or is untested

Everything here is off or hidden unless you switch it on.

| Part | State |
|---|---|
| **Installed Windows** | Has never started. [The plan](tools/WINDOWS_INSTALL.md) needs a microSD card of its own first. The scripts for it and the SD card driver are written, but have not run on the console |
| **Buttons and sticks** | The test for them is ready and needs a person. A newer driver, which should double the report rate, has only run in simulation |
| **Sound** | The driver started on 31 December, but nothing has ever been played. The part that should make Windows offer a speaker is newer and has only run in simulation. The normal build is silent on purpose ([details](drivers-iowa/SwitchAudio/SPEC.md)) |
| **Wi-Fi** | With `-D SWITCH_WIFI_IOWA=TRUE` the chip starts and Windows sees it. Connecting needs an installed Windows ([plan](drivers-iowa/SwitchWireless/SPEC.md#2-wi-fi-pcie)) |
| **Bluetooth** | The driver compiles and passes its simulation. It has never run, and its pins need `-D SWITCH_IOWA_BT_PINS=TRUE` |
| **USB devices** | The code that puts 5 V on the port has only run against simulated chips. Reading USB drives in the firmware (`-D SWITCH_USB_DRIVES=TRUE`) has only been built |
| **Graphics acceleration, sleep, charging control** | Nothing exists for graphics. The others are untested |
| **Heat** | The fan's behaviour and the 85 °C shutdown have never been tested on a hot console |

All 10 drivers in [`drivers-iowa/`](drivers-iowa/) compile and are test-signed, and 8 of them have run in WinPE. `SwitchBtHci` and `SwitchWifiNet` (unfinished, for the wrong bus) have not.

### Worth taking from other ports next

Reported as working by their authors on real consoles, not tested here. All are GPL-2.0 without "or later", so they count as GPL-2.0-only, which our rules allow. Nothing below is in `drivers-iowa/` yet. The first helps before Windows is installed.

| Fix | Source | Reported on |
|---|---|---|
| **USB-C port power** switched on when an adapter is plugged in and off when it is removed. Ours sets it once per boot. | [`windows-switch`](https://github.com/DanilKhmyrov/windows-switch) `832d090`, `drivers/swbatt/swbatt.c` | OLED, with a wireless mouse receiver |
| **Switching to headphones.** Our audio driver only knows the speaker. The topology filter of this driver is in ours since 1 January 2027, not run on the console yet. | [`steck0714`](https://github.com/steck0714/Windows-for-Switch-Drivers) `d835091`, `drivers/SwitchAudio` | Lite (speakers), OLED (speakers and headphones) |
| **Bluetooth** driver as a reference for ours, which has never run. Needs `BCM4356A3.hcd` from the user. | `steck0714` `d835091`, `drivers/SwitchBluetooth` | Lite, OLED (mouse) |
| **Clock:** reads the power chip's clock without changing it, so Horizon's time stays right. | `steck0714` `d835091`, `drivers/SwitchRtc` | Lite |
| **Power button and screen-off.** The volume buttons need no driver of ours: `-D SWITCH_IOWA_BUTTONS=TRUE`, never run ([details](drivers-iowa/TegraGpio/SPEC.md)). | `windows-switch` `832d090`, `drivers/swhid/swhid.c` | OLED; its screen-off for LCD models is untested |

---

## Repository Layout

| Path | Description |
|---|---|
| [`edk2-switch-iowa/NintendoSwitchPkg/`](edk2-switch-iowa/NintendoSwitchPkg/) | `Iowa` (`T210b01`) EDK2 platform package, ACPI tables, GOP/USB drivers, and `bl31`/`bl33` build scripts |
| [`edk2-switch-iowa/out/hekate_ipl_iowa.ini`](edk2-switch-iowa/out/hekate_ipl_iowa.ini) | Ready-to-merge `hekate` L4T boot stanza (`UART-A` enabled) |
| [`drivers-iowa/`](drivers-iowa/) | GPL-2.0-only WDK driver templates, `SwitchIowaDrivers.sln`, and ARM64 build/injection scripts ([details](drivers-iowa/README.md)) |
| [`tools/`](tools/) | Offline Windows 11 23H2 ARM64 deployment scripts (`prepare_win11_23h2_iowa.sh` / `.ps1`) |
| [`AGENTS.md`](AGENTS.md) | Consolidated hardware/register reference, build commands, and bring-up traps (`CLAUDE.md` / `.cursorrules`) |

---

## Building from Source

### 1. Firmware (`bl31.bin`, `bl33.bin`, `UsbPrepare.efi`) on Linux

Install cross-compilation dependencies:

- **Fedora:** `sudo dnf install gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu acpica-tools nasm dtc gcc-c++ libuuid-devel python3`
- **Ubuntu/Debian:** `sudo apt install gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu acpica-tools nasm device-tree-compiler g++ uuid-dev python3`
- **Arch:** `sudo pacman -S aarch64-linux-gnu-gcc aarch64-linux-gnu-binutils acpica nasm dtc gcc util-linux python`

Clone the upstream EDK2 and TF-A trees (ignored by `.gitignore`) into `edk2-switch-iowa/`:

```bash
git clone --branch edk2-stable202402 --depth 1 --recurse-submodules \
  https://github.com/tianocore/edk2.git edk2-switch-iowa/edk2

git clone --depth 1 \
  https://github.com/LineageOS/android_hardware_nintendo_arm-trusted-firmware.git edk2-switch-iowa/atf
```

Build `BaseTools`, EL3 `bl31.bin`, EDK2 `TEGRA210_EFI.fd`, `UsbPrepare.efi`, and verified `bl33.bin`:

```bash
make -C edk2-switch-iowa/edk2/BaseTools BUILD_CFLAGS="-std=gnu17 -Wno-error"

python3 edk2-switch-iowa/NintendoSwitchPkg/Tools/build-t214-atf.py \
  edk2-switch-iowa/atf edk2-switch-iowa/out \
  --cross-prefix aarch64-linux-gnu-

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

### 2. Drivers on Windows (Visual Studio 2022 + Windows 11 WDK ARM64)

From an Administrator Developer PowerShell prompt:

```powershell
cd drivers-iowa
.\build_drivers_arm64.ps1 -Configuration Release -OutputDir .\out\ARM64
```

See [`drivers-iowa/README.md`](drivers-iowa/README.md) for the full driver inventory and ACPI bindings.

---

## Deploying & Booting

### Optional hands-free Iowa first boot

Add `-D SWITCH_IOWA_DIAGNOSTICS=TRUE` to the Mariko firmware build and package BL33 as above. Keep the regular BL33 as a fallback. Use a separate Hekate entry with `boot_prefixes=switchroot/iowa-test/` and place BL31 and the diagnostic BL33 there. The embedded Shell needs no external EFI loader.

On a matching Iowa board with console output, photograph the diagnostics during the ten-second pause. The embedded Shell then starts with `-nostartup`. Photograph its filesystem mappings and prompt. The diagnostic screen reports protocol presence only. Exiting the Shell returns to the usual menu.

### 1. Provision Windows 11 23H2 ARM64 Media

Skip provisioning for a UEFI Shell test. **Both installers erase the whole target disk**, including any existing emuMMC. Keep the image, firmware, and drivers on another disk. Both scripts accept only ARM64 builds 22621 and 22631.

**An installed Windows does not start yet**, from no drive: [the plan, what is missing and what you need](tools/WINDOWS_INSTALL.md).

Both scripts show the name and size of the disk, refuse internal disks, card readers and USB sticks (for `SD`: everything but a card), and always ask before erasing. `-WhatIf` on Windows and `--dry-run` on Linux only check. Unmount all target filesystems before actual deployment. After Linux deployment run `apply_bcd_on_windows.cmd` from the ESP on Windows or WinPE to create the BCD store. A microSD card can [do that on the console](tools/WINDOWS_INSTALL.md#what-a3-made) instead.

**Windows (Administrator PowerShell):**
```powershell
.\tools\prepare_win11_23h2_iowa.ps1 `
  -DiskNumber <N> `
  -ImagePath D:\sources\install.wim `
  -FirmwareOutDir .\edk2-switch-iowa\out `
  -DriverDir .\drivers-iowa\out\ARM64 `
  -TargetMedia USB
```

**Linux (supports `--dry-run`):**
```bash
./tools/prepare_win11_23h2_iowa.sh \
  --disk /dev/sdX \
  --image /path/to/install.wim \
  --firmware-out ./edk2-switch-iowa/out \
  --media usb \
  --dry-run
```

### 2. Stage SD Card Files for `hekate`

**The firmware protects the microSD card**, because games and saves are on it: Windows cannot see it, and UEFI refuses to write. `make-bl33.py` refuses an image without this. Windows therefore has to be on a USB drive. To run Windows from a card of its own, build with `-D SWITCH_UNPROTECTED_SD=TRUE` and give `make-bl33.py` `--unprotected-sd`. **Never use such a build with a card that has games or saves on it.** [What the protection does not cover](tools/winpe/console/README.md#the-sd-card-must-be-protected)

Copy the built firmware and standard Switchroot L4T sys files to your microSD card:

```text
sdmc:/bootloader/hekate_ipl.ini          # append edk2-switch-iowa/out/hekate_ipl_iowa.ini
sdmc:/bootloader/sys/l4t/bpmpfw_b01.bin  # from Switchroot / Hekate L4T sys pack
sdmc:/bootloader/sys/l4t/mtc_tbl_b01.bin # from Switchroot / Hekate L4T sys pack
sdmc:/switchroot/winx-iowa/bl31.bin      # built at edk2-switch-iowa/out/bl31.bin
sdmc:/switchroot/winx-iowa/bl33.bin      # built at edk2-switch-iowa/out/bl33.bin
sdmc:/EFI/BOOT/BOOTAA64.EFI              # Windows Boot Manager or UEFI Shell
```

Boot stanza from [`edk2-switch-iowa/out/hekate_ipl_iowa.ini`](edk2-switch-iowa/out/hekate_ipl_iowa.ini) (`uart_port=1` enables 1.8V `UART-A` at `0x70006000`, `115200 8N1`):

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

## Contributing

Contributions — especially WDK ARM64 build fixes, `HAD-001` hardware `UART-A` bring-up logs, and `AFI` PCIe0 Wi-Fi support — are welcome. Please read [`CONTRIBUTING.md`](CONTRIBUTING.md) first for hardware constraints and license rules.

---

## License

Copyright (c) 2026 Windows-on-Switch-V2 Contributors

Project-owned code, drivers, tools and documentation are licensed under [GPL-2.0-only](LICENSE). Third-party files retain their own notices and terms.
Versions previously published under MIT remain available under MIT.

[`edk2-switch-iowa/NintendoSwitchPkg/`](edk2-switch-iowa/NintendoSwitchPkg/) is derived from upstream Switch EDK2 work and remains under the **GNU General Public License v2.0** (see [`edk2-switch-iowa/NintendoSwitchPkg/LICENSE`](edk2-switch-iowa/NintendoSwitchPkg/LICENSE)). Externally cloned `edk2` and `atf` trees follow their respective upstream licenses.
