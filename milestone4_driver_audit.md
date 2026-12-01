# Milestone 4 Driver Audit: Existing Switch Driver Repositories & Clean-Room Transition (`Iowa` / `T210b01`)

**Audited Repositories (Read-Only in `./refs/`):**
- [`refs/hayato41200-Windows-for-Switch-Drivers`](file:///home/levente/windows-on-switch-v2/refs/hayato41200-Windows-for-Switch-Drivers) (commit `d462dc9`, `GPL-2.0`)
- [`refs/steck0714-Windows-for-Switch-Drivers`](file:///home/levente/windows-on-switch-v2/refs/steck0714-Windows-for-Switch-Drivers) (commit `d835091`, `GPL-2.0`)
- [`refs/winx/WindowsDrivers/`](file:///home/levente/windows-on-switch-v2/refs/winx/WindowsDrivers/README.md) (`t210/Icosa` & `t214/Hoag`, `GPL-2.0`)
- [`refs/hekate/bdk/`](file:///home/levente/windows-on-switch-v2/refs/hekate/bdk) (`i2c.c`, `max17050.c`, `touch.c`, `GPL-2.0`)

---

## 1. License Hygiene & Clean-Room Boundary (`deep-repo-auditor` Rule 3)

| Repository | License | Audit Constraint |
|---|---|---|
| `hayato41200/Windows-for-Switch-Drivers` | **GNU GPL v2** (`LICENSE`) | Cannot copy C source verbatim into MIT/BSD/proprietary WDK KMDF drivers. |
| `steck0714/Windows-for-Switch-Drivers` | **GNU GPL v2** (`LICENSE`) | Same GPL-2.0 boundary; note also WDK headers vs GPL distribution rules. |
| `CTCaer/hekate` (`bdk/`) | **GNU GPL v2** | Authoritative bare-metal hardware reference for extracting register maps, constants, and initialization sequences. |

**Milestone 4 Strategy:** Extract register offsets, bitmasks, scaling equations, and ACPI resource bindings into standalone hardware specification documents (`drivers-iowa/*/SPEC.md`), then author clean-room MIT-licensed WDK KMDF C driver templates and `.inf` packages in [`drivers-iowa/`](file:///home/levente/windows-on-switch-v2/drivers-iowa) with zero GPL source copied verbatim.

---

## 2. Subsystem Audit & Erista (`T210`) / Lite (`Hoag`) Gaps vs. `Iowa` (`T210b01`)

| Driver / Subsystem | Upstream Reference (`hayato41200` / `steck0714`) | Verified Hardware Details (`Iowa` / `T210b01`) | Erista / Lite Assumptions Flagged |
|---|---|---|---|
| **I2C (`SpbCx`)** | `Tegra210I2c/src/tegra210i2c.c` (`ACPI\SWOA0201`) | `I2C1` (`0x7000C000`), `I2C3` (`0x7000C500`), `I2C5` (`0x7000D000`); packet-mode FIFO + `I2C_CONFIG_LOAD` (`0x8C`) + bus clear (`0x84`) | **Erista-only bug:** Both `hayato41200` (L477) and `steck0714` (L498) probe `0x1B` (`MAX77621` VDD_CPU) on `I2C5` in `D0Entry`. `Iowa` uses `MAX77812EWB` at `0x31`/`0x33` (and `MAX77620HEWJ` at `0x3C`) instead of `0x1B`. |
| **GPIO (`GpioClx`)** | `Tegra210Gpio/src/tegra210gpio.c` (`ACPI\SWOA0101`) | `0x6000D000`, 8 banks × 4 ports × 8 pins = 256 GPIOs, per-port masked writes at `+0x80`, 8 separate per-bank GIC SPIs (`0x40..0x9D`) | Register map is compatible across `T210`/`T210b01`. Requires 8 separate `Interrupt` entries in `Dsdt` (`GpioClx` expects one interrupt descriptor per bank, previously gated only on `SWITCH_LITE_TOUCH`). |
| **Battery (`battc.sys`)** | `SwitchBattery/src/switchbattery.c` (`ACPI\SWOA0301`, `SWOA0314`) | `MAX17050` on `I2C1` (`0x36`, `DevName 0x21 = 0x00AC`, `RSENSE = 5 mΩ` × `CGAIN = 2` → `10 mΩ`), `BQ24193` (`0x6B`), `BM92T36` (`0x18`) | Upstream `.inf` only handles `PdBoard=0` (Erista) and `PdBoard=1` (Lite, `3570 mAh`, no dock). `Iowa` uses the **4310 mAh / ~16.0 Wh (`HAC-003`)** cell AND supports 15V USB-C Dock PD on `T210b01`. |
| **Touch (`VHF` HID)** | `SwitchTouch` (`SWOA0501`) & `SwitchLiteTouch` (`SWOA0502`) | `STMicroelectronics FTM4` (`FTM4CD60DA1BE`, chip ID `0x3670`) on `I2C3` (`0x49`), `GpioInt PX1` (`GPIO 185` level active-low), reset `PJ7`, `LDO6` `2.9V` | `SwitchLiteTouch` (`SWOA0502`) hardcodes Lite **5.5" (`68.5 × 121.8 mm`)** physical extents. `Iowa` requires the **6.2" (`77.0 × 137.0 mm`)** HID physical size matching the retail V2 panel, plus active DSDT `I2C3` + `TCH0` `_DEP { GPI0, I2C3 }`. |

---

## 3. Clean-Room Hardware Bindings Implemented for `Iowa` (`Milestone 4`)

| Target Driver (`drivers-iowa/`) | ACPI `_HID` / `_CID` | `_CRS` Resources (`Dsdt` / `SwitchExtensions.asl`) | `_DEP` Dependencies |
|---|---|---|---|
| [`TegraI2cSpb`](file:///home/levente/windows-on-switch-v2/drivers-iowa/TegraI2cSpb) | `_HID "SWOA0201"`, `_CID "IOWA0201"` | `I2C1`: `0x7000C000` (`0x100`, GSI `0x46`); `I2C3`: `0x7000C500` (`0x100`, GSI `0x7C`); `I2C5`: `0x7000D000` (`0x100`, GSI `0x55`) | Root (`_SB`) |
| [`SwitchBattery`](file:///home/levente/windows-on-switch-v2/drivers-iowa/SwitchBattery) | `_HID "IOWA0301"`, `_CID "SWOA0301"` | `I2cSerialBusV2` `0x36` (`MAX17050`), `0x6B` (`BQ24193`), `0x18` (`BM92T36`) @ 100 kHz on `\_SB.I2C1` | `\_SB.I2C1` |
| [`SwitchTouchFtm4`](file:///home/levente/windows-on-switch-v2/drivers-iowa/SwitchTouchFtm4) | `_HID "IOWA0501"`, `_CID "SWOA0501"` | `I2cSerialBusV2` `0x49` @ 400 kHz on `\_SB.I2C3` + `GpioInt` (`Level, ActiveLow, Exclusive, PullUp`, GPIO `185` / `PX1` on `\_SB.GPI0`) | `\_SB.GPI0`, `\_SB.I2C3` |
