---
name: tegra-t210b01-hardware-reference
description: Hardware specifications, memory maps, and bootloader constraints specific to the Nintendo Switch V2 (Mariko / T210b01 / codename Iowa). Use whenever analyzing Switch V2 hardware, firmware, or OS porting.
---
# Nintendo Switch V2 (Iowa / HAD-001) Hardware Rules
1. **SoC Architecture:** Uses NVIDIA Tegra X1+ (`T210b01`, codename *Mariko*), fabricated on 16nm TSMC, NOT the 20nm `T210` (*Erista*) found in V1 units.
2. **Exploit & Boot Entry:** The RCM `Fusée Gelée` bootROM vulnerability is patched in hardware on `Iowa`. Any bare-metal payload execution must assume a hardware modchip glitching the CPU to load `hekate` or a custom Stage-2 bootloader.
3. **PMIC & Power Differences:** `Iowa` uses updated power management (`MAX77812` / `MAX77620` variants) and LPDDR4X memory running at higher clocks with lower voltage than `Erista`. Never apply Erista DVFS (Dynamic Voltage and Frequency Scaling) tables to Iowa.
4. **Authoritative Sources:** Always cross-reference register offsets and hardware initialization against the **Switchbrew Wiki** (`switchbrew.org`) and the **Switchroot L4T Linux kernel** (`Tegra210b01` device tree files).
