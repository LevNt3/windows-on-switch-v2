# Source notices

Copyright (c) 2026 Windows-on-Switch-V2 Contributors

Project-owned code and documentation use GPL-2.0-only. Third-party notices and terms remain in effect. See [the import rules](CONTRIBUTING.md#licensing).

## Hekate: Joy-Con rail sequence

- **Source:** https://github.com/CTCaer/hekate, commit `8e1392df4569ac501a115867056b13c361429e9e`, `bdk/input/joycon.c`, `bdk/soc/uart.c`
- **License:** GPL-2.0-only. Copyright (c) 2018 naehrwert, copyright (c) 2019-2026 CTCaer
- **Used in:** `drivers-iowa/SwitchJoyConRail/SwitchJoyConRail.c`, `drivers-iowa/SwitchJoyConRail/JoyConNwcp.h`
- **Changes, 2026-12-31:** wake packet, receive buffer clearing and retries (also of the first packet at 3 Mbaud) rewritten for a Windows serial target; attach check, only in the test build
