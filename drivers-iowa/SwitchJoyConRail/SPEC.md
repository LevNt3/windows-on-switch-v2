# Clean-Room Specification: `SwitchJoyConRail` (`VHF` HID / Gamepad for `Iowa`)

**Hardware:** Left & Right Joy-Con wired rail slots using Nintendo Wired Control Protocol (`NWCP`) over Tegra `SerCx2` UARTs  
**ACPI Bindings:**
- `\_SB.JCNL` (Left Rail): `_HID "IOWA0A01"`, `_DEP { \_SB.UAR3, \_SB.GPI0 }`, `UartSerialBusV2("\\_SB.UAR3")`, `GpioInt PE6 (38)`, `GpioIo PCC3 (227)`, `GpioIo PA5 (5)`
- `\_SB.JCNR` (Right Rail): `_HID "IOWA0A02"`, `_DEP { \_SB.UAR2, \_SB.GPI0 }`, `UartSerialBusV2("\\_SB.UAR2")`, `GpioInt PH6 (62)`, `GpioIo PK3 (83)`, `GpioIo PA5 (5)`

---

## 1. Switch V2 (`Iowa`) vs. Erista (`T210`) / Lite (`Hoag`) Rail GPIOs

- **`PA5` (`GPIO 5`):** 5V rail battery regulator EN (shared on both `T210` & `T210b01`).
- **`PCC4` (`GPIO 228`):** **Erista (`T210`) ONLY** USB 5V VBUS rail EN — absent on `Iowa`; never drive it on `T210b01`.
- **`PCC3` (`GPIO 227`) / `PK3` (`GPIO 83`):** Left / Right rail 5V charge FET enable (`GPIO_HIGH`).
- **`PE6` (`GPIO 38`) / `PH6` (`GPIO 62`):** Active-low attach detection (`0` = Joy-Con attached to rail).

### Rail power

The driver does the same as Hekate's menu (Nyx) when it starts (`bdk/input/joycon.c:463-512`), through `TegraGpio`:

- `D0Entry`: `PA5` high, then the rail's own pin (`PCC3` or `PK3`) high. If either fails, the rail pin goes low and the device does not start.
- `D0Exit`: the rail pin goes low. `PA5` stays high because it also feeds the fan; `TegraGpio` refuses to drive it low.
- The Iowa firmware does not start the fan by default, so the regulator is not known to be on before this driver switches it on. The fan may start then.
- UEFI sets both rail pins low (firmware after run 5; before it, the pads were not driven), and opening them does not change their level, so nothing is powered before `D0Entry`.
- The rail is powered even without a Joy-Con, as in Hekate. `PE6`/`PH6` cannot tell while the UART uses the shared `TX` line.
- On the console (2026-12-31) both sides started, so Windows lets them share `PA5`. Whether 5 V reached the Joy-Cons was not measured. An answer does not prove it either: a Joy-Con has its own battery.

---

## 2. `NWCP` Wired Framing & Handshake Sequence

1. **UART Frame Header (12 bytes total before payload):**
   - Bytes `[0..2]`: Magic (`0x19 0x01 0x03` TX / `0x19 0x81 0x03` RX)
   - Bytes `[3..4]`: `TotalSize` (little-endian `7 + PayloadSize`)
   - Byte `[5]`: Command (`0xA5` Handshake, `0x91` Wired Cmd, `0x92` Wired HID, `0x94` Reply)
   - Byte `[6]`: Subcommand (`0x01 GET_INFO`, `0x10 HID_CONN`, `0x11 HID_DISC`, `0x12 SET_HIDRATE`, `0x20 SET_BRATE`)
   - Bytes `[7..8]`: `PayloadSize` (LE)
   - Byte `[9]`: Status / Flags
   - Byte `[10]`: Payload CRC-8 (`0x00` or CRC-8 poly `0x8D`)
   - Byte `[11]`: Header CRC-8 (poly `0x8D`, init `0x00` over bytes `[5..10]`)
