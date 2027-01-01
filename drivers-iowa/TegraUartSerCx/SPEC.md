# Clean-Room Specification: `TegraUartSerCx` (`SerCx2` APB/HSUART for `T210b01`)

**Hardware:** NVIDIA Tegra X1+ (`T210b01` / *Iowa*) 16550-compatible APB/HSUART controllers  
**ACPI Bindings:** `\_SB.UAR2` (`UART-B`), `\_SB.UAR3` (`UART-C`), `\_SB.UAR4` (`UART-D`) — `_HID "NVDA0100"`, `_CID "IOWA0100"`. The INF matches only `IOWA0100`, because `UAR1` (debug console) is `NVDA0100` too

---

## 1. Controller Instances (`Iowa` DSDT)

| Controller | MMIO Base | Length | GIC SPI | ACPI GSIV (`SPI + 32`) | APB DMA Req / Ch | Attached Function (`Iowa`) |
|---|---|---:|---:|---:|---|---|
| `UAR2` (`UART-B`) | `0x70006040` | `0x40` | `37` | `69` (`0x45`) | Req `9`, Ch `2` | Right Joy-Con Rail (`JCNR`, 1M → 3M baud `NWCP`) |
| `UAR3` (`UART-C`) | `0x70006200` | `0x40` | `46` | `78` (`0x4E`) | Req `10`, Ch `4` | Left Joy-Con Rail (`JCNL`, 1M → 3M baud `NWCP`) |
| `UAR4` (`UART-D`) | `0x70006300` | `0x40` | `90` | `122` (`0x7A`) | Req `19`, Ch `6` | `BCM4356A3` Bluetooth HCI H4 (`BTH0`, 115200 → 3M baud) |

*(Note: `UAR1` / `UART-A` at `0x70006000` is reserved for Windows kernel serial debugging via `DBG2` and must not be claimed by `SerCx2` while `/debug` is active.)*

---

## 2. Register Map (32-bit Access at 4-Byte Stride)

| Offset | Name | Access / Bitfields |
|---:|---|---|
| `0x00` | `THR / RBR / DLL` | TX Hold / RX Buffer (`DLAB=0`), Divisor Latch LSB (`DLAB=1`) |
| `0x04` | `IER / DLM` | Interrupt Enable (`BIT(0) RDR`, `BIT(1) THRE`, `BIT(2) RLS`, `BIT(4) RX_TIMEOUT`), Divisor MSB (`DLAB=1`) |
| `0x08` | `IIR / FCR` | Read `IIR` (`BIT(0) NO_INT`, `bits 3:1` ID: `0x2 THRI`, `0x4 RDI`, `0x6 RLS`, `0xC RX_TO`); Write `FCR` (`BIT(0) FIFO_EN`, `BIT(1) RX_CLR`, `BIT(2) TX_CLR`, RX/TX trigger bits `[7:4]`) |
| `0x0C` | `LCR` | `bits 1:0 = 0x3` (8-bit), `BIT(2) STOP2` (set when `BaudRate > 1,000,000`), `BIT(7) DLAB` |
| `0x10` | `MCR` | `BIT(0) DTR`, `BIT(1) RTS`, `BIT(4) LOOP` (sends to itself; also used by Linux's `serial-tegra.c`), `BIT(5) CTS_EN`, `BIT(6) RTS_EN` |
| `0x14` | `LSR` | `BIT(0) RDR`, `BIT(1) OE`, `BIT(2) PE`, `BIT(3) FE`, `BIT(4) BI`, `BIT(5) THRE`, `BIT(6) TEMT` |
| `0x18` | `MSR` | `BIT(4) CTS` state |
| `0x1C` | `SPR` | Scratch register (dummy read acts as APB write-posting flush) |
| `0x20` | `IRDA_CSR` | Polarity inversion: `BIT(0) RXD`, `BIT(1) TXD`, `BIT(2) CTS`, `BIT(3) RTS`. Joy-Con rails (`UART-B`/`UART-C`) need `TXD` and `RTS` inverted, Bluetooth (`UART-D`) nothing. A Joy-Con sends only while `RTS` is high, and without the inversion an active `RTS` is low |
| `0x24` | `RX_FIFO_CFG` | Hardware RX trigger level tuning (`bits 5:0`) |
| `0x3C` | `ASR` | Async status (`BIT(0) RX_FIFO_BUSY`) |

---

## 3. FIFO Thresholds, Clocking & Flow-Control Rules

1. **FIFO Depth & Safe TX Burst:** Tegra HSUART implements a 32/36-byte FIFO. `LSR_THRE` asserts below FIFO trigger rather than guaranteeing 32 free slots; **cap PIO TX bursts at 16 bytes per `THRE` interrupt** and configure `FCR` for `8-byte` RX trigger + `BIT(4)` RX-timeout in `IER` so short HCI/NWCP packets drain without stalling or overflowing.
2. **High-Baud Clocking (> 1 Mbaud):**
   - With `PLLP = 408 MHz` (`CAR` `BIT(24) = 0`), `Divisor = (408000000 + 8 * Baud) / (16 * Baud)` (`DLL = 221` → `115384 baud`).
   - At **`3,000,000 baud`**, enable `CAR` `CLK_SOURCE_UARTx` fractional override (`BIT(24) | 15` = `2 * 408 / (15 + 2) = 48 MHz = 16 × 3 Mbaud`, `DLL = 1`) and set `LCR_STOP` (**2 stop bits**) per Switchbrew/hekate timing requirements above 1 Mbaud.
3. **Hardware RTS/CTS Flow Control:**
   - Enable `MCR_RTS_EN | MCR_CTS_EN | MCR_RTS` (`0x62`) when `SERIAL_HANDFLOW` requests CTS output handshake / RTS_CONTROL_HANDSHAKE; revert cleanly to `MCR_RTS` (`0x02`) when software disables HW flow control.
   - `RTS_CONTROL_HANDSHAKE` alone gives `MCR_RTS_EN` (`0x40`), for the Joy-Con rails.

---

## 4. State

All three ports started on `HAD-001` (WinPE). `UART-B` and `UART-C` send and receive there at 1 and 3 Mbaud (both Joy-Cons, run 6; `UART-C` needs firmware from `ffbb206` or later, which switches its pins on, [details](../SwitchJoyConRail/SPEC.md#unattended-winpe-run)). The pins of `UART-D` are switched on only by firmware built with `-D SWITCH_IOWA_BT_PINS=TRUE`, which has not run on the console yet ([details](../TegraGpio/SPEC.md#pads-that-uefi-sets)). `IOCTL_SERIAL_GET_COMMSTATUS` returns the line errors since the last call and `IOCTL_SERIAL_GET_MODEMSTATUS` the raw `MSR`; SerCx2 requires both. The build for the Joy-Con test also accepts `IOCTL_SERIAL_SET_MODEM_CONTROL`, only to switch the loopback on or off; while it is on, `TXD` and `RTS` are not inverted. `tools/test_uart_driver.c` runs the unchanged driver file on a pretend Windows with a simulated port: reads and writes of 1 to 300 bytes, cancelled waits, a speed change while a read waits, sleep. A speed change empties both FIFOs, so a client must wait for the answer to its last packet first; the Joy-Con and Bluetooth drivers do.
