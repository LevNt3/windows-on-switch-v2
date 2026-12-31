# Source notices

Copyright (c) 2026 Windows-on-Switch-V2 Contributors

Project-owned code and documentation use GPL-2.0-only. Third-party notices and terms remain in effect. See [the import rules](CONTRIBUTING.md#licensing).

## Excluded display sample

Treat the entire nested `edk2-switch-iowa/NintendoSwitchPkg/winx-display/winx-display/` sample as excluded from GPL imports. Its accompanying `LICENSE.MIT-Microsoft` contains the Microsoft Public License (MS-PL), copyright (c) 2015 Microsoft, despite the filename and README. The separate display build script and sample solution reference these files. The Iowa firmware and driver builds do not use them.

## Hekate: Joy-Con rail sequence

- **Source:** https://github.com/CTCaer/hekate, commit `8e1392df4569ac501a115867056b13c361429e9e`, `bdk/input/joycon.c`, `bdk/soc/uart.c`
- **License:** GPL-2.0-only. Copyright (c) 2018 naehrwert, copyright (c) 2019-2026 CTCaer
- **Used in:** `drivers-iowa/SwitchJoyConRail/SwitchJoyConRail.c`, `drivers-iowa/SwitchJoyConRail/JoyConNwcp.h`
- **Changes, 2026-12-31:** wake packet, receive buffer clearing, waits, retries and the RTS window rewritten for a Windows serial target
