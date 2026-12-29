# Switch V2 (`Iowa` / `HAD-001` / `T210b01`) Clean-Room KMDF/WDM Drivers

Clean-room MIT-licensed Windows Driver Kit (WDK) driver scaffolds and VS 2022 / MSBuild ARM64 packaging scripts for bare-metal **Windows 11 23H2 ARM64 (Build 22631)** on Nintendo Switch V2 (`Iowa` / `T210b01`).

> **Build Scope Note:** `build_drivers_linux.sh` compiles and test-signs all 10 drivers on Linux (Zig plus the headers and libraries of the Microsoft WDK/SDK NuGet packages, see the top of the script). It also makes a signed `.cat` for each (`make_cat.py`) and `out/ARM64/SwitchIowaTestSign.cer`. `TegraI2cSpb`, `SwitchTouchFtm4`, `SwitchBattery`, `TegraGpio` (no pin used) and `TegraUartSerCx` (no data sent) have run on `HAD-001`, in WinPE with `drvload`. The other five have only been compiled, and no driver has run in an installed Windows. `SwitchWifiNet` has no radio code and `SwitchAudio` makes no sound yet, so do not install them. The Joy-Con, Bluetooth and audio drivers also need `TegraGpio`; the audio driver still has to open its pins. The Visual Studio build below is untested. `tools/winpe/touch-keys.c` starts the I2C and touch drivers in WinPE without catalogs and shows an on-screen keyboard; `tools/winpe/battery-info.c` prints what Windows gets from `SwitchBattery`.
>
> **Versions:** the Linux build sets `DriverVer` to the date and number of the last commit in `drivers-iowa/`, for example `12/29/2026,1.0.23.0`, because Windows picks the newer of two matching drivers by it. Uncommitted changes get the present time and a last number above 0. The same commit gives byte-identical files. To see what an installed Windows really uses, compare `Driver Version` in `pnputil /enum-drivers` with the `.inf`. The WDK's own stamping in the Visual Studio build uses date and time instead, so do not mix both kinds of build on one day.

## Driver Inventory (`SwitchIowaDrivers.sln`)

