# Graph Report - windows-on-switch-v2  (2026-12-01)

## Corpus Check
- 43 files · ~34,171 words
- Verdict: corpus is large enough that graph structure adds value.

## Summary
- 464 nodes · 873 edges · 25 communities (16 shown, 9 thin omitted)
- Extraction: 94% EXTRACTED · 6% INFERRED · 0% AMBIGUOUS · INFERRED: 51 edges (avg confidence: 0.87)
- Token cost: 0 input · 0 output

## Community Hubs (Navigation)
- WaveRT Audio Miniport Implementation
- AHUB ADMA ALC5639 Registers
- Clean-Room Driver Specifications
- MAX17050 Fuel Gauge Driver
- Tegra SpbCx I2C Driver
- Tegra SerCx2 UART Driver
- Joy-Con NWCP Rail Driver
- EDK2 ACPI Tables & DSDT
- BCM4356 Bluetooth HCI Protocol
- FTM4 Multitouch HID Driver
- T210b01 PMIC & Debug Audit
- BCM4356 NetAdapterCx Wi-Fi Driver
- Linux Media Provisioning Script
- EDK2 Mariko Firmware & BL31
- EL2 Timer & Boot Architecture
- Win11 23H2 Porting Strategy
- UEFI GOP Framebuffer & Memory
- SDMMC3 ACPI Device Node
- Hoag SIO Compatibility Stub
- MADT GIC-400 Interrupt Table
- PPTT Quad-Core Topology
- Joy-Con Rail UART Audit

## God Nodes (most connected - your core abstractions)
1. `CIowaWaveStream` - 33 edges
2. `SwitchAudio` - 22 edges
3. `SwitchBattery` - 21 edges
4. `TegraI2cPacketTransfer()` - 16 edges
5. `UartWr()` - 14 edges
6. `_SWAUD_HW` - 13 edges
7. `CIowaMiniportWaveRT` - 13 edges
8. `TegraUartProgramHwLocked()` - 11 edges
9. `SwAudStartDevice()` - 10 edges
10. `SwBatQueryStatus()` - 10 edges

## Surprising Connections (you probably didn't know these)
- `XHC0 XSTA Safety Gate` --semantically_similar_to--> `UART-A Debug Serial (0x70006000)`  [INFERRED] [semantically similar]
  milestone2_3_acpi_gop_xusb_audit.md → milestone1_edk2_audit.md
- `ALC5639 Audio Codec & AHUB/I2S1/ADMA` --semantically_similar_to--> `UART-A Debug Serial (0x70006000)`  [INFERRED] [semantically similar]
  milestone4b_peripherals_audit.md → milestone1_edk2_audit.md
- `ALC5639 Audio Codec & AHUB/I2S1/ADMA` --references--> `TegraI2cSpb (SpbCx I2C1/I2C3/I2C5)`  [INFERRED]
  milestone4b_peripherals_audit.md → milestone4_driver_audit.md
- `Iowa vs Erista PCC4 Rail GPIO Guard` --semantically_similar_to--> `T210b01 I2C5 No-MAX77621 (0x1B) Rule`  [INFERRED] [semantically similar]
  drivers-iowa/SwitchJoyConRail/SPEC.md → drivers-iowa/TegraI2cSpb/SPEC.md
- `VHF HID Gamepad Translation (0x30 Input Report)` --semantically_similar_to--> `Iowa 6.2-inch VHF HID Multitouch Descriptor`  [INFERRED] [semantically similar]
  drivers-iowa/SwitchJoyConRail/SPEC.md → drivers-iowa/SwitchTouchFtm4/SPEC.md

## Import Cycles
- None detected.

