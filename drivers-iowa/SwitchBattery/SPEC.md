# Clean-Room Specification: `SwitchBattery` (`battc.sys` Miniport for `Iowa`)

**Hardware:** Maxim `MAX17050` ModelGauge m5 Fuel Gauge (`I2C1` slave `0x36`), paired on `\_SB.BAT0` with `TI BQ24193` (`0x6B`) and `ROHM BM92T36` (`0x18`)  
**ACPI Binding:** `\_SB.BAT0` (`_HID "IOWA0301"`, `_CID "SWOA0301"`, `_DEP { \_SB.I2C1 }`)

---

## 1. Switch V2 (`Iowa` / `HAC-003`) Battery Parameters

- **Cell Capacity:** `4310 mAh` nominal (~`15,950 mWh` at `3.7 V` nominal) — unlike Switch Lite (`Hoag`, `3570 mAh`).
- **Design capacity in the chip:** `DesignCap` reads `4667 mAh` (`17,267 mWh`), 8 % above the label. This is the chip's own value, not a conversion error: Hekate uses the same `0.5 mAh/LSB` and names the same `0x2476` = 4667 mAh (`bdk/power/max17050.c:172`). The measured full charge was `16,786 mWh`.
- **Sense Resistor Configuration:** `R_SENSE = 5 mOhm`, `CGAIN = 2` → effective `R_SENSE_ADJ = 10 mOhm`.
- **Expected `DevName` (`0x21`):** `0x00AC` (16-bit little-endian over I2C).

---

## 2. `MAX17050` Register Map & Fixed-Point Scaling

| Reg | Name | Width | Raw Encoding & Clean-Room Conversion Formula |
|---:|---|---:|---|
| `0x00` | `STATUS` | 16-bit | `BIT(1)` `POR`, `BIT(3)` `BST` (battery status), `BIT(8..14)` alerts |
| `0x05` | `RepCap` | 16-bit unsigned | Remaining charge: `0.5 mAh/LSB` (`raw * 5 / 10` mAh; `mWh` approx via `mAh * 37 / 10`) |
| `0x06` | `RepSOC` | 16-bit unsigned | State of charge in `1/256 %` (`percent = raw >> 8`) |
| `0x08` | `TEMP` | 16-bit signed | Cell temperature in `1/256 °C` (`tenths_C = ((int16_t)raw * 10) / 256`; WMI ACPI tenths-Kelvin = `tenths_C + 2731`) |
| `0x09` | `VCELL` | 16-bit unsigned | Cell voltage: `(raw >> 3) * 625 / 1000` mV (`0.625 mV/LSB` on `bits 15:3`) |
| `0x0A` | `Current` | 16-bit signed | Instant current (`>0` charging, `<0` discharging): `((int16_t)raw * 15625) / 100` µA (`0.15625 mA/LSB`) |
| `0x0B` | `AvgCurrent` | 16-bit signed | Averaged current, same `156.25 µA/LSB` scaling as `0x0A` |
| `0x10` | `FullCAP` | 16-bit unsigned | Full charge capacity (`0.5 mAh/LSB`) |
| `0x11` | `TTE` | 16-bit unsigned | Time to empty (`5.625 s/LSB`) |
| `0x17` | `Cycles` | 16-bit unsigned | Charge cycle counter |
| `0x18` | `DesignCap` | 16-bit unsigned | Design capacity (`0.5 mAh/LSB`) |
| `0x21` | `DevName` | 16-bit unsigned | Expected `0x00AC` |

---

## 3. Windows Battery Class (`battc.sys`) Mapping

- **Technology (`BATTERY_INFORMATION.Technology`):** `1` (Rechargeable Secondary).
- **Chemistry:** `"LION"`.
- **Capabilities:** `BATTERY_SYSTEM_BATTERY`. Capacities are in mWh, not relative.
- **`BATTERY_STATUS`:**
  - `Capacity`: `RepCap_mWh` (`RepCap_mAh * NominalMv / 1000`, the same units as `DesignCap` / `FullCAP`).
  - `Voltage`: `VCELL` in millivolts.
  - `Rate`: `(Current_mA * Vcell_mV) / 1000` in signed mW (charging/discharging).
  - `PowerState`: `BATTERY_CHARGING` when `Current_mA > 0`, `BATTERY_DISCHARGING` when `Current_mA < 0`, `BATTERY_POWER_ON_LINE` when `Current_mA >= 0` (`>= -5 mA`), and `BATTERY_CRITICAL` when `RepSOC% <= 5 && Current_mA < 0`.
- **Note on Charger/PD Companion Connections:** `_CRS` exposes Connection `0` (`0x36` `MAX17050`), Connection `1` (`0x6B` `BQ24193`), and Connection `2` (`0x18` `BM92T36`) on `\_SB.I2C1` so the same miniport can expand into full USB-C 15V dock PD + `BQ24193` charge-termination control without changing ACPI `_CRS`.

## 4. Start and failed transfers

Each read during the start (`DevName`, `DesignCap`, `FullCap`) is tried up to three times. If the gauge never answers, the start fails with the last error of the bus; if another chip answers, it fails with `STATUS_DEVICE_DOES_NOT_EXIST` without a second try. If only a capacity cannot be read, the battery still starts and reports 4310 mAh for it, until a later query of Windows can read it.

`tools/test_drivers.c` (`battery_start`) runs this on the simulated I2C controller with no answer, a lost bus and a hanging bus, each for one, two, three and all further transfers. This has not been tested with a real fault on the console.

Later reads are also tried up to three times. If the gauge still does not answer, Windows gets `STATUS_IO_DEVICE_ERROR`: I2C's own `STATUS_NO_SUCH_DEVICE` would tell `battc.sys` that the battery was taken out. This was added after `f1ee144`. With it, `b5fc6a2` gave six good readings on the console on 2026-12-29; no read failed, so the error itself has not been seen.

After a sleep the start runs again. Capacities that cannot be read then keep their old values. If the gauge does not answer at all, the battery stays and its reads fail until the gauge is back: a failed start at this point would remove the battery until Windows restarts. Another chip at the address still ends it.

`RepCap` can be slightly above `FullCAP` (16712 of 16705 mWh on the console), so the reported charge is limited to the full one.

`tools/test_battery_driver.c` runs the unchanged driver file on a pretend Windows (`tools/host-wdk/`) and tests short and lasting faults at every read, unknown capacities and sleep. None of the sleep and fault handling has run on the console. Not handled: a gauge that answers with wrong numbers, for example after it lost its own power.

On 2026-12-28 this start code (`f1ee144`) ran on `HAD-001` in WinPE: both capacities came from the gauge (design 17267 mWh, full 16705 mWh), and six readings over two calls gave 16705 to 16712 mWh at 4200 to 4204 mV while charging, without an error.
