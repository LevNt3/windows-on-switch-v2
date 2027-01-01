# Clean-Room Specification: `TegraGpio` (`GpioClx` driver for the `T210b01` GPIO controller)

**ACPI binding:** `\_SB.GPI0`, `_CID "IOWA0101"` only. The pin list below is for `HAD-001`, so the INF does not match `SWOA0101`, which Lite and Erista firmware also use.  
**Hardware:** `0x6000D000`, 8 banks of 32 pins, one GIC interrupt per bank (GSIV `64`, `65`, `66`, `67`, `87`, `119`, `121`, `157`). Pin number = port * 8 + bit.  
**State:** compiled, signed and tested against a simulated chip (`tools/test_drivers.c`). It starts on `HAD-001` (WinPE). On 2026-12-31 it accepted the two requests that switch the 5 V of the Joy-Con rails; the voltage was not measured, but in run 6 both Joy-Cons reported that they were charging.

---

## 1. Pins it may use

Everything is in the `TegraGpioPins` table in `TegraGpioHw.h`. Paths below are in `refs/hekate/` or `edk2-switch-iowa/NintendoSwitchPkg/`.

| Pin | GPIO | Allowed | Function | Source |
|---|---:|---|---|---|
| `PA5` | 5 | Output, high only | 5 V regulator for both Joy-Con rails **and the fan** | `bdk/power/regulator_5v.c:35-37` |
| `PE6` | 38 | Input | Left Joy-Con attached (low) | `bdk/input/joycon.c:529`, `bdk/soc/hw_init.c:131` |
| `PH3` | 59 | Output | Bluetooth wake (low = awake) | `UsbPowerAudit.c` R390 notes |
| `PH4` | 60 | Output | Bluetooth power (high = on) | `UsbPowerAudit.c` R390 notes |
| `PH5` | 61 | Input | Bluetooth wakes the CPU | `UsbPowerAudit.c` R390 notes |
| `PH6` | 62 | Input | Right Joy-Con attached (low) | `bdk/input/joycon.c:528`, `bdk/soc/hw_init.c:132` |
| `PK3` | 83 | Output | Right Joy-Con 5 V | `bdk/input/joycon.c:492-494` |
| `PS7` | 151 | Input only | Fan tachometer | `bdk/thermal/fan.c:45-48` |
| `PV6` | 174 | Input | Headphones plugged in (low) | `UsbPowerAudit.c` R403 notes |
| `PX6`, `PX7` | 190, 191 | Input | Volume up and down (low = pressed), only with `-D SWITCH_IOWA_BUTTONS=TRUE` | `bdk/utils/btn.c`, `SidebandButtonDxe` |
| `PZ4` | 204 | Output | Audio codec `LDO1` | `UsbPowerAudit.c` R393 notes |
| `PCC3` | 227 | Output | Left Joy-Con 5 V | `bdk/input/joycon.c:486-488` |

The R390, R393 and R403 notes come from the upstream project's work on Erista and Lite boards and L4T device trees. The Bluetooth and audio pins are therefore not confirmed on `HAD-001`.

## 2. Pins it must never touch

All 243 other pins are refused. These are the ones that matter:

| Pin | GPIO | What it controls | Source |
|---|---:|---|---|
| `PX3` | 187 | USB-C port 5.3 V supply | `UsbPowerAuditDxe/t214/iowa-vbus.h` |
| `PK5` | 85 | USB-C `VCONN` | `UsbPowerAuditDxe/t214/iowa-vbus.h` |
| `PCC4` | 228 | Erista-only USB 5 V, forbidden on Iowa | `AGENTS.md` rule 3, `bdk/power/regulator_5v.c:39-45` |
| `PCC5` | 229 | Charger enable, or Lite controller reset | `bdk/usb/usbd.c:231-239`, `bdk/input/joycon.c:1444-1446` |
| `PE4` | 36 | microSD card power | `bdk/storage/sdmmc_driver.c:1283` |
| `PM0`-`PM5` | 96-101 | microSD card bus | `bdk/storage/sdmmc_driver.c:1237-1241` |
| `PZ1` | 201 | microSD card detect | `bdk/storage/sdmmc_driver.c:1192` |
| `PI0`, `PI1` | 64, 65 | LCD +5.4 V and -5.4 V | `bdk/display/di.c:396-397` |
| `PV0`, `PV1` | 168, 169 | Backlight brightness and power | `bdk/display/di.c:400-404` |
| `PV2` | 170 | LCD reset | `bdk/display/di.c:415` |
| `PV4` | 172 | Fan speed | `bdk/thermal/fan.c:56-57` |
| `PJ7` | 79 | Touch reset | `bdk/input/touch.c:418` |
| `PG0`, `PD1` | 48, 25 | UART-B and UART-C transmit | `bdk/input/joycon.c:519-520` |
| `PH0`-`PH2` | 56-58 | Wi-Fi radio disable, reset and wake | `WifiBtApp/WifiPexStages.h` |
| `PBB3` | 219 | Game card chip power | `Include/Device/PinMux.h` |

The touch interrupt (`PX1`) would be a safe input, but nothing uses it through Windows yet, so it is refused too.

