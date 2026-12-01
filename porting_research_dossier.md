# Architectural Research Dossier: Bare-Metal Windows 11 on ARM64 Port to Nintendo Switch V2 (`Iowa` / `HAD-001` / `T210b01`)

> **Scope & Mandate:** Ground-truth architectural feasibility study and engineering roadmap for booting **Windows 11 on ARM (ARM64)** **natively (bare-metal)** on the **Nintendo Switch V2** (model `HAD-001`, mainboard `HAD-CPU-10`, Switchroot codename **Iowa**, SoC **NVIDIA Tegra X1+ / `T210b01` / `ODNX10-A1`** *"Mariko"*).
>
> **Strict Exclusion Policy (`deep-repo-auditor` Rule 1):** Any solution relying on Linux + KVM + QEMU virtualization (e.g., booting Windows inside Switchroot L4T Ubuntu or Fedora L4T) is explicitly **rejected** as out of scope. Every architectural decision below applies strictly to bare-metal UEFI/ACPI -> `bootmgfw.efi` -> `winload.efi` -> `ntoskrnl.exe` execution.

---

## Executive Feasibility Verdict

| Dimension | Verdict | Architectural Rationale |
| :--- | :--- | :--- |
| **Overall Bare-Metal Feasibility** | **Conditionally Feasible (Win11 22H2/23H2)** | Viable for bare-metal NT kernel bring-up, UEFI GOP / KMDOD display, USB/microSD boot, and custom KMDF peripheral drivers using a hardware modchip + `hekate` + EDK2 UEFI + EL3/EL2 PSCI firmware. |
| **Target OS Ceiling** | **Windows 11 23H2 ARM64 (Build 22631)** | **24H2+ (Build 26100+) is architecturally blocked** on unmodified `T210b01` silicon due to mandatory ARMv8.1-A LSE atomic instructions absent on Cortex-A57 (ARMv8.0-A). |
| **Display & Graphics** | **2D Software / KMDOD Only** | `BasicDisplay.sys` over UEFI GOP works immediately; a custom **KMDOD** can add VSync, rotation, and backlight control. **No 3D acceleration** (`GM20B` Maxwell lacks signed Windows ARM64 WDDM/UMD drivers). |
| **Hyper-V / VBS / HVCI** | **Incompatible (unless EL3 BL31 used)** | `T210b01` ships no standard EL3 PSCI firmware. Resident EL2 PSCI shims lock out EL2 from Hyper-V/VBS; migrating PSCI to EL3 (TF-A `BL31`) frees EL2, though 4GB RAM makes VBS undesirable anyway. |
| **Erista (`T210`) Reuse** | **Partial (High Risk on Power/DRAM)** | Peripheral MMIO blocks largely align, but `T210b01` uses `MAX77812` + `MAX77620H`, LPDDR4X, and Mariko-specific XUSB Falcon / DVFS / memory training. **Never reuse Erista DVFS or EMC tables on Iowa.** |

---

## Phase 1: Hardware & Silicon Constraints (`Tegra X1+` / `T210b01` "Mariko")

### 1.1 CPU & ISA Compatibility (`ARMv8.0-A` vs. Windows 11 `22H2/23H2` vs. `24H2+`)

1. **Physical Core Topology Correction (`T210` vs. `T210b01`):**
   - **Original `T210` (*Erista*, `ODNX02-A2`, 20nm):** Physically contained 4x ARM Cortex-A57 + 4x ARM Cortex-A53 clusters, but lacked Cache Coherent Interconnect (CCI) heterogeneous multi-processing (HMP); only one cluster could operate at a time, and due to cluster-switching crossbar errata, Nintendo permanently disabled the Cortex-A53 cluster in firmware/silicon configuration.
   - **Switch V2 `T210b01` (*Mariko / Iowa*, `ODNX10-A1`, 16nm TSMC):** In the 16nm die shrink, NVIDIA **physically removed the 4x Cortex-A53 cluster** from the silicon die. `Iowa` exposes strictly **4x ARM Cortex-A57** cores (`CCPLEX`) alongside an auxiliary 32-bit **ARM7TDMI** Boot and Power Management Processor (`BPMP` / `AVP`).
   - **Implication for Windows ACPI/HAL:** Do **not** model asymmetric `big.LITTLE` processor nodes or heterogeneous scheduling domains in `MADT`/`DSDT`. Present a uniform quad-core Cortex-A57 SMP topology (`MPIDR_EL1` `0x0`–`0x3`).

2. **ARMv8.0-A Instruction Set Ceiling (`22H2/23H2` vs. `24H2+`):**
   - ARM Cortex-A57 implements **ARMv8.0-A**, which supports only Load-Exclusive / Store-Exclusive (`LDXR`/`STXR`) atomic primitives. It **lacks** the **ARMv8.1-A Large System Extensions (LSE)** atomic instructions (`CAS`, `CASP`, `LDADD`, `LDCLR`, `LDEOR`, `LDSET`, `SWP`).
   - **Windows 11 22H2 (Build 22621) & 23H2 (Build 22631):** The last mainstream Windows 11 ARM64 baselines compiled to tolerate ARMv8.0-A cores without unconditional LSE execution in `ntoskrnl.exe` and core inbox drivers (matching the documented compatibility ceiling for Raspberry Pi 4 Cortex-A72 and Lumia 950 XL Snapdragon 810).
   - **Windows 11 24H2 (Build 26100+, and Insider builds ~25163+):** Microsoft raised the ARM64 architectural floor to **ARMv8.1-A+** with mandatory LSE atomics emitted directly in the NT kernel, HAL, and system libraries. Attempting to boot stock 24H2 on `T210b01` triggers fatal undefined-instruction exceptions (`EXCEPTION_ILLEGAL_INSTRUCTION`) during early kernel initialization.
   - **Why EL2 Trapping or Kernel Binary Patching Fails as a Sustainable Solution:**
     - *Hardware Trap Limitation:* On ARMv8.0-A, undefined instructions executed at EL1 (`ntoskrnl.exe`) synchronously trap to **`VBAR_EL1`** (handled by NT itself), **not** EL2 (`HCR_EL2` contains no general-purpose trap control to redirect EL1 undefined-opcode faults to a hypervisor shim). An EL2 shim therefore **cannot** transparently trap and emulate LSE opcodes for Windows.
     - *Static Binary Patching Limitation:* Rewriting LSE opcodes into `LDXR`/`STXR` sequences or hooking EL1 `VBAR_EL1` breaks **Kernel Patch Protection (PatchGuard / KPP)**, invalidates Authenticode signatures across hundreds of binaries, breaks Windows servicing, and introduces extreme spin/trap latency under multi-core lock contention.
   - **Architectural Mandate:** Lock the target OS baseline to **Windows 11 23H2 ARM64 (Build 22631)** (or 22H2 Build 22621).