## Hyperedges (group relationships)
- **Iowa Bare-Metal Boot and Firmware Chain** — porting_research_dossier_modchip_boot_chain, milestone1_edk2_audit_ctcaer_hekate, milestone1_edk2_audit_el3_bl31_psci, milestone1_edk2_audit_steck0714_winx, milestone2_3_acpi_gop_xusb_audit_edk2_switch_iowa [INFERRED 0.95]
- **Iowa Hardened ACPI 6.x Table Suite** — milestone2_3_acpi_gop_xusb_audit_madt_gicv2, milestone2_3_acpi_gop_xusb_audit_gtdt_timers, milestone2_3_acpi_gop_xusb_audit_fadt_hw_reduced, milestone2_3_acpi_gop_xusb_audit_dbg2_uarta, milestone2_3_acpi_gop_xusb_audit_pptt_topology, milestone2_3_acpi_gop_xusb_audit_dsdt_iowa [EXTRACTED 1.00]
- **Iowa Clean-Room MIT KMDF Peripheral Driver Suite** — milestone4_driver_audit_tegra_i2c_spb, milestone4_driver_audit_tegra_gpio_gpioclx, milestone4_driver_audit_switch_battery, milestone4_driver_audit_switch_touch_ftm4, milestone4b_peripherals_audit_joycon_rail_uart_nwcp, milestone4b_peripherals_audit_bcm4356_bluetooth_uar4, milestone4b_peripherals_audit_bcm4356_wifi_pcie_sdio, milestone4b_peripherals_audit_alc5639_ahub_adma_audio [INFERRED 0.85]
- **I2C1 Shared Peripheral Bus (Iowa)** — drivers_iowa_tegrai2cspb_spec_i2c1, drivers_iowa_switchbattery_spec_max17050, drivers_iowa_switchbattery_spec_bq24193, drivers_iowa_switchbattery_spec_bm92t36, drivers_iowa_switchaudio_spec_alc5639 [EXTRACTED 1.00]
- **Tegra SerCx2 3 Mbaud Peripheral UART Flow** — drivers_iowa_tegrauartsercx_spec_uar2, drivers_iowa_tegrauartsercx_spec_uar3, drivers_iowa_tegrauartsercx_spec_uar4, drivers_iowa_switchjoyconrail_spec_nwcp_protocol, drivers_iowa_switchwireless_spec_bth0_patchram_h4 [EXTRACTED 1.00]
- **SwitchIowaDrivers Clean-Room Driver Suite** — drivers_iowa_switchiowadrivers, drivers_iowa_tegrai2cspb_spec_tegrai2cspb, drivers_iowa_switchbattery_spec_switchbattery, drivers_iowa_switchtouchftm4_spec_switchtouchftm4, drivers_iowa_tegrauartsercx_spec_tegrauartsercx, drivers_iowa_switchjoyconrail_spec_switchjoyconrail, drivers_iowa_switchwireless_spec_switchwireless, drivers_iowa_switchaudio_spec_switchaudio [EXTRACTED 1.00]
- **NintendoSwitchPkg ACPI Table Bundle** — edk2_switch_iowa_nintendoswitchpkg_acpitables_acpitables_nintendoswitchacpitables, edk2_switch_iowa_nintendoswitchpkg_acpitables_dbg2_dbg2, edk2_switch_iowa_nintendoswitchpkg_acpitables_facs_facs, edk2_switch_iowa_nintendoswitchpkg_acpitables_fadt_fadt, edk2_switch_iowa_nintendoswitchpkg_acpitables_gtdt_gtdt, edk2_switch_iowa_nintendoswitchpkg_acpitables_madt_madt, edk2_switch_iowa_nintendoswitchpkg_acpitables_pptt_pptt, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_dsdttable [EXTRACTED 1.00]
- **Tegra Quad-Core Cortex-A57 ACPI Topology** — edk2_switch_iowa_nintendoswitchpkg_acpitables_madt_madt, edk2_switch_iowa_nintendoswitchpkg_acpitables_pptt_pptt, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_cpu0, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_cpu1, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_cpu2, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_cpu3 [INFERRED 0.95]
- **USB-C Dual-Controller Visibility Multiplexing** — edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_ubsl, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_xhc0, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_xfw0, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_ehc0 [EXTRACTED 1.00]

## Communities (25 total, 9 thin omitted)