**Volume buttons, off by default, never run on the console:** firmware built with `-D SWITCH_IOWA_BUTTONS=TRUE` describes both buttons to Windows (`BTNS`, `ACPI0011`). Windows' own `hidinterrupt.sys` reads them through this driver, so there is no driver of ours for them. The WinPE image has it too. The power button is on the power chip and is not part of this.

## 3. Rules

1. A request with a pin that is not on the list for that use fails, and no register is written, not even for the allowed pins in the same request.
2. `CNF`, `OE`, `OUT` and `INT_ENB` are written only through the masked registers (`+0x80`, bits 15:8 select the pins), so a write cannot change another pin. `INT_LVL` has no complete masked register and is changed with a read-modify-write.
3. `PA5` cannot be switched off, because that would stop the fan. Opening it switches it on. It stays on until the restart.
4. Opening another output keeps the level that is already in its output register. Closing any pin leaves it as it is.
5. At the start the driver turns off all GPIO interrupts that the firmware left on, for every pin. This does not change any pin's direction or level.
6. Pull resistors are not changed. UEFI sets the pads (`Include/Device/PinMux.h`), but only those above the comment that covers the second half of that table. The fixes of 27 December 2026 for `PCC3`, `PV6` and `PE6` were made inside it and never had an effect. `PCC3` and `PK3` are now above it, driven and low, which needs a new `bl33.bin`. `PE6` read `0x50` on the console, a correct input. `PV6` and the Bluetooth pins are switched on only with `-D SWITCH_IOWA_BT_PINS=TRUE`, see [below](#pads-that-uefi-sets).

## 4. Side effects of having a GPIO driver

- Windows can start devices that waited for `GPI0`. `SDM3` is one: the inbox `sdbus.sys` matches it, and its controller has no clock, so its `_STA` is now 0.
- The Joy-Con and Bluetooth drivers open their output pins when they start. The audio driver does not yet.
- `PE6` and `PH6` share a line with the UART-C and UART-B transmit pins. Hekate turns those pins into inputs before it reads them (`bdk/input/joycon.c:514-529`), so a reading is only reliable while the UART does not drive the line.

## Pads that UEFI sets

**Off by default, never run on the console:** the firmware sets the pads in this table only when it is built with `-D SWITCH_IOWA_BT_PINS=TRUE`. `SwitchBtHci` needs that, and so does reading the headphone jack.

`Include/Device/PinMux.h`. The Bluetooth and headphone pads are set like Switchroot's Linux for this model (`switch-l4t-platform-t210-nx` `cf785c4`, `tegra210b01-modin-{pinmux,gpio}.dtsi`). Hekate never uses these pins; its general UART settings agree. `tools/test_joycon_pads.sh` runs the real pin code and compares the result, with and without the flag.

| Pin | Use | Set to | Electrical risk |
|---|---|---|---|
| `PH4` | Bluetooth chip on | Output, low = off | Very low. Its pull-down already asks for off |
| `PH3` | Wakes the chip (low) | Output, low | Very low. 1.8 V pin at 0 V, chip off |
| `PH5` | Chip wakes Windows | Input, no pull | None expected, it drives nothing. It may float while the chip is off, nothing listens |
| `UART4_TX` `PI4`, `UART4_RTS` `PI6` | Data and flow control to the chip | Output of the serial port | Low. Idle is 1.8 V into a chip that is off, so a tiny current can flow through its input protection. Linux does the same |
| `UART4_RX` `PI5`, `UART4_CTS` `PI7` | From the chip | Input, pull-down | None expected |
| `PV6` | Headphones plugged in (low) | Input, no pull | None expected. The old line in the comment made it an **output**, which would work against the switch in the jack |

**Still open: the other 120 pads in the comment.** They keep what Hekate and the reset left. Do not switch the comment off as a whole, since many lines are from another board. Known traps:

| Pads | Why not |
|---|---|
| `PK0`, `PK1`, `PK2`, `PH7` | More Bluetooth lines. Linux makes the first three inputs and `PH7` a low output, with the comment "What's this?" |
| `PJ5`, `PL0` | Current selection of the charger. The line for `PJ5` would turn it into an audio pin |
| `PV5` | Reset of the USB-C chip |
| `PCC4` | USB 5 V of the first Switch, not used here |
| `PA5` | Fan and Joy-Con 5 V. The line would turn it into a disk light |
| `PH0`, `PH1`, `PH2`, `PA0` to `PA4` | Wi-Fi. `-D SWITCH_WIFI_IOWA=TRUE` sets what it needs itself |
| `PB0` to `PB3`, `PBB0`, `PBB4`, `PZ4` | Speaker and headphones. The audio start-up sets what it needs itself |
| `PP0` to `PP5` | Not Wi-Fi on this model |
| `PX1`, `PE6`, `PH6` | Touch interrupt and Joy-Con attach signal. They work as they are, or are not used |
| Power, clock and reset pads (`CORE_PWR_REQ` to `SHUTDOWN`) | Set by the boot chip and Hekate. A wrong value could switch the console off |
| All others | Buttons, camera, display, modem and test pins. Nothing in Windows uses them yet, or they are not connected |