| Driver | Framework | Target Hardware (`Iowa` / `T210b01`) | Verified ACPI Binding (`Dsdt.aml`) |
|---|---|---|---|
| [`TegraI2cSpb/`](TegraI2cSpb/SPEC.md) | KMDF 1.15 + `SpbCx` | `I2C1` (`0x7000C000`), `I2C3` (`0x7000C500`), `I2C5` (`0x7000D000`) | `ACPI\IOWA0201` / `ACPI\SWOA0201` |
| [`SwitchFan/`](SwitchFan/SPEC.md) | KMDF 1.15 | `TMP451` (`I2C1` `0x4C`) + `PWM1`; only measures unless the firmware runs the fan | `ACPI\IOWA0401` (`FAN0`) |
| [`TegraGpio/`](TegraGpio/SPEC.md) | KMDF 1.15 + `GpioClx` | GPIO controller (`0x6000D000`), 10 allowed pins, refuses the rest | `ACPI\IOWA0101` (`GPI0`) |
| [`SwitchBattery/`](SwitchBattery/SPEC.md) | KMDF 1.15 + `battc.sys` | Maxim `MAX17050` Fuel Gauge (`I2C1` `0x36`) | `ACPI\IOWA0301` (4310 mAh / 15.95 Wh) |
| [`SwitchTouchFtm4/`](SwitchTouchFtm4/SPEC.md) | KMDF 1.15 + `vhf.sys` | STMicroelectronics `FTM4` (`I2C3` `0x49`, `PX1` IRQ) | `ACPI\IOWA0501` (6.2" `77x137 mm` panel) |
| [`TegraUartSerCx/`](TegraUartSerCx/SPEC.md) | KMDF 1.15 + `SerCx2` | APB `UART-B` (`0x70006040`), `UART-C` (`0x70006200`), `UART-D` (`0x70006300`) | `ACPI\IOWA0100` (`UAR2`..`UAR4`) |
| [`SwitchJoyConRail/`](SwitchJoyConRail/SPEC.md) | KMDF 1.15 + `vhf.sys` | `NWCP` Left (`UAR3`, `PE6`, `PCC3`, shared `PA5`) & Right (`UAR2`, `PH6`, `PK3`, shared `PA5`) | `ACPI\IOWA0A01` (`JCNL`) / `ACPI\IOWA0A02` (`JCNR`) |
| [`SwitchWireless/` (`SwitchBtHci`)](SwitchWireless/SPEC.md) | KMDF 1.15 + `SerialHCI` | `BCM4356A3` Bluetooth over `\\_SB.UAR4` (`PH4` reg, `PH3` wake, `PH5` host wake) | `ACPI\IOWA0B01` / `ACPI\SWOA0B01` (`BTH0`) |
| [`SwitchWireless/` (`SwitchWifiNet`)](SwitchWireless/SPEC.md) | KMDF 1.31 + `NetAdapterCx 2.0` | `SDMMC3` (`0x700B0400`, `PH0`/`PH1`/`PH2`) SDIO Wi-Fi scaffold* | `ACPI\IOWA0D03` (`SDM3`) |
| [`SwitchAudio/`](SwitchAudio/SPEC.md) | WDM + `PortCls` (`WaveRT`) | `AHUB` (`0x702D0000`) + `ADMA` (`0x702E2000`) + `ALC5639` (`I2C1` `0x1C`, `PZ4` EN, `PV6` JD) | `ACPI\IOWA0C01` / `ACPI\SWOA0C01` (`AUD0`) |

*\*Retail Switch V2 (`Iowa`) Wireless Note:* Retail consoles connect `BCM4356A3` Wi-Fi on `AFI` PCIe0 (`0x01003000`, `MAX77620` `LDO1 = 1.0V`, `PH0 = RF_DISABLE`) rather than `SDMMC3` (`SDM3`). `SDM3` (`ACPI\IOWA0D03`) is exposed in `Dsdt.asl` for `SwitchWifiNet` scaffold bring-up while preserving retail PCIe bring-up guidance in [`SwitchWireless/SPEC.md`](SwitchWireless/SPEC.md) and [`../AGENTS.md`](../AGENTS.md).

## Provenance & License Hygiene

All hardware specifications (`SPEC.md`), headers, and driver templates in `drivers-iowa/` were authored cleanly under the MIT license from register-level hardware references (`refs/hekate/bdk/`, Tegra210 TRM maps, and ACPI/DT documentation), maintaining a strict clean-room boundary from `GPL-2.0` upstream Windows driver repositories (`refs/steck0714-Windows-for-Switch-Drivers`, `refs/hayato41200-Windows-for-Switch-Drivers`, and `refs/winx/Drivers/`) and guarding against Erista (`T210` `PCC4` VBUS / `0x1B` `MAX77621`) and Lite (`Hoag` 5.5" touch) assumptions.

## Building & Offline Injection (Windows 10/11 WDK ARM64 Host)

Run from a **Visual Studio 2022 + Windows 11 WDK** PowerShell prompt inside `drivers-iowa\`:

```powershell
# 1. Build all 10 ARM64 drivers, generate ARM64 catalogs (10_VB_ARM64), and test-sign:
.\build_drivers_arm64.ps1 -Configuration Release -OutputDir .\out\ARM64

# 2. Inject signed packages into your mounted offline Windows 11 ARM64 volume (Run as Admin):
.\inject_drivers_offline.ps1 -WindowsRoot W:\ -DriverDir .\out\ARM64 -EspRoot S:\
```

Both this script and `tools\prepare_win11_23h2_iowa.ps1` install only `TegraI2cSpb`, `SwitchBattery` and `SwitchTouchFtm4`, not everything in the folder: Windows would start the other drivers by itself, and they switch pins, 5 V or clocks, or are unfinished. `-Drivers` changes the list.

If you have extracted your own console's Broadcom Bluetooth firmware patchram (`BCM4356A3.hcd`), pass `-BcmFirmwareHcd path\to\BCM4356A3.hcd` to stage it into `W:\Windows\System32\drivers\SwitchBt\BCM4356A3.hcd`. Never commit proprietary firmware blobs into git.