### Community 0 - "WaveRT Audio Miniport Implementation"
Cohesion: 0.06
Nodes (13): CIowaMiniportWaveRT, m_Port, CIowaMiniportWaveRT::NonDelegatingQueryInterface(), CIowaWaveStream, m_BaseXferPeriods, m_BufBytes, m_DmaPa, m_DmaVa (+5 more)

### Community 1 - "AHUB ADMA ALC5639 Registers"
Cohesion: 0.07
Nodes (21): AdmaCalcPeriodBytes(), Alc5639DecodeBe16(), Alc5639EncodeBe16(), SwitchAudio, DriverEntry(), ReadPhys32(), SWAUD_HW, _SWAUD_HW (+13 more)

### Community 2 - "Clean-Room Driver Specifications"
Cohesion: 0.06
Nodes (31): Tegra210b01 AHUB & ADMA Audio Subsystem, Realtek ALC5639 Audio Codec (I2C1 0x1C), \_SB.AUD0 (ACPI\IOWA0C01 / SWOA0C01), SwitchAudio Driver Specification, T210b01 AUDIO/AUDIO_HV 1.8V Pad DPD Release, Windows Battery Class (battc.sys) Mapping, ROHM BM92T36 USB-C PD Controller (I2C1 0x18), TI BQ24193 Charger (I2C1 0x6B) (+23 more)

### Community 3 - "MAX17050 Fuel Gauge Driver"
Cohesion: 0.11
Nodes (21): Max17050MahToMwh(), Max17050RawSocToPercent(), Max17050RawToMah(), Max17050RawToMv(), Max17050RawToTenthsKelvin(), Max17050RawToUa(), SwitchBattery, DriverEntry() (+13 more)

### Community 4 - "Tegra SpbCx I2C Driver"
Cohesion: 0.16
Nodes (19): TegraI2cBuildHeader2(), CopyFromRequestMdl(), CopyToRequestMdl(), DriverEntry(), RegRead(), RegWrite(), TegraI2cBusClear(), TegraI2cEvtD0Entry() (+11 more)

### Community 5 - "Tegra SerCx2 UART Driver"
Cohesion: 0.16
Nodes (22): TegraUartCalcDivisor(), TegraUartCarOffsetFromPhys(), DriverEntry(), TegraUartEvtApplyConfig(), TegraUartEvtControl(), TegraUartEvtD0Entry(), TegraUartEvtD0Exit(), TegraUartEvtDeviceAdd() (+14 more)

### Community 6 - "Joy-Con NWCP Rail Driver"
Cohesion: 0.12
Nodes (15): NwcpBuildPacket(), NwcpCrc8(), NwcpNormalizeAxis(), NwcpUnpackStick12(), DriverEntry(), JcRailEvtD0Entry(), JcRailEvtD0Exit(), JcRailEvtDeviceAdd() (+7 more)

### Community 7 - "EDK2 ACPI Tables & DSDT"
Cohesion: 0.07
Nodes (33): NintendoSwitchAcpiTables (AcpiTables.inf), Dbg2 (Debug Port 2 Table), EFI_ACPI_DBG2_DDI_STRUCT, EFI_ACPI_DEBUG_PORT_2_TABLE, _SB.CPU0, _SB.CPU1, _SB.CPU2, _SB.CPU3 (+25 more)

### Community 8 - "BCM4356 Bluetooth HCI Protocol"
Cohesion: 0.14
Nodes (14): BcmBuildBaudUpdateCmd(), BcmBuildHciCommand(), BcmValidateHcdStream(), BtLoadAndFlashHcd(), BtSendHciCmdSync(), BtSetUartBaud(), DriverEntry(), SwBtEvtChildIoDeviceControl() (+6 more)

### Community 9 - "FTM4 Multitouch HID Driver"
Cohesion: 0.14
Nodes (14): Ftm4DecodeEvent(), DriverEntry(), Ftm4EvtD0Entry(), Ftm4EvtD0Exit(), Ftm4EvtDeviceAdd(), Ftm4EvtIsr(), Ftm4EvtPrepareHardware(), Ftm4EvtReleaseHardware() (+6 more)

