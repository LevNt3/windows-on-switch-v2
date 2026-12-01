# Milestone 1 Audit Report: `T210b01` (`Iowa` / Switch V2) EDK2, PSCI & Toolchain Gap Analysis

> **Audit Scope:** Concrete source-level gap analysis of `steck0714/winx` and `DanilKhmyrov/windows-switch` against authoritative `CTCaer/hekate` (`bdk/`) hardware initialization for **Nintendo Switch V2 (`HAD-001`, codename `Iowa`, SoC `T210b01` "Mariko")**, paired with local Fedora 45 build toolchain verification.
>
> **Skills Enforced:** [`tegra-t210b01-hardware-reference`](file:///home/levente/windows-on-switch-v2/.agent/skills/tegra-t210b01-hardware-reference/SKILL.md), [`woa-edk2-acpi-porting`](file:///home/levente/windows-on-switch-v2/.agent/skills/woa-edk2-acpi-porting/SKILL.md), [`deep-repo-auditor`](file:///home/levente/windows-on-switch-v2/.agent/skills/deep-repo-auditor/SKILL.md).

---

## 1. Executive Summary & Cloned Repository Inventory

| Repository | Local Clone Path | Checked-out Commit | Target EDK2 Base | PSCI / Exception Model | `T210b01` (`Iowa`) Readiness Verdict |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **`steck0714/winx`** | [`refs/winx/`](file:///home/levente/windows-on-switch-v2/refs/winx) | `2a081e2` | `edk2-stable202402` | **EL3 TF-A `BL31`** (LineageOS `85081ca` + `patches/atf/`) | **Best EDK2/ATF foundation, but `Iowa` is un-wired:** defines `SWITCH_BOARD_MARIKO` (`Iowa`), yet gates all working `t214` Mariko DXE/ATF/ACPI features behind `SWITCH_LITE_*` (`Hoag` HDH-001), which is mutually exclusive with `SWITCH_BOARD_MARIKO`. |
| **`DanilKhmyrov/windows-switch`** | [`refs/windows-switch/`](file:///home/levente/windows-on-switch-v2/refs/windows-switch) | `832d090` | `edk2-stable202102` (patches `imbushuo/NintendoSwitchPkg`) | **Resident EL2 Shim** ([`shim.S`](file:///home/levente/windows-on-switch-v2/refs/windows-switch/shim/shim.S), `"WPSHIM01"`) over stock `hekate` `BL31` | **Proven Mariko (`HEG-001` OLED) runtime hacks, fragile architecture:** boots Mariko via `DELAY_MS` + inline `SdMmc.c` patches (`CpuBoost1428`, `BpmpEmcRaise`) and EL2 Stage-2/SMC traps, but lacks board-profile isolation and has memory-map/UART gaps. |
| **`CTCaer/hekate`** | [`refs/hekate/`](file:///home/levente/windows-on-switch-v2/refs/hekate) | `8e1392d` | Bare-metal BPMP (`ARM7TDMI`) | Stage-2 Bootloader + `bdk/` | **Authoritative `T210b01` (`Iowa`) ground truth** for `MAX77620HEWJ` / `MAX77812EWB`, `minerva` LPDDR4X training, `UART-A`, `CCPLEX` release, and memory carveouts. |

**Key Architectural Takeaway:** Neither repository builds a clean, validated **`Iowa` (`HAD-001` / `T210b01`)** EDK2 image out of the box. `winx` provides the cleanest modular structure (`edk2-stable202402`, `BoardProfile.h`, `t214` TF-A patches, `make-bl33.py`), while `windows-switch` contributes critical empirical Mariko workarounds (`shim.S` explicit `CNTVOFF_EL2` zeroing, Mariko BPMP DRAM-training startup race awareness, and `MAX77812` `M4` probe/boost).

---

## 2. File-by-File Erista (`T210`) vs. Mariko (`T210b01` / `Iowa`) Gap Matrix

| Repo & File (Clickable) | Inspected Lines | Current SoC / Board Assumption | Exact `T210b01` (`Iowa`) Gap | Required Remediation |
| :--- | :--- | :--- | :--- | :--- |
| [`NintendoSwitch.dsc`](file:///home/levente/windows-on-switch-v2/refs/winx/NintendoSwitch.dsc) (`winx`) | L53–262, L438–450, L610–661, L732–746 | Defines `SWITCH_BOARD_MARIKO` (`-DSWITCH_BOARD_IOWA=1`), **forbids** combining with `SWITCH_LITE_TOUCH` (L58–60); SMBIOS strings hardcode `NVIDIA Tegra X1` / `HAC-001` (L620–627); `SerialPortLib` defaults to `Null` under `SWITCH_HEKATE` (L444). | All `t214` Mariko DXE modules (`LiteResetDxe`, `LitePerformanceDxe`, `LiteUsbPrepare`, `LiteBluetooth`, `LiteAudio`) are gated on `SWITCH_LITE_*` and excluded from `SWITCH_BOARD_MARIKO` builds. | Introduce shared `SWITCH_SOC_T210B01` / `SWITCH_T214` feature flags decoupled from `Hoag`-specific panel/pinmux assumptions; update SMBIOS strings for `T210B01` / `HAC-001-01`; wire `UART-A` debug build option. |
| [`BoardProfile.h`](file:///home/levente/windows-on-switch-v2/refs/winx/Platforms/Switch/t214/Iowa/BoardProfile.h) & [`SwitchBoardDetect.h`](file:///home/levente/windows-on-switch-v2/refs/winx/Platforms/Switch/SwitchBoardDetect.h) (`winx`) | L1–10; L47–84 | Correctly detects `ChipMajor >= 2` (`0x70000804`) and `FUSE_RESERVED_ODM4 >> 16 == 1` (`Iowa`). | [`Platforms/Switch/README.md`](file:///home/levente/windows-on-switch-v2/refs/winx/Platforms/Switch/README.md#L16) confirms `Iowa` has **only** an ID profile—no board-specific power/pinmux/ACPI headers. | Populate `t214/Iowa/` with Iowa-specific `BoardProfile` constants (no `Hoag` `LDO8` I2C1 pad quirk; standard Joy-Con UART-B/C rails present). |
| [`Max7762xPmicLib.c`](file:///home/levente/windows-on-switch-v2/refs/winx/Library/Max7762xPmicLib/Max7762xPmicLib.c) & [`Max77620.h`](file:///home/levente/windows-on-switch-v2/refs/winx/Include/Device/Max77620.h) (`winx`) | L55–78, L146–157; L80 | Models **only** `MAX77620` (`0x3C`) SD0..3 & LDO0..8 with Erista `mv_default` (`sd0=625mV`, `sd1=1100mV`, `SD0_VOLT_MASK=0x3F`). | **Zero `MAX77812` (`0x31`/`0x33`) support**; `max77620_config_default()` ignores `T210B01` `SD0=1.05V` and `SD2=1.325V` rules (`hw_init.c` L353–365). | Port `MAX77812` phase detection (`0x31` vs `0x33`) and `M1`/`M3`/`M4` descriptors from [`max7762x.c`](file:///home/levente/windows-on-switch-v2/refs/hekate/bdk/power/max7762x.c#L91-L133); never run Erista FPS/SD defaults on `T210B01`. |
| [`Pmic.c`](file:///home/levente/windows-on-switch-v2/refs/winx/Drivers/PmicDxe/Pmic.c) & [`LiteResetDxe.c`](file:///home/levente/windows-on-switch-v2/refs/winx/Drivers/PmicDxe/t214/LiteResetDxe.c) (`winx`) | L96–108; L28–45 | `PmicDxe` wraps `Max7762xPmicLib` over `I2C_5`; `LiteResetDxe` writes `PMC_BR_COMMAND` (`0x7000ED08`) for `(HIDREV & 0xFFF0) == 0x2120`. | `PmicDxe` cannot address `MAX77812` (`0x31`/`0x33`); `LiteResetDxe` is gated behind `SWITCH_LITE_RESET`. | Enable `LiteResetDxe` for all `T210B01` boards (rename/generalize to `MarikoResetDxe`) and extend `PMIC_PROTOCOL` for `MAX77812` telemetry/control. |
| [`LitePerformanceDxe.c`](file:///home/levente/windows-on-switch-v2/refs/winx/Drivers/ClockManagementDxe/t214/LitePerformanceDxe.c) (`winx`) | L128–215 | Probes `MAX77812` (`0x31`/`0x33` reg `0x26`), checks `Sku == 0x83`, reads BPMP `MRQ_CLK` EMC rates via `ATOMICS` mailbox. | Gated under `SWITCH_LITE_PERFORMANCE`; expects `0xA9FB0000`–`0xA9FFFFFF` (`ENV_ADDRESS` `0xA9FC0000`) reserved only when `SWITCH_LITE_PERFORMANCE` is defined. | Generalize BPMP EMC/DFLL handoff for `Iowa` (`T210B01`) and reserve `0xA9FB0000` unconditionally under `SWITCH_BOARD_MARIKO`. |
| [`Tegra8250SerialPortLib.c`](file:///home/levente/windows-on-switch-v2/refs/winx/Library/Tegra8250SerialPortLib/Tegra8250SerialPortLib.c) & [`Serial.h`](file:///home/levente/windows-on-switch-v2/refs/winx/Library/Tegra8250SerialPortLib/Serial.h) (`winx`) | L19–43; L6–7 | Hardcodes **`UART-B` (`0x70006040`)** and `divisor = 221` without checking/enabling CAR clocks or pinmux. | Wrong port for `Iowa` Milestone 1 (`UART-A` is `0x70006000` on Cluster C pads; `UART-B` is Right Joy-Con rail and left unclocked by `hekate`, causing bus hangs). | Switch base to `0x70006000` (`UART-A`), verify/enable `CAR` `CLK_ENB_L` bit 6 (`UARTA`), `RST_DEV_L` bit 6, `CLK_SOURCE_UARTA` (`PLLP` 408 MHz), and `UART1` pinmux. |
| [`Dbg2.aslc`](file:///home/levente/windows-on-switch-v2/refs/winx/AcpiTables/Dbg2.aslc) & [`Dsdt.asl`](file:///home/levente/windows-on-switch-v2/refs/winx/AcpiTables/Dsdt/Dsdt.asl) (`winx`) | L58–69; L104–121 | `Dbg2.aslc` exposes `0x70006040` (`\_SB.UAR2`), `Dsdt.asl` enables `UAR2` (`NVDA0100`, `_STA=0x0F`). | `Dbg2` points WinDbg `kd` at Joy-Con `UART-B`; active `UAR2` with inbox `NVDA0100` triggers SError if `UART-B` is unclocked (as discovered in `windows-switch`). | Point `Dbg2.aslc` to `UART-A` (`0x70006000`, `\_SB.UAR1`); set `UAR2._STA = 0` until a Joy-Con `SerCx2`/`NWCP` driver owns `UART-B` clocks. |
| [`Switch.c`](file:///home/levente/windows-on-switch-v2/refs/winx/Library/NintendoSwitchPlatformLib/Switch.c) & [`ArchPrePi.c`](file:///home/levente/windows-on-switch-v2/refs/winx/PrePi/AArch64/ArchPrePi.c) (`winx`) | L57–62; L23–33 | `Switch.c` lists `mSwitchCoreInfoTable` as `{0x0, 0x100}..{0x0, 0x103}`; `ArchPrePi.c` sets `HCR_EL2 = TGE` and `CNTHCTL_EL2 = 3`. | `mSwitchCoreInfoTable` MPIDR `0x100..0x103` conflicts with `NintendoSwitch.dsc` (`PcdArmPrimaryCore=0`) and `Madt.aslc` (`0..3`); PrePi does **not** explicitly zero `CNTVOFF_EL2`. | Fix `mSwitchCoreInfoTable` to `{0x0, 0x0}..{0x0, 0x3}` and verify/add `msr cntvoff_el2, xzr` in EL2 startup / `BL31` for all 4 cores. |
| [`MemoryMap.h`](file:///home/levente/windows-on-switch-v2/refs/winx/Include/Device/MemoryMap.h) (`winx`) | L61–213 | Maps `0x80000000`–`0xFE000000` + `0x100000000`–`0x170000000`; reserves `0xA0000000` (1 MiB MTC), `0xAA000000` (1 MiB BL33), `0xF5A00000` (16 MiB FBs). | `0xA9FB0000` (320 KiB) & `0xFFE00000` (1 MiB BPMP) only reserved if `SWITCH_LITE_PERFORMANCE` is set; top 256 MiB (`0x170000000`–`0x17FFFFFFF`) omitted; FB uses `EfiMaxMemoryType`. | Always reserve `0xA9FB0000` & `0xFFE00000` for `T210B01` BPMP/env; change reserved regions from `EfiMaxMemoryType` to `EfiReservedMemoryType`. |
| [`shim.S`](file:///home/levente/windows-on-switch-v2/refs/windows-switch/shim/shim.S) (`windows-switch`) | L10–96, L126–136, L246–295, L432–459, L788–979 | EL2 shim (`"WPSHIM01"`) targeting Mariko (`DELAY_MS`, `UHS_MODE`), traps `SMC`/`ACTLR_EL1`/SD page, zeroes `CNTVOFF_EL2` on all 4 cores, handles `MAX77620` `I2C5` off. | Hardcodes **`UART-B` (`0x70006040`, `UARTB_BIT=7`)**; reserves `0xAA0FF000` (`S2_L1..L3` at `0xAA0FC000`); identity-maps `S2` as Normal WB without protecting shim RAM; occupies EL2 permanently. | Change `UART_BASE`/`UARTB_BIT` to `UART-A` (`0x70006000`, bit 6) for Milestone 1 serial debug, or adopt `winx`'s EL3 `BL31` model so EL2 stays clean. |
| [`nintendoswitchpkg-hekate.patch`](file:///home/levente/windows-on-switch-v2/refs/windows-switch/patches/nintendoswitchpkg-hekate.patch) & [`-zzzzzzshim-a64only.patch`](file:///home/levente/windows-on-switch-v2/refs/windows-switch/patches/nintendoswitchpkg-zzzzzzshim-a64only.patch) (`windows-switch`) | L1–79; L1–33 | Patches upstream `MemoryMap.h` (`T210` `edk2-stable202102`) for `hekate` + shim at `0xAA000000`. | Only reserves `0x00384000` at `0xF5A00000` (misses `LOG_FB`/`NYX_FB` up to `0xF6A00000`) and cuts first bank at `0xFE900000` (collides if `NVDEC/TSEC` carveout extends to `0xFE600000`). | Adopt `winx`'s `0x01000000` FB reservation (`0xF5A00000`–`0xF6A00000`) and `0xFE000000` upper DRAM cutoff. |
| [`nintendoswitchpkg-zzzzzzzzzcpu1428.patch`](file:///home/levente/windows-on-switch-v2/refs/windows-switch/patches/nintendoswitchpkg-zzzzzzzzzcpu1428.patch) (`windows-switch`) | L9–157 | Probes `MAX77812` (`0x31`/`0x33`) `M4_VOUT` inside `SdMmc.c` (`CpuBoost1428`), raises `VDD_CPU` to 1120 mV (`0xAE`) and `PLLX` to 1785.6 MHz. | Mixes CPU/PMIC DVFS logic inside `SdMmcDxe`; bypasses `PmicDxe`/`ClockManagementDxe`; assumes `T210B01` static boost without thermal feedback. | Extract `MAX77812` logic into a proper `Max77812Lib`/`PmicDxe` driver and coordinate clocks via `ClockManagementDxe` / TF-A. |

---

## 3. Deep-Dive 1: PMIC & Power Rail Initialization (`MAX77620HEWJ` + `MAX77812EWB` on `I2C5`)

### Ground-Truth `T210B01` (`Iowa`) Reference (`refs/hekate/bdk/`)
Per [`refs/hekate/bdk/power/max7762x.c`](file:///home/levente/windows-on-switch-v2/refs/hekate/bdk/power/max7762x.c#L76-L133), [`max77812.h`](file:///home/levente/windows-on-switch-v2/refs/hekate/bdk/power/max77812.h#L20-L60), [`soc/hw_init.c`](file:///home/levente/windows-on-switch-v2/refs/hekate/bdk/soc/hw_init.c#L302-L373), and [`soc/ccplex.c`](file:///home/levente/windows-on-switch-v2/refs/hekate/bdk/soc/ccplex.c#L32-L52):
1. **Regulator Topology Shift:** Erista (`T210`) uses `MAX77620AEWJ` (`0x3C`) + two single-phase `MAX77621` bucks (`0x1B` CPU, `0x1C` GPU) gated by `MAX77620` `GPIO5`/`GPIO6`. Mariko (`T210B01` / `Iowa`) **removes both `MAX77621` chips** and pairs `MAX77620HEWJ` (`0x3C`) with a **`MAX77812EWB` multi-phase buck regulator** on **`I2C5` (`0x7000D000`)**:
   - **I2C Slave Address (`0x31` vs `0x33`):** Determined by `FUSE_RESERVED_ODM28_B01 & 1` (`0` -> `0x31` Phase-31: 3-phase `M1` GPU + 1-phase `M4` CPU; `1` -> `0x33` Phase-211: 2-phase `M1` GPU + 1-phase `M3` DRAM + 1-phase `M4` CPU).
   - **Register Map:** `EN_CTRL` = `0x06` (`M1` bit 0, `M3` bit 4, `M4` bit 6), `M1_VOUT` (GPU) = `0x23`, `M3_VOUT` (DRAM on Phase-211) = `0x25`, `M4_VOUT` (CPU) = `0x26`. Step size = `5 mV` from `250 mV` base (`V = 250 + reg * 5` mV).
2. **`MAX77620HEWJ` Differences on `T210B01`:**
   - `SD0` (`VDD_CORE`) is set to **`1.05 V`** on `T210B01` (vs. `1.125 V` on `T210` Erista).
   - `SD2` is set to **`1.325 V`** with `SD_CFG1_FSRADE_SD_ENABLE` to supply `LDO0`/`LDO1`/`LDO8`.
   - `LDO8` (`2.8 V`) is enabled on `Hoag` (`hw_init.c` L367–371) for `I2C1` pad power, whereas `Iowa` relies on standard board pull-ups.
   - `LDO2` (`1.8 V`/`3.3 V`) powers `SDMMC1` I/O; `LDO6` (`2.9 V`) powers the `FTM4` touchscreen.

### Gap Comparison (`winx` vs. `windows-switch`)
- **`winx`:**
  - [`Max7762xPmicLib.c`](file:///home/levente/windows-on-switch-v2/refs/winx/Library/Max7762xPmicLib/Max7762xPmicLib.c#L55-L69) only implements `MAX77620` (`0x3C`) and embeds Erista defaults (`sd0=625 mV`, `MAX77620_SD0_VOLT_MASK=0x3F` in [`Max77620.h`](file:///home/levente/windows-on-switch-v2/refs/winx/Include/Device/Max77620.h#L80) vs `0x7F` in `hekate`). Calling `max77620_config_default()` on `Iowa` would corrupt Mariko rail sequencing.
  - [`LitePerformanceDxe.c`](file:///home/levente/windows-on-switch-v2/refs/winx/Drivers/ClockManagementDxe/t214/LitePerformanceDxe.c#L131-L136) correctly detects `MAX77812` (`0x31` vs `0x33`) by probing `M4_VOUT` (`0x26`) without needing secure ODM28 fuse reads, and [`0001-t214-psci-pmic-power.patch`](file:///home/levente/windows-on-switch-v2/refs/winx/patches/atf/0001-t214-psci-pmic-power.patch#L65-L232) cleanly implements `T210B01` `I2C5` reset/shutdown in `BL31`—but both are isolated behind `Hoag`/`Lite` flags.
- **`windows-switch`:**
  - [`CpuBoost1428`](file:///home/levente/windows-on-switch-v2/refs/windows-switch/patches/nintendoswitchpkg-zzzzzzzzzcpu1428.patch#L107-L157) probes `0x31`/`0x33` inside `SdMmcDxe` and safely ramps `MAX77812` `M4_VOUT` to `0xAE` (`1120 mV`) before switching `CCLK_BURST` (`0x60006020`/`0x60006368`) and `PLLX` (`1785.6 MHz`), while [`shim.S`](file:///home/levente/windows-on-switch-v2/refs/windows-switch/shim/shim.S#L863-L915) handles `MAX77620` (`0x3C`) `ONOFFCNFG1`/`2` power-off on `PSCI_SYSTEM_OFF`. However, `PmicDxe` / `Max7762xPmicLib` itself remains unpatched Erista code.

---

## 4. Deep-Dive 2: `UART-A` (`0x70006000`) `SerialPortLib` (115200 Baud)

### Ground-Truth `T210B01` (`Iowa`) Serial Architecture
- **Pin & Port Mapping:** On `Iowa` (`HAD-CPU-10`), **`UART-A` (`0x70006000`)** is the primary debug serial port exposed on **Cluster C testpads** (`UART1_TX`/`RX`/`RTS`/`CTS`, 1.8V logic) and explicitly pinmuxed by [`hekate` `hw_init.c`](file:///home/levente/windows-on-switch-v2/refs/hekate/bdk/soc/hw_init.c#L136). Conversely, `UART-B` (`0x70006040`) and `UART-C` (`0x70006200`) are routed to the **Right and Left Joy-Con rails** and put into GPIO input mode by `hekate` (`hw_init.c` L117–124).
- **Clock & Divisor Math ([`hekate/bdk/soc/uart.c`](file:///home/levente/windows-on-switch-v2/refs/hekate/bdk/soc/uart.c#L26-L49)):** With `UART-A` clocked from `PLLP` (`408 MHz`, `CLK_SOURCE_UARTA` = `0x60006178`), the 8250/16550 divisor for `115200` baud (8N1, 32-bit MMIO stride `RegShift = 2`) is:
  $$\text{divisor} = \left\lfloor \frac{8 \times 115200 + 408000000}{16 \times 115200} \right\rfloor = 221 \text{ (`0xDD`, } 115384.6 \text{ baud)}$$

### Critical Gaps in Both Codebases
1. **Both `winx` and `windows-switch` target `UART-B` (`0x70006040`), NOT `UART-A` (`0x70006000`):**
   - [`refs/winx/Library/Tegra8250SerialPortLib/Serial.h`](file:///home/levente/windows-on-switch-v2/refs/winx/Library/Tegra8250SerialPortLib/Serial.h#L6-L7): `#define CONFIG_CONSOLE_SERIAL_TEGRA210_UART_ADDRESS 0x70006040` (`UARTB`).
   - [`refs/winx/AcpiTables/Dbg2.aslc`](file:///home/levente/windows-on-switch-v2/refs/winx/AcpiTables/Dbg2.aslc#L64-L68): Hardcodes `0x70006040` and `"\\_SB.UAR2"`.
   - [`refs/windows-switch/shim/shim.S`](file:///home/levente/windows-on-switch-v2/refs/windows-switch/shim/shim.S#L24-L37): Hardcodes `UART_BASE = 0x70006040` and `UARTB_BIT = 7`.
2. **Unclocked MMIO Bus Hang Risk:**
   - [`NintendoSwitch.dsc`](file:///home/levente/windows-on-switch-v2/refs/winx/NintendoSwitch.dsc#L438-L450) disables `Tegra8250SerialPortLib` (`BaseSerialPortLibNull`) by default under `SWITCH_HEKATE` because `hekate`'s `hw_deinit()` may gate UART clocks—and [`Tegra8250SerialPortLib.c`](file:///home/levente/windows-on-switch-v2/refs/winx/Library/Tegra8250SerialPortLib/Tegra8250SerialPortLib.c#L19-L43) writes `uart_ptr->ier`/`lcr` **without checking or enabling `CAR` (`0x60006000`) clocks/resets**, which freezes the CPU!
   - By contrast, `shim.S` (L954–979) checks `CAR` `CLK_ENB_L` (`0x60006010`) and `RST_DEV_L` (`0x60006004`) before touching UART registers, preventing hangs.
   - `windows-switch` also had to hide `\_SB.UAR2` in [`nintendoswitchpkg-zzzzzzzzzzzzzznouart-a64only.patch`](file:///home/levente/windows-on-switch-v2/refs/windows-switch/patches/nintendoswitchpkg-zzzzzzzzzzzzzznouart-a64only.patch#L10-L12) because Windows ARM64's inbox `NVDA0100` driver raised an SError probing unclocked `UART-B`, and [`nintendoswitchpkg-zzzzzzzzzzzzzrtnull-a64only.patch`](file:///home/levente/windows-on-switch-v2/refs/windows-switch/patches/nintendoswitchpkg-zzzzzzzzzzzzzrtnull-a64only.patch#L9-L13) forced `DXE_RUNTIME_DRIVER` to use `BaseSerialPortLibNull` to prevent physical-address UART writes after `SetVirtualAddressMap()`.

**Milestone 1 Action:** Update `Serial.h`, `Dbg2.aslc`, and (if used) `shim.S` to **`UART-A` (`0x70006000`, `CLK_ENB_L` / `RST_DEV_L` bit 6)**, and add a `CAR` + `PINMUX_AUX_UART1_*` initializer inside `Tegra8250SerialPortLib.c` (plus keep `DXE_RUNTIME_DRIVER` bound to `BaseSerialPortLibNull`).

---

## 5. Deep-Dive 3: PSCI `CPU_ON`, `CNTFRQ_EL0` (`19200000`), and `CNTVOFF_EL2` Zeroing

| Requirement (4x Cortex-A57) | `refs/winx` Implementation (EL3 `BL31` Model) | `refs/windows-switch` Implementation (EL2 Shim Model) | Gap / Risk Assessment |
| :--- | :--- | :--- | :--- |
| **Secondary Core `PSCI_CPU_ON`** | Handled natively at **EL3** by Lineage TF-A [`bl31`](file:///home/levente/windows-on-switch-v2/refs/winx/Tools/build-t214-atf.py#L59-L68) (`TZDRAM_BASE=0xFFF00000`, `PROGRAMMABLE_RESET_ADDRESS=1`). [`Fadt.aslc`](file:///home/levente/windows-on-switch-v2/refs/winx/AcpiTables/Fadt.aslc#L68) advertises `ARM_PSCI_COMPLIANT` (`SMC`). | Stock `hekate` `BL31` boots secondary cores at EL2. [`shim.S`](file:///home/levente/windows-on-switch-v2/refs/windows-switch/shim/shim.S#L432-L459) traps `SMC` (`HCR_EL2.TSC`), saves Windows' entry/context in `SMP_TABLE` (`0xAA0FF000`), passes `secondary_entry` to `BL31`, and drops to **EL1** ([L788–835](file:///home/levente/windows-on-switch-v2/refs/windows-switch/shim/shim.S#L788-L835)). | Both work on `T210B01`. Note `winx`'s [`Switch.c`](file:///home/levente/windows-on-switch-v2/refs/winx/Library/NintendoSwitchPlatformLib/Switch.c#L57-L62) has stale `MPIDR` `{0x0, 0x100..0x103}` (Cluster 1) instead of `0..3` (`Aff1=0`) used by [`Madt.aslc`](file:///home/levente/windows-on-switch-v2/refs/winx/AcpiTables/Madt.aslc#L61-L72) and [`NintendoSwitch.dsc`](file:///home/levente/windows-on-switch-v2/refs/winx/NintendoSwitch.dsc#L610-L611). |
| **`CNTFRQ_EL0` (`19200000`)** | [`NintendoSwitch.dsc`](file:///home/levente/windows-on-switch-v2/refs/winx/NintendoSwitch.dsc#L612) sets `PcdArmArchTimerFreqInHz|19200000`. [`PrePi.c`](file:///home/levente/windows-on-switch-v2/refs/winx/PrePi/PrePi.c#L181) notes `edk2-stable202402` relies on `BL31` programming `CNTFRQ_EL0` (`19.2 MHz`). | [`nintendoswitchpkg-zzzzzel1-a64only.patch`](file:///home/levente/windows-on-switch-v2/refs/windows-switch/patches/nintendoswitchpkg-zzzzzel1-a64only.patch#L9-L10) sets `PcdArmArchTimerFreqInHz|0` because `edk2-stable202102` `ArmArchTimerLib` attempted to **write** `CNTFRQ_EL0` from EL1, faulting immediately. | Keep `edk2-stable202402` (`winx`) or `PcdArmArchTimerFreqInHz=0` when running UEFI at EL1; verify `BL31` sets `CNTFRQ_EL0 = 19200000` on **all 4 cores** during `PSCI_CPU_ON`. |
| **`CNTVOFF_EL2` Zeroing** | [`ArchPrePi.c`](file:///home/levente/windows-on-switch-v2/refs/winx/PrePi/AArch64/ArchPrePi.c#L23-L33) sets `CNTHCTL_EL2` (`EL1PCTEN | EL1PCEN`) on Core 0, **but never writes `CNTVOFF_EL2`** (relies on TF-A `BL31` zeroing it per-core). | **Explicitly verified:** [`shim.S`](file:///home/levente/windows-on-switch-v2/refs/windows-switch/shim/shim.S#L280-L282) executes `msr cntvoff_el2, xzr` on Core 0 and again at [`secondary_entry`](file:///home/levente/windows-on-switch-v2/refs/windows-switch/shim/shim.S#L818-L820) for Cores 1–3 before `eret` to EL1. | **Critical:** In `winx`, verify Lineage `BL31` zeroes `CNTVOFF_EL2` on warm/secondary `CPU_ON` or add `msr cntvoff_el2, xzr` in `ArchPrePi.c` (when `CurrentEL == EL2`) to prevent `CLOCK_WATCHDOG_TIMEOUT` (`0x101`). |
| **Mariko BPMP Boot Race** | Not present in `bl33_stub.S` / `PrePi` (relies on `hekate` + `BL31` ordering). | [`shim.S`](file:///home/levente/windows-on-switch-v2/refs/windows-switch/shim/shim.S#L126-L136) documents that on **Mariko (`T210B01`)**, BPMP DRAM training continues briefly after `hekate` handoff and adds a configurable `DELAY_MS` before UEFI starts. | Worth testing/preserving as a diagnostic guard during Milestone 1 `Iowa` bring-up if early SEC hangs occur. |

---

## 6. Deep-Dive 4: UEFI Memory Map Carveouts (TZRAM / EL2 Shim / GOP Framebuffer)

Switch V2 (`Iowa`) ships **4 GiB LPDDR4X** spanning `0x80000000`–`0x17FFFFFFF` (`4096 MiB`), split around the 32-bit MMIO/carveout boundary at `0x100000000`. Comparing [`refs/winx/Include/Device/MemoryMap.h`](file:///home/levente/windows-on-switch-v2/refs/winx/Include/Device/MemoryMap.h#L61-L213), [`refs/windows-switch/patches/nintendoswitchpkg-hekate.patch`](file:///home/levente/windows-on-switch-v2/refs/windows-switch/patches/nintendoswitchpkg-hekate.patch#L5-L66), and [`refs/hekate/bdk/memory_map.h`](file:///home/levente/windows-on-switch-v2/refs/hekate/bdk/memory_map.h#L44-L112):

| Physical Address Range | Size | Owner / Purpose on `T210B01` | `refs/winx` Status (`SWITCH_BOOT_CHAIN_HEKATE`) | `refs/windows-switch` Status (`hekate` + `shim` patches) |
| :--- | :--- | :--- | :--- | :--- |
| `0x00000000`–`0x7FFFFFFF` | 2048 MiB | Tegra MMIO (`GIC`, `CAR`, `UART`, `I2C`, `SDMMC`, `XUSB`, `DC`) & IRAM | Mapped `AddDev` / `EfiMemoryMappedIO` (`Device`). | Mapped `AddDev` / `EfiMemoryMappedIO` (`Device`). |
| `0x80000000`–`0x8010FFFF` | 1.06 MiB | Bank 0 low DRAM (Note: `hekate` `HOS_RSVD` is `0x80000000`–`0x81000000` during IPL, free post-handoff) | `EfiConventionalMemory`. | `0x80000000`–`0x8010FFFF` `EfiConventionalMemory`; **`0x80110000`–`0x801EFFFF`** holds copied UEFI FD (`EfiBootServicesCode`). |
| `0xA0000000`–`0xA00FFFFF` | 1 MiB | `hekate` `mtc_tbl_b01.bin` (`T210B01` DRAM table staging) | Reserved (`EFI_RESOURCE_MEMORY_RESERVED` / `EfiMaxMemoryType`, defensive). | Reserved (`EFI_RESOURCE_MEMORY_RESERVED` / `EfiMaxMemoryType`). |
| `0xA9FB0000`–`0xA9FFFFFF` | 320 KiB | `hekate` BL33 env (`0xA9FC0000`) & `LitePerformanceDxe` handoff | **GAP:** Reserved **only** if `SWITCH_LITE_PERFORMANCE` is defined! | **Not reserved** (available as `EfiConventionalMemory`). |
| `0xAA000000`–`0xAA0FFFFF` | 1 MiB | `bl33.bin` (`4 KiB` stub + FD in `winx`; `"WPSHIM01"` + `0xAA0FC000` S2 tables + `0xAA0FF000` EL2 trap vectors/stack in `windows-switch`) | `EfiBootServicesCode` (reclaimable by OS after `ExitBootServices`, safe since `winx` uses EL3 `BL31`). | Reserved via `-zzzzzzshim-a64only.patch` (`EfiMaxMemoryType`). **Gap:** Stage-2 tables in `shim.S` still map `0xAA000000` RW to EL1. |
| `0xF5A00000`–`0xF69FFFFF` | 16 MiB | `hekate` Framebuffers (`IPL_FB` `0xF5A00000`, `LOG_FB` `0xF5E00000`, `NYX_FB` `0xF6200000`, `NYX_FB2` `0xF6600000`) | **Correctly reserved** (full `0x01000000` = 16 MiB, `WRITE_THROUGH`, `EfiMaxMemoryType`). | **GAP:** Only reserves `0x00384000` (3.52 MiB at `0xF5A00000`), leaving `0xF5D84000`–`0xF69FFFFF` exposed as free RAM! |
| `0xFE000000`–`0xFFFFFFFF` | 32 MiB | Security Carveouts (`NVDEC/TSEC` down to `0xFE600000`, GPU WPR `0xFFC00000`, GPU FW `0xFFD00000`, SECFW/BPMP `0xFFE00000`, TZDRAM `0xFFF00000`) | **Safely unmapped** (`0xFE000000` cutoff). If `SWITCH_LITE_PERFORMANCE` is set, maps `0xFFE00000` (1 MiB) as `EfiReservedMemoryType` (`Device`) for BPMP mailbox. | **GAP:** Only cuts at `0xFE900000` (`23 MiB`), which overlaps if `CARVEOUT_NVDEC_TSEC_ENABLE=1` (`0xFE600000`), and lacks `0xFFE00000` BPMP mailbox mapping. |
| `0x100000000`–`0x16FFFFFFF` | 1792 MiB | Bank 1 DRAM (3.75 GiB ceiling) | `EfiConventionalMemory`. | `EfiConventionalMemory`. |
| `0x170000000`–`0x17FFFFFFF` | 256 MiB | Upper Bank 1 DRAM (4.0 GiB top) | **Unmapped** (inherited from legacy coreboot map). | **Unmapped** (inherited from `NintendoSwitchPkg`). |

> **UEFI Type Hygiene Note:** Both repos mark reserved regions with `EFI_RESOURCE_MEMORY_RESERVED` + `EfiMaxMemoryType` in `MemoryMap.h`. For strict Windows 11 `winload.efi` / ACPI compliance, permanent firmware/framebuffer carveouts (`0xF5A00000` GOP FB, `0xAA0FF000` EL2 shim, `0xA0000000` MTC, `0xA9FB0000` handoff) should use **`EfiReservedMemoryType`** so `MemoryAllocationHob` never presents an invalid `EfiMaxMemoryType` enum to the boot manager.

---

## 7. Local Build Toolchain Verification (Fedora Linux 45 Workstation)

Host environment inspected on `2026-12-01` (`Fedora Linux 45 Workstation Edition`):

| Tool / Package | Status on Host | Detected Path / Version | Required RPM Package(s) | Purpose |
| :--- | :--- | :--- | :--- | :--- |
| `git` | **Installed** | `/usr/bin/git` (`2.56.1`) | `git` | Repository & submodule management |
| `python3` | **Installed** | `/usr/bin/python3` (`3.15.2`) | `python3` | EDK2 `BaseTools`, `make-bl33.py`, `shim/build.py` |
| `gcc` (host) | **Installed** | `/usr/bin/gcc` (`16.2.1`) | `gcc` | Host EDK2 `BaseTools` C compilation |
| `make` | **Installed** | `/usr/bin/make` | `make` | EDK2 `BaseTools` & `hekate` builds |
| `uuidgen` | **Installed** | `/usr/bin/uuidgen` | `util-linux` | GUID generation |
| **`aarch64-linux-gnu-gcc`** | **MISSING** | — | `gcc-aarch64-linux-gnu`, `binutils-aarch64-linux-gnu` | AArch64 cross-compiler/linker for EDK2 `GCC5`, `bl33_stub.S`, and TF-A `bl31` |
| **`iasl`** | **MISSING** | — | `acpica-tools` | ACPICA compiler for `AcpiTables/` (`Dsdt.asl` -> `.aml`) |
| **`nasm`** | **MISSING** | — | `nasm` | Required by EDK2 `BaseTools` build system checks |
| **`dtc`** | **MISSING** | — | `dtc` | Device Tree Compiler (inspecting/validating Switchroot `tegra210b01` DTS references) |
| **`g++`** *(extra EDK2 req)* | **MISSING** | — | `gcc-c++` | Required to compile EDK2 `BaseTools/Source/C` (`GenFv`, `VfrCompile`, etc.) |
| **`libuuid-devel`** *(extra EDK2 req)* | **MISSING** | — | `libuuid-devel` | Required headers (`<uuid/uuid.h>`) to compile EDK2 `BaseTools/Source/C` |
| `arm-none-eabi-gcc` *(optional)* | **MISSING** | — | `arm-none-eabi-gcc-cs` | Only needed if recompiling `CTCaer/hekate` BPMP payloads (`ARM7TDMI`) |

### Installation Command (Fedora 45)
```bash
sudo dnf install gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu acpica-tools nasm dtc gcc-c++ libuuid-devel
```
*(Optional, if rebuilding `hekate` BPMP binaries: add `arm-none-eabi-gcc-cs arm-none-eabi-newlib`.)*

### Fedora 45 Toolchain Pitfalls to Anticipate
1. **Host `gcc` 16.2.1 Strictness:** Older EDK2 `BaseTools/Source/C` (`edk2-stable202102` or `edk2-stable202402`) may fail under GCC 16 with new `-Werror` diagnostics (e.g., `-Wdangling-pointer`, `-Wuse-after-free`, or C23 default `-std=gnu23` keyword/prototype rules). Expect to pass `BUILD_CFLAGS="-std=gnu17 -Wno-error"` when running `make -C BaseTools`.
2. **Host `python3` 3.15.2 Compatibility:** Older EDK2 `BaseTools/Source/Python` scripts (especially `edk2-stable202102` used by `windows-switch`) reference stdlib modules removed in Python 3.12+/3.13+ (e.g., `distutils`, `imp`, `cgi`). Prefer **`edk2-stable202402`** (`winx`) or run `BaseTools` inside a Python 3.11/3.12 virtual environment / container.

---

## 8. Concrete Milestone 1 Remediation Plan (Next Actions)

1. **Install Missing Packages:** Run the `dnf install` command above and verify `aarch64-linux-gnu-gcc --version`, `iasl -v`, `nasm -v`, `dtc --version`.
2. **Adopt `refs/winx` (`edk2-stable202402` + EL3 `BL31`) as Primary Firmware Base:** Avoid `windows-switch`'s resident EL2 `shim.S` memory/Stage-2 constraints; use `winx`'s clean `SWITCH_HEKATE` + TF-A `BL31` path (`0xFFF00000` TZDRAM + `0xAA000000` `bl33.bin`), while porting `shim.S`'s `CNTVOFF_EL2` verification and Mariko `DELAY_MS` awareness if needed.
3. **Decouple `T210B01` Core Support from `Hoag` (`SWITCH_LITE_*`) in `refs/winx`:**
   - Introduce a shared `-D SWITCH_SOC_T210B01=1` flag in `NintendoSwitch.dsc` so `Iowa` (`SWITCH_BOARD_MARIKO`) automatically pulls `LiteResetDxe.c`, `LitePerformanceDxe.c` (BPMP + `MAX77812` `0x31`/`0x33` probe), and `MemoryMap.h` (`0xA9FB0000` + `0xFFE00000` carveouts) without triggering `Hoag`-specific panel/GPIO assumptions.
   - Fix `mSwitchCoreInfoTable` in `Library/NintendoSwitchPlatformLib/Switch.c` (`0x100..0x103` -> `0..3`) and change `EfiMaxMemoryType` carveouts in `MemoryMap.h` to `EfiReservedMemoryType`.
4. **Bring Up `UART-A` (`0x70006000`) at 115200 Baud:**
   - Update `Library/Tegra8250SerialPortLib/Serial.h` (`0x70006040` -> `0x70006000`) and `AcpiTables/Dbg2.aslc` (`0x70006000`, `\_SB.UAR1`), add safe `CAR` (`0x60006000`) `UARTA` clock/reset + pinmux setup in `SerialPortInitialize()`, and set `UAR2._STA = 0` in `Dsdt.asl` for initial bring-up.
5. **Validate Milestone 1 Build & Hardware Gate:**
   - Build `bl31.bin` (`Tools/build-t214-atf.py`) + `bl33.bin` (`Tools/build-woa.sh` with `-D SWITCH_BOARD_MARIKO=1 -D SWITCH_SERIAL_8250=1`), verify with `Tools/make-bl33.py --verify`, and confirm **EDK2 UEFI Shell** over `UART-A` (`115200 8N1`) on `HAD-001` (`Iowa`) showing 4 Cortex-A57 cores and valid `memmap`.
