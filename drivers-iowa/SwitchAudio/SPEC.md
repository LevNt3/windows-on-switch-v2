# Clean-Room Specification: `SwitchAudio` (`ALC5639` + `AHUB`/`I2S1`/`ADMA` `WaveRT` for `Iowa`)

The unattended WinPE package `SwitchAudioWinPE` always builds with the speaker disabled. WinPE has `ks.sys` but lacks `ks.inf`, so this package keeps only the `wdmaudio.inf` registration for PortCls. This test cannot demonstrate playback.

**First run on the console (WinPE, 2026-12-31): code 10, `0xC000028C` (`STATUS_RANGE_NOT_FOUND`).** Cause: the pin to the speaker had no data ranges. `portcls.sys` refuses such a filter when the WaveRT port starts.

- Known from the log and the code: the driver got past the clock checks, its ACPI resources, both codec IDs, muting and mapping the registers, because each of those fails with another code.
- Known from Microsoft's file: in `portcls.sys` 10.0.22621.1 the code occurs once, in the function that reads the filter description. That function, run in an emulator on the compiled drivers, returns `0xC000028C` for the old one and success for the fixed one.
- `refs/steck0714-...` has the same data range on this pin. `refs/windows-switch` reports sound from a build of that driver family on its consoles.
- **Fixed (run 4, 2026-12-31):** the device starts, and Windows lists one enabled audio interface, `WaveSpeaker`.
- Not known: whether Windows offers a playback device, and whether anything plays.

**New on 1 January 2027, not run on the console yet: the topology filter `TopologySpeaker`.** Up to then the driver had only the wave filter. Windows looks for a playback device at the far end of a topology filter, so it would probably not have offered one. Both filters are now registered and connected (wave pin 1 to topology pin 0), like in the driver of `refs/steck0714-...`, which its author heard on a Lite and an OLED.

- `tools/test_audio_driver.c` runs the unchanged driver on a pretend PortCls: both filters, their connection, the names in the INF, a failure at each of the 17 steps of the start, and streams that stay silent, on a simulated DMA and clock.
- The function of the real `portcls.sys` 10.0.22621.1 that reads filter descriptions accepts both (run in an emulator, not in the repository).
- On the console, without a person and without a sound: `make_regression.py --both`. The log must list both interfaces as enabled.

**Playing, also new on 1 January 2027 and only simulated:**

- **It could not have played before.** Nothing switched the DMA controller on as a whole (`ADMA_GLOBAL_CMD`): the firmware only does that for its test tone, which Iowa skips. The driver now does it at each start.
- **Position:** the hardware only counts finished periods (8 per buffer). Inside a period the driver goes by the clock. In the simulation it is at most 3 bytes off, or 1.5 ms if the two clocks differ by 0.2 %, and never goes backwards.
- **Pause** keeps the position. If the DMA does not confirm the pause within 1 ms, the driver stops it.
- **Stop:** the DMA is off before the buffer is freed, and when the device stops or is removed. The registers are then unmapped.
- **Refused:** every format except 48 kHz, 16 bit, stereo; a second buffer; a second stream while one plays.
- **Next test on the console, without a sound:** `make_regression.py --both` or `--silent` now also runs `tools/winpe/play-silence.c`. It plays zeros through the muted codec and logs the speed (192,000 bytes per second expected), a pause and a second stream. WinPE has no audio service, so it opens the stream itself. The test build of the driver also records the DMA state and the codec's mute bits at each stop (`HARDWARE\DEVICEMAP\IowaAudio`), and `check_log.py` judges both. The position is partly reckoned from the clock, so the checker also wants the DMA's own counter to show about 384,000 bytes. Each stop overwrites that counter, so the test build also keeps it for the first two streams on their own (`Stop1Periods`, `Stop2Periods`). `run4.wim` of `461d865` does not: the checker then says `UNPROVEN` for the first stream and ends with exit code 2, neither passed nor failed. The same program runs in `tools/test_audio_driver.c` against the simulated driver.
- Not handled: sleep. Windows gets no signal per period, because there is no interrupt.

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
| `0x01` | `SPK_VOL` | `12 dB - 1.5 dB * value` per side; `0x8080` mutes. Limit here: `0x2020` (`-36 dB`) |
| `0x02` | `HP_VOL` | Same scale. Always muted for now |
| `0x45` | `HPO_MIXER` | `BIT(13)` (`M_HPVOL_HM`: 0 = unmuted to HP out) |
| `0x4F` / `0x52` | `OUT_L3_MIXER` / `OUT_R3_MIXER` | Route `DAC L1/R1` into `OUT MIX` |
| `0x8E..0x91` | `DEPOP_M1..CHARGE_PUMP` | Class-AB HP depop & charge-pump enable |
| `0x61` | `PWR_DIG1` | `BIT(0)` = speaker amplifier (class D) on |
| `0x74` | `ADDA_CLK2` | `BIT(11)` = high-pass filter in the DAC, on after reset |
| `0x8C` | `CLS_D_OVCD` | `BIT(9)` = switch off on overload, `5:0` = threshold; `0x0228` after reset |
| `0xBF` | `INT_IRQ_ST` | `BIT(3)` = too hot, `BIT(0)` = speaker overload |
| `0xFE` / `0xFF` | `VENDOR_ID1` / `VENDOR_ID2` | Expected `0x10EC` (Realtek) / `0x6231` |

---

## 4. Speaker protection

**State:** compiled and tested in simulation (`audio()` in `tools/test_drivers.c`). The start, silent, has worked on an Iowa console (WinPE). Playback, sleep and the speaker have not run there.

What could hurt a speaker is too much power for too long, or a constant signal that holds the cone to one side. No public rating of the Switch's speakers was found, so the limit does not rely on one.

| Case | What stops it |
|---|---|
| Too loud | The codec's own volume is fixed at `-36 dB`. A codec of this family gives at most about 1.5 W per side into 8 ohm, so about 0.4 mW is left, whatever Windows plays. Its volume control can only lower that. |
| Constant signal | The codec's high-pass filter. When the DMA stops, `I2S1` sends zeros (`REPLICATE`, bit 3 of the CIF, is 0). |
| Overload or heat | The codec switches its amplifier off on overload. The driver also refuses to start it when the overload or heat bit is set. |
| Windows hangs or crashes while playing | The DMA repeats the last buffer until the restart, at `-36 dB`. The driver has no crash handler for this. |
| Codec stops answering | The driver cannot mute, so it stops the DMA. |

`Alc5639SpeakerOn` switches the amplifier on while muted, reads the filter, overload and fault registers back, and only then unmutes. If any check or transfer fails, it mutes and switches the amplifier off. Both also happen when playback stops.

Three separate switches are needed for sound:

1. Firmware with `-D SWITCH_LITE_AUDIO=1`. It powers the APE and the codec (`PZ4`), sets the pads to 1.8 V (their supply, `SD3`, is always on) and starts the clocks. On Iowa it leaves everything muted and the amplifier off. Without it the driver does not start.
2. The driver built with `SWITCH_AUDIO_SPEAKER=1 ./build_drivers_linux.sh SwitchAudio`. The normal build plays into a muted codec.
3. Something that plays.

Headphones stay muted and their amplifier off. They need a limit of their own, because they sit at the ear.

Not known yet: whether the filter and overload bits do what the Linux register names say. The datasheet's register pages were not available.
