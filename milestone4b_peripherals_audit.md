# Milestone 4B Peripherals Audit: Joy-Con Rail UART, BCM4356 Wi-Fi/BT, & ALC5639 Audio (`Iowa` / `T210b01`)

**Audited References (Read-Only in `./refs/`):**
- [`refs/steck0714-Windows-for-Switch-Drivers`](file:///home/levente/windows-on-switch-v2/refs/steck0714-Windows-for-Switch-Drivers) (`d835091`, `GPL-2.0`)
- [`refs/hayato41200-Windows-for-Switch-Drivers`](file:///home/levente/windows-on-switch-v2/refs/hayato41200-Windows-for-Switch-Drivers) (`d462dc9`, `GPL-2.0`)
- [`refs/winx/Drivers/WifiBtApp/`](file:///home/levente/windows-on-switch-v2/refs/winx/Drivers/WifiBtApp/WifiBt.c) & [`UsbPowerAuditDxe/`](file:///home/levente/windows-on-switch-v2/refs/winx/Drivers/UsbPowerAuditDxe/UsbPowerAudit.c) (`GPL-2.0-only`)
- [`refs/hekate/bdk/`](file:///home/levente/windows-on-switch-v2/refs/hekate/bdk) (`uart.h`, `uart.c`, `joycon.c`, `regulator_5v.c`, `irq.h`, `gpio.h`, `GPL-2.0`)

---

## 1. License Audit & Clean-Room Boundary (`deep-repo-auditor` Rule 3)

| Reference Component | License | Findings & Action |
|---|---|---|
| `SwitchBluetooth` (`switchbt.c`), `SwitchWifi`, `SwitchAudio` (`switchaudio.cpp`), `SwitchWlan` | **GPL-2.0** (`LICENSE`) | Cannot copy C/C++ implementation verbatim into MIT WDK drivers. Extract verified register maps, clock divisors, GPIO indices, and protocol state machines into clean-room `SPEC.md` documents + freshly authored MIT-licensed templates in [`drivers-iowa/`](file:///home/levente/windows-on-switch-v2/drivers-iowa). |
| `CTCaer/hekate` (`bdk/input/joycon.c`, `bdk/soc/uart.c`, `bdk/power/regulator_5v.c`) | **GPL-2.0** | Authoritative ground-truth reference for `NWCP` rail framing, `T210` vs `T210b01` 5V regulator GPIOs, and Tegra APB UART quirks. |

---

## 2. `T210` (Erista) vs. `T210b01` (`Iowa`) vs. `Hoag` (Lite) Hardware & GPIO Delta

GPIO numbering follows Tegra210 `GpioClx` convention: `GPIO = port * 8 + pin` (`GPIO_PORT_A = 0` .. `GPIO_PORT_EE = 30`). ACPI interrupts follow `GSIV = GIC_SPI + 32`.

### 2.1 Tegra APB UARTs & Joy-Con Rails (`UAR2`, `UAR3`, `JCNL`, `JCNR`)

| Signal / Controller | Pin / Base | Value / GPIO ID (`Iowa` `T210b01`) | Erista (`T210`) / Lite (`Hoag`) Delta |
|---|---|---|---|
| **Right Rail UART (`UAR2`)** | `UART-B` MMIO | `0x70006040` (`0x40`), SPI `37` → GSIV `69` (`0x45`), APB DMA `9` | Same MMIO/IRQ; hidden (`_STA = 0`) in Milestone 1 until `TegraUartSerCx` owns clocks. |
| **Left Rail UART (`UAR3`)** | `UART-C` MMIO | `0x70006200` (`0x40`), SPI `46` → GSIV `78` (`0x4E`), APB DMA `10` | Missing from upstream `winx` `Dsdt.asl` for `Iowa`. |
| **5V Rail Regulator EN** | `PA5` (`A`, pin 5) | GPIO **`5`** (`PINMUX_AUX_SATA_LED_ACTIVE = 1`) | Shared across `T210` and `T210b01`; must enable 1.8V `PMC_NO_IOPOWER` / `PWR_DET_VAL`. |
| **USB 5V VBUS Rail Switch** | `PCC4` (`CC`, pin 4) | **Absent on `Iowa`** | **`T210` (Erista) ONLY** (`regulator_5v.c:39`); never drive `PCC4` (`GPIO 228`) on `Iowa`. |
| **Right / Left Charge EN** | `PK3` / `PCC3` | `PK3` = GPIO **`83`** (`Right`), `PCC3` = GPIO **`227`** (`Left`) | `Hoag` uses fixed `Sio` protocol (`0x91`/`0x92` on `UART-C`); `Iowa` uses detachable `NWCP` rails on both sides. |
| **Right / Left Rail Detect** | `PH6` / `PE6` | `PH6` = GPIO **`62`** (`Right`), `PE6` = GPIO **`38`** (`Left`), active-low | Shared with TX pad mux (`PG0`/`PD1`); unlatch GPIO input before reading, or sample during `SPIO`/idle. |
| **High-Baud Stop Bits & TX FIFO** | APB UART quirk | `> 1 Mbaud` uses **`2 STOP` bits**; **16 B max TX burst** per `THRE` | `switchbt.c` v1.0.0.11 proved `32 B` `THRE` bursts overflow TX FIFO; cap PIO TX bursts at **16 bytes**. |

### 2.2 `BCM4356A3` Wireless (`BT` on `UART-D` & `Wi-Fi` `SDMMC3` vs. `PCIe0 AFI`)

| Signal / Bus | Resource | `Iowa` (`T210b01`) Binding & Constraints | Upstream Caveats |
|---|---|---|---|
| **Bluetooth UART (`UAR4`)** | `UART-D` MMIO | `0x70006300` (`0x40`), SPI `90` → GSIV `122` (`0x7A`), APB DMA `19` | `switchbt.c` hardcoded MMIO `0x70006300` inside `BTH0`; clean `SerCx2` architecture assigns `0x70006300` to `UAR4` and connects `BTH0` via `UartSerialBusV2("\\_SB.UAR4")` + `_DEP` to avoid MMIO conflicts. |
| **BT Control GPIOs** | `PH4`, `PH3`, `PH5` | `BT_REG_ON` = `PH4` (**`60`**, high = on, >=150 ms settle); `AP_WAKE_BT` = `PH3` (**`59`**, active-low); `BT_WAKE_AP` = `PH5` (**`61`** IRQ) | Requires `MAX77620` `GPIO4` `32.768 kHz` out1 LPO clock enabled by firmware (`WifiBt.c:279`). |
| **BT 3 Mbaud Clocking** | `CLK_SOURCE_UARTD` (`0x600061C0`) | `115200`: `PLLP 408 MHz`, `DLL = 221`, `DLM = 0`. `3 Mbaud`: `BIT(24)` source-div override with `N = 15` → `2 * 408 / (15 + 2) = 48 MHz = 16 × 3 Mbaud` (`DLL = 1`) | Setting `BIT(24)` in CAR bypasses `DLL`/`DLM` as 16x fractional clock; revert to 115200 on D0Exit (`switchbt.c` v1.0.0.9/12). |
| **Wi-Fi `SDMMC3` (`SDM3`)** | `0x700B0400` (`0x200`) | SPI `19` → GSIV `51` (`0x33`), `_CID "PNP0D40"`, `_CCA = Zero`, `_DEP { \_SB.GPI0 }` | **Critical `T210b01` Silicon Note:** Retail Switch V1 (`Erista`), V2 (**`Iowa`**), and Lite (`Hoag`) wire `BCM4356A3` to **Tegra PCIe Root Port 0 (`AFI` `0x01003000`, `pcie-0`, SPI `98`/GSIV `130`)**, powered by `T210b01` **`MAX77620` `LDO1 = 1.0 V`** (`0xC8`, preserving `SD3 = 1.8 V`, ref: `WifiBtApp/t214/Hoag/power.h`), NOT `SDMMC3` (`WifiBt.c:1089` confirms zero `CMD5` reply on retail boards). `SDM3` is exposed per Milestone 4B alongside transport-abstracted `NetAdapterCx` `PCIe`/`SDIO` hooks. |
| **Wi-Fi Control GPIOs** | `PH0`, `PH1`, `PH2` | `RF_DISABLE` = `PH0` (**`56`** on `B01` vs `WIFI_EN` naming on legacy Erista!), `WIFI_RST` = `PH1` (**`57`**), `WIFI_WAKE_AP` = `PH2` (**`58`** IRQ) | Must NOT drive `PH0` blindly with inverted Erista `WIFI_EN` assumptions without checking board `RF_DISABLE` polarity (`WifiBt.c:87`). |

### 2.3 Audio Subsystem (`ALC5639` + `AHUB`/`I2S1`/`ADMA`)

| Resource / Pin | Address / GPIO | `Iowa` (`T210b01`) Details | Critical Constraints Flagged |
|---|---|---|---|
| **AHUB (`ADMAIF` / `XBAR` / `I2S1`)** | `0x702D0000` (`0x2000`) | `ADMAIF1`: `+0x300..+0x700`, `XBAR`: `+0x840`, `I2S1` (`DAP1`): `+0x1000..+0x10B0` | Reading APE before `PMC_PG_AUD` (`BIT(27)`), `d_audio` (`CAR_V` `BIT(10)`), `APE` (`CAR_Y` `BIT(6)`), and **CAR `i2s0`** (`CAR_L` `BIT(30)`) are un-gated hangs the CPU (`switchaudio.cpp:17`, `UsbPowerAudit.c:3940`). |
| **ADMA Ch 0** | `0x702E2000` (`0x1000`) | Channel 0 at `+0x000`, global `+0xC00`, continuous 8-period ring | **ARM64 Trap:** WaveRT DMA pages **must** be mapped **`MmWriteCombined`** (`Normal NC`), **NOT** `MmNonCached` (Device memory faults `audiodg.exe` unaligned / `DC ZVA` stores, `switchaudio.cpp:36`). |
| **`ALC5639` Codec** | `I2C1` `0x1C` (`100 kHz`) | 16-bit big-endian registers (`ID1 0xFE = 0x10EC`, `ID2 0xFF = 0x6231`) | `PZ4` = GPIO **`204`** (`LDO1_EN`, active-high, **400 ms settle** before first I2C access); `PBB4` = GPIO **`220`** codec IRQ. |
| **Headphone Jack Switch** | `PV6` (`V`, pin 6) | GPIO **`174`** (`TOUCH_RST` pad repurposed on audio switch, active-low = plugged) | Debounced transitions mute speaker (`SPK_VOL 0x01 = 0x9414`) / unmute HP (`HP_VOL 0x02 = 0x1818`). |
| **`T210b01` Audio Pads** | `PMC 0x7000E400` | `AUDIO` (`0x1B8/0x1BC` bit 17) & `AUDIO_HV` (`0x1C0/0x1C4` bit 29) | `T210b01` firmware must clear deep power-down (`DPD`) and configure `1.8 V` pad voltage in `PMC_PWR_DET_VAL` (`audio-pads.h`). |