### 1.2 Memory & Storage Architecture

1. **4GB LPDDR4X Ceiling & Memory Map:**
   - **Physical RAM:** 4 GiB LPDDR4X mapped starting at physical address `0x80000000` (4 GiB span `0x80000000`–`0x17FFFFFFF`).
   - **Reserved Carveouts:** TZRAM / EL3 `BL31` or EL2 PSCI shim memory, TrustZone carveouts, and the UEFI GOP linear framebuffer (`1280 * 720 * 4 ≈ 3.52 MiB`, typically rounded to 4–8 MiB aligned) reduce OS-visible `EfiConventionalMemory` to roughly **~3.6–3.8 GiB**.
   - **Mariko LPDDR4X & Power Rules (`tegra-t210b01-hardware-reference` Rule 3):** Unlike Erista's 1.1V LPDDR4, `Iowa` uses **LPDDR4X** (0.6V I/O `VDDQ`) with different EMC timing parameters, lower core voltages, and higher clock headroom (stock 1600 MHz; Switchroot/Minerva PTSA profiles scale up to 2133–3200 MT/s). **Never apply `T210` (Erista) DVFS or EMC frequency/voltage tables to `T210b01` (Iowa).**
   - **Windows 11 Footprint & Paging Strategy:**
     - Unmodified Windows 11 ARM64 consumes ~1.8–2.5 GiB commit at idle, leaving tight physical headroom for DWM, browser/app workloads, and driver pools.
     - **Mitigations:** Strip non-essential inbox UWP/telemetry services during offline WIM servicing, retain NT Memory Compression (`Enable-MMAgent -MemoryCompression`), and provision a **fixed 2–4 GiB `pagefile.sys`**:
       - *Onboard 32GB eMMC (`SDMMC4` @ `0x700b0600`, HS400 ~250–300 MB/s):* Best 4K random IOPS for paging, **but** risks wearing out the internal eMMC module and colliding with Horizon OS / `PRODINFO` / `BOOT0`/`BOOT1` partitions unless carefully partitioned behind an `emuMMC`-safe layout.
       - *microSD (`SDMMC1` @ `0x700b0000`, UHS-I SDR104 capped at ~90–104 MB/s):* Strongly preferred for initial non-destructive bring-up using high-endurance **A2 / U3** microSD cards, accepting higher paging latency.

2. **SDMMC Controller Map (`T210b01`):**
   - `SDMMC1` (`0x700b0000`): External microSD card slot (4-bit UHS-I).
   - `SDMMC3` (`0x700b0400`): Internal `BCM4356` SDIO Wi-Fi bus (4-bit SDIO).
   - `SDMMC4` (`0x700b0600`): Internal 32GB eMMC flash module (8-bit HS400).

### 1.3 GPU (`GM20B` Maxwell) & Display Alternatives

The Tegra X1+ integrates an NVIDIA **GM20B** Maxwell GPU (256 CUDA cores, unified memory architecture via Tegra SMMU/IOMMU and `host1x` syncpoints).

1. **Absence of Signed ARM64 WDDM Drivers:**
   - NVIDIA has **never** published a Windows ARM64 WDDM driver for Tegra Maxwell (`GM20B`), Jetson Nano, or Tegra X1.
   - Legacy Windows RT / Windows 8.1 drivers from Microsoft Surface RT (Tegra 3) and Surface 2 (Tegra 4) are **32-bit ARMv7 (ARM32)** binaries targeting pre-Maxwell VLIW/scalar Tegra GPUs; Windows ARM64 cannot load ARM32 kernel-mode drivers (`ntoskrnl.exe` enforces pure AArch64 PE images).

2. **Three-Tier Display & Graphics Architecture:**
   - **Tier 1 — UEFI GOP + `BasicDisplay.sys` (Mandatory Bring-up Path):**
     - EDK2 (or `hekate` + EDK2 Dxe driver) initializes Tegra Display Controller `DC_A` (`0x54200000`) and MIPI-DSI `DSI_A` (`0x54300000`) in landscape `1280x720` (32bpp linear framebuffer) and publishes `EFI_GRAPHICS_OUTPUT_PROTOCOL`.
     - `winload.efi` inherits the GOP address and binds Microsoft's inbox **`BasicDisplay.sys`**, using **WARP** (CPU-based Direct3D 12 software rasterization across the 4x Cortex-A57 cores) for DWM composition. *Limitations:* No VSync interrupt, no hardware panel rotation, no sleep/DPMS power-off, and no PWM backlight control.
   - **Tier 2 — Custom KMDOD (Kernel-Mode Display-Only Driver) (Recommended Practical Target):**
     - Implement a minimal WDK **KMDOD** (`DXGK_DRIVER_TYPE` display-only) targeting `DC_A` + `DSI_A` + Tegra PWM backlight.
     - *Benefits:* Enables VSync pacing, S0/S3 panel power transitions (`D0`/`D3`), dynamic PWM brightness (`IOCTL_VIDEO_SET_DISPLAY_BRIGHTNESS`), and hardware/scanout orientation handling (critical because Switch LCD panels are natively portrait `720x1280` requiring scanout/framebuffer rotation to `1280x720`). Leaves 3D rendering on Microsoft WARP with ~10x less complexity than a full WDDM driver.
   - **Tier 3 — Full WDDM 2.x/3.x + UMD via `host1x` / `GM20B` (Long-Term Research):**
     - Requires a full Kernel-Mode Driver (KMD) managing Tegra `host1x` channels, syncpoints, `GM20B` GMMU page tables, GPFIFO command submission, and signed/unsigned Falcon microcontroller firmware, paired with a Direct3D 11/12 User-Mode Driver (or Mesa `NVK`/`Zink` ICD bridge).
     - Clean-room register specs exist in Linux `drivers/gpu/drm/tegra/` and `drivers/gpu/drm/nouveau/`, plus community proposals (e.g., Mesa `NVK` + WDDM wrapper discussions on GBAtemp), but represent a multi-person-year engineering effort.

