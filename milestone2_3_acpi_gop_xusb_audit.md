# Milestone 2 & Milestone 3 Technical Audit: ACPI 6.x Hardening, UEFI GOP Framebuffer, and Mariko XUSB Falcon Readiness (`Iowa` / `T210b01`)

**Target Platform:** Nintendo Switch V2 (`Iowa` / `HAD-001` / NVIDIA Tegra X1+ `T210b01`)  
**Target OS:** Windows 11 23H2 ARM64 (Build `22631`; ARMv8.0-A compatible)  
**Working Firmware Tree:** [`edk2-switch-iowa/`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa)  
**Toolchain Verification:** `iasl` (ACPICA `20260930`), `aarch64-linux-gnu-gcc`, `edk2-stable202402` (`GCC5`, `RELEASE`)

---

## 1. ACPI 6.x Table Verification & Milestone 2 Hardening (`ntoskrnl.exe` Readiness)

All compiled ACPI binary tables under [`AcpiTables/OUTPUT/`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/edk2/Build/NintendoSwitch-AARCH64/RELEASE_GCC5/AARCH64/NintendoSwitchPkg/AcpiTables/AcpiTables/OUTPUT) were trimmed to each table header's exact `Length` field and disassembled with `iasl -d`. *(Note: static `.acpi` build intermediates carry zeroed checksums prior to DXE `AcpiTableDxe` table installation, which populates final table checksums and `FADT.Dsdt`/`XDsdt` pointers at boot.)*

### 1.1 `MADT` (`APIC`, Revision 4, 388 bytes) — Verified Clean
- **Source:** [`Madt.aslc`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/NintendoSwitchPkg/AcpiTables/Madt.aslc)
- **Distributor (`GICD`):** Base `0x50041000`, GIC Version `0x02` (GIC-400 / GICv2).
- **Local Interface (`GICC`):** Global Local APIC Address `0x50042000`; `Flags = 0` (`PC-AT Compatibility = 0`).
- **4x Cortex-A57 GICC Subtables:**
  - `CPU 0..3`: `Processor UID = 0..3`, `ARM MPIDR = 0x0..0x3`, `Enabled = 1`, `Base Address = 0x50042000`, `Virtual GIC (GICV) = 0x50046000`, `Hypervisor GIC (GICH) = 0x50044000`, `Virtual GIC Interrupt (VGIC) = 0x19` (`25`), `Performance Interrupt = 0xB0..0xB3` (`176..179`), `Parking Protocol Version = 0`.
  - **Result:** Matches uniform `T210b01` MPIDR `0x0..0x3` and `Switch.c` `mSwitchCoreInfoTable` with zero stale `0x100..0x103` cluster IDs.

