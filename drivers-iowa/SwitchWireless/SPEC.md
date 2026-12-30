# Clean-Room Specification: `SwitchWireless` (`BCM4356A3` BT HCI & Wi-Fi for `Iowa`)

**Chip:** Broadcom / Cypress `BCM4356XKUBG` (`BCM4356A3`) Combo Wi-Fi (802.11ac) + Bluetooth 4.1  
**ACPI Bindings:**
- Bluetooth: `\_SB.BTH0` (`_HID "IOWA0B01"`, `_CID "SWOA0B01"`, `_DEP { \_SB.UAR4, \_SB.GPI0 }`, `UartSerialBusV2("\\_SB.UAR4")` + `GpioIo PH4=60, PH3=59` + `GpioInt PH5=61`)
- Wi-Fi (`SDMMC3` Milestone Node): `\_SB.SDM3` (`_HID "IOWA0D03"`, `_CID "PNP0D40"`, `0x700B0400` (`0x200`), GSIV `51` (`0x33`), `GpioIo PH0=56, PH1=57` + `GpioInt PH2=58`)

---

## 1. Bluetooth H4 / Broadcom `.hcd` Patchram (`UART-D` `0x70006300`)

1. **GPIO & Clock Prerequisites:**
   - `MAX77620` `GPIO4` outputs `32.768 kHz` LPO sleep clock (`AME_GPIO 0x40` / `GPIO4 0x3A`).
   - `PH4` (`GPIO 60`, `BT_REG_ON`): deasserted low (`>= 20 ms`), then driven HIGH (`>= 150 ms` ROM settle).
   - The driver switches `PH4` and `PH3` itself through `TegraGpio` (`BtPowerOn`), and `PH4` off in `D0Exit` or when the start fails.
   - After a sleep or hibernation the chip starts from scratch. The driver starts it again, reports the old radio as gone and a new one with the same name, so Windows sets it up again. Connections end, and pairings are kept by Windows, not by the chip. `tools/test_bt_driver.c` runs the unchanged driver file on a pretend Windows with a simulated chip and tests this. Not tested: how the real `BthPort` takes the change. Microsoft's published framework source (`fxchildlist.cpp`) replaces a child the same way when Windows asks for it again.
   - **On Iowa** our firmware does not touch the 32 kHz clock (only `LiteBluetooth.inf` sets `AME_GPIO` bit 4). On the console the register read `0x1E` in Windows on 2026-12-27, so the bit was already set, after a restart from Horizon. Not known: who set it, and whether it is also set after a cold start. Setting it changes a power chip register and needs the user's approval.
   - `PH3` (`GPIO 59`, `AP_WAKE_BT`): active-low (`0` = awake). `PH5` (`GPIO 61`, `BT_WAKE_AP`): wake input.
   - Initial ROM UART speed: **`115200 baud` 8N1** (`PLLP 408 MHz`, `DLL = 221`, `MCR = RTS`).
2. **`.hcd` Firmware Loading (`\SystemRoot\System32\drivers\SwitchWOA\BCM4356A3.hcd`):**
   - Each `.hcd` record is `[u16le Opcode][u8 ParamLen][ParamLen bytes]`. Validate all records sum cleanly to `FileLength` before entering minidriver.
   - Sequence:
     1. Send `HCI_RESET` (`0x0C03`, no params), wait `Command Complete` (`0x0E`, `status == 0`), stall `100 ms`.
     2. Send `BCM_DOWNLOAD_MINIDRIVER` (`0xFC2E`, no params), wait `50 ms`.
     3. Stream every `.hcd` record as an H4 `0x01` HCI Command with HW flow control (`MCR = 0x62`).
     4. Wait `250 ms` for RAM firmware boot, then issue `HCI_RESET` (`0x0C03`) and `HCI_READ_LOCAL_VERSION` (`0x1001`).
     5. Program MAC via `BCM_WRITE_BD_ADDR` (`0xFC01`, 6 bytes `OUI 98:B6:E9` + per-console suffix).
3. **3 Mbaud Switch & Windows `BthMini` Transport:**
   - Send `BCM_UPDATE_UART_BAUD` (`0xFC18`, params `{0x00, 0x00, u32le(3000000)}`), switch `SerCx2` (`UAR4`) to `3,000,000 baud` with HW RTS/CTS, verify with `HCI_READ_LOCAL_VERSION`.
   - Expose child PDO with Compatible ID `MS_BTHX_BTHMINI` (`bth.inf` attaches inbox `BthMini.sys` + `BthPort.sys`) handling `IOCTL_BTHX_{GET_VERSION, SET_VERSION, QUERY_CAPABILITIES, WRITE_HCI, READ_HCI}`.

---

## 2. Wi-Fi (`SDMMC3` `NetAdapterCx` Scaffold + `T210b01` AFI PCIe0 Silicon Note)

- **Critical `T210b01` Retail Hardware Distinction:**
  - `SDM3` (`SDMMC3` @ `0x700B0400`, GSIV `51`) exposes standard SDHCI/SDIO register semantics and `CMD5`/`CMD52`/`CMD53` windows; however, Switchboot/WinX probes (`WifiBt.c:1089`) show **retail Switch units wire `BCM4356A3` WLAN to Tegra PCIe Root Port 0 (`AFI` `0x01003000`, `pcie-0`, SPI `98` / GSIV `130`)** rather than `SDMMC3`, and `T210b01` powers PCIe via `MAX77620` `LDO1 = 1.0 V` (`0xC8`, preserving `SD3 = 1.8 V`) with `PH0` acting as `RF_DISABLE`.
- `SwitchWifiNet` implements a **clean-room `NetAdapterCx` 2.x KMDF Ethernet/802.11 adapter scaffold** (`NetDeviceInitConfig`, `NetAdapterCreate`, TX/RX packet queue advance) that extracts `SDMMC3` MMIO + `PH0`/`PH1`/`PH2` GPIOs (or switches via transport abstraction onto `AFI` PCIe0 `msgbuf` rings when `WFI0` firmware handoff is enabled).