---

## Phase 2: Boot Chain & Firmware (UEFI / ACPI)

### 2.1 Bootloader Entry on Mariko (`Iowa`) Hardware

Unlike Erista (`T210`), whose USB Recovery Mode (RCM) BootROM suffered from CVE-2018-6242 (*Fusée Gelée*), the `T210b01` BootROM patches the RCM DMA buffer overflow in mask ROM. Bare-metal execution on `Iowa` **must** begin with a hardware voltage/clock glitch modchip (**Picofly** RP2040/RP2350 or **Hwfly** FPGA/MCU):

```mermaid
flowchart TD
    A["Power-On Reset -> BPMP (ARM7TDMI) runs immutable T210b01 BootROM"] --> B["BootROM reads encrypted BCT & Package1 from eMMC (SDMMC4)"]
    B --> C{"Hardware Modchip\n(Picofly / Hwfly)"}
    C -->|"Monitors eMMC CMD/CLK/DAT0;\ninjects precision voltage glitch\non SoC core rail"| D["BootROM signature/BCT check bypassed;\nunsigned payload injected"]
    D --> E["Stage-2 on BPMP: CTCaer/hekate\n- Detects T210b01 (Iowa)\n- Inits MAX77620HEWJ + MAX77812EWB\n- Trains LPDDR4X via Minerva (Mariko tables)\n- Brings up DC_A/DSI_A panel"]
    E --> F["hekate loads ARM64 firmware package\ninto DRAM & releases CCPLEX (4x Cortex-A57)"]
    F --> G["EL3 / EL2 Firmware Layer\n(TF-A BL31 at EL3 OR resident EL2 PSCI shim\ntrapping SMC via HCR_EL2.TSC)"]
    G --> H["EDK2 UEFI (AArch64)\n- Publishes GOP Framebuffer\n- Publishes ACPI 6.x Tables\n- Reserves TZRAM/EL2/GOP in Memory Map"]
    H --> I["EFI System Partition (SDMMC1 / USB)\nbootmgfw.efi -> winload.efi"]
    I --> J["Windows 11 23H2 ARM64\nntoskrnl.exe at EL1\n(BasicDisplay.sys + KMDF Drivers)"]
```

### 2.2 EDK2 / UEFI Porting & Pre-`winload.efi` Initialization

#### Audit of Existing EDK2 Implementations
- **`NVIDIA/edk2-nvidia`:** Official NVIDIA Jetson UEFI BSP **does NOT support `T210` or `T210b01`**. Support starts at `T194` (Jetson Xavier) and `T234` (Jetson Orin); original `T210` Jetson Nano used U-Boot/CBoot.
- **`imbushuo/NintendoSwitchPkg`:** Foundational EDK2 + Coreboot platform package for Nintendo Switch (`T210` Erista). Establishes UEFI memory map, GICv2, timer, and basic ACPI scaffolding, but lacks Mariko (`T210b01`) power/DRAM/XUSB init.
- **`hayato41200/Windows-for-Switch`:** Continuation of `NintendoSwitchPkg` adding USB-C, panel handling, and companion Windows drivers, primarily targeting Erista (`T210`) SD boot.
- **`steck0714/winx` & `DanilKhmyrov/windows-switch`:** Newer EDK2 (2024+) forks explicitly adding EL2 PSCI shims and experimental `T210b01`/`T214` (*Mariko*, Switch Lite `Vali`, Switch OLED `Aula`) bring-up (e.g., Mariko XUSB Falcon firmware handling and ACPI updates).
- **`pftf/RPi4`, `WOA-Project/SurfaceDuoPkg` (`Project-Aloha`), `edk2-porting/edk2-msm` (`Renegade-Project`):** Gold-standard SBBR/ACPI 6.x and Project Mu UEFI architectural references for ARMv8.0-A + GICv2 (`pftf/RPi4`) and mobile WOA ACPI/SPB conventions.

#### Pre-`winload.efi` Hardware Initialization Checklist (`Iowa`)
Before `EFI_BOOT_SERVICES.ExitBootServices()` hands control to `winload.efi`, `hekate` + EDK2 must complete:
1. **CAR (`0x60006000`) Clocks & Resets:** Configure `PLLX` (CPU), `PLLM` (LPDDR4X via `minerva`), `PLLC`/`PLLP` (peripherals), `PLLD` (DSI pixel clock), and de-assert resets for `UART-A`, `I2C1`/`I2C3`/`I2C5`, `SDMMC1`/`SDMMC4`, `XUSB`, `DC_A`, and `DSI_A`. Verify `CNTFRQ_EL0` = `19200000` (19.2 MHz) and `CNTVOFF_EL2 = 0` on all 4 Cortex-A57 cores.
2. **Mariko PMIC Initialization (`I2C5` @ `0x7000d000`):**
   - **`MAX77620HEWJ` (`0x3c`):** Enable LDOs/SD rails (`LDO2` 3.3V/1.8V for `SDMMC1` signaling, display `AVDD`/`AVEE` +/-5.4V, touch `3.3V`, Wi-Fi/BT rails) and configure GPIO/32kHz RTC clock output.
   - **`MAX77812EWB` (`0x31`/`0x33`):** Configure Mariko's multi-phase buck rails (`VDD_CPU`, `VDD_GPU`, `VDD_CORE`, `VDD_DDR`) using **strictly Mariko voltage/ramp limits**.