### 1.2 `GTDT` (Revision 2, 96 bytes) — Verified Clean
- **Source:** [`Gtdt.aslc`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/NintendoSwitchPkg/AcpiTables/Gtdt.aslc) & [`NintendoSwitch.dsc`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/NintendoSwitchPkg/NintendoSwitch.dsc#L610-L618)
- **System-Register Timers:** `Counter Block Address = 0xFFFFFFFFFFFFFFFF`, `Counter Read Block Address = 0xFFFFFFFFFFFFFFFF` (uses `CNTPCT_EL0`/`CNTVCT_EL0` at `19.2 MHz`).
- **GSIV PPIs & Flags:**
  - `Secure EL1 Interrupt` = `29` (`0x1D`), `Non-Secure EL1 Interrupt` = `30` (`0x1E`), `Virtual Timer Interrupt` = `27` (`0x1B`), `Non-Secure EL2 Interrupt` = `26` (`0x1A`).
  - All 4 timer flags = `0x00000002` (`Trigger Mode = 0` level, `Polarity = 1` active-low, `Always On = 0`).
- **Timer Sync Guarantee:** EL3 `BL31` (`cm_init_context_common`) + [`ArchPrePi.c`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/NintendoSwitchPkg/PrePi/AArch64/ArchPrePi.c#L28) explicitly clear `CNTVOFF_EL2 = 0` and lock `CNTFRQ_EL0 = 19200000` across cores `0..3` to prevent `CLOCK_WATCHDOG_TIMEOUT` (`0x101`).

### 1.3 `FADT` (`FACP`, Revision 6, 276 bytes) — Verified Clean
- **Source:** [`Fadt.aslc`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/NintendoSwitchPkg/AcpiTables/Fadt.aslc)
- **Flags (`0x00300000`):** `Hardware Reduced (HW_REDUCED_ACPI) = 1`, `Low Power S0 Idle = 1`.
- **ARM Boot Architecture (`0x0001`):** `PSCI Compliant = 1`, `Must use HVC for PSCI = 0` (`SMC` calling convention matching our EL3 [`bl31.bin`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/out/bl31.bin)).

### 1.4 `DBG2` (94 bytes) — Hardened in Milestone 2
- **Source:** [`Dbg2.aslc`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/NintendoSwitchPkg/AcpiTables/Dbg2.aslc#L58-L68)
- **Fix Applied:** Updated GAS `Bit Width` from `0` to `32` (`0x20`) alongside `Access Width = 0x03` (`DWord`), matching `UART-A` (`0x70006000`, length `0x40`, Port Type `0x8000` Serial, Port Subtype `0x0005` Tegra 8250, Namepath `"\_SB.UAR1"`).

### 1.5 `PPTT` (Revision 1, 136 bytes) — Verified Clean
- **Source:** [`Pptt.aslc`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/NintendoSwitchPkg/AcpiTables/Pptt.aslc)
- **Topology:** 1 physical package node (`flags = 0x03`, offset `0x24`) + 4 leaf CPU core nodes (`flags = 0x0A`, `Parent = 0x24`, `ACPI Processor ID = 0..3`).

### 1.6 `DSDT` (Revision 1, 1,247 bytes compiled AML) — Hardened in Milestone 2
- **Sources:** [`Dsdt.asl`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/NintendoSwitchPkg/AcpiTables/Dsdt/Dsdt.asl), [`SwitchExtensions.asl`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/NintendoSwitchPkg/OperatingSystems/Windows/Acpi/SwitchExtensions.asl), [`NintendoSwitch.dsc`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/NintendoSwitchPkg/NintendoSwitch.dsc#L53-L62)
- **`SDM1` (microSD, `SDMMC1`):**
  - Exposed at `0x700B0000` (length `0x0200`, GSI `0x2E` = SPI `14` + `32`), `_HID = "NVDA0212"`, `_CID = "PNP0D40"` (inbox `sdbus.sys`).
  - **Hardening Applied:** Added `Name (_CCA, Zero)` (Tegra `SDMMC1` DMA is non-cache-coherent) and `Name (_RMV, One)` (removable slot) to the default `PNP0D40` branch so inbox `sdbus.sys` does not issue coherent DMA assumptions on ARM64.
- **`SDM4` (Internal eMMC, `SDMMC4`):**
  - Resource template `0x700B0600` (length `0x0200`, GSI `0x3F`), `_STA` returns `Zero` by default to protect `PRODINFO`/`BOOT0`/`BOOT1`/Horizon partitions unless `-D SWITCH_ACPI_EMMC=1` is passed.
- **`XHC0` (USB-C Host, `XUSB`):**
  - Enabled in `NintendoSwitch.dsc` under `SWITCH_BOARD_MARIKO` (`DEFINE SWITCH_ACPI_XHCI = 1`) and extended to `SWITCH_SOC_T210B01` in `Dsdt.asl`:
    - `_HID = "PNP0D10"`, `_CID = "PNP0D10"`, `_CCA = Zero` (non-coherent xHCI DMA).
    - `_CRS`: `0x70090000/0x8000` (xHCI), `0x70098000/0x1000` (FPCI), `0x70099000/0x1000` (IPFS), shared interrupts `0x47` (`SPI 39`), `0x48` (`SPI 40`), `0x51` (`SPI 49`).
    - **Hardening Applied (`XSTA` Safety Gate):** Emits `Name (XSTA, 0x10)` (`08 58 53 54 41 0A 10` confirmed in compiled `Dsdt.aml`) and `_STA` returns `0x0F` **only** when `XSTA == 0x0F`, otherwise `Zero`. This keeps `USBXHCI.SYS` from touching an uninitialized Falcon controller while allowing `UsbPrepare.efi` to unhide `XHC0` cleanly once firmware is loaded.
- **Serial & Power/SPB Dependencies:**
  - `UAR1`: `0x70006000` (`0x40`, GSI `0x44`), `_STA = 0x0F`. `UAR2` (`0x70006040`): `_STA = Zero` on `SWITCH_SOC_T210B01`.
  - `GPI0` (`0x6000D000`), `I2C5` (`0x7000D000`, `0x100`, GSI `0x55`), `I2C1` (`0x7000C000`, `0x100`, GSI `0x46`), `RTC0` (`I2C5` `0x68`, `_DEP { I2C5 }`), `PWRB` (`I2C5` `0x3C` — **Milestone 2 added `_DEP { I2C5 }`** so `SpbCx` starts before power-button driver attach).

---

## 2. UEFI GOP Linear Framebuffer Verification (`BasicDisplay.sys`)

1. **Handoff & Native Panel Mode (`hekate` + `NintendoSwitch.dsc` + `MemoryMap.h`):**
   - `hekate` initializes `DC_A` (`0x54200000`) Window A in pitch-linear `B8G8R8A8` at `IPL_FB_ADDRESS = 0xF5A00000` (`refs/hekate/bdk/memory_map.h:98`, kept active across handoff via `sld_type=1` in [`hw_deinit`](file:///home/levente/windows-on-switch-v2/refs/hekate/bdk/soc/hw_init.c#L471-L478)).
   - [`NintendoSwitch.dsc`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/NintendoSwitchPkg/NintendoSwitch.dsc#L645-L653) binds:
     - `PcdMipiFrameBufferAddress = 0xF5A00000`
     - `PcdMipiFrameBufferWidth = 720`
     - `PcdMipiFrameBufferHeight = 1280`
     - `PcdMipiFrameBufferPixelBpp = 32`
   - Total framebuffer span: `720 * 1280 * 4 = 3,686,400` bytes (`0x384000`, ~3.52 MiB), residing wholly inside [`MemoryMap.h`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/NintendoSwitchPkg/Include/Device/MemoryMap.h#L168-L177) descriptor `{ 0xf5a00000, 0x01000000, EFI_RESOURCE_MEMORY_RESERVED, EFI_RESOURCE_ATTRIBUTE_WRITE_THROUGH_CACHEABLE, ARM_MEMORY_REGION_ATTRIBUTE_WRITE_THROUGH, AddMem, EfiReservedMemoryType }` (16 MiB `0xF5A00000–0xF6A00000`, covering `IPL_FB`, `LOG_FB`, `NYX_FB`, `NYX_FB2`). Because both `ResourceType` is `EFI_RESOURCE_MEMORY_RESERVED` and `MemoryType` is `EfiReservedMemoryType`, Windows never allocates this window as OS RAM.
2. **UEFI Console vs. Windows OS Loader Mode Switching ([`SimpleFbDxe.c`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/NintendoSwitchPkg/Drivers/SimpleFbDxe/SimpleFbDxe.c#L616-L671)):**
   - Built with `-D SWITCH_FB_ROTATE=2`:
     - **Mode `0` (`MODE_ROTATED`):** `1280x720`, `PixelBltOnly` (software-rotated landscape console for UEFI Shell / menus).
     - **Mode `1` (`MODE_NATIVE`):** `720x1280`, `PixelBlueGreenRedReserved8BitPerColor`, linear framebuffer at `0xF5A00000` (`PixelsPerScanLine = 720`, `FrameBufferSize = 0x384000`).
   - `HookedStartImage()` automatically switches GOP to **Mode `1`** right before executing `bootmgfw.efi` / `bootaa64.efi` / `bootmgr.efi` / `winload.efi`, so `winload.efi` and `BasicDisplay.sys` receive the true linear hardware scanout geometry without pitch/rotation corruption. *(Portrait `720x1280` scanout is expected under `BasicDisplay.sys` until a custom Display-Only KMDOD or Windows display rotation setting is applied.)*

---

## 3. Mariko (`T210b01`) `XUSB` (`0x70090000`) Falcon Init Analysis

Comparing [`edk2-switch-iowa`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/NintendoSwitchPkg/Drivers/UsbPowerAuditDxe/t214/usb-host.h), [`refs/winx`](file:///home/levente/windows-on-switch-v2/refs/winx/Drivers/XusbInitApp/XusbInit.c), and [`refs/hekate/bdk/usb/xusbd.c`](file:///home/levente/windows-on-switch-v2/refs/hekate/bdk/usb/xusbd.c):

1. **Why `hekate` Is Insufficient for Host Mode:** `refs/hekate/bdk/usb/xusbd.c` configures `XUSB_DEV` (`0x700D0000`) solely for USB gadget/UMS device mode and tears it down / does not load host Falcon firmware onto `XUSB_HOST` (`0x70090000`).
2. **Why Falcon Firmware Is Mandatory Before `ExitBootServices()` (or Companion KMDF Driver):**
   - Tegra `XUSB` xHCI registers at `0x70090000` do not respond to host transfers (`USBXHCI.SYS`) until power partitions (`XUSBA`/`XUSBC`), PLLU/PLLE (38.4 MHz Mariko crystal), USB2 UTMI tracking + fuse calibration, UPHY lane muxing (`pcie-5` / `USB3-0` on `T210b01`), FPCI (`0x70098000`) / IPFS (`0x70099000`), `XUSB_HOST_ASID = 0`, and the NVIDIA Falcon microcontroller firmware are uploaded and booted.
   - **Critical `T210` vs. `T210b01` Binary Difference:** As enforced in [`usb-host.h`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/NintendoSwitchPkg/Drivers/UsbPowerAuditDxe/t214/usb-host.h#L7-L42), Mariko requires `tegra210b01_xusb_firmware` carrying header version `0x51` (`(ReadLe32(Data + 72) >> 24) == 0x51`), **not** the Erista `T210` `tegra21x_xusb_firmware` (`0x50`, `124,416` bytes documented in `Firmware/README.md`). Furthermore, [`LiteUsbPads`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/NintendoSwitchPkg/Drivers/UsbPowerAuditDxe/t214/usb-host.h#L100-L108) notes that `B01` USB3 relies on `pcie-5` sharing UPHY/PLLE state with `pcie-0`, checks SoC ID `0x2120` (`HIDREV`), allocates the Falcon buffer in `AllocateMaxAddress` (`<= 4 GiB`) `EfiReservedMemoryType` memory, routes SPI 39/40 via `XUSB_LIC1`, and patches `XHC0.XSTA` from `0x10` to `0x0F`.
3. **Fallback & Current Readiness:**
   - **SD (`SDM1`)** and **USB2 EHCI (`EHC0`, if built with `-D SWITCH_ACPI_EHCI=1`)** do not require external NVIDIA Falcon blobs; for Mariko **USB3 XUSB host (`XHC0`)**, [`UsbPrepare.efi`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/out/UsbPrepare.efi) is now built and output alongside `bl33.bin`, and requires the user-supplied `tegra210b01_xusb_firmware` (version `0x51`) + running `UsbPrepare.efi` (or integrating the UPHY/PLLE init path) prior to `winload.efi`.

---

## 4. Rebuilt Firmware Artifact Summary (`edk2-switch-iowa/out/`)

| Artifact | Size | SHA-256 | Notes |
|---|---:|---|---|
| [`bl31.bin`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/out/bl31.bin) | 53,851 B | `48adc4b8e61048af491c9f64c1c9941703b8bdd3433974d3b8f0a592a14d74a7` | EL3 TF-A `t210` BL31 (`19.2 MHz`, `CNTVOFF_EL2=0`) |
| [`bl33.bin`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/out/bl33.bin) | 1,048,576 B | `dfe2d2002bf24b0a9b54e611e2a1475adaf044e0222191513a809dde1a019e1e` | Verified by `make-bl33.py --verify`; contains hardened ACPI |
| [`TEGRA210_EFI.fd`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/out/TEGRA210_EFI.fd) | 1,044,480 B | `da9b6d8aa5bb067369462cb2fc3e238c8e03ea7f5481fc86b1ddc1d1239a32f6` | `FVMAIN_COMPACT` 68% used (`0xaf0f8`/`0xff000`) |
| [`UsbPrepare.efi`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/out/UsbPrepare.efi) | 24,576 B | `5ae884ad44d0b43a1cb75a812bab4919a21b14c33ab9a52a32700dd95b82d303` | `T210b01` XUSB Falcon loader (`XSTA` AML patcher) |
| [`hekate_ipl_iowa.ini`](file:///home/levente/windows-on-switch-v2/edk2-switch-iowa/out/hekate_ipl_iowa.ini) | 844 B | — | `uart_port=1`, `ram_oc=1600000`, `sld_type=1` |
