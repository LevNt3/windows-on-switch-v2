# Clean-Room Specification: `SwitchFan` (fan and temperature for `Iowa`)

**ACPI binding:** `\_SB.FAN0`, `_HID "IOWA0401"`, `_DEP { \_SB.I2C1 }`
**Hardware:** `TMP451` temperature sensor (`I2C1` `0x4C`), fan speed `PWM1` (`0x7000A010`, pad `PV4`), 5 V regulator `PA5`
**State:** compiled, signed and tested in simulation. Nothing here has run on a console.

## 1. What protects the console from heat without this

| Protection | State on Iowa |
|---|---|
| Fan | Not controlled. Hekate's boot loader and our default firmware do not start it. |
| Heat shutdown inside the SoC (`SOC_THERM`) | Not set up by Hekate, `bl31.bin` or `bl33.bin`. |
| `TMP451` | Nothing reads it. Hekate's menu (Nyx) puts it to sleep before the handoff (`tmp451_end`). Its `THERM` output has built-in limits (108 C SoC, 85 C board, read back on the console), but it is not known whether the pin is connected. |
| Power chips | They protect themselves (`MAX77620` alarms at 120 and 140 C), not the SoC. |
| Clock speed | Hekate starts the CPU at 998.4 MHz (`clock.c`, `clock_enable_pllx`), and the Iowa firmware does not raise it. The GPU is not used. |
| Time limit of the test firmware | Restarts after 180 s, even when Windows hangs. |

So for a test the time limit is the only protection that is known to work. A session without it needs the fan.

## 2. Three layers

1. **Firmware (`FanDxe`):** `-D SWITCH_FAN_DUTY=102` switches the 5 V regulator on and runs the fan at a fixed speed. This keeps working when Windows hangs. Off by default. `Tools/test-fan-trace` checks that it writes the same registers in the same order as Hekate's fan code.
2. **This driver:** follows the SoC temperature. Off below 40 C, 51 (slowest) at 40 C, 235 (full speed) from 70 C, slower only after 3 C less. Three failed measurements in a row mean full speed. If the driver is removed, the fan stays at 102.
3. **ACPI thermal zone (`TSOC`):** Windows shuts down at 85 C, after two hot measurements in a row. It works without this driver, but needs `TegraI2cSpb`.

Without `SWITCH_FAN_DUTY`, `FAN0` has no `PWM1` register and there is no thermal zone: the driver only measures.

`PA5` stays with the firmware. It also feeds the Joy-Con rails, and `TegraGpio` never switches it off.

## 3. Reading the values

`reg query HKLM\HARDWARE\DEVICEMAP\IowaFan` shows `SocC`, `BoardC` (0 = no valid measurement) and `Duty`. The key exists in memory only.

## 4. Not known yet

- The SoC temperature under load, or in an installed Windows. Only an idle WinPE was measured (section 5).
- Whether the fan already runs now: `PA5` is an input with a pull-up, which could switch the regulator on.
- Whether Windows lets the thermal zone and the driver share the sensor. Both ask for a shared connection.
- A hardware limit in the SoC (`SOC_THERM`) would also work without Windows and I2C, but it needs calibration values from the fuses. A wrong one switches the console off for no reason, so it is not prepared.

## 5. Measured on the console

2026-12-27, `HAD-001`, idle WinPE, charging cable connected, 100 % battery, no fan control, logged by `tools/winpe/sensor-log.h`. Seconds count from the reset.

| Time | SoC | Board |
|---:|---:|---:|
| 55.8 s | 37.1 C | 37.1 C |
| 61.8 s (highest) | 37.5 C | 37.1 C |
| 100.0 s | 36.8 C | 37.0 C |
| 174.1 s (last) | 36.4 C | 36.6 C |

It fell slowly, so an idle WinPE does not heat the console up. Whether the fan was turning is not known. The sensor was awake at its chip defaults, with offset 0. Without the -12.5 C offset it showed 49.7 C.
