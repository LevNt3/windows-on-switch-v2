# Clean-Room Specification: `SwitchAudio` (`ALC5639` + `AHUB`/`I2S1`/`ADMA` `WaveRT` for `Iowa`)

**Hardware:** Realtek `ALC5639` (`rt5640`-compatible, `I2C1` slave `0x1C`) + NVIDIA Tegra210b01 `AHUB` / `ADMAIF1` / `XBAR` / `I2S1` (`0x702D0000`) + `ADMA` (`0x702E2000`)  
**ACPI Binding:** `\_SB.AUD0` (`_HID "IOWA0C01"`, `_CID "SWOA0C01"`, `_DEP { \_SB.I2C1, \_SB.GPI0 }`)

---

## 1. MMIO, I2C, & GPIO Resources (`Iowa`)

| Resource | Address / ID | Purpose |
|---|---|---|
| `AHUB` MMIO | `0x702D0000` (`0x2000`) | `ADMAIF` (`+0x000..+0x7FF`), `XBAR` (`+0x800..+0xFFF`), `I2S1` / `DAP1` (`+0x1000..+0x1FFF`) |
| `ADMA` MMIO | `0x702E2000` (`0x1000`) | `ADMA` Channel 0 (`+0x000..+0x0FF`), Global control (`+0xC00`) |
| `ALC5639` SPB | `I2C1` (`0x7000C000`), `0x1C` (`100 kHz`) | 16-bit big-endian codec registers |
| `LDO1_EN` | `PZ4` (`GPIO 204`, active-high) | Powers codec core (`400 ms` settle before first I2C access) |
| `HP_DET` | `PV6` (`GPIO 174`, active-low = plugged) | Headphone jack detect (`Edge, ActiveBoth` or polled) |
| Codec IRQ | `PBB4` (`GPIO 220`) | Optional jack/button interrupt from `ALC5639` |

---

## 2. Critical `T210b01` & ARM64 Bring-Up Guardrails

1. **APE Clock Gate Guard (No CPU Freeze):** Reading `AHUB`/`ADMA` MMIO while `APE` clocks are off hangs the ARM64 fabric. Before accessing `0x702D0000`/`0x702E2000`, verify:
   - `PMC 0x7000E438` (`PWRGATE_STATUS`): `BIT(27)` (`AUD`) == `1`
   - `CAR 0x60006360` (`CLK_ENB_V`): `BIT(10)` (`d_audio`) == `1` & `RST_V` `BIT(10) == 0`
   - `CAR 0x60006298` (`CLK_ENB_Y`): `BIT(6)` (`APE`) == `1` & `RST_Y` `BIT(6) == 0`
   - `CAR 0x60006010` (`CLK_ENB_L`): `BIT(30)` (`i2s0` feeding `I2S1 @ 0x702D1000`) == `1` & `RST_L` `BIT(30) == 0`
2. **`T210b01` `AUDIO` / `AUDIO_HV` 1.8V Pads:** On `Iowa` (`T210b01`), firmware must release PMC DPD on `AUDIO` (`0x1B8/0x1BC` bit 17) and `AUDIO_HV` (`0x1C0/0x1C4` bit 29) and program `1.8 V` in `PMC_PWR_DET_VAL` (`0x7000E4E4`).
3. **`MmWriteCombined` WaveRT Ring Buffer:** ARM64 treats `MmNonCached` as Device-nGnRnE memory, which causes alignment faults when `audiodg.exe` performs unaligned SIMD/`DC ZVA` writes. **Always map WaveRT audio DMA buffers as `MmWriteCombined` (Normal Non-Cacheable).**
4. **48 kHz / 16-bit Stereo Path:** `ADMA` Channel 0 (`CTRL = (1<<28)|(4<<12)|(2<<8)|(1<<1)`) feeds `ADMAIF1 TX` (`0x702D0300`, 16-bit packed `BIT(30)`) → `XBAR_I2S1_RX_MUX` (`+0x840`) → `I2S1` (`+0x1000`) → `ALC5639` `BCLK = 1.536 MHz` (`PLL` → `24.576 MHz`).

---

## 3. `ALC5639` Codec Registers (`I2C1` `0x1C`, 16-Bit Big-Endian)

| Reg | Name | Value / Field Notes |
|---:|---|---|
| `0x00` | `RESET` | Write `0x0000` to soft-reset codec |
| `0x01` | `SPK_VOL` | `0x1414` (`-18 dB` L/R); OR `0x8080` to mute (`SA_MUTE`) |
| `0x02` | `HP_VOL` | `0x1818` (`-24 dB` L/R); OR `0x8080` to mute |
| `0x45` | `HPO_MIXER` | `BIT(13)` (`M_HPVOL_HM`: 0 = unmuted to HP out) |
| `0x4F` / `0x52` | `OUT_L3_MIXER` / `OUT_R3_MIXER` | Route `DAC L1/R1` into `OUT MIX` |
| `0x8E..0x91` | `DEPOP_M1..CHARGE_PUMP` | Class-AB HP depop & charge-pump enable |
| `0xFE` / `0xFF` | `VENDOR_ID1` / `VENDOR_ID2` | Expected `0x10EC` (Realtek) / `0x6231` |
