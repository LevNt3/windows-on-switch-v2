# Specification: `SwitchWireless` (`BCM4356A3` BT HCI & Wi-Fi for `Iowa`)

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

## 2. Wi-Fi (PCIe)

**State:** the firmware part worked on `HAD-001` on 2026-12-31: PCIe link up at the first try, chip `4356` rev 3 with 6 memory banks, `ACPI\SWOA0D01` visible in WinPE, and USB still started after it. The driver builds but has not run. Switching the radio on again needs the user's approval.

### Hardware

- The radio is on PCIe, not `SDMMC3`: Tegra root port 1 (lane `pcie-0`), registers `0x01000000` (`AFI` `0x01003800`), legacy interrupt SPI `98` / GSIV `130`, DMA not coherent, no IOMMU. It speaks Broadcom's `msgbuf` version 5 protocol over rings in memory.
- It needs `MAX77620` `LDO1`, the 32 kHz clock (`AME_GPIO` bit 4), `PH0` low (not disabled), `PH1` high (out of reset) for PCIe startup. Iowa `WifiPrepare.efi` leaves the wake line `PH2` untouched. Startup never reads it. The app uses PCIe backplane access directly, so the shared reset code cannot fall back to SDIO.
- **`LDO1` is 1.05 V on Iowa (`0xCA`)**, as Hekate and Horizon use it. The Lite code uses 1.0 V (`0xC8`). USB shares this rail and its clock, and `UsbPrepare.efi` accepts only 1.05 V, so with the Lite's value USB would stay off.

### What exists and what its licence allows

The firmware tree already has a Windows driver for the same radio on the Switch Lite, which has the same SoC: `edk2-switch-iowa/NintendoSwitchPkg/WindowsDrivers/t214/Hoag/drivers/SwitchWifi`. According to its README it reached the Internet over WPA2 on a real Lite with Windows 11 23H2.

| Part | Licence | Use |
|---|---|---|
| `SwitchWifi/core`, parts of `SwitchWifi/windows` | ISC | may be reused with its notice, also in `drivers-iowa/` |
| the rest of `SwitchWifi/windows`, `platform/`, the PCIe start-up in `WifiBtApp` | GPL-2.0-only | built in the firmware tree. Reuse requires [file-level review and attribution](../../CONTRIBUTING.md#licensing) |
| `brcmfmac4356A3-pcie.bin` and `.txt` (radio firmware and board file) | Broadcom, not free | the user supplies them in `\Windows\System32\drivers\SwitchWOA\`; never commit them |

So Iowa uses that driver as it is, instead of a new one. `SwitchWifiNet` in this folder is an `SDMMC3` scaffold without radio code, on a bus where the radio is not. It is kept only as a compile check.

### Steps

1. **Firmware, done in simulation:** `-D SWITCH_WIFI_IOWA=TRUE` (off by default) adds the hidden ACPI device `WFI0` and `WifiPrepare.efi`. If that file is on the card in `\SwitchWOA\Wifi\`, it starts the radio before Windows and shows `WFI0` only when that worked. It runs before `UsbPrepare.efi`, because USB reuses the clock that Wi-Fi started. After a failure the radio is switched off, but `LDO1` stays on for USB. `tools/test_usb_clocks.sh` runs both parts one after the other on one simulated board, with 11 faults.
2. **Driver, done:** `./build_drivers_linux.sh switchwifi` builds and test-signs it (not part of the default build). Its own tests of the radio protocol run in `tools/test_all.sh`.
3. **Console, firmware part:** done on 2026-12-31, see State.
4. **Console, driver:** needs an installed Windows 11 23H2, because WinPE has no `wificx.sys`, and the two Broadcom files. Only this step shows whether Wi-Fi works.

Not covered by the simulation: the analog tuning of the PCIe lane, real link timing, and the radio's own firmware. Not known: whether the Lite's board file suits an Iowa. The board file sets the transmit power, so use one for this model.