2. **Bring-Up Sequence (starting at `1,000,000 baud` 8N1):**
   - Assert rail 5V power (`PA5` + `PCC3`/`PK3`). Up to 10 times: wake bytes `A1 A2 A3 A4`, empty the receive buffer, handshake, read for up to 50 ms. Hekate also sends the two separately; the console and the iOS port send them as one packet.
   - The Joy-Con sends only while its flow control line is high. The port controls it (`SERIAL_RTS_HANDSHAKE`, with `RTS` inverted in `TegraUartHw.h`) and lowers it when the receive FIFO fills.
   - Send Handshake (`0xA5`, `0x19 01 03 07 00 A5 02 01 7E 00 00 00`).
   - Send `GET_INFO` (`0x91 0x01`) → read Joy-Con side (`0x01 = Left`, `0x02 = Right`) and 6-byte BT MAC.
   - Send `SET_BRATE` (`0x91 0x20`, 8 bytes: `3,000,000` as `C0 C6 2D 00` and four zeros) → after the reply, switch the local UART to `3,000,000` (with 2 stop bits).
   - Send `HID_DISC` (`0x91 0x11`) up to 10 times until it is answered, as Hekate does, then `HID_CONN` (`0x91 0x10`) and `SET_HIDRATE` (`0x91 0x12`, `15 ms`). The answer to the last one takes about 350 ms; the driver waits up to 1.8 s. Stick calibration is not read yet, so the sticks use default values.
   - If an answer is missing, start over after 100 ms. `JcHandshake` in `JoyConNwcp.h` does this; `tools/test_drivers.c` compares every byte with a captured console ([dekuNukem's notes](https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering)).
   - Poll standard HID status (`0x92 0x00`, `1` byte `0x1F`) about every 16 ms to receive `0x30` input reports. Every answer has a fixed length (`NwcpReplyLength`), and the driver asks for exactly that many bytes, so the read ends with the last byte.
3. **Loss of the Joy-Con:** after 20 polls without an answer (about 1.3 s) or a sleep, the driver tells Windows once that nothing is pressed, and starts over at `1,000,000 baud`. Shorter gaps keep the last report. `tools/test_joycon_driver.c` runs the driver through this on a pretend Windows. Its Joy-Con forgets the connection after 2 s of silence, the time named in Hekate's `joycon.c`; not measured here.

---

## 3. Input Report (`0x30`) & `VHF` Gamepad Translation

- Standard `0x30` report layout inside `JC_WIRED_HID` payload:
  - Bytes `[3..5]`: 24-bit combined button mask (`btn_right | (btn_left << 12)`), masked by `0xFF2900` (Left) or `0x0056FF` (Right).
  - Bytes `[6..8]`: Left stick 12-bit packed `X = b[6] | ((b[7] & 0xF) << 8)`, `Y = (b[7] >> 4) | (b[8] << 4)`.
  - Bytes `[9..11]`: Right stick 12-bit packed in identical nibble layout.
- Normalizes calibrated 12-bit sticks (`~400..3600`, center `~2048`) to signed 16-bit Windows HID gamepad axes (`-32767..+32767`) and reports 16 buttons + D-pad hat over inbox `vhf.sys`.

## Unattended WinPE run

Only the WinPE test packages use `IOWA_RAIL_TEST`. The serial driver refuses UART-D before mapping it, since the same INF matches all three ports. UART-B and C invert TXD and RTS. No Bluetooth driver is included. The rail driver publishes the first and every 32nd valid HID report count under `HKLM\HARDWARE\DEVICEMAP\IowaRails`, named by the side. The high nibble of HID byte 2 is logged as raw battery information without a second command. A missing side means absent or unresponsive. A count that stops advancing also fails the test. This cannot verify button mapping; `tools/winpe/buttons.c` does. It asks for one button or stick direction at a time and compares what the driver sent (`LeftReport`, `RightReport`) and what a program reads from the gamepad. Not run on the console yet. `tools/test_joycon_driver.c` checks its list with this driver against Hekate's button bits.

**First run (2026-12-31): both serial ports and both rail drivers started, no valid report from either side.**

Probable cause: the serial driver did not invert `RTS`. It kept `RTS` active, which without the inversion is a low pin, and that tells both Joy-Cons not to send. The log fits but does not prove it: it does not say whether anything was received, whether 5 V was present or whether the Joy-Cons were attached. Four sources agree on the line:

- [dekuNukem's notes](https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering): "Joy-Con will only send data to console when this line is HIGH".
- Hekate inverts `TXD` and `RTS`, waits with `RTS` active while the answer arrives, and releases it only while it empties the FIFO. Once connected it lets the port control `RTS`.
- Switchroot's device tree (`switch-l4t-platform-t210-nx` `cf785c4`, `tegra210-odin-common.dtsi`) has `nvidia,invert-txd` and `nvidia,invert-rts` for both ports, and its driver turns on flow control.
- The iOS port (below) inverts both and uses `RTS_EN` from the first byte.

**Second run (run 4, 2026-12-31, with the right polarity):**

- **Right:** 528 bytes in 35 attempts, all undamaged, `CTS` active, no input report. Every count was a multiple of 44, which is exactly the answers to the handshake, `GET_INFO` and `SET_BRATE`. So 12 connections got as far as the change to 3 Mbaud, and nothing was received after it. About every third attempt worked, which fits a Joy-Con that did change its speed and needs 2 s of silence to go back.
- **Cause:** the driver sent `HID_DISC` once at the new speed, Hekate sends it up to 10 times. Run 5 confirmed that the first one gets no answer and the second one does.
- **Left:** nothing received in 30 attempts, `CTS` never active. Cause unknown. HOME showed both Joy-Cons attached before and after.
- `LoopSame` was 0 on both sides although the right port works. Probably the loopback passes the inverted `TXD` to a receiver that expects a plain one; the test build now switches the inversion off for it.

**Fourth run (run 6, 2026-12-31, new firmware and driver): both sides connect at 3 Mbaud on the first attempt and send input reports.**

| | Left | Right |
|---|---|---|
| Valid input reports, at two moments 12 s apart | 672, 992 | 352, 672 |
| `SET_HIDRATE` answered after about | 0.1 s | 0.4 s |
| Rejected answers in total | 15 | 5 |
| `CTS` | active | active |
| 5 V pad (`PCC3`, `PK3`) | driven, high | driven, high |

- **5 V:** not measured with a meter, but both Joy-Cons report "full, charging" (`BatteryRaw` 9: the lowest bit means charging), so they get a supply.
- The rails were switched on one after the other, about 15 s apart. The battery stayed at 4,183 to 4,185 mV and the fan at 6,605 to 6,660 RPM.
- **About 27 reports per second and side, and rejected answers: both our driver's fault, fixed, not run on the console yet.** The driver always asked for 256 bytes, so every read ended by timeout instead of with the last byte. Windows ends normal timeouts only at its next clock tick, every 15.6 ms, and the 2 ms limit between two bytes could end at a tick in the middle of a report. The rest of that report then spoiled the next answers. Now the driver asks for the exact length, allows 20 ms between bytes and uses a high-resolution timer.
- **In the simulation** (`tools/test_joycon_driver.c`, with the clock tick) the old driver gets 32 reports per second and side with 2 torn reads and 3 rejected answers, the new one 62 with none. Hekate asks again after 15 ms, so 66 is the most. The exact length brings almost all of it. The simulation does not explain why the console got 24 to 27 instead of 32.
- Nobody pressed anything, so the button and stick mapping is not tested, and neither is a program that uses the gamepad.

**Third run (run 5, 2026-12-31, `HID_DISC` repeated, with the detailed log): 3 Mbaud works on the right, still no input report.**

| | Right | Left |
|---|---|---|
| Attach check, before and after the 5 V | attached | attached |
| Received | 3,924 bytes | nothing, in 37 attempts |
| `CTS` | active | never active |
| Loopback at 1 and 3 Mbaud | passed | passed |
| How far | `HID_DISC` and `HID_CONN` answered at 3 Mbaud in all three tries, then stopped at `SET_HIDRATE` | no answer to the first packet |

- **Right, measured:** `SET_HIDRATE` got no answer within the 50 ms the driver waits. At 1 Mbaud the answer came undamaged about 350 ms after the command. At 3 Mbaud 4 damaged bytes came after about the same time, when the driver was already back at 1 Mbaud.
- **Right, fixed, confirmed by run 6:** the driver now waits up to 1.8 s for this one answer, like Hekate.
- **Left, measured:** its `RTS` pin was not driven (`0x74`, the right one `0x20`), `RX` and `CTS` still had their reset values too. A Joy-Con sends only while `RTS` is high.
- **Left, fixed in the firmware, confirmed by run 6:** the lines for `UART3` in `Include/Device/PinMux.h` were inside a comment that covers half of the table. An earlier version of this page said that the firmware set both sides the same; that was wrong. `tools/test_joycon_pads.sh` runs the real pin code: with the old table it ends with exactly the values that run 5 measured, with the new one both sides are the same.
- **5 V, both sides:** the pads of `PCC3` (`0x74`) and `PK3` (`0x6074`) were not driven either, for the same reason, while Hekate drives them. So the 5 V may never have been on: the right Joy-Con answers from its own battery. The new firmware sets both like Hekate, and low until Windows asks.
- At 1 Mbaud the right Joy-Con accepts all commands too.

**Needs firmware from `ffbb206` or later:** the driver fix alone can only help the right side.

The test build writes these values for each side (`Left...`, `Right...`), and `check_log.py` prints them in words:

| Value | Meaning |
|---|---|
| `Trace` | Every packet sent and its answer: time, speed, command, number of bytes, the first 13 of them, line errors, `CTS`. The same packet with the same result is only counted. Serial numbers are left out. |
| `AttachOff`, `AttachOn` | Hekate's attach check, before and 100 ms after the 5 V: `0` means that a Joy-Con pulls the line low. It releases the `TX` pin (`PD1`/`PG0`) for 20 microseconds, before the first packet, and only reads `PE6`/`PH6`. |
| `PowerOff`, `PowerOn` | Pins, GPIO, pad power, clock and serial port registers before and 100 ms after the 5 V, `CTS` among them (`JcRegisters` in the driver). At the end the Bluetooth and headphone pins, only read, to check [what the firmware sets](../TegraGpio/SPEC.md#pads-that-uefi-sets) |
| `Before3M`, `After3M` | The same registers around the first change to 3 Mbaud |
| `LoopStatus`, `LoopBytes`, `LoopSame`, `LoopErrors` | Once before the first packet: the port sends 24 bytes to itself at 1 and at 3 Mbaud, with its TX pin idle. `0`, `0x30`, `2`, `0` means that the serial driver, its interrupts and its clock work at both speeds. |
| `RxBytes`, `Rejected` | Bytes received, and answers that were damaged or unexpected |
| `LineErrors` | All errors since the loopback: 1 break, 2 framing, 4 overrun, 16 parity |
| `Modem` | Modem status register, `0x10` is CTS. Hekate's comment names CTS as a second sign of an attached Joy-Con; in runs 4 to 6 it was active only on a side that answered |
| `Attempts`, `Step`, `Status`, `Baud` | How far the connection got. `Step` is the command and subcommand |
| `Operation` | What `Status` belongs to: 1 timeouts, 2 speed, 3 wake bytes, 4 emptying the buffer, 5 sending, 6 reading, 7 flow control |

After three failed connections at 3 Mbaud the test build stays at 1 Mbaud, to compare. `check_log.py` counts a connection at 1 Mbaud as failed even if reports arrive. It also wants at least 50 reports per second and side between the two readings, which the driver of run 6 (27) does not reach, and the same after audio was loaded.

### Working wired Joy-Cons elsewhere

| Source | Wired Joy-Cons |
|---|---|
| Hekate `8e1392d` (GPL-2.0-only) | Works, its menu uses them. Adapted here, see `NOTICE.md` |
| Switchroot Linux `switch-l4t-kernel-4.9`, `joycon-serdev.c` (GPL-2.0-or-later) | Works, used by its Linux and Android. Facts only |
| [ios-on-switch-lmao](https://github.com/brunostjohn/ios-on-switch-lmao) `ba7e0fb`, `drivers/SwitchJoyCon` (BSD-2-Clause-Patent) | Complete driver with tests meant for real Joy-Cons. Its list of what works could not be opened, so not confirmed here. Facts only |
| `refs/winx` | None. `docs/verification-status.md` lists them as unverified, `docs/driver-gap-audit-ja.md` as not implemented |
| `refs/hayato41200-...` | None. Its copy in `refs/winx/docs/hayato41200` lists the rail under "Not done" |
| `refs/steck0714-...` | None. Its `switchsio` reads the Lite's built-in controls in Windows over the same `UART-C`, seen working on a Lite, but with another protocol and its own register access |
| `refs/windows-switch` | None. Its README mentions two Joy-Cons over Bluetooth |
