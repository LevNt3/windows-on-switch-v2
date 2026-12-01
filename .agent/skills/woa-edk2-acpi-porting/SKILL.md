---
name: woa-edk2-acpi-porting
description: Architectural standards for porting Windows 11 ARM64 to non-PC ARM devices using EDK2 UEFI and custom ACPI tables. Use when researching or writing bootloaders, ACPI AML, or KMDF drivers for Windows on ARM.
---
# Windows 11 on ARM (WOA) Bare-Metal Porting Standards
1. **No Device Tree Support:** The Windows NT ARM64 kernel (`ntoskrnl.exe`) does NOT parse Linux Device Trees (`.dtb`). All hardware discovery must be exposed via **ACPI 6.x tables** (`DSDT`, `FADT`, `MADT`, `GTDT`, `MCFG`, `CSRT`).
2. **Display Bring-up:** Before a full WDDM GPU driver exists, Windows must boot using the **UEFI Graphics Output Protocol (GOP)** linear framebuffer configured by EDK2, bound to the Windows Basic Display Driver (`BasicDisplay.sys`).
3. **Driver Framework:** All custom peripheral drivers (I2C, SPI, SDHCI, GPIO, UART) must target **KMDF (Kernel-Mode Driver Framework)** or **UMDF 2** compiled for `ARM64` using the Windows Driver Kit (WDK), referencing the `WOA-Project` (`SurfaceDuoPkg` / `RenegadePkg`) as architectural templates.
4. **ARMv8.0-A Compatibility:** Windows 11 24H2+ enforces strict ARMv8.1+ instruction checks (such as LSE atomics) in newer builds. Always evaluate whether Windows 11 22H2/23H2 ARM64 builds or kernel binary patching is required for pure ARMv8.0-A Cortex-A57 cores.