### Community 10 - "T210b01 PMIC & Debug Audit"
Cohesion: 0.12
Nodes (18): CTCaer/hekate (bdk/), MAX77620HEWJ PMIC (I2C5 0x3C), MAX77812EWB Multi-Phase Buck (I2C5 0x31/0x33), T210b01 (Iowa / Mariko) SoC, UART-A Debug Serial (0x70006000), DBG2 Table (UART-A 0x70006000), Hardened DSDT (SDM1, SDM4, XHC0, SPB), Mariko XUSB Falcon Firmware Init (UsbPrepare.efi) (+10 more)

### Community 11 - "BCM4356 NetAdapterCx Wi-Fi Driver"
Cohesion: 0.27
Nodes (9): DriverEntry(), SwWifiEvtCreateRxQueue(), SwWifiEvtCreateTxQueue(), SwWifiEvtDeviceAdd(), SwWifiEvtPrepareHardware(), SwWifiEvtQueueCancel(), SwWifiEvtReleaseHardware(), SwWifiEvtRxAdvance() (+1 more)

### Community 12 - "Linux Media Provisioning Script"
Cohesion: 0.44
Nodes (7): check_tools(), die(), log(), part_path(), resolve_wim_path(), prepare_win11_23h2_iowa.sh script, usage()

### Community 14 - "EDK2 Mariko Firmware & BL31"
Cohesion: 0.29
Nodes (4): Fedora 45 Cross-Build Toolchain, steck0714/winx EDK2 Repository, edk2-switch-iowa Firmware Tree, FADT Table (HW-Reduced PSCI SMC)

### Community 15 - "EL2 Timer & Boot Architecture"
Cohesion: 0.40
Nodes (3): DanilKhmyrov/windows-switch Repository, Mariko BPMP DRAM Training Boot Race, GTDT Table (System-Register Generic Timers)

### Community 16 - "Win11 23H2 Porting Strategy"
Cohesion: 0.50
Nodes (3): Bare-Metal Windows 11 23H2 ARM64 on Switch V2 (Iowa), 4GB LPDDR4X & microSD Paging Strategy, 4-Milestone Bare-Metal Porting Roadmap

## Knowledge Gaps
- **58 isolated node(s):** `Ahub`, `AhubLen`, `Adma`, `AdmaLen`, `SpbHandle` (+53 more)
  These have ≤1 connection - possible missing edges or undocumented components. (Counts symbols only; 141 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **9 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `SwitchAudio` connect `AHUB ADMA ALC5639 Registers` to `WaveRT Audio Miniport Implementation`, `Clean-Room Driver Specifications`, `MAX17050 Fuel Gauge Driver`?**
  _High betweenness centrality (0.250) - this node is a cross-community bridge._
- **What connects `Ahub`, `AhubLen`, `Adma` to the rest of the system?**
  _58 weakly-connected nodes found - possible documentation gaps or missing edges._
- **Should `WaveRT Audio Miniport Implementation` be split into smaller, more focused modules?**
  _Cohesion score 0.06019871420222092 - nodes in this community are weakly interconnected._
- **Why does `CIowaWaveStream` connect `WaveRT Audio Miniport Implementation` to `AHUB ADMA ALC5639 Registers`?**
  _High betweenness centrality (0.108) - this node is a cross-community bridge._
- **Should `AHUB ADMA ALC5639 Registers` be split into smaller, more focused modules?**
  _Cohesion score 0.06976744186046512 - nodes in this community are weakly interconnected._
- **Why does `SwitchBattery` connect `MAX17050 Fuel Gauge Driver` to `AHUB ADMA ALC5639 Registers`, `Clean-Room Driver Specifications`, `BCM4356 NetAdapterCx Wi-Fi Driver`?**
  _High betweenness centrality (0.088) - this node is a cross-community bridge._
- **Should `Clean-Room Driver Specifications` be split into smaller, more focused modules?**
  _Cohesion score 0.06312292358803986 - nodes in this community are weakly interconnected._