# Clean-Room Specification: `SwitchFan` (fan and temperature for `Iowa`)

**ACPI binding:** `\_SB.FAN0`, `_HID "IOWA0401"`, `_DEP { \_SB.I2C1 }`
**Hardware:** `TMP451` temperature sensor (`I2C1` `0x4C`), fan speed `PWM1` (`0x7000A010`, pad `PV4`), 5 V regulator `PA5`
**State:** compiled, signed and tested in simulation. On `HAD-001` (WinPE, 2026-12-31, four runs) the fan turned at 6,521 to 6,669 RPM at duty 102 (assuming two pulses per turn), and the driver stopped it at an SoC temperature of 34 C, as intended. Not tested there: speeding up when warm, and the 85 C shutdown.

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
2. **This driver:** follows the SoC temperature. Off below 40 C, 51 (slowest) at 40 C, 235 (full speed) from 70 C, slower only after 3 C less. Three failed measurements in a row mean full speed. A sensor that sleeps (it would keep giving its last value), has lost its settings or has no connection to the SoC counts as failed and is set up again. If the driver is removed, the fan stays at 102.
3. **ACPI thermal zone (`TSOC`):** Windows shuts down at 85 C, after two hot measurements in a row. It needs `TegraI2cSpb`, and correct values need this driver, which sets the offset and wakes the sensor (section 4).

Without `SWITCH_FAN_DUTY`, `FAN0` has no `PWM1` register and there is no thermal zone: the driver only measures.

`PA5` stays with the firmware. It also feeds the Joy-Con rails, and `TegraGpio` never switches it off.

## 3. Reading the values

`reg query HKLM\HARDWARE\DEVICEMAP\IowaFan` shows `SocC`, `BoardC` (0 = no valid measurement) and `Duty`. The key exists in memory only.

With `-D SWITCH_FAN_TACH=TRUE` and fan duty enabled, Iowa firmware sets CAM1_PWDN (PS7) as a tristated input without a pull, as Hekate does on Mariko. The fan driver needs TegraGpio for this build. It counts rising edges during the first two seconds at duty 102, assuming two pulses per revolution. `StartupRPM`, `StartupDuty` and `StartupSocC` preserve that interval even if cooling stops afterwards. Missing or implausible pulses give “not measured”. The two registry snapshots repeat the same startup sample. `RPM` is the speed over the last two seconds, 0 when there was no plausible one. The WinPE Joy-Con images use `SwitchFanWinPE`, which never goes below duty 102, so that the speed shows whether switching the rails on disturbs the fan. A failed measurement cannot distinguish a stopped fan from a missing interrupt.

## 4. Not known yet

- The SoC temperature under load, or in an installed Windows. Only an idle WinPE was measured (section 5).
- Whether the fan already runs now: `PA5` is an input with a pull-up, which could switch the regulator on.
- **Gaps in the thermal zone, to fix before it is relied on (firmware change, not made):** when the sensor does not answer or sleeps, `TSOC` keeps reporting the last temperature, so Windows never shuts down for it. Only this driver reacts, with full speed. If this driver does not start, the offset stays as it was found: with the 0 seen on the console, `TSOC` reads 12.5 C too much and shuts down at 72.5 C.
- If `TegraI2cSpb` is restarted while this driver runs, Windows closes the connection to the sensor, and the fan probably stays at full speed until this driver is restarted too.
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

2026-12-28, same conditions, with the sensor code of `f1ee144` (61 readings, one every 2 s, none failed):

| Time | SoC | Board |
|---:|---:|---:|
| 52.2 s (first) | 36.7 C | 36.6 C |
| 56.2 s (highest) | 37.0 C | 36.6 C |
| 100.3 s | 36.4 C | 36.6 C |
| 172.5 s (last) | 36.1 C | 36.4 C |

The sensor again started with offset 0, and at 174.5 s the log read back that its settings were as found. All transfers worked, so the retries were not needed.

Both times it fell slowly, so an idle WinPE does not heat the console up. Whether the fan was turning is not known. The sensor was awake at its chip defaults, with offset 0. Without the -12.5 C offset it showed 49.7 C.

`tools/test_drivers.c` simulates the I2C controller and this sensor as it was found, and gets the same first lines as the console's log. With these measurements the driver would run the fan at 51 at first and switch it off at 81.9 s.
