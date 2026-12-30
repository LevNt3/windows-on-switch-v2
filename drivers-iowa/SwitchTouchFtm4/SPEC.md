# Clean-Room Specification: `SwitchTouchFtm4` (`VHF` HID Touch for `Iowa`)

**Hardware:** STMicroelectronics `FTM4` (`FTM4CD60DA1BE`, 6.2" 10-point capacitive touch controller)  
**Bus / IRQ:** `I2C3` (`0x7000C500`) @ `400 kHz`, slave `0x49`; interrupt on `PX1` (`GPIO 185`, active low) is unused: the GPIO driver refuses it, so the driver polls every 10 ms  
**Power / Reset (UEFI Firmware Prerequisites):** `MAX77620` `LDO6 = 2.9V`, reset pin `PJ7` deasserted HIGH  
**ACPI Binding:** `\_SB.TCH0` (`_HID "IOWA0501"`, `_CID "SWOA0501"`, `_DEP { \_SB.I2C3 }`)

---

## 1. Register & Command Protocol (`I2C3` `0x49`)

| Opcode / Reg | Payload | Purpose |
|---|---|---|
| `0xB6 0x00 0x04` (read 7 B) | Read HW reg `0x0004` | Chip ID at bytes `[1..2]` (`0x3670` big-endian) |
| `0xB6 0x00 0x23` (read 2 B) | Read HW reg `0x0023` | Queued FIFO event count: `buf[1] >> 1` |
| `0x85` (read 8 B) | `FTS4_CMD_READ_ONE_EVENT` | Pop one 8-byte event from FIFO |
| `0xA1` (0 B) | `FTS4_CMD_CLEAR_EVENT_STACK` | Flush pending event FIFO |
| `0xC3 0x01` (write) | `FTS4_CMD_SWITCH_SENSE_MODE` | Select Finger mode (`0x01`) |
| `0x93` / `0x92` (0 B) | `FTS4_CMD_MS_MT_SENSE_ON` / `OFF` | Start / stop Mutual-Sense Multi-Touch scanning. The driver sends `0x92` before a sleep |
| `0x90` / `0x91` (0 B) | `SLEEP_IN` / `SLEEP_OUT` | Suspend / Resume scan engine. Not used: after `0x90` the chip may need `0x91` first, which no start sends |

---

## 2. 8-Byte Event Packet Decoding

- `EventId = ev[0] & 0x0F`:
  - `0x00` (`NO_EVENT`): FIFO empty
  - `0x03` (`ENTER`), `0x05` (`MOTION`): finger active (`ev[0] >> 4` = finger slot `0..9`)
  - `0x04` (`LEAVE`): finger lifted (`ev[0] >> 4` = finger slot `0..9`)
  - `0x0F` (`ERROR`): ignored. The whole first byte `0x10` with `0x00` behind it (`CONTROLLER_READY`): the chip has restarted and scans nothing
- Raw panel coordinates (reported in landscape sensor space `0..1279 x 0..719`):
  - `RawX = ((uint16_t)ev[1] << 4) | ((ev[3] >> 4) & 0x0F)` (12-bit)
  - `RawY = ((uint16_t)ev[2] << 4) | (ev[3] & 0x0F)` (12-bit)
- **Portrait Coordinate Mapping (matching `SimpleFbDxe` native `720x1280` scanout under `BasicDisplay.sys`):**
  - If `RawX >= 1280` clamp to `1279`; if `RawY >= 720` clamp to `719`.
  - Standard Switch 6.2" panel (`BasicDisplay` portrait, `Rotation = 0`): `PortraitX = RawY`, `PortraitY = 1279 - RawX` (measured with four taps on `HAD-001`).

---

## 3. Windows HID Multitouch Descriptor (`Iowa` 6.2" Panel)

- **Physical Dimensions:** `77.0 mm x 137.0 mm` (encoded in `UnitExponent(-1)` cm = `770 x 1370` tenths-of-mm: `0x0302` / `0x055A`, **distinct** from Switch Lite's 5.5" `68.5 x 121.8 mm`).
- **Logical Range:** `X: 0..719` (`0x02CF`), `Y: 0..1279` (`0x04FF`), `ContactCountMax = 10`.
- **HID Framework:** KMDF driver exposes a virtual HID source via inbox `vhf.sys` (`LowerFilters = "vhf"`), implementing Feature Report `0x02` (`ContactCountMax`) and Feature Report `0x03` (THQA 256-byte blob required by Windows Precision Touch).

## 4. Start and failed transfers

Each transfer during the start (`0xB6` chip ID, `0xA1` clear, `0xC3` finger mode, `0x93` sensing on) is tried up to three times. The start fails with the last error of the bus if the chip ID or `0x93` never gets through, and with `STATUS_DEVICE_DOES_NOT_EXIST`, without sending a command, if another chip answers. If `0xA1` or `0xC3` never gets through, it goes on.

Each start, also one after a sleep or a restart of the chip, writes whether finger mode (`0xC3`) got through. `reg query HKLM\HARDWARE\DEVICEMAP\IowaTouch` shows it as `ModeStatus`: 0 = yes, also after a repeated try; 1 = not sent, because the start ended before it; anything else = the error of the third and last try. The key exists in memory only. A lost `0xA1` is not reported.

`tools/test_drivers.c` (`touch_start`) runs this on the simulated I2C controller with no answer, a lost bus and a hanging bus, each for one, two, three and all further transfers. This has not been tested with a real fault on the console.

## 5. Reports to Windows

Every 10 ms the driver reads up to 16 events and sends one report per event, so a tap between two polls is not lost. A report always has every finger that is down, and a lifted one once with Tip 0. The report has no Scan Time, so there is no timestamp that could wrap; the driver counts polls.

- **A finger that rests:** if a poll has nothing new, the last report is sent again as long as a finger is down (100 per second). Windows wants a steady stream for press-and-hold and may otherwise treat a finger as gone. Whether this chip sends motion events for a finger at rest is not known.
- **After a sleep:** a finger that was down before it is lifted after 0.3 s, unless the chip reports it again. If the start after a sleep fails, the driver tries again every second instead of giving up.
- **The chip restarts by itself** (`CONTROLLER_READY`): the driver starts it again after 0.1 s, and every second if that fails.
- **A failed read may have lost that message:** if no touch event follows in 50 quiet polls (0.5 s), the driver starts the chip again to be sure. By then no finger is reported as down. A tap in that moment can be lost, and whether the chip reports a finger again that rested through it is not known. No read has failed on the console so far.

`tools/test_touch_driver.c` runs the unchanged driver file against a simulated chip on a pretend Windows (`tools/host-wdk/`) and tests all of this. None of it has run on the console yet. Assumed, not measured: what the chip does after `0x92`, that it announces a restart like Hekate expects (`bdk/input/touch.c`), and that Windows takes reports in the first moments after a sleep.

A lost lift that is followed by a lost touch and then a movement with the same number still looks like one finger that jumps. A finger can also be lost if the chip drops events by itself, which it does not tell. If the chip loses its state without ever sending `CONTROLLER_READY`, touch stays dead until the next sleep or start of the driver: no known register tells that it does not scan.

A failed read while polling can lose the event that a finger was lifted. A finger without any event in the next 30 polls (0.3 s, longer on a hanging bus) is therefore reported as lifted, and comes back when it moves. If a new finger touches with the same number before that, the old one is lifted first, so Windows sees two taps and not a line. So a finger held still can be lifted by mistake, but only after a failed read. `tools/test_touch.c` tests this. A driver with it (`b5fc6a2`) started on the console on 2026-12-29, but nobody touched the screen.

On 2026-12-28 this start code (`f1ee144`) ran on `HAD-001` in WinPE: `ModeStatus` was 0 and Windows started the `HID-compliant touch screen`. Nobody touched the screen in that run; typing was tested with an earlier version.
