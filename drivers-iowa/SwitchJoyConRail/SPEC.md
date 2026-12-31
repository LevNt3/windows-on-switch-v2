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
- UEFI leaves both rail pins low, and opening them does not change their level, so nothing is powered before `D0Entry`.
- The rail is powered even without a Joy-Con, as in Hekate. `PE6`/`PH6` cannot tell while the UART uses the shared `TX` line.
- Not run on the console yet. Not known: whether Windows lets `JCNL` and `JCNR` open the shared `PA5` at the same time. If not, only one side starts.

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
   - Assert rail 5V power (`PA5` + `PCC3`/`PK3`), send 4-byte wake pulse `A1 A2 A3 A4`.
   - Send Handshake (`0xA5`, `0x19 01 03 07 00 A5 02 01 7E 00 00 00`).
   - Send `GET_INFO` (`0x91 0x01`) → read Joy-Con side (`0x01 = Left`, `0x02 = Right`) and 6-byte BT MAC.
   - Send `SET_BRATE` (`0x91 0x20`, 8 bytes: `3,000,000` as `C0 C6 2D 00` and four zeros) → after the reply, switch the local UART to `3,000,000` (with 2 stop bits).
   - Send `HID_DISC` (`0x91 0x11`), `HID_CONN` (`0x91 0x10`) and `SET_HIDRATE` (`0x91 0x12`, `15 ms`). Stick calibration is not read yet, so the sticks use default values.
   - If an answer is missing, start over after 100 ms. `JcHandshake` in `JoyConNwcp.h` does this; `tools/test_drivers.c` compares every byte with a captured console ([dekuNukem's notes](https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering)).
   - Poll standard HID status (`0x92 0x00`, `1` byte `0x1F`) every ~15 ms to receive `0x30` input reports.
3. **Loss of the Joy-Con:** after 20 polls without an answer (about 1.3 s) or a sleep, the driver tells Windows once that nothing is pressed, and starts over at `1,000,000 baud`. Shorter gaps keep the last report. `tools/test_joycon_driver.c` runs the driver through this on a pretend Windows. Its Joy-Con forgets the connection after 2 s of silence, the time named in Hekate's `joycon.c`; not measured here.

---

## 3. Input Report (`0x30`) & `VHF` Gamepad Translation

- Standard `0x30` report layout inside `JC_WIRED_HID` payload:
  - Bytes `[3..5]`: 24-bit combined button mask (`btn_right | (btn_left << 12)`), masked by `0xFF2900` (Left) or `0x0056FF` (Right).
  - Bytes `[6..8]`: Left stick 12-bit packed `X = b[6] | ((b[7] & 0xF) << 8)`, `Y = (b[7] >> 4) | (b[8] << 4)`.
  - Bytes `[9..11]`: Right stick 12-bit packed in identical nibble layout.
- Normalizes calibrated 12-bit sticks (`~400..3600`, center `~2048`) to signed 16-bit Windows HID gamepad axes (`-32767..+32767`) and reports 16 buttons + D-pad hat over inbox `vhf.sys`.

## Unattended WinPE run

Only the WinPE test packages use `IOWA_RAIL_TEST`. The serial driver refuses UART-D before mapping it, since the same INF matches all three ports. UART-B and C still invert TXD. No Bluetooth driver is included. The rail driver publishes the first and every 32nd valid HID report count under `HKLM\HARDWARE\DEVICEMAP\IowaRails`, named by the side returned during the handshake. The high nibble of HID byte 2 is logged as raw battery information without a second command. A missing side means absent or unresponsive. A count that stops advancing also fails the test. This cannot verify button mapping.
