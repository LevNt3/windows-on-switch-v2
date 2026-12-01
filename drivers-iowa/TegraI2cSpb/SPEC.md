# Clean-Room Specification: `TegraI2cSpb` (`SpbCx` Controller for `T210b01`)

**Hardware:** NVIDIA Tegra X1+ (`T210b01` / *Iowa*) APB I2C Masters (`I2C1`, `I2C3`, `I2C5`)  
**ACPI Bindings:** `\_SB.I2C1`, `\_SB.I2C3`, `\_SB.I2C5` (`_HID "SWOA0201"`, `_CID "IOWA0201"`)

---

## 1. Controller Instances (`Iowa` DSDT)

| Controller | MMIO Base | Length | GIC SPI | ACPI GSIV (`SPI + 32`) | Connected `Iowa` Peripherals |
|---|---|---:|---:|---:|---|
| `I2C1` | `0x7000C000` | `0x100` | `38` | `70` (`0x46`) | `MAX17050` (`0x36`), `BQ24193` (`0x6B`), `BM92T36` (`0x18`), `TMP451` (`0x4C`), `ALC5639` (`0x1C`) |
| `I2C3` | `0x7000C500` | `0x100` | `92` | `124` (`0x7C`) | `STMicro FTM4` Touch (`0x49`) |
| `I2C5` | `0x7000D000` | `0x100` | `53` | `85` (`0x55`) | `MAX77620HEWJ` PMIC (`0x3C`, RTC `0x68`), `MAX77812EWB` (`0x31` / `0x33`) |

> **Critical `T210b01` Rule:** NEVER probe slave `0x1B` (`MAX77621` VDD_CPU) on `I2C5`. `MAX77621` exists on Erista (`T210`) only; `Iowa` uses `MAX77812EWB` at `0x31`/`0x33`.

---

## 2. Register Map (Byte Offsets from Controller MMIO Base)

| Offset | Name | Purpose |
|---:|---|---|
| `0x000` | `I2C_CNFG` | Master control (`BIT(9)` `NORMAL_MODE_GO`, `BIT(10)` `PACKET_MODE_GO`, `BIT(11)` `NEW_MASTER_FSM`, `BIT(13:12)=2` debounce 4T) |
| `0x004` | `I2C_CMD_ADDR0` | 7-bit address (`addr << 1 | R/W`) |
| `0x01C` | `I2C_STATUS` | `BIT(8)` `BUSY`, `BIT(3:0)` `NOACK` (`0xF`) |
| `0x050` | `I2C_TX_FIFO` | 32-bit write FIFO port (up to 8 entries / 32 B packet) |
| `0x054` | `I2C_RX_FIFO` | 32-bit read FIFO port |
| `0x058` | `I2C_PACKET_TRANSFER_STATUS` | `BIT(24)` `PKT_TRANSFER_COMPLETE`, `BIT(15:4)` bytes transferred - 1 |
| `0x05C` | `I2C_FIFO_CONTROL` | `BIT(0)` `RX_FIFO_FLUSH`, `BIT(1)` `TX_FIFO_FLUSH` |
| `0x060` | `I2C_FIFO_STATUS` | `BIT(3:0)` `RX_FIFO_FULL_CNT`, `BIT(7:4)` `TX_FIFO_EMPTY_CNT` |
| `0x064` | `I2C_INT_MASK` | Interrupt mask enable |
| `0x068` | `I2C_INT_STATUS` | Write-1-to-clear status (`BIT(7)` `PACKET_COMPLETE`, `BIT(6)` `ALL_PACKETS_COMPLETE`, `BIT(3)` `NO_ACK`, `BIT(2)` `ARB_LOST`, `BIT(11)` `BUS_CLEAR_DONE`) |
| `0x06C` | `I2C_CLK_DIVISOR` | Standard/Fast divisor (`bits 31:16`) & High-Speed (`bits 15:0`) |
| `0x084` | `I2C_BUS_CLEAR_CONFIG` | SCL clock-out recovery (`(9 << 16) | BIT(1) | BIT(0)`) |
| `0x088` | `I2C_BUS_CLEAR_STATUS` | `BIT(0)` `BUS_CLEAR_DONE` status |
| `0x08C` | `I2C_CONFIG_LOAD` | Shadow-to-active latch (`BIT(5) | BIT(2) TIMEOUT_LOAD | BIT(0) MSTR_LOAD`) |

---

## 3. Packet-Mode Protocol & `SpbCx` Sequence Mapping

1. **Initialization (`D0Entry`):**
   - Preserve UEFI/Hekate clock divisor if valid; write `I2C_CONFIG_LOAD = 0x25` and poll until `BIT(0)` (`MSTR_CONFIG_LOAD`) clears (bounded 20 µs loop).
   - Flush RX/TX FIFOs (`I2C_FIFO_CONTROL = 0x03`), clear `I2C_INT_STATUS`, and issue a bus-clear pulse only if SDA is stuck low.
2. **Packet Transfer Header (3 × 32-bit words pushed to `I2C_TX_FIFO`):**
   - Word 0: `0x00000010` (`PROTOCOL_I2C`)
   - Word 1: `(PayloadBytes - 1)` (`0..255`, max 16–32 bytes per chunk for PIO FIFO)
   - Word 2: `(SlaveAddr7 << 1)` | `BIT(17)` (`IE_ENABLE`) | optional `BIT(16)` (`REPEAT_START` before following segment) | optional `BIT(19)` (`READ`)
3. **`IOCTL_SPB_EXECUTE_SEQUENCE` (`EvtSpbIoSequence`):**
   - Segment 0 (write command/register): emits header with `I2C_HEADER_REP_START` (`BIT(16)`), pushes TX words.
   - Segment 1 (read data): emits header with `I2C_HEADER_READ | I2C_HEADER_IE_ENABLE`, drains RX FIFO words as `RX_FIFO_FULL_CNT > 0`.
   - On `NO_ACK` (`BIT(3)`): flush FIFOs, clear `PACKET_MODE_GO`, complete with `STATUS_NO_SUCH_DEVICE`.
   - On `ARB_LOST` (`BIT(2)`) or timeout: trigger `I2C_BUS_CLEAR_CONFIG`, reset FIFOs, complete with `STATUS_IO_DEVICE_ERROR`.