3. **Display Bring-up (`DC_A` `0x54200000` + `DSI_A` `0x54300000`):** Probe panel ID over MIPI-DSI DCS (`JDI` / `Innolux` / `AUO` 6.2" 720x1280 panels used in `HAD-001`), run panel-specific DCS init sequence, configure `DC_A` scanout window + GOP mode, and reserve the framebuffer address in the UEFI Memory Map (`EfiReservedMemoryType` or `EfiMemoryMappedIO` / GOP `BltOnly`/linear mapping).
4. **Privilege Level & PSCI Handoff:** Drop all 4 cores cleanly to **EL1** (or EL2 if Windows starts at EL2 and drops itself, though with an EL2 PSCI shim, `winload.efi` enters at **EL1** with `HCR_EL2.TSC=1` trapping `SMC` calls to EL2). Reserve EL3/EL2 shim pages as `EfiReservedMemoryType` so `ntoskrnl.exe` never allocates over them.

### 2.3 Translating Switchroot `Tegra210b01` DTS to ACPI 6.x Tables

Per `woa-edk2-acpi-porting` Rule 1, `ntoskrnl.exe` **ignores Device Trees**. All buses, interrupts, and power dependencies from Switchroot `tegra210b01` `.dts`/`.dtsi` files must be compiled into **ACPI 6.x AML** (`iasl`).

#### Authoritative `Tegra210b01` (`Iowa`) MMIO & I2C Reference Map
*(Cross-referenced against Switchbrew Wiki, `tegra210.dtsi` / `tegra210b01` DTS, and `CTCaer/hekate`)*

| Hardware Block | Base MMIO Address | Linux DTS / Bus Role | Windows ACPI / Driver Mapping |
| :--- | :--- | :--- | :--- |
| **GIC-400 (GICv2)** | `0x50041000` (Dist), `0x50042000` (CPU) | `arm,gic-400` | ACPI `MADT` (`GICD`, `GICC` x4) |
| **CAR (Clock & Reset)** | `0x60006000` | `nvidia,tegra210-car` | UEFI init + custom PEP/clock KMDF (`switchcpu`) |
| **UART-A** | `0x70006000` | Primary serial console | ACPI `DBG2` (WinDbg `kd`) or `DSDT` `SerCx2` |
| **UART-B / UART-C** | `0x70006040` / `0x70006200` | Joy-Con Right / Left rails | `DSDT` `SerCx2` UART + `NWCP` KMDF |
| **UART-D** | `0x70006300` | `BCM4356` Bluetooth HCI | `DSDT` `SerCx2` + Windows `SerialHCI` |
| **I2C1** | `0x7000c000` | `BM92T36` (`0x18`), `ALC5639` (`0x1c`), `MAX17050` (`0x36`), `BQ24193` (`0x6b`) | `DSDT` `SpbCx` I2C controller + `I2cSerialBusV2` children |
| **I2C3** | `0x7000c500` | `STMicroelectronics FTM4` touch (`0x49`) | `DSDT` `SpbCx` I2C controller + `I2cSerialBusV2` child |
| **I2C5 (PWR_I2C)** | `0x7000d000` | `MAX77620H` (`0x3c`), `MAX77812` (`0x31`/`0x33`) | `DSDT` `SpbCx` I2C controller (PMIC/PEP) |
| **XUSB (xHCI)** | `0x70090000` | USB 3.0/2.0 Host Controller | `DSDT` `PNP0D10` (`USBXHCI.SYS` post-Falcon init) |
| **SDMMC1** | `0x700b0000` | External microSD slot | `DSDT` `PNP0D40` (`sdbus.sys`) or custom Tegra SDHCI KMDF |
| **SDMMC3** | `0x700b0400` | `BCM4356` Wi-Fi SDIO | `DSDT` SDIO host + `SwitchWifi` KMDF |
| **SDMMC4** | `0x700b0600` | Internal 32GB eMMC | `DSDT` `PNP0D40` / custom Tegra SDHCI KMDF |
| **DC_A / DSI_A** | `0x54200000` / `0x54300000` | Display Controller & MIPI-DSI | UEFI GOP (`BasicDisplay.sys`) or custom KMDOD |

#### Required ACPI 6.x Tables
1. **`MADT` (Multiple APIC Description Table):**
   - `GIC Distributor`: Physical base `0x50041000`, GIC Version = `0x02` (GICv2).
   - `GIC CPU Interface (GICC)` x4: One entry per Cortex-A57 (`ProcessorUID` `0..3`, `MPIDR` `0x0..0x3`), GICC base `0x50042000`, `GICV` `0x50046000`, `GICH` `0x50044000`, `VGICMaintenanceInterrupt` = `25`, `PerformanceInterrupt` = `23` (or per-core PMU SPI/PPI), `Enabled` flag = `1`.
2. **`GTDT` (Generic Timer Description Table):**
   - `SecurePL1TimerGSIV` = `29`, `NonSecurePL1TimerGSIV` = `30`, `VirtualTimerGSIV` = `27`, `NonSecurePL2TimerGSIV` = `26` (all PPIs, active-low level-triggered flags).
   - Provide `CntControlBase` / `CntReadBase` if exposing MMIO generic timer frame, or `0xFFFFFFFFFFFFFFFF` when using CP15/system-register generic timers (`CNTPCT_EL0`/`CNTVCT_EL0`).
3. **`FADT` (Fixed ACPI Description Table):**
   - Set **`HW_REDUCED_ACPI`** flag (`Bit 20`).
   - Set **`ARM_BOOT_ARCH`** flags: `PSCI_COMPLIANT` (`Bit 0` = 1), and `PSCI_USE_HVC` (`Bit 1` = 0 for `SMC` trapped by EL2/EL3, or `1` if `HVC` is explicitly used by the EL2 shim).
4. **`DBG2` (Debug Port Table 2):**
   - Expose `UART-A` (`0x70006000`, length `0x40`, Port Type `0x8000` Serial, Subtype `0x0003` ARM PL011 / `0x0000` 16550-compatible — Tegra APB UART is 16550-register-compatible at 32-bit stride `RegShift=2`). Enables early `ntoskrnl.exe` WinDbg (`kd`) debugging.
5. **`DSDT` (Differentiated System Description Table):**
   - Convert each DTS device node into an ACPI `Device()` with vendor/standard `_HID`/`_CID`, `_CRS` (`Memory32Fixed`, `Interrupt(ResourceConsumer, Level, ActiveHigh, Exclusive)` or `GpioInt`, `I2cSerialBusV2`), and **`_DEP`** packages ensuring `SpbCx` (`I2C1`/`I2C3`/`I2C5`) and `GPIO` controller drivers initialize before leaf peripherals (`MAX17050`, `FTM4`, `BM92T36`, `ALC5639`).
   - *Note on `MCFG` / `CSRT`:* `MCFG` is omitted or empty on `Iowa` (internal PCIe root port is not wired to user NVMe/PCIe slots on retail Switch V2; Wi-Fi uses SDIO). `CSRT` (Core System Resource Table) is only needed if exposing non-standard HAL timer or Tegra APB DMA channels (`0x60020000`) to `hal.dll`.

---

## Phase 3: Critical Peripheral & Bus Drivers (KMDF / UMDF 2)

### 3.1 Reusable Driver Templates vs. Legacy Tegra Windows RT Artifacts

- **Recommended Templates (`woa-edk2-acpi-porting` Rule 3):**
  - **`WOA-Project/SurfaceDuoPkg` (`Project-Aloha`) & `edk2-porting/edk2-msm` (`Renegade-Project`):** Provide battle-tested ARM64 WDK KMDF/UMDF2 patterns for `SpbCx` I2C bridges, `GpioClx` GPIO controllers, `BattC` battery miniports, touchscreen `VHF`/`mshidkmdf` drivers, and ACPI `_DEP` coordination.
  - **`hayato41200/Windows-for-Switch-Drivers` & `steck0714/Windows-for-Switch-Drivers`:** Existing community Switch KMDF repositories (CPU/clock, fan, battery, touch, Wi-Fi/BT prototypes) usable as reference architecture—subject to `T210b01` Mariko verification and license audit.
- **NVIDIA Tegra 3/4 Windows RT 8.1 (`Surface RT` / `Surface 2`) Legacy Artifacts:**
  - **Zero Binary Compatibility:** Windows RT 8.1 drivers are 32-bit ARMv7 (ARM32) and cannot load on ARM64 `ntoskrnl.exe`. Furthermore, Tegra 3/4 (`T30`/`T114`) register layouts differ significantly from `T210b01` (e.g., XUSB, AHUB, SDMMC pad calibration, and GIC-400). Their sole value is historical inspection of how Microsoft/NVIDIA structured Windows ACPI `_HID` bindings and INF sections for Tegra buses.

### 3.2 Subsystem-by-Subsystem KMDF / UMDF 2 Driver Architecture

| Subsystem | Hardware IC / Block (`Iowa`) | Bus / Address | Windows Driver Strategy & Clean-Room Reference |
| :--- | :--- | :--- | :--- |
| **Storage (microSD & eMMC)** | Tegra `SDMMC1` & `SDMMC4` | MMIO `0x700b0000` (SD), `0x700b0600` (eMMC) | Inbox `sdbus.sys` (`PNP0D40`) supports basic SDHCI, **but** Tegra `SDMMC` requires vendor-specific pad drive-strength auto-calibration, SDR104/HS400 DLL tuning taps, and `MAX77620H` `LDO2` 3.3V->1.8V signaling switch. **Strategy:** Pre-configure clocks/1.8V pads in UEFI for slow/safe `sdbus.sys` bring-up, then build a clean-room KMDF SDHCI miniport (or ACPI `_DSM` + filter driver) based on Linux `drivers/mmc/host/sdhci-tegra.c`. |
| **USB 3.0 / 2.0 Host** | Tegra `XUSB` (`xHCI` + Falcon MCU) | MMIO `0x70090000` + `XUSB_PADCTL` (`0x7009f000`) | Standard inbox `USBXHCI.SYS` (`PNP0D10`) handles xHCI **only after** `XUSB_PADCTL` lane muxing and NVIDIA Falcon firmware upload (`tegra21x_xusb_firmware`, Mariko-specific init). **Strategy:** Perform `XUSB_PADCTL` + Falcon upload in EDK2 UEFI before `ExitBootServices()`, or write a KMDF companion bus driver referencing `drivers/usb/host/xhci-tegra.c` and `drivers/phy/tegra/xusb-tegra210.c`. |
| **USB-C PD & Charger** | `ROHM BM92T36` (PD) + `TI BQ24193` (Charger) | `I2C1` (`0x7000c000`): `0x18` (`BM92T36`), `0x6b` (`BQ24193`) | Custom **KMDF SPB (`SpbCx`) + UCSI / USB Role-Switch** driver managing `BM92T36` PD contract negotiation (5V/15V dock profiles), `BQ24193` input current limits / OTG VBUS FETs, and `XUSB_PADCTL` host/device role switching (ref: `drivers/usb/typec/` & Switchroot `bm92txx`). |
| **Battery / Fuel Gauge** | `Maxim MAX17050` | `I2C1` (`0x7000c000`): `0x36` | Custom **KMDF Battery Class Miniport (`battc.sys`)** using `SpbCx` to poll voltage, current, remaining capacity, and temperature from `MAX17050` registers (ref: `drivers/power/supply/max17042_battery.c` + Switchbrew `MAX17050` notes). |
| **Touchscreen** | `STMicroelectronics FTM4` (`stmfts`) | `I2C3` (`0x7000c500`): `0x49` + `GpioInt` | **Note:** `Iowa` (V2) uses **FTM4 (`st,stmfts`)**, whereas OLED (*Aula*) uses Goodix. Implement as a **KMDF/UMDF2 `VHF` (Virtual HID Framework)** or `mshidkmdf` multitouch driver translating `FTM4` touch events over `SpbCx` into Windows Precision Touch HID descriptors (ref: `drivers/input/touchscreen/stmfts.c`). |
| **Joy-Con (Wired & Wireless)** | Rail UART + `BCM4356` BT | `UART-B` (`0x70006040`) & `UART-C` (`0x70006200`) | **Wired:** Tegra `SerCx2` UART driver + KMDF/UMDF2 protocol driver speaking Nintendo's **`NWCP`** (Nintendo Wired Control Protocol) over 1M/3M baud, bridged to virtual XInput/HID via `VHF`. **Wireless:** Standard Windows Bluetooth HID stack over `BCM4356` HCI. |
| **Audio Subsystem** | `Realtek ALC5639` + Tegra `AHUB`/`I2S1`/`ADMA` | `I2C1` (`0x1c`) + AHUB MMIO (`0x702d0000`) | Two-part architecture: (1) **PortCls / WaveRT** KMDF audio miniport driving Tegra `ADMA` + `AHUB` XBAR + `I2S1`; (2) SPB/I2C codec driver configuring `ALC5639` speaker/headphone jack routing, gain, and jack-detect IRQ (ref: `sound/soc/tegra/` & `sound/soc/codecs/rt5640.c`). |
| **Wi-Fi (802.11ac)** | `Broadcom / Cypress BCM4356XKUBG` | `SDMMC3` (`0x700b0400`) SDIO | No signed inbox Windows ARM64 driver exists. Requires a custom **KMDF `NetAdapterCx` / `WiFiCx`** driver loading the vendor firmware `.bin` + Switchboard NVRAM `.txt` over `SDMMC3` SDIO (ref: `steck0714/winx` `SwitchWifi` & clean-room specs from Linux `brcmfmac`). |
| **Bluetooth 4.1** | `BCM4356` HCI UART | `UART-D` (`0x70006300`) | High viability: expose `UART-D` as a `SerCx2` UART controller with `GPIO` BT_REG_ON/wake pins in `DSDT`, pair with Windows inbox **`SerialHCI` / `BthMini`** + a small KMDF/UMDF2 `.hcd` patchram firmware loader. |

---

## Phase 4: Prior Art & Existing Codebases (Audit Matrix)

Per `deep-repo-auditor`, every relevant repository was audited for **bare-metal vs. virtualization**, **explicit `T210b01` (`Iowa` / Mariko) coverage**, and **license compatibility**.

| Repository | Purpose | Bare-Metal? | Explicit `T210b01` (`Iowa`) Support? | License | Audit Verdict |
| :--- | :--- | :--- | :--- | :--- | :--- |
| [`CTCaer/hekate`](https://github.com/CTCaer/hekate) | Switch bootloader, `minerva` DRAM trainer, `bdk/` hardware init | **Yes** | **Yes (Authoritative)** — full `T210b01` / `Iowa` detection, `MAX77812`, LPDDR4X | GPL-2.0 | **Essential Stage-2 dependency** & primary bare-metal C reference (`bdk/`). |
| [`CTCaer/switch-l4t-kernel-4.9`](https://github.com/CTCaer/switch-l4t-kernel-4.9) & [`switch-l4t-platform-t210-nx`](https://github.com/CTCaer/switch-l4t-platform-t210-nx) | Switchroot L4T Linux kernel & platform configs | Yes (Linux) | **Yes (Authoritative)** — `tegra210b01` *Iowa* `.dts`/`.dtsi`, PTSA, DVFS, errata | GPL-2.0 | **Primary ground-truth hardware spec** for ACPI translation & clean-room KMDF specs. |
| [`imbushuo/NintendoSwitchPkg`](https://github.com/imbushuo/NintendoSwitchPkg) | Original Switch EDK2 UEFI platform package | **Yes** | **No (`T210` Erista only)** | BSD-2-Clause-Patent / MIT | Historical baseline; cannot boot Mariko unmodified. |
| [`hayato41200/Windows-for-Switch`](https://github.com/hayato41200/Windows-for-Switch) & [`Windows-for-Switch-Drivers`](https://github.com/hayato41200/Windows-for-Switch-Drivers) | Erista EDK2 UEFI + KMDF drivers (`switchcpu`, `switchfan`, `switchbattery`, touch) | **Yes** | **No / Partial** — primarily targets unpatched `T210` Erista microSD boot | GPL-2.0 / Mixed | Valuable driver pattern reference; requires `T210b01` adaptation. |
| [`steck0714/winx`](https://github.com/steck0714/winx) & [`Windows-for-Switch-Drivers`](https://github.com/steck0714/Windows-for-Switch-Drivers) | Modern EDK2 (2024+) fork + `SwitchWifi` / BT / audio drivers | **Yes** | **Experimental** — actively targets `T210` & `T210b01`/`T214` (Lite/OLED/Mariko, XUSB Falcon) | GPL-2.0-only + vendor blobs | **Closest active bare-metal codebase**; inspect `.dsc`/`.fdf` & Mariko commits directly. |
| [`DanilKhmyrov/windows-switch`](https://github.com/DanilKhmyrov/windows-switch) | EL2 PSCI shim + patched `NintendoSwitchPkg` + SD deployment tools | **Yes** | **Partial / Experimental** — includes EL2 shim & Mariko/OLED targets | GPL-2.0-only | Strong reference for EL2 `HCR_EL2.TSC` PSCI trapping & Windows deployment. |
| [`fail0verflow/switch-coreboot`](https://github.com/fail0verflow/switch-coreboot) | Early Switch coreboot / LinuxBoot bring-up | **Yes** | **No (`T210` Erista only)** | GPL-2.0 | Historical reference only. |
| [`NVIDIA/edk2-nvidia`](https://github.com/NVIDIA/edk2-nvidia) | Official NVIDIA Jetson EDK2 UEFI BSP | **Yes** | **No (`T194` / `T234` only)** — explicitly excludes `T210` | BSD-2-Clause-Patent | Useful for NVIDIA EDK2 driver idioms, zero `T210b01` silicon code. |
| [`pftf/RPi4`](https://github.com/pftf/RPi4) | Raspberry Pi 4 SBBR-compliant UEFI for Windows 11 ARM64 | **Yes** | N/A (BCM2711) | BSD-2-Clause-Patent | **Gold-standard reference** for ARMv8.0-A + GICv2 + ACPI 6.x Windows 11 bring-up. |
| [`WOA-Project/SurfaceDuoPkg`](https://github.com/WOA-Project/SurfaceDuoPkg) & [`edk2-porting/edk2-msm`](https://github.com/edk2-porting/edk2-msm) | Project Mu / EDK2 UEFI + KMDF drivers for mobile WOA | **Yes** | N/A (Qualcomm) | MIT / BSD-2-Clause-Patent | **Gold-standard architectural template** for Windows ARM64 ACPI & KMDF/UMDF2 drivers. |
| *Switchroot L4T + KVM + QEMU Windows demos* | Linux host running Windows VM via KVM | **No (Virtualization)** | N/A | N/A | **Explicitly rejected** under `deep-repo-auditor` Rule 1. |

### 4.1 Clean-Room Artifact Extraction & License Compliance (`deep-repo-auditor` Rule 3)

- **Permitted Artifact Extraction (Specifications, Offsets & Sequences):**
  - `CTCaer/hekate/bdk/`: `MAX77620H`/`MAX77812` I2C register maps, Mariko `T210b01` clock/CAR setup, `DC_A`/`DSI_A` panel init, `minerva` DRAM tables.
  - `drivers/soc/tegra/` (`pmc.c`, `flowctrl.c`, `fuse/`): Powergate partition IDs, CPU reset vectors, `T210b01` SKU/speedo fuses.
  - `drivers/mmc/host/sdhci-tegra.c`, `drivers/usb/host/xhci-tegra.c`, `drivers/i2c/busses/i2c-tegra.c`, `drivers/input/touchscreen/stmfts.c`, `drivers/gpu/drm/tegra/`: Register offsets, bitmasks, clock dividers, and hardware errata workarounds.
- **License Hygiene Boundary:** Linux kernel sources and `CTCaer/hekate` are **GPL-2.0**. Do **not** copy GPL-2.0 C code verbatim into MIT/BSD-licensed or closed-source WDK KMDF drivers. Document register maps and state machines in clean-room hardware specs first, then implement KMDF drivers independently against the Windows Driver Kit (or release the entire custom driver suite cleanly under GPL-2.0-compatible terms if reusing GPL code, noting WDK header compatibility boundaries).

---

## Phase 5: Blockers, Security & Signing

1. **Driver Signature Enforcement (DSE) & UEFI Secure Boot:**
   - Because the port controls the EDK2 UEFI firmware on `Iowa`, **UEFI Secure Boot** can be disabled during bring-up (or enrolled with custom developer `PK`/`KEK`/`db` certificates).
   - Enable **Test Signing** in the Windows Boot Configuration Data (`BCD`) on the EFI System Partition:
     - `bcdedit /store <ESP>\EFI\Microsoft\Boot\BCD /set {default} testsigning on`
     - `bcdedit /store <ESP>\EFI\Microsoft\Boot\BCD /set {default} nointegritychecks on`
   - Sign all custom ARM64 KMDF/UMDF2 `.sys` and `.cat` packages with a local self-signed code-signing certificate installed into `Trusted Root Certification Authorities` and `Trusted Publishers`. Avoid boot-time memory-patching hacks like `EfiGuard` when native BCD `testsigning` suffices.

2. **PatchGuard (KPP), VBS/HVCI & EL2 Hypervisor Constraints:**
   - **PatchGuard (`0x109` `CRITICAL_STRUCTURE_CORRUPTION`):** Never patch `ntoskrnl.exe` in memory (neither for DSE nor to alter ARM64 exception vectors).
   - **EL2 Residency vs. Windows VBS/HVCI:**
     - If PSCI (`CPU_ON`, `CPU_OFF`, `SYSTEM_RESET`) is implemented inside a **resident EL2 shim** (trapping `SMC` via `HCR_EL2.TSC=1`), Windows cannot run Hyper-V, Virtualization-Based Security (VBS), or HVCI because ARMv8.0-A lacks Nested Virtualization (`FEAT_NV`). You **must** set `bcdedit /set {default} hypervisorlaunchtype off` and disable Memory Integrity/HVCI.
     - *Superior Alternative:* Implement PSCI inside a minimal **ARM Trusted Firmware (`TF-A` `BL31`)** image loaded at **EL3** in `TZRAM` by `hekate` before releasing `CCPLEX`, then boot EDK2 at EL2/EL1. This keeps EL2 clean and matches SBBR standards (though VBS should still remain off on 4GB RAM to preserve memory).

3. **GICv2 & ARM Generic Timer Pitfalls:**
   - Windows 11 22H2/23H2 ARM64 HAL natively supports **GICv2 (`arm,gic-400`)**.
   - **Critical Failure Modes to Prevent in Firmware:**
     1. **`CNTVOFF_EL2` Desynchronization:** Must be explicitly zeroed (`MSR CNTVOFF_EL2, XZR`) on **all 4 Cortex-A57 cores** before entering EL1; otherwise cross-core virtual timer drift causes immediate scheduler hangs or `CLOCK_WATCHDOG_TIMEOUT` (`0x101`) bugchecks.
     2. **`CNTFRQ_EL0` Mismatch:** Must be initialized to `19200000` (19.2 MHz) on every secondary core awakened via PSCI `CPU_ON`.
     3. **Non-Secure Interrupt Group Routing:** GIC-400 Distributor (`GICD_IGROUPRn`) must assign all peripheral SPIs and PPIs (including Timer PPIs `27`/`30`) to **Group 1 (Non-Secure)** before handing off to EL1.

---

## Phase 6: Phased Execution Roadmap

### Milestone 1: Serial UART + Modchip -> `hekate` -> Mariko Init -> PSCI -> EDK2 UEFI Shell
- **Hardware Rig:** Switch V2 (`HAD-001`) with **Picofly/Hwfly** modchip installed + **1.8V USB-TTL UART adapter** soldered to Cluster C `UART-A` testpads (`0x70006000`) or wired via a Joy-Con rail `UART-B`/`UART-C` breakout (verify 1.8V logic level!).
- **Tasks:**
  1. Boot `CTCaer/hekate` on BPMP; verify `T210b01` (`Iowa`) fuses, `MAX77620HEWJ` (`0x3c`) + `MAX77812EWB` (`0x31`/`0x33`) telemetry, and `minerva` LPDDR4X training.
  2. Port/adapt `T210b01` clock/PMIC/PSCI init (`BL31` in EL3 or `DanilKhmyrov`/`steck0714` EL2 shim) and build an AArch64 EDK2 image (`NintendoSwitchPkg` / `winx` fork) with `SerialPortLib` bound to `UART-A`.
  3. Bring up all 4 Cortex-A57 cores via PSCI `CPU_ON`, verify `CNTFRQ_EL0` = 19.2 MHz and `CNTVOFF_EL2` = 0 across all cores.
- **Verification Gate:** Interactive **EDK2 UEFI Shell** prompt over 115200 baud UART displaying all 4 CPUs, ~3.7 GiB `EfiConventionalMemory`, and zero PMIC brownouts.

### Milestone 2: UEFI GOP Framebuffer (`1280x720`) + Minimal ACPI + `winload.efi` Boot
- **Tasks:**
  1. Initialize `DC_A` (`0x54200000`) + `DSI_A` (`0x54300000`) + panel DCS sequence (in `hekate` handoff or EDK2 DXE) for `1280x720` 32bpp GOP linear framebuffer; mark framebuffer memory reserved in UEFI Memory Map.
  2. Author minimal ACPI 6.x tables: `MADT` (4x GICC + GICD `0x50041000`), `GTDT` (PPIs 29/30/27/26), `FADT` (HW-reduced + PSCI), `DBG2` (`UART-A`), and minimal `DSDT`.
  3. Load Windows 11 **23H2** ARM64 (`Build 22631`) `bootmgfw.efi` -> `winload.efi` with `hypervisorlaunchtype off`, `testsigning on`, and `/debug` enabled over `DBG2`.
- **Verification Gate:** Windows Boot Manager logo renders on the Switch V2 LCD via GOP, `ntoskrnl.exe` initializes all 4 cores, and **WinDbg (`kd`) attaches over `UART-A`** with no GIC/timer bugchecks.

### Milestone 3: RAMDisk (`boot.wim`) & Mass Storage / USB Mass Storage Boot
- **Tasks:**
  1. Boot a stripped **Windows 11 23H2 ARM64 WinPE (`boot.wim`)** from RAMDisk to isolate NT kernel + `BasicDisplay.sys` stability from storage driver bugs.
  2. Enable `SDMMC1` (`0x700b0000`) in `DSDT` (with UEFI pre-initialized 3.3V/1.8V signaling and safe clocks for `sdbus.sys`) and/or `XUSB` (`0x70090000`, pre-loading Mariko Falcon firmware in UEFI so inbox `USBXHCI.SYS` enumerates a USB-C SSD/flash drive).
  3. Deploy a debloated Windows 11 23H2 ARM64 image to a dedicated GPT partition on an A2/U3 microSD (or USB-C NVMe enclosure) with a fixed 3 GiB `pagefile.sys` and `testsigning on`.
- **Verification Gate:** System reaches the **Windows 11 23H2 ARM64 Desktop** on the internal Switch V2 LCD with `BasicDisplay.sys`, persistent storage I/O, and interactive USB keyboard/mouse via `XUSB`.

### Milestone 4: Full `DSDT` + Peripheral KMDF/UMDF2 Drivers & Thermal/Power Stabilization
- **Tasks (Ordered by Operational Priority):**
  1. **Core Bus & Power:** `SpbCx` I2C drivers (`I2C1`, `I2C3`, `I2C5`) + Tegra GPIO driver -> `MAX17050` battery miniport (`0x36`) -> `BM92T36` (`0x18`) & `BQ24193` (`0x6b`) USB-C PD/charger driver -> Mariko-safe thermal/fan PWM + `MAX77812` DVFS management.
  2. **Input:** `STMicroelectronics FTM4` (`I2C3` `0x49`) `VHF` multitouch driver; `UART-B`/`UART-C` `SerCx2` + `NWCP` Joy-Con rail HID/XInput driver.
  3. **Connectivity & Audio:** `BCM4356` Bluetooth (`UART-D` `SerialHCI` + `.hcd` loader) -> `BCM4356` Wi-Fi (`SDMMC3` `SwitchWifi` `NetAdapterCx`) -> `ALC5639` (`I2C1` `0x1c`) + `AHUB`/`I2S1`/`ADMA` WaveRT audio driver.
  4. **Display Polish:** Custom **KMDOD** for `DC_A`/`DSI_A` (VSync, sleep/DPMS, PWM backlight, orientation).
- **Verification Gate:** Untethered handheld operation on battery with working touchscreen, attached Joy-Cons, Wi-Fi/BT, audio, charging, and safe thermal throttling under load.

---

## Consolidated References & Citations

### Hardware Documentation & Bootloaders
- **Switchbrew Wiki (Hardware, IC Map, Services, Testpads):** [switchbrew.org](https://switchbrew.org/)
- **Hekate Bootloader & `bdk/` Hardware Library:** [`CTCaer/hekate`](https://github.com/CTCaer/hekate)
- **Switchroot L4T Kernel (`tegra210b01` / `Iowa` DTS & Errata):** [`CTCaer/switch-l4t-kernel-4.9`](https://github.com/CTCaer/switch-l4t-kernel-4.9) & [`CTCaer/switch-l4t-platform-t210-nx`](https://github.com/CTCaer/switch-l4t-platform-t210-nx)

### Bare-Metal Switch & WOA EDK2 / Driver Repositories
- **Original Switch EDK2 UEFI:** [`imbushuo/NintendoSwitchPkg`](https://github.com/imbushuo/NintendoSwitchPkg)
- **Windows for Switch (EDK2 + KMDF Drivers):** [`hayato41200/Windows-for-Switch`](https://github.com/hayato41200/Windows-for-Switch) & [`hayato41200/Windows-for-Switch-Drivers`](https://github.com/hayato41200/Windows-for-Switch-Drivers)
- **WinX Modern EDK2 + Mariko/Wi-Fi/Audio Explorations:** [`steck0714/winx`](https://github.com/steck0714/winx) & [`steck0714/Windows-for-Switch-Drivers`](https://github.com/steck0714/Windows-for-Switch-Drivers)
- **EL2 PSCI Shim & Windows-Switch Tooling:** [`DanilKhmyrov/windows-switch`](https://github.com/DanilKhmyrov/windows-switch)
- **Historical Coreboot Bring-up:** [`fail0verflow/switch-coreboot`](https://github.com/fail0verflow/switch-coreboot)
- **Official NVIDIA Jetson EDK2 (Confirming no T210 support):** [`NVIDIA/edk2-nvidia`](https://github.com/NVIDIA/edk2-nvidia)
- **WOA & ARMv8.0-A Reference Ports:** [`pftf/RPi4`](https://github.com/pftf/RPi4), [`WOA-Project/SurfaceDuoPkg`](https://github.com/WOA-Project/SurfaceDuoPkg), [`edk2-porting/edk2-msm`](https://github.com/edk2-porting/edk2-msm)

### Linux Clean-Room Reference Subsystems & IC Components
- **Linux Kernel Tegra Drivers:** `drivers/soc/tegra/`, `drivers/gpu/drm/tegra/`, `drivers/gpu/drm/nouveau/`, `drivers/mmc/host/sdhci-tegra.c`, `drivers/usb/host/xhci-tegra.c`, `drivers/i2c/busses/i2c-tegra.c`, `drivers/input/touchscreen/stmfts.c`, `sound/soc/tegra/`
- **Board-Level ICs (`Iowa` / `HAD-CPU-10`):** Maxim/Analog Devices `MAX77620HEWJ`, `MAX77812EWB`, `MAX17050`; ROHM `BM92T36`; Texas Instruments `BQ24193`; STMicroelectronics `FTM4` (`stmfts`); Realtek `ALC5639`; Broadcom/Cypress `BCM4356XKUBG`
