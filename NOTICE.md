# Source notices

Copyright (c) 2026 Windows-on-Switch-V2 Contributors

Project-owned code and documentation use GPL-2.0-only. Third-party notices and terms remain in effect. See [the import rules](CONTRIBUTING.md#licensing).

## Switchroot Linux: Bluetooth and headphone pins

- **Source:** https://github.com/CTCaer/switch-l4t-platform-t210-nx, commit `cf785c4`, `kernel-dts/nx-platforms/tegra210b01-modin-pinmux.dtsi`, `tegra210b01-modin-gpio.dtsi`
- **License:** GPL-2.0-only. Copyright (c) 2022-2023 CTCaer
- **Used in:** `edk2-switch-iowa/NintendoSwitchPkg/Include/Device/PinMux.h`, eight lines and their GPIO settings
- **Changes, 2026-12-31:** the settings rewritten in U-Boot's format

## Hekate: Joy-Con rail sequence

- **Source:** https://github.com/CTCaer/hekate, commit `8e1392df4569ac501a115867056b13c361429e9e`, `bdk/input/joycon.c`, `bdk/soc/uart.c`
- **License:** GPL-2.0-only. Copyright (c) 2018 naehrwert, copyright (c) 2019-2026 CTCaer
- **Used in:** `drivers-iowa/SwitchJoyConRail/SwitchJoyConRail.c`, `drivers-iowa/SwitchJoyConRail/JoyConNwcp.h`
- **Changes, 2026-12-31:** wake packet, receive buffer clearing and retries (also of the first packet at 3 Mbaud) rewritten for a Windows serial target; attach check, only in the test build

## steck0714's audio driver: topology filter, position and pause

- **Source:** https://github.com/steck0714/Windows-for-Switch-Drivers, commit `d835091`, `drivers/SwitchAudio/src/switchaudio.cpp`, `drivers/SwitchAudio/switchaudio.inf`
- **License:** GPL-2.0-only
- **Used in:** `drivers-iowa/SwitchAudio/SwitchAudio.cpp`, `drivers-iowa/SwitchAudio/SwitchAudio.inf`, `drivers-iowa/SwitchAudio/Alc5639Ahub.h`
- **Changes, 2027-01-01:** the pins of the topology filter, its connection to the wave filter and its interface entries, rewritten for our classes and names; how the position inside a period is estimated, the pause bits, the format check and the clean-up when the device stops, rewritten
