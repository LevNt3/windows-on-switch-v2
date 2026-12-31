# Graph Report - windows-on-switch-v2  (2026-12-31)

## Corpus Check
- 552 files · ~419,204 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 149 file(s) not represented in the graph (top: .inf 57, (none) 13, .cmd 11)
- WARNING: 149 of 707 files seen (21%) have no supported extractor and are missing from this graph entirely. It may look complete while representing only part of the codebase.

## Summary
- 4869 nodes · 13383 edges · 312 communities (183 shown, 129 thin omitted)
- Extraction: 87% EXTRACTED · 13% INFERRED · 0% AMBIGUOUS · INFERRED: 1757 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `35388344`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- CIowaWaveStream
- SwitchAudio
- SwitchIowaDrivers.sln
- SwitchBattery
- ntddk
- TegraUartSerCx.c
- SwitchJoyConRail.c
- NintendoSwitchAcpiTables (AcpiTables.inf)
- SwitchBtHci.c
- SwitchTouchFtm4.c
- station_data.c
- SwitchWifiNet.c
- prepare_win11_23h2_iowa.sh
- build_drivers_arm64.ps1
- Ehci.c
- BaseMemoryLib.h
- WinbootSpyDxe.c
- prepare_win11_23h2_iowa.ps1
- SdMmc.c
- _SB.SDM3 (SDMMC3 SDIO Wireless Slot)
- Sio.asl Compatibility Entry Point
- uefi
- NTSTATUS
- Pmic.c
- ULONG
- ntddk.h
- test_mock.py
- ClockManagementDxe/clock.c
- LiteTouch/touch-check.c
- Patcher.RunAsync
- performance-check.c
- regmodel.cpp
- control.c
- PVOID
- Updater.cs
- PciEmulation.c
- WifiBt.c
- MouseCursorDxe.c
- VOID
- Rd
- Log
- join.c
- test_drivers.c
- TrayApp
- AutoScreen
- Hoag/power.h
- MainForm
- stdint
- SidebandButtons.c
- memcpy
- Updater
- subprocess
- uefilib
- ClockManagement.c
- Max77620RealTimeClockLib.c
- EfiBlkDeviceOp.c
- WifiMsgbuf.h
- USHORT
- struct
- test_ring.c
- scan.c
- BOOLEAN
- requests.c
- LiteHomeBoot.c
- UsbPowerAudit.c
- test-msgbuf.c
- re
- test_wifi_prepare.c
- make_regression.py
- DllImport
- SwitchFan
- pinmux-common.c
- TouchPanel.c
- MainForm
- windows
- UINT32
- PlatformBm.c
- UINT8
- test_uart_driver.c
- common.sh
- README.md
- GpuHandoffApp.c
- transport.c
- FreePool
- LitePerformanceDxe.c
- UCHAR
- Switch コントロールセンター
- SwitchVisuals.c
- Ftm4Protocol.h
- Tegra8250SerialPortLib.c
- sensor-log.h
- crash-log.c
- SmBiosTableDxe.c
- station_filter.c
- test_bt_driver.c
- PrePiMain
- SwitchBootMenu.c
- test_touch_driver.c
- touch-keys.c
- WifiEscan.h
- test_joycon_driver.c
- WriteBackDataCacheRange
- memset
- console/README.md
- SwAudStartDevice
- TegraI2cPacketTransfer
- PexNvramBuild
- PexEnum
- capabilities.c
- AGENTS.md — Windows 11 ARM64 on Nintendo Switch V2 (`Iowa` / `T210b01`)
- SimpleFbDxe.c
- SwitchBootEntries.c
- Switch Lite HDH-001
- make_cat.py
- blk_desc
- CIowaMiniportWaveRT
- R366GpioSet
- LiteUsbPrepareMain
- Original WinX notes for Nintendo Switch T210 (Erista)
- host_start
- SwitchAudio Driver Specification
- if_type
- Write-Host
- Windows 11 ARM64 on Nintendo Switch V2 (`Iowa` / `T210b01`)
- STDMETHODIMP
- PsCreateSystemThread
- SwitchScreenshot.c
- test-pmic.c
- trace-export.c
- Switch Wi-Fi
- SystemUsage
- Switch コントロールセンター：設計
- test_intx.c
- IowaUsbPrepareClocks
- BOOLEAN
- build-full.sh
- compare.py
- CPU のクロック切り替え：設計（タスクバー常駐）
- rx_metadata.c
- Candidates
- test_usb_clocks.c
- test_dry_run.py
- Copy-ElfImages
- SwitchBoardDetect.h
- WinPE (ARM64) USB テスト計画(テスト用・未検証)
- バッテリー表示：Nintendo Switch のバッテリーのドライバー（battc）
- verify_backups.py
- Contributing to Windows on Switch V2 (`Iowa` / `T210b01`)
- _SWAUD_HW
- NintendoSwitchPkg/README.md
- 前提（調査結果）
- SwitchPatcher（PC で SD の Windows にドライバーを入れる道具）：設計
- 段階1：Tegra210 GPIO コントローラーのドライバー
- TegraUartHw.h
- PexEromParse
- run-build.sh
- main.c
- BatteryInfo
- ドライバーの別リポジトリと OTA 更新：設計
- swifi_phy_rates
- Get-CimInstance
- CPU のクロック切り替え（段階1）：ドライバーと試験用スクリプト
- ファンの自動制御：Nintendo Switch のファン制御ドライバー
- 段階0：自作ドライバーを Switch の Windows で読み込めるようにする
- 段階3：Tegra210 I2C コントローラーのドライバー（SpbCx）
- winx `usually` 修正版 (2026-11-13)
- TegraEhciFix(補助ドライバ)の使い方 ― 手順 A で `USBMODE = 00` だった場合だけ
- winx - licensing and third-party notices
- station_frame.c
- 音声（スピーカー）ドライバ `switchaudio`（試験中）
- Bluetooth：Nintendo Switch の Bluetooth ドライバー
- 電源ボタン：Nintendo Switch の電源ボタンドライバー
- 時計（RTC）：Nintendo Switch の RTC ドライバー
- 明るさセンサーと傾きセンサー：Nintendo Switch のセンサードライバー
- タッチパネル：Nintendo Switch のタッチスクリーンドライバー
- EhciComponentNameGetControllerName
- EhcDumpQh
- i2c_recv_buf_small
- test-pci-layout.c
- CpuClock.ps1
- USB の診断：抜き差しで認識しなくなる原因を調べる
- PE
- T214 PSCI power and BL33 entry patches
- WinX for Nintendo Switch
- SwitchPatcher
- Record
- i2c_recv_buf_small
- 取り込み一覧と使い道（2026-11-13）
- i2c_send_byte
- Build and test
- Bluetooth.ps1
- PowerButton.ps1
- Rtc.ps1
- Windows ARM64 drivers for Nintendo Switch Lite
- test_media_preflight.sh
- check_kit.sh
- LitePerformanceCheck/build.sh
- test-rtc/run.sh
- run-qemu.sh
- SwitchCenter.csproj
- SwitchPatcher.csproj
- hdh001/build-check.sh
- Battery.ps1
- Sensor.ps1
- Stage1-Gpio.ps1
- build-landscape.sh
- test_all.sh
- deep-repo-auditor/SKILL.md
- tegra-t210b01-hardware-reference/SKILL.md
- woa-edk2-acpi-porting/SKILL.md
- Firmware/README.md
- Boot/README.md
- Icosa/README.md
- Aula/README.md
- Platforms/t214/Hoag/README.md
- Iowa/README.md
- Linux/README.md
- Windows/README.md
- Switch/README.md
- Tools/build.sh
- build-efifs-extras.sh
- build-grub.sh
- build-latest.sh
- fbtext/run.sh
- gpu-handoff/run.sh
- gpu-i2c/run.sh
- mousecursor/run.sh
- setup_efifs.sh
- test-fan-trace/run.sh
- hdh001/build-drivers.sh
- Switch-Sd/README-ja.md
- test_joycon_pads.sh
- test_rotated_blt.sh
- test_usb_clocks.sh script

## God Nodes (most connected - your core abstractions)
1. `VOID` - 430 edges
2. `NTSTATUS` - 269 edges
3. `ULONG` - 145 edges
4. `BOOLEAN` - 111 edges
5. `Log()` - 67 edges
6. `UCHAR` - 66 edges
7. `memcpy()` - 65 edges
8. `PVOID` - 62 edges
9. `memset()` - 60 edges
10. `MainForm` - 58 edges

## Surprising Connections (you probably didn't know these)
- `ACPI 6.x, Display & XUSB Handoff` --references--> `HookedStartImage()`  [INFERRED]
  CLAUDE.md → edk2-switch-iowa/NintendoSwitchPkg/Drivers/SimpleFbDxe/SimpleFbDxe.c
- `Packet ownership contract` --references--> `swifi_data_stopped_after_reset()`  [INFERRED]
  edk2-switch-iowa/NintendoSwitchPkg/WindowsDrivers/t214/Hoag/drivers/SwitchWifi/README.md → edk2-switch-iowa/NintendoSwitchPkg/WindowsDrivers/t214/Hoag/drivers/SwitchWifi/core/msgbuf_data.c
- `host_vhf_new()` --calls--> `memset()`  [INFERRED]
  tools/test_joycon_driver.c → edk2-switch-iowa/NintendoSwitchPkg/Tools/LitePerformanceCheck/performance-check.c
- `Windows chip and firmware initialization` --references--> `SwifiChipRuntimeRegisters()`  [INFERRED]
  edk2-switch-iowa/NintendoSwitchPkg/WindowsDrivers/t214/Hoag/drivers/SwitchWifi/README.md → edk2-switch-iowa/NintendoSwitchPkg/WindowsDrivers/t214/Hoag/drivers/SwitchWifi/windows/chip.c
- `Get-OrCreateTestCert()` --calls--> `Write-Host()`  [INFERRED]
  drivers-iowa/build_drivers_arm64.ps1 → tools/test_media_disk.ps1

## Import Cycles
- None detected.

## Hyperedges (group relationships)
- **NintendoSwitchPkg ACPI Table Bundle** — edk2_switch_iowa_nintendoswitchpkg_acpitables_acpitables_nintendoswitchacpitables, edk2_switch_iowa_nintendoswitchpkg_acpitables_dbg2_dbg2, edk2_switch_iowa_nintendoswitchpkg_acpitables_facs_facs, edk2_switch_iowa_nintendoswitchpkg_acpitables_fadt_fadt, edk2_switch_iowa_nintendoswitchpkg_acpitables_gtdt_gtdt, edk2_switch_iowa_nintendoswitchpkg_acpitables_madt_madt, edk2_switch_iowa_nintendoswitchpkg_acpitables_pptt_pptt, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_dsdttable [EXTRACTED 1.00]
- **I2C1 Shared Peripheral Bus (Iowa)** — drivers_iowa_tegrai2cspb_spec_i2c1, drivers_iowa_switchbattery_spec_max17050, drivers_iowa_switchbattery_spec_bq24193, drivers_iowa_switchbattery_spec_bm92t36, drivers_iowa_switchaudio_spec_alc5639 [EXTRACTED 1.00]
- **SwitchIowaDrivers Clean-Room Driver Suite** — drivers_iowa_switchiowadrivers, drivers_iowa_tegrai2cspb_spec_tegrai2cspb, drivers_iowa_switchbattery_spec_switchbattery, drivers_iowa_switchtouchftm4_spec_switchtouchftm4, drivers_iowa_tegrauartsercx_spec_tegrauartsercx, drivers_iowa_switchjoyconrail_spec_switchjoyconrail, drivers_iowa_switchwireless_spec_switchwireless, drivers_iowa_switchaudio_spec_switchaudio [EXTRACTED 1.00]
- **Tegra SerCx2 3 Mbaud Peripheral UART Flow** — drivers_iowa_tegrauartsercx_spec_uar2, drivers_iowa_tegrauartsercx_spec_uar3, drivers_iowa_tegrauartsercx_spec_uar4, drivers_iowa_switchjoyconrail_spec_nwcp_protocol, drivers_iowa_switchwireless_spec_bth0_patchram_h4 [EXTRACTED 1.00]
- **USB-C Dual-Controller Visibility Multiplexing** — edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_ubsl, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_xhc0, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_xfw0, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_ehc0 [EXTRACTED 1.00]
- **Tegra Quad-Core Cortex-A57 ACPI Topology** — edk2_switch_iowa_nintendoswitchpkg_acpitables_madt_madt, edk2_switch_iowa_nintendoswitchpkg_acpitables_pptt_pptt, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_cpu0, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_cpu1, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_cpu2, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_cpu3 [INFERRED 0.95]

## Communities (312 total, 129 thin omitted)

### Community 0 - "CIowaWaveStream"
Cohesion: 0.13
Nodes (10): AdmaCalcPeriodBytes(), CIowaWaveStream, m_BaseXferPeriods, m_BufBytes, m_DmaPa, m_DmaVa, m_Mdl, m_PeriodBytes (+2 more)

### Community 1 - "SwitchAudio"
Cohesion: 0.18
Nodes (5): SwitchAudio, ReadPhys32(), SWAUD_HW, SwAudAddDevice(), SwAudVerifyApeClocks()

### Community 2 - "SwitchIowaDrivers.sln"
Cohesion: 0.10
Nodes (19): \_SB.JCNL (IOWA0A01) & \_SB.JCNR (IOWA0A02) Rail Bindings, Nintendo Wired Control Protocol (NWCP), SwitchJoyConRail Driver Specification, VHF HID Gamepad Translation (0x30 Input Report), STMicroelectronics FTM4 Touch Controller (I2C3 0x49), Iowa 6.2-inch VHF HID Multitouch Descriptor, SwitchTouchFtm4 Driver Specification, \_SB.TCH0 (ACPI\IOWA0501 / SWOA0501) (+11 more)

### Community 3 - "SwitchBattery"
Cohesion: 0.11
Nodes (29): Max17050KnownOrUsual(), Max17050MahToMwh(), Max17050RawSocToPercent(), Max17050RawToMah(), Max17050RawToMv(), Max17050RawToTenthsKelvin(), Max17050RawToUa(), Max17050ReadCapacity() (+21 more)

### Community 4 - "ntddk"
Cohesion: 0.11
Nodes (13): CopyFromRequestMdl(), CopyToRequestMdl(), DriverEntry(), TegraI2cEvtDeviceAdd(), TegraI2cEvtIoRead(), TegraI2cEvtIoSequence(), TegraI2cEvtIoWrite(), TegraI2cEvtPrepareHardware() (+5 more)

### Community 5 - "TegraUartSerCx.c"
Cohesion: 0.19
Nodes (24): CarRd(), CarWr(), DriverEntry(), TegraUartEnableClock(), TegraUartEvtApplyConfig(), TegraUartEvtControl(), TegraUartEvtD0Entry(), TegraUartEvtD0Exit() (+16 more)

### Community 6 - "SwitchJoyConRail.c"
Cohesion: 0.09
Nodes (47): JcCommand(), JcHandshake(), JcRailPower(), NwcpBuildPacket(), NwcpCrc8(), NwcpGetPayload(), NwcpNormalizeAxis(), NwcpUnpackStick12() (+39 more)

### Community 7 - "NintendoSwitchAcpiTables (AcpiTables.inf)"
Cohesion: 0.07
Nodes (33): NintendoSwitchAcpiTables (AcpiTables.inf), Dbg2 (Debug Port 2 Table), EFI_ACPI_DBG2_DDI_STRUCT, EFI_ACPI_DEBUG_PORT_2_TABLE, _SB.CPU0, _SB.CPU1, _SB.CPU2, _SB.CPU3 (+25 more)

### Community 8 - "SwitchBtHci.c"
Cohesion: 0.07
Nodes (38): BcmBuildBaudUpdateCmd(), BcmBuildHciCommand(), BcmH4Feed(), BcmIsCommandOk(), BcmValidateHcdStream(), BtPowerOn(), BtDeliverPacket(), BtLoadAndFlashHcd() (+30 more)

### Community 9 - "SwitchTouchFtm4.c"
Cohesion: 0.18
Nodes (10): DriverEntry(), Ftm4EvtD0Exit(), Ftm4EvtDeviceAdd(), Ftm4EvtPrepareHardware(), Ftm4EvtReleaseHardware(), Ftm4EvtTimer(), Ftm4EvtVhfGetFeature(), Ftm4OpenI2cTarget() (+2 more)

### Community 10 - "station_data.c"
Cohesion: 0.05
Nodes (75): dma_range(), find_slot(), flow_at(), get16(), get32(), put16(), put32(), put_address() (+67 more)

### Community 11 - "SwitchWifiNet.c"
Cohesion: 0.29
Nodes (11): DriverEntry(), SwWifiEvtCreateRxQueue(), SwWifiEvtCreateTxQueue(), SwWifiEvtDeviceAdd(), SwWifiEvtPrepareHardware(), SwWifiEvtQueueNotify(), SwWifiEvtReleaseHardware(), SwWifiEvtRxAdvance() (+3 more)

### Community 12 - "prepare_win11_23h2_iowa.sh"
Cohesion: 0.40
Nodes (8): check_tools(), die(), disk_identity(), log(), part_path(), resolve_wim_path(), prepare_win11_23h2_iowa.sh script, usage()

### Community 14 - "Ehci.c"
Cohesion: 0.07
Nodes (74): EhcAsyncInterruptTransfer(), EhcAsyncIsochronousTransfer(), EhcBulkTransfer(), EhcClearRootHubPortFeature(), EhcControlTransfer(), EhcCreateUsb2Hc(), EhcDriverBindingStart(), EhcDriverBindingStop() (+66 more)

### Community 15 - "BaseMemoryLib.h"
Cohesion: 0.04
Nodes (17): LiteResetInitialize(), FileExists(), OnReadyToBoot(), PatchDsdt(), Scan(), SdAutoEntry(), AddHob(), InitMmu() (+9 more)

### Community 16 - "WinbootSpyDxe.c"
Cohesion: 0.07
Nodes (42): ConsoleSummary(), Event(), FindBlk(), FindFil(), Flush(), HAllocatePages(), HAllocatePool(), HBlkRead() (+34 more)

### Community 17 - "prepare_win11_23h2_iowa.ps1"
Cohesion: 0.20
Nodes (4): Assert-Armv80CompatibleImage(), Clear-Disk(), Get-Disk(), Read-Host()

### Community 18 - "SdMmc.c"
Cohesion: 0.07
Nodes (59): mmc_bread(), mmc_bwrite(), mmc_complete_op_cond(), mmc_go_idle(), mmc_read_blocks(), mmc_read_blocks_once(), mmc_select_hwpart(), mmc_send_if_cond() (+51 more)

### Community 22 - "uefi"
Cohesion: 0.06
Nodes (14): clk_m_get_rate(), tegra_plle_enable(), tegra_pllref_enable(), gpio_config_table(), set_config(), set_direction(), set_level(), timer_get_us() (+6 more)

### Community 23 - "NTSTATUS"
Cohesion: 0.07
Nodes (44): GpioEvtDeviceAdd(), GpioEvtUnload(), GpioPrepare(), SwifiCreateAdapter(), DeviceAdd(), EnterD0(), Online(), Prepare() (+36 more)

### Community 24 - "Pmic.c"
Cohesion: 0.07
Nodes (33): DisableRegulator(), EnableRegulator(), PmicDxeInitialize(), QueryPowerButton(), SetRegulatorVoltage(), get_tmr(), get_tmr_ms(), get_tmr_s() (+25 more)

### Community 25 - "ULONG"
Cohesion: 0.09
Nodes (46): FanTachEdge(), BpRead(), BpWrite(), CoreDisable(), CoreReset(), DelayMs(), ProbeBar(), ReadImage() (+38 more)

### Community 26 - "ntddk.h"
Cohesion: 0.03
Nodes (49): BATTERY_INFORMATION, BATTERY_MINIPORT_INFO_V1_1, BATTERY_SET_INFORMATION_LEVEL, BCLASS_DISABLE_STATUS_NOTIFY_CALLBACK, BCLASS_QUERY_INFORMATION_CALLBACK, BCLASS_QUERY_STATUS_CALLBACK, BCLASS_QUERY_TAG_CALLBACK, BCLASS_SET_INFORMATION_CALLBACK (+41 more)

### Community 27 - "test_mock.py"
Cohesion: 0.08
Nodes (28): basics(), check_backups(), check_kit(), every_call(), firmware(), card(), petest(), refused() (+20 more)

### Community 28 - "ClockManagementDxe/clock.c"
Cohesion: 0.07
Nodes (46): adjust_periph_pll(), clk_get_divider(), clock_adjust_periph_pll_div(), clock_disable(), clock_early_init_done(), clock_enable(), clock_get_periph_parent(), clock_get_periph_rate() (+38 more)

### Community 29 - "LiteTouch/touch-check.c"
Cohesion: 0.06
Nodes (26): LLVM_DLLTOOL, build-check.sh script, build-drivers.sh script, Historical WinPE test, Source and build, Switch Lite HDH-001 touchscreen driver R1, Validation, Windows Home (+18 more)

### Community 30 - "Patcher.RunAsync"
Cohesion: 0.10
Nodes (12): DiskInfo, Esp, LooksLikeSd, Disks, Images, PartInfo, HasWindows, IsEsp (+4 more)

### Community 31 - "performance-check.c"
Cohesion: 0.08
Nodes (28): gpu_3d_pass(), gpu_backend_pass(), gpu_draw_pass(), gpu_gr_pass(), gpu_irq_pass(), gpu_pass(), gpu_pixel_pass(), backlight_io() (+20 more)

### Community 32 - "regmodel.cpp"
Cohesion: 0.06
Nodes (25): main(), fuse_read_hw_type(), get_tmr_us(), hw_get_chip_id(), main(), cur(), dump_trace(), Event (+17 more)

### Community 33 - "control.c"
Cohesion: 0.08
Nodes (34): swifi_control_refill_events(), Device startup, power and radio capabilities, Windows command execution and event workers, CreateWorker(), EventWorker(), MailboxWorker(), ProtocolStatus(), ReportFault() (+26 more)

### Community 34 - "PVOID"
Cohesion: 0.08
Nodes (29): GpioClearActive(), GpioConnectPins(), GpioDisableInterrupt(), GpioDisconnectPins(), GpioEnableInterrupt(), GpioMaskInterrupts(), GpioQueryActive(), GpioQueryEnabled() (+21 more)

### Community 35 - "Updater.cs"
Cohesion: 0.12
Nodes (5): SwitchCenter, SwitchPatcher, Program, ImageEdition, IsArm64

### Community 36 - "PciEmulation.c"
Cohesion: 0.13
Nodes (31): Bm92tCheck(), Bm92tEnableSource(), Bm92tPollTimer(), Bm92tRead16(), Bm92tReapply(), ClkWr(), ConfigController(), ConfigureUSBHost() (+23 more)

### Community 37 - "WifiBt.c"
Cohesion: 0.18
Nodes (37): Ms(), BOOLEAN(), BtName(), BtReport(), BtScan(), CoreDisable(), CoreReset(), EFI_STATUS() (+29 more)

### Community 38 - "MouseCursorDxe.c"
Cohesion: 0.09
Nodes (22): Accel(), CursorDraw(), CursorErase(), GetMouseCursorState(), IsTouchPointerHandle(), MouseCursorEntry(), PollMouse(), RecFind() (+14 more)

### Community 39 - "VOID"
Cohesion: 0.13
Nodes (43): CloseResultLog(), DumpXusb(), DumpXusbPowerState(), DumpXusbUsb2State(), EnterPacketMode(), InstallWinXAudioOutputProtocol(), LoadConfig(), LogText() (+35 more)

### Community 40 - "Rd"
Cohesion: 0.18
Nodes (33): T214PcieLaneDefaults(), T214UphyManagementEnable(), T214UphyPllDefaults(), PadctlUp(), PexIsB01(), PlleEnable(), PlleHwSequence(), UphyCalibrate() (+25 more)

### Community 41 - "Log"
Cohesion: 0.17
Nodes (35): Log(), AcpiFindUbsl(), AcpiRd32(), AcpiRd64(), AcpiSelect(), AcpiSelectArm(), AcpiSelectOnExitBootServices(), BOOLEAN() (+27 more)

### Community 42 - "join.c"
Cohesion: 0.17
Nodes (34): AbortConnect(), Arm(), AssocResult(), BeginLeave(), ChangeKeys(), Connect(), Disassociated(), Down() (+26 more)

### Community 43 - "test_drivers.c"
Cohesion: 0.10
Nodes (37): Alc5639Read(), Alc5639Write(), battery_start(), bluetooth(), BtSetPins(), BtWaitMs(), bus_chip_read(), bus_chip_write() (+29 more)

### Community 44 - "TrayApp"
Cohesion: 0.08
Nodes (3): HistoryChart, TrayApp, AppTitle

### Community 45 - "AutoScreen"
Cohesion: 0.11
Nodes (11): AutoScreen, AutoBrightness, AutoRotate, Last, LastError, RotateReverse, Watching, Display (+3 more)

### Community 46 - "Hoag/power.h"
Cohesion: 0.07
Nodes (12): EristaPciePmicRead(), EristaPcieSupplyObserve(), EristaPcieSupplyRestore(), EristaRestoreAdapter(), WifiPrepareMain(), T214PciePmicRead(), T214PcieSupplyEnable(), T214PcieSupplyRestore() (+4 more)

### Community 47 - "MainForm"
Cohesion: 0.11
Nodes (4): MainForm, AppVersion, Beta, DiagnosticReport

### Community 48 - "stdint"
Cohesion: 0.11
Nodes (3): MicroSecondDelay(), Print(), main()

### Community 49 - "SidebandButtons.c"
Cohesion: 0.10
Nodes (19): FanApplyDuty(), FanDxeInitialize(), FanPower5vOn(), FanPwmClockEnable(), FanPwmClockRunning(), ConfigureVolumeButtonInputs(), KeyboardReadKeyStroke(), KeyboardReset() (+11 more)

### Community 50 - "memcpy"
Cohesion: 0.14
Nodes (27): memcpy(), finish_command(), get16(), get32(), post_buffer(), put16(), put32(), swifi_control_command() (+19 more)

### Community 51 - "Updater"
Cohesion: 0.11
Nodes (10): ManifestDriver, Release, ReleaseClient, SdBoot, DriverRow, DriverStatus, Updater, UpdateRoot (+2 more)

### Community 52 - "subprocess"
Cohesion: 0.11
Nodes (11): main(), b_target(), build_stub(), check_fd(), check_sd(), check_stub(), check_stub_branch(), fail() (+3 more)

### Community 53 - "uefilib"
Cohesion: 0.09
Nodes (13): BaseName(), DefaultExceptionHandler(), DescribeExceptionSyndrome(), DescribeInstructionOrDataAbort(), GetImageName(), ExcDebug(), ExcWrite(), Flush() (+5 more)

### Community 54 - "ClockManagement.c"
Cohesion: 0.13
Nodes (26): ClockManagementDxeInitialize(), EnableClDvfs(), EnableI2c(), EnableUart(), SdMmcClockConfigSource(), SdMmcClockDisable(), SdMmcClockEnable(), SdMmcClockGetParams() (+18 more)

### Community 55 - "Max77620RealTimeClockLib.c"
Cohesion: 0.14
Nodes (24): BcdToBin(), BuildDateEpochSeconds(), CivilFromDays(), DaysFromCivil(), EnsureSynced(), HwReadEpoch(), HwWriteEpoch(), LibGetTime() (+16 more)

### Community 56 - "EfiBlkDeviceOp.c"
Cohesion: 0.11
Nodes (18): BioInstanceContructor(), LitePrepareWindowsDisk(), MMCHSFlushBlocks(), MMCHSReadBlocks(), MMCHSReset(), MMCHSWriteBlocks(), MmcReadInternal(), SdAddIfFat() (+10 more)

### Community 57 - "WifiMsgbuf.h"
Cohesion: 0.19
Nodes (22): main(), verify_release(), MsgIndexRead(), MsgIndexWrite(), MsgInitialize(), MsgIoctl(), MsgLe16(), MsgLoadClm() (+14 more)

### Community 58 - "USHORT"
Cohesion: 0.17
Nodes (21): SwBatReadReg16(), GetBandwidth(), Iovar(), OptionalU32(), QueryInfo(), StringQuery(), SwifiFirmwareCommand(), SwifiFirmwareGetU32() (+13 more)

### Community 59 - "struct"
Cohesion: 0.11
Nodes (17): main(), packages(), problems(), sections(), uefi_writes(), uses_controller(), volume(), volumes() (+9 more)

### Community 60 - "test_ring.c"
Cohesion: 0.11
Nodes (20): swifi_ring_drain(), swifi_ring_init(), swifi_ring_submit(), swifi_ring_submit_batch(), submit(), consume(), device_read(), device_write() (+12 more)

### Community 61 - "scan.c"
Cohesion: 0.15
Nodes (24): AbortLocked(), AddChannel(), ArmTimer(), Begin(), ClearReported(), Discard(), Finish(), ForgetReported() (+16 more)

### Community 62 - "BOOLEAN"
Cohesion: 0.12
Nodes (23): DebugAssert(), DebugAssertEnabled(), DebugClearMemoryEnabled(), DebugCodeEnabled(), DebugPrintEnabled(), DebugPrintLevelEnabled(), BOOLEAN, armed() (+15 more)

### Community 63 - "requests.c"
Cohesion: 0.11
Nodes (17): StationBindingCleanup(), SwifiRouteFirmwareEvent(), CommandWorker(), ConfigureAdapter(), Handle(), RadioStatus(), SendCommand(), SetSoftwareRadio() (+9 more)

### Community 64 - "LiteHomeBoot.c"
Cohesion: 0.10
Nodes (13): GpuHandoffText(), PlatformGpuHandoffBeforeBoot(), BootCheckMode(), BootWindows(), BootWindowsFromMenu(), CaptureWifiOutput(), CheckBootFile(), CheckPowerBeforeWindows() (+5 more)

### Community 65 - "UsbPowerAudit.c"
Cohesion: 0.11
Nodes (21): AuditXusbFirmwareFile(), CaptureR260PadctlGateState(), CaptureR292CarFileSnapshot(), CaptureR293Car(), CaptureR294Usb2(), DumpR260ProtocolPortMap(), PrintR260EndSummary(), R260PadctlStatusText() (+13 more)

### Community 66 - "test-msgbuf.c"
Cohesion: 0.19
Nodes (25): address_at(), BpWr32(), bus_pointer(), complete(), DmaAllocateBuffer(), DmaFreeBuffer(), DmaMap(), DmaUnmap() (+17 more)

### Community 67 - "re"
Cohesion: 0.11
Nodes (15): routine(), patch(), routine(), battery(), installed(), judge(), rail_bytes(), rail_registers() (+7 more)

### Community 68 - "test_wifi_prepare.c"
Cohesion: 0.18
Nodes (24): board(), cell(), check_powered(), chip_reset(), config_of(), FileHandleFlush(), FileHandleWrite(), i2c_init() (+16 more)

### Community 69 - "make_regression.py"
Cohesion: 0.14
Nodes (14): stage(), approved(), main(), build(), check(), extract(), listing(), main() (+6 more)

### Community 70 - "DllImport"
Cohesion: 0.15
Nodes (9): CpuClock, Profile, Default, Experimental, Status, Native, Sensors, Status (+1 more)

### Community 71 - "SwitchFan"
Cohesion: 0.14
Nodes (22): FanCurve(), FanPoll(), FanPwmValue(), FanRpm(), FanSensorSetup(), FanTempValid(), FanUpdate(), SwitchFan (+14 more)

### Community 72 - "pinmux-common.c"
Cohesion: 0.12
Nodes (27): pinmux_clear_tristate_input_clamping(), pinmux_config_drvgrp(), pinmux_config_drvgrp_table(), pinmux_config_mipipadctrlgrp(), pinmux_config_mipipadctrlgrp_table(), pinmux_config_pingrp(), pinmux_config_pingrp_table(), pinmux_mipipadctrl_set_func() (+19 more)

### Community 73 - "TouchPanel.c"
Cohesion: 0.16
Nodes (19): AbsPtrGetState(), AbsPtrReset(), AbsPtrWaitForInput(), MousePtrGetState(), MousePtrReset(), MousePtrWaitForInput(), TouchCmd(), TouchEventCount() (+11 more)

### Community 74 - "MainForm"
Cohesion: 0.11
Nodes (6): Lang, English, InstallForm, Result, MainForm, Program

### Community 75 - "windows"
Cohesion: 0.10
Nodes (11): fan(), main(), main(), property(), report(), summary(), bindVhf(), main() (+3 more)

### Community 76 - "UINT32"
Cohesion: 0.15
Nodes (25): BeginTransfer(), R362UsbStatus(), R363Le32(), R363PrintPdo(), R366FanRpm(), R366GpioBit(), R366PrintFan(), R366StartFan() (+17 more)

### Community 77 - "PlatformBm.c"
Cohesion: 0.11
Nodes (11): AddOutput(), Connect(), FilterAndProcess(), IowaPrepare(), IsPciDisplay(), PlatformBootManagerAfterConsole(), PlatformBootManagerBeforeConsole(), PlatformBootManagerUnableToBoot() (+3 more)

### Community 78 - "UINT8"
Cohesion: 0.18
Nodes (21): IowaBmSet(), IowaBqSet(), IowaPortPower(), IowaPortPowerOn(), IowaPortRails(), IowaPortWait(), R288BeginI2c(), R288LoadI2cConfig() (+13 more)

### Community 79 - "test_uart_driver.c"
Cohesion: 0.19
Nodes (25): host_add(), arrive(), baud(), car(), control(), data(), dpc(), drain() (+17 more)

### Community 80 - "common.sh"
Cohesion: 0.21
Nodes (22): awake(), call(), connected(), failed(), finish(), has_entry(), kill_child(), note() (+14 more)

### Community 81 - "README.md"
Cohesion: 0.09
Nodes (18): 1. What protects the console from heat without this, 2. Three layers, 3. Reading the values, 4. Not known yet, 5. Measured on the console, Clean-Room Specification: `SwitchFan` (fan and temperature for `Iowa`), SwitchWireless Driver Specification, 1. Pins it may use (+10 more)

### Community 82 - "GpuHandoffApp.c"
Cohesion: 0.14
Nodes (15): AppDelay(), AppRead32(), AppWrite32(), HasArgument(), PrintState(), UefiMain(), gh_drain_mc(), gh_is_cold() (+7 more)

### Community 83 - "transport.c"
Cohesion: 0.14
Nodes (18): SwifiAfiInterruptMask(), ServiceInterrupt(), SwifiBarrier(), SwifiDisable(), SwifiDpc(), SwifiEnable(), SwifiIndexRead(), SwifiIsr() (+10 more)

### Community 84 - "FreePool"
Cohesion: 0.10
Nodes (8): CheckMarker(), EFI_STATUS(), PlatformBootManagerAfterConsole(), PlatformWifiPrepareBeforeBoot(), WifiPrepareFilePath(), EndWinPeGptView(), UefiMain(), FreePool()

### Community 85 - "LitePerformanceDxe.c"
Cohesion: 0.13
Nodes (10): LiteEmcRequiredMv(), EFI_STATUS(), EnvNumber(), LitePerformanceInitialize(), PublishEmcChannel(), WaitChannel(), main(), LiteDfllClockMKhz() (+2 more)

### Community 86 - "UCHAR"
Cohesion: 0.15
Nodes (11): SwifiJoinKey(), SwifiJoinReadFrames(), SwifiLeaveFirmware(), NegotiatedPhy(), Apply(), Identify(), KeyMask(), SwifiKeysChange() (+3 more)

### Community 87 - "Switch コントロールセンター"
Cohesion: 0.08
Nodes (24): PC での確認, PC での確認（2026-10-26）, Switch での結果（2026-10-26、ユーザー報告）, Switch での結果（2026-10-27、ユーザー報告）, Switch コントロールセンター, SwitchClock との違い, v0.2.1（2026-10-26）: 使用率とメモリ, v0.3.0（2026-10-26）: 言語の設定 (+16 more)

### Community 88 - "SwitchVisuals.c"
Cohesion: 0.29
Nodes (17): AllocateScreenBuffer(), ConnectRemovableStorage(), ContainsAsciiInsensitive(), CopyScreenRegion(), EFI_STATUS(), LoadBitmap(), LoadBitmapFromRoot(), PresentScreen() (+9 more)

### Community 89 - "Ftm4Protocol.h"
Cohesion: 0.18
Nodes (16): Ftm4AnyActive(), Ftm4ApplyEvent(), Ftm4BuildReport(), Ftm4ChipRestarted(), Ftm4DecodeEvent(), Ftm4EventsLost(), Ftm4LiftDoubtful(), Ftm4LiftReplaced() (+8 more)

### Community 90 - "Tegra8250SerialPortLib.c"
Cohesion: 0.14
Nodes (17): BaseDebugLibSerialPortConstructor(), DebugPrint(), EnableSynchronousSerialPortIO(), SerialPortFlush(), SerialPortGetControl(), SerialPortInitialize(), SerialPortPoll(), SerialPortRead() (+9 more)

### Community 91 - "sensor-log.h"
Cohesion: 0.26
Nodes (18): sensors(), CrashLogText(), SensorFlush(), SensorNow(), SensorThread(), SensorDegrees(), SensorEnd(), SensorNoAnswer() (+10 more)

### Community 92 - "crash-log.c"
Cohesion: 0.15
Nodes (15): PIRP, crash_log(), SensorFlush(), AddLoadedModules(), AddModule(), CrashLogAddress(), CrashLogBytes(), CrashLogHex() (+7 more)

### Community 93 - "SmBiosTableDxe.c"
Cohesion: 0.20
Nodes (15): BIOSInfoUpdateSmbiosType0(), BoardInfoUpdateSmbiosType2(), BootInfoUpdateSmbiosType32(), CacheInfoUpdateSmbiosType7(), CpuDependentAdds(), EnclosureInfoUpdateSmbiosType3(), LogSmbiosData(), MeasureCpuMhz() (+7 more)

### Community 94 - "station_filter.c"
Cohesion: 0.17
Nodes (13): swifi_filter_accepts(), swifi_filter_list(), swifi_filter_wire(), main(), Change(), Program(), Publish(), SetReceiveFilter() (+5 more)

### Community 95 - "test_bt_driver.c"
Cohesion: 0.25
Nodes (21): answer(), ask_now(), boot(), command(), complete(), data_comes_back(), fresh(), host_ioctl() (+13 more)

### Community 96 - "PrePiMain"
Cohesion: 0.11
Nodes (10): ArmPlatformGetBootMode(), ArmPlatformGetPlatformPpiList(), ArmPlatformInitialize(), PrePeiCoreGetMpCoreInfo(), ArchInitialize(), PrimaryMain(), SecondaryMain(), CEntryPoint() (+2 more)

### Community 97 - "SwitchBootMenu.c"
Cohesion: 0.32
Nodes (17): BootManagerMenu(), ClassifyBootOption(), ContainsAsciiNoCase(), CountProtocolHandles(), DrawBootMenu(), DrawDiagnostics(), FormatItemName(), GetConsoleDimensions() (+9 more)

### Community 98 - "test_touch_driver.c"
Cohesion: 0.34
Nodes (20): host_release(), host_resume(), host_sleep(), anything(), chip_event(), chip_reset(), dice(), down() (+12 more)

### Community 99 - "touch-keys.c"
Cohesion: 0.15
Nodes (9): LONG, addService(), isModifier(), keyRect(), paint(), press(), proc(), sendKey() (+1 more)

### Community 100 - "WifiEscan.h"
Cohesion: 0.20
Nodes (14): SwifiDecodeScan(), SwifiEncodeScan(), SwifiEncodeScanAbort(), SwifiScanBe32(), SwifiScanChanspec(), SwifiScanLe16(), SwifiScanLe32(), SwifiScanPrimary() (+6 more)

### Community 101 - "test_joycon_driver.c"
Cohesion: 0.18
Nodes (18): host_poll(), answer(), fresh(), held(), hold(), host_ioctl(), host_read(), host_reg() (+10 more)

### Community 102 - "WriteBackDataCacheRange"
Cohesion: 0.13
Nodes (9): LiteAudioInitialize(), LiteBluetoothInitialize(), R386MaskGpioIrq(), StartAudioOnce(), UsbPowerAuditEntryPoint(), WinXAudioStop(), WinXAudioWritePcm16(), MarkExitBootServices() (+1 more)

### Community 103 - "memset"
Cohesion: 0.23
Nodes (17): memset(), has_suite(), le16(), psk_ccmp(), put32(), swifi_assoc_ies_match(), swifi_ccmp_key(), swifi_join_request() (+9 more)

### Community 104 - "console/README.md"
Cohesion: 0.11
Nodes (17): Next session on the console, Procedure, Results of 31 December 2026, What could come next, What only the owner can approve, Check the backups and read the restore report, If something goes wrong, Move an older copy of these scripts to the later nx-connect (+9 more)

### Community 105 - "SwAudStartDevice"
Cohesion: 0.20
Nodes (12): Alc5639DecodeBe16(), Alc5639EncodeBe16(), Alc5639Silence(), Alc5639SpeakerOn(), Alc5639Read(), Alc5639Write(), SwAudOpenSpb(), SwAudSpeaker() (+4 more)

### Community 106 - "TegraI2cPacketTransfer"
Cohesion: 0.31
Nodes (11): TegraI2cBuildHeader2(), TegraI2cEvtD0Entry(), RegRead(), RegWrite(), TegraI2cBusClear(), TegraI2cFlushFifos(), TegraI2cPacketTransfer(), TegraI2cPushHeader() (+3 more)

### Community 107 - "PexNvramBuild"
Cohesion: 0.18
Nodes (8): expect(), main(), reject(), PexFirmwareRamSize(), PexNvramBuild(), expect(), main(), reject()

### Community 108 - "PexEnum"
Cohesion: 0.24
Nodes (10): WifiProbeMain(), PexAfiErr(), PexBarSize(), PexCfgDump(), PexChip(), PexConsole(), PexEnum(), PexOff() (+2 more)

### Community 109 - "capabilities.c"
Cohesion: 0.20
Nodes (6): AddPhy(), Build(), MakeBand(), SameCapabilities(), SwifiPublishRadioCaps(), SwifiChannelFrequencyMhz()

### Community 110 - "AGENTS.md — Windows 11 ARM64 on Nintendo Switch V2 (`Iowa` / `T210b01`)"
Cohesion: 0.12
Nodes (17): 1. Project Mission & Strict Constraints, 2. Workspace Directory Map & Code Graph, 3. Exact Build, Packaging & Verification Commands, 4. Current Status & Immediate Next Milestones (Handoff State), 5. Consolidated `T210b01` (`Iowa`) Hardware, ACPI & Bring-Up Traps, ACPI 6.x, Display & XUSB Handoff, AGENTS.md — Windows 11 ARM64 on Nintendo Switch V2 (`Iowa` / `T210b01`), Completed & Verified on Linux Host (+9 more)

### Community 111 - "SimpleFbDxe.c"
Cohesion: 0.30
Nodes (10): DisplayBlt(), DisplayBltRotated(), DisplayQueryMode(), DisplaySetMode(), HookedStartImage(), ImageIsUefiShell(), ImageNeedsNativeFramebuffer(), NameEqualsNoCase() (+2 more)

### Community 112 - "SwitchBootEntries.c"
Cohesion: 0.29
Nodes (9): AsciiEqualsNoCase(), AsciiLower(), IsEfiPath(), ParseCategory(), ReadManifestFromVolume(), TrimField(), TryAddManifestLine(), WinxBootEntriesFree() (+1 more)

### Community 113 - "Switch Lite HDH-001"
Cohesion: 0.12
Nodes (17): Audio 1.0.0.8 follow-up, Audio integration and display rollback, Backlight, audio pads and paging follow-up, Bluetooth preparation, Built-in gamepad and motion, Charge termination, Compile the Lite driver set, EMC failure and fan-floor correction (+9 more)

### Community 114 - "make_cat.py"
Cohesion: 0.33
Nodes (12): build_drivers_linux.sh script, SOURCE_DATE_EPOCH, attribute(), catalog(), hashed_bytes(), member(), name_value(), octets() (+4 more)

### Community 115 - "blk_desc"
Cohesion: 0.12
Nodes (16): blk_desc, blksz, devnum, hwpart, if_type, lba, log2blksz, lun (+8 more)

### Community 117 - "R366GpioSet"
Cohesion: 0.27
Nodes (12): LiteAudioPreparePads(), R366GpioSet(), R393AudioProbe(), R393CodecRead16(), R395AudioTone(), R395CodecSetup(), R395CodecUpdate(), R395CodecWrite() (+4 more)

### Community 118 - "LiteUsbPrepareMain"
Cohesion: 0.25
Nodes (7): LiteReadXusb(), LiteUsbClocks(), LiteUsbPads(), LiteUsbPlls(), LiteUsbPrepareMain(), LiteUsbWait(), RunR249FalconStart()

### Community 119 - "Original WinX notes for Nintendo Switch T210 (Erista)"
Cohesion: 0.13
Nodes (15): Bluetooth / Wi-Fi bring-up experiment: `SWITCH_WIFIBT` (DRAFT, UNTESTED), Build (Linux, GCC5, `aarch64-linux-gnu-`), Credits (Windows-for-Switch stack), hekate setup, Integrated full build, Known caveats, License, One ROM for Windows 10 and Windows 11 (`-D SWITCH_ACPI_SD_AUTO=1`) (+7 more)

### Community 120 - "host_start"
Cohesion: 0.38
Nodes (14): BATTERY_QUERY_INFORMATION_LEVEL, BATTERY_STATUS, host_start(), broken_reads(), capacities(), faults(), fresh(), main() (+6 more)

### Community 121 - "SwitchAudio Driver Specification"
Cohesion: 0.20
Nodes (11): Tegra210b01 AHUB & ADMA Audio Subsystem, Realtek ALC5639 Audio Codec (I2C1 0x1C), \_SB.AUD0 (ACPI\IOWA0C01 / SWOA0C01), SwitchAudio Driver Specification, T210b01 AUDIO/AUDIO_HV 1.8V Pad DPD Release, Windows Battery Class (battc.sys) Mapping, ROHM BM92T36 USB-C PD Controller (I2C1 0x18), TI BQ24193 Charger (I2C1 0x6B) (+3 more)

### Community 122 - "if_type"
Cohesion: 0.14
Nodes (14): if_type, IF_TYPE_ATAPI, IF_TYPE_COUNT, IF_TYPE_DOC, IF_TYPE_HOST, IF_TYPE_IDE, IF_TYPE_MMC, IF_TYPE_NVME (+6 more)

### Community 123 - "Write-Host"
Cohesion: 0.22
Nodes (8): Log(), Show-Status(), Log(), Show-Status(), Log(), Show-Status(), Log(), Write-Host()

### Community 124 - "Windows 11 ARM64 on Nintendo Switch V2 (`Iowa` / `T210b01`)"
Cohesion: 0.14
Nodes (14): 1. Firmware (`bl31.bin`, `bl33.bin`, `UsbPrepare.efi`) on Linux, 1. Provision Windows 11 23H2 ARM64 Media, 2. Drivers on Windows (Visual Studio 2022 + Windows 11 WDK ARM64), 2. Stage SD Card Files for `hekate`, Building from Source, Contributing, Current Status, Deploying & Booting (+6 more)

### Community 126 - "PsCreateSystemThread"
Cohesion: 0.23
Nodes (10): DriverEntry(), DriverEntry(), DriverEntry(), FixThread(), Rd32(), Wr32(), DriverEntry(), PsCreateSystemThread() (+2 more)

### Community 127 - "SwitchScreenshot.c"
Cohesion: 0.42
Nodes (7): CaptureOnVolume(), EFI_STATUS(), OpenOrCreateDirectory(), PutLe16(), PutLe32(), WinxCaptureBootMenuScreenshot(), WriteBitmap()

### Community 128 - "test-pmic.c"
Cohesion: 0.27
Nodes (10): bus_lines(), master_lines(), wire_falling(), wire_reg_read(), wire_reg_write(), check_reset(), main(), mmio_read_32() (+2 more)

### Community 129 - "trace-export.c"
Cohesion: 0.22
Nodes (7): append(), event(), flush(), read_trace(), start(), WCHAR, host_match()

### Community 130 - "Switch Wi-Fi"
Cohesion: 0.15
Nodes (13): Association and keys, Board preparation and resource binding, Implementation and earlier bring-up, On-device status, Packet ownership contract, Receive filters, Receive metadata and link measurements, Shared firmware session (+5 more)

### Community 131 - "SystemUsage"
Cohesion: 0.26
Nodes (7): SystemUsage, MemoryStatus, MemoryTotalMb, MemoryUsedMb, PerCore, ProcessorTimes, Total

### Community 132 - "Switch コントロールセンター：設計"
Cohesion: 0.17
Nodes (11): 1. 概要, 2. パフォーマンス, 3. 画面, Switch コントロールセンター：設計, あとの段階で足すタブ, ソースの置き場所, データの取り方, 技術の選択 (+3 more)

### Community 133 - "test_intx.c"
Cohesion: 0.23
Nodes (4): swifi_select_intx(), update(), main(), reset()

### Community 134 - "IowaUsbPrepareClocks"
Cohesion: 0.47
Nodes (7): IowaPmicRead(), IowaUsbCheckClocks(), IowaUsbPrepareClocks(), IowaUsbSupply(), UINT32(), VOID(), main()

### Community 135 - "BOOLEAN"
Cohesion: 0.29
Nodes (5): XusbEnableSsPort0(), BOOLEAN(), SsPlleHwSeq(), SsPortOn(), StepSs()

### Community 136 - "build-full.sh"
Cohesion: 0.18
Nodes (8): GCC5_AARCH64_PREFIX, PACKAGES_PATH, build-full.sh script, WORKSPACE, GCC5_AARCH64_PREFIX, PACKAGES_PATH, build-woa.sh script, WORKSPACE

### Community 137 - "compare.py"
Cohesion: 0.31
Nodes (7): check(), effective(), fan_args_duty(), fmt(), main(), run(), scenario()

### Community 138 - "CPU のクロック切り替え：設計（タスクバー常駐）"
Cohesion: 0.18
Nodes (10): 1. UEFI R375: DSDT にデバイス CPUC を追加, 2. ドライバー `switchcpu.sys`（KMDF）, 3. 常駐アプリ `SwitchClock.exe`, CPU のクロック切り替え：設計（タスクバー常駐）, プロファイル案, 今の状態（事実）, 安全策, 構成 (+2 more)

### Community 139 - "rx_metadata.c"
Cohesion: 0.29
Nodes (8): le16(), le32(), swifi_parse_rx_metadata(), swifi_signal_quality(), swifi_station_rates(), main(), test_peer_rates(), test_sideband()

### Community 140 - "Candidates"
Cohesion: 0.22
Nodes (5): AuthMask(), Candidates(), Listed(), MatchDesiredSsid(), VendorBlob()

### Community 141 - "test_usb_clocks.c"
Cohesion: 0.29
Nodes (6): delay(), i2c_recv_buf_small(), i2c_send_byte(), Print(), read_reg(), write_reg()

### Community 142 - "test_dry_run.py"
Cohesion: 0.29
Nodes (7): dry_run(), hive(), fill(), library(), load(), make_wim(), run()

### Community 143 - "Copy-ElfImages"
Cohesion: 0.29
Nodes (3): Copy-ElfImages(), Get-GnuAarch64CrossCollectionPath(), Test-GnuAarch64CrossCollectionVersionRequirements()

### Community 144 - "SwitchBoardDetect.h"
Cohesion: 0.31
Nodes (5): VOID(), WinxSwitchBoardName(), WinxSwitchBuildHasPinnedBoard(), WinxSwitchBuildMatchesBoard(), WinxSwitchIsT210B01()

### Community 145 - "WinPE (ARM64) USB テスト計画(テスト用・未検証)"
Cohesion: 0.20
Nodes (9): WinPE (ARM64) USB テスト計画(テスト用・未検証), このキットの中身, どちらの案を先に試すか, 事前準備, 手順 A: UEFI で、リセット後のホストモードを確認する(約10分), 手順 B: WinPE で確認する, 手順 C(補助): 手順 A が `00` だった場合, 注意 (+1 more)

### Community 146 - "バッテリー表示：Nintendo Switch のバッテリーのドライバー（battc）"
Cohesion: 0.20
Nodes (9): v3（1.0.0.3）: AC の抜き差しが反映されるようになった, v4（1.0.0.4、2026-10-26）: USB-C の抜き差しへの対応, もし起動しなくなったら, ドライバーの作り（v1）, バッテリー表示：Nintendo Switch のバッテリーのドライバー（battc）, 中身, 手順, 結果（2026-10-25）: バッテリー表示は完了 (+1 more)

### Community 147 - "verify_backups.py"
Cohesion: 0.29
Nodes (5): candidates(), check(), known_good(), main(), sha256()

### Community 148 - "Contributing to Windows on Switch V2 (`Iowa` / `T210b01`)"
Cohesion: 0.22
Nodes (9): Contributing to Windows on Switch V2 (`Iowa` / `T210b01`), Drivers (`drivers-iowa/`), Firmware & ACPI (`edk2-switch-iowa/`), Hard Technical Rules, High-Priority Areas, Licensing, Provisioning Scripts (`tools/`), Pull Request Guidelines (+1 more)

### Community 149 - "_SWAUD_HW"
Cohesion: 0.22
Nodes (8): _SWAUD_HW, Adma, AdmaLen, Ahub, AhubLen, ClocksReady, Lock, SpbId

### Community 151 - "前提（調査結果）"
Cohesion: 0.22
Nodes (8): GPIO コントローラー, I2C コントローラー（6 本）, Windows ドライバー：GPIO・ボタン・I2C の設計と進め方（2026-10-24）, ビルド環境（この PC）, ボタン（L4T の `running-decompiled.dts` の `gpio-keys`。どれもアクティブ Low）, 前提（調査結果）, 注意, 進め方（段階）

### Community 152 - "SwitchPatcher（PC で SD の Windows にドライバーを入れる道具）：設計"
Cohesion: 0.22
Nodes (8): SwitchPatcher（PC で SD の Windows にドライバーを入れる道具）：設計, Windows を入れる中身, まだやらないこと, パッチの中身, 作り, 前提（今の SD の作り）, 安全のための決まり, 目的

### Community 153 - "段階1：Tegra210 GPIO コントローラーのドライバー"
Cohesion: 0.22
Nodes (8): v4（1.0.0.4、2026-10-29）: 診断用のタイマーを外した, まだ確認できないこと, ドライバーの作り, 中身, 手順, 段階1：Tegra210 GPIO コントローラーのドライバー, 結果（2026-10-25）: 段階1は完了, 結果の見方

### Community 154 - "TegraUartHw.h"
Cohesion: 0.43
Nodes (4): TegraUartCalcDivisor(), TegraUartCarFromPhys(), TegraUartClockSource(), uart()

### Community 155 - "PexEromParse"
Cohesion: 0.25
Nodes (3): main(), PexEromParse(), main()

### Community 156 - "run-build.sh"
Cohesion: 0.46
Nodes (7): DevelopmentBuild(), FixPermission(), HelpMsg(), SetupEnv(), SetWorkspace(), run-build.sh script, SourceEnv()

### Community 157 - "main.c"
Cohesion: 0.61
Nodes (6): main_(), putc_(), puti(), puts_(), putu(), sp()

### Community 158 - "BatteryInfo"
Cohesion: 0.25
Nodes (6): BatteryInfo, PowerText, UsbcText, DriverTrace, FanInfo, Percent

### Community 159 - "ドライバーの別リポジトリと OTA 更新：設計"
Cohesion: 0.25
Nodes (7): 1. 別リポジトリ, 2. 配布の形（GitHub Releases）, 3. OTA（コントロールセンターの「ドライバー」タブ）, 4. 段階, ドライバーの別リポジトリと OTA 更新：設計, 決めてほしいこと, 目的

### Community 160 - "swifi_phy_rates"
Cohesion: 0.36
Nodes (4): add_rate(), swifi_phy_rates(), directions(), main()

### Community 161 - "Get-CimInstance"
Cohesion: 0.43
Nodes (6): Log(), Show-Status(), Get-TouchDevice(), Log(), Show-Status(), Get-CimInstance()

### Community 162 - "CPU のクロック切り替え（段階1）：ドライバーと試験用スクリプト"
Cohesion: 0.25
Nodes (7): CPU のクロック切り替え（段階1）：ドライバーと試験用スクリプト, もし固まったら, プロファイル, 中身, 安全策, 手順, 結果

### Community 163 - "ファンの自動制御：Nintendo Switch のファン制御ドライバー"
Cohesion: 0.25
Nodes (7): v2（1.0.0.2）: 画面の明るさ, もし起動しなくなったら, ドライバーの作り, ファンの自動制御：Nintendo Switch のファン制御ドライバー, 中身, 手順, 結果（2026-10-25、ユーザー報告）

### Community 164 - "段階0：自作ドライバーを Switch の Windows で読み込めるようにする"
Cohesion: 0.25
Nodes (6): Switch 側の手順, うまくいかないとき, この PC 側（済み）, 段階0：自作ドライバーを Switch の Windows で読み込めるようにする, 結果（2026-10-24）: 段階0は完了, _guard_check_icall()

### Community 165 - "段階3：Tegra210 I2C コントローラーのドライバー（SpbCx）"
Cohesion: 0.25
Nodes (7): v4（1.0.0.4、2026-10-29）: 診断用のタイマーを外した, もし起動しなくなったら, ドライバーの作り（v1）, 中身, 手順, 段階3：Tegra210 I2C コントローラーのドライバー（SpbCx）, 結果（2026-10-25）: 段階3は完了

### Community 166 - "winx `usually` 修正版 (2026-11-13)"
Cohesion: 0.29
Nodes (6): Lite (t214/Hoag) 追加更新 — ruje0504-2/Windows-for-Switch-Drivers `hdh001-winarm-bounded-write` (6cd7305, 2026-11-12) より, winx `usually` 修正版 (2026-11-13), ファームウェア分離（bl33.bin と NVIDIA XUSB ファームを別ファイルで扱う）, 注意, 追加・更新 (WindowsDrivers/t210/Icosa), 追加取り込み（機種を問わず使えるもの）— 詳細は INTEGRATION-MAP-ja.md

### Community 167 - "TegraEhciFix(補助ドライバ)の使い方 ― 手順 A で `USBMODE = 00` だった場合だけ"
Cohesion: 0.29
Nodes (6): TegraEhciFix(補助ドライバ)の使い方 ― 手順 A で `USBMODE = 00` だった場合だけ, WinPE への入れ方, ビルド(Windows PC), 何をするか, 動作, 注意

### Community 168 - "winx - licensing and third-party notices"
Cohesion: 0.29
Nodes (7): 1. Effective license of winx, 2. Components, 3. Things that are NOT in this repository, 4. If you distribute `bl33.bin`, 5. Names and trademarks, 6. Copyright, winx - licensing and third-party notices

### Community 169 - "station_frame.c"
Cohesion: 0.52
Nodes (6): special_type(), swifi_clear_eapol(), swifi_ether_eapol(), swifi_station_rx(), swifi_station_tx(), main()

### Community 170 - "音声（スピーカー）ドライバ `switchaudio`（試験中）"
Cohesion: 0.29
Nodes (6): しくみ（段階 1）, まだできていないこと, ヘッドホン（1.0.0.7 以降、UEFI R403 以降）, 入れ方, 必要なもの, 音声（スピーカー）ドライバ `switchaudio`（試験中）

### Community 171 - "Bluetooth：Nintendo Switch の Bluetooth ドライバー"
Cohesion: 0.29
Nodes (6): Bluetooth：Nintendo Switch の Bluetooth ドライバー, ドライバーの作り, 中身, 手順, 第3段：ファームウェアと 3 Mbps（1.0.0.9 以降、UEFI R390 でよい）, 起動が止まったとき（1.0.0.5 以降）

### Community 172 - "電源ボタン：Nintendo Switch の電源ボタンドライバー"
Cohesion: 0.29
Nodes (6): ほかの動作にしたいとき, ドライバーの作り, 中身, 手順, 結果（2026-10-25、ユーザー報告）, 電源ボタン：Nintendo Switch の電源ボタンドライバー

### Community 173 - "時計（RTC）：Nintendo Switch の RTC ドライバー"
Cohesion: 0.29
Nodes (6): 中身, 仕組み, 手順, 時計（RTC）：Nintendo Switch の RTC ドライバー, 結果（2026-10-26）, 結果を共有してほしいこと

### Community 174 - "明るさセンサーと傾きセンサー：Nintendo Switch のセンサードライバー"
Cohesion: 0.29
Nodes (6): ドライバーの作り, 中身, 手順, 明るさの自動調整, 明るさセンサーと傾きセンサー：Nintendo Switch のセンサードライバー, 画面の自動回転

### Community 175 - "タッチパネル：Nintendo Switch のタッチスクリーンドライバー"
Cohesion: 0.29
Nodes (6): うまくいかないとき, タッチパネル：Nintendo Switch のタッチスクリーンドライバー, ドライバーの作り, 中身, 手順, 結果（2026-10-25、ユーザー報告）

### Community 178 - "EhcDumpQh"
Cohesion: 0.80
Nodes (4): EhcDumpBuf(), EhcDumpQh(), EhcDumpQtd(), EhcDumpStatus()

### Community 179 - "i2c_recv_buf_small"
Cohesion: 0.40
Nodes (6): R364PllxKhz(), R364RaiseCpuClock(), R364ReadCpuVout(), R364SetCpuVout(), R364VoutMv(), i2c_recv_buf_small()

### Community 181 - "CpuClock.ps1"
Cohesion: 0.73
Nodes (5): Log(), Run-Bench(), Show-Clock(), Show-Profiles(), Show-Status()

### Community 182 - "USB の診断：抜き差しで認識しなくなる原因を調べる"
Cohesion: 0.33
Nodes (5): USB の診断：抜き差しで認識しなくなる原因を調べる, 中身, 何を読むか（書き込みは一切しない）, 手順, 見るところ

### Community 184 - "T214 PSCI power and BL33 entry patches"
Cohesion: 0.40
Nodes (4): BL33 entry state, Build, T214 PSCI power and BL33 entry patches, Validation and deployment state

### Community 185 - "WinX for Nintendo Switch"
Cohesion: 0.40
Nodes (5): Building and installing, Credits, Storage profiles, Switch Lite hardware status, WinX for Nintendo Switch

### Community 186 - "SwitchPatcher"
Cohesion: 0.40
Nodes (4): SwitchPatcher, 使い方, 入れるもの, 試したこと

### Community 189 - "取り込み一覧と使い道（2026-11-13）"
Cohesion: 0.50
Nodes (3): 入れなかったもの, 取り込み一覧と使い道（2026-11-13）, 次にやるとよいこと（未実施）

### Community 191 - "Build and test"
Cohesion: 0.50
Nodes (4): ACPI interrupt fixture (0.5.0.0), ARM64 Windows load regression, Build and test, Station adapter startup on HDH-001

### Community 193 - "PowerButton.ps1"
Cohesion: 1.00
Nodes (3): Log(), Show-Action(), Show-Status()

### Community 194 - "Rtc.ps1"
Cohesion: 0.83
Nodes (3): FromBcd(), Log(), Show-Status()

### Community 195 - "Windows ARM64 drivers for Nintendo Switch Lite"
Cohesion: 0.50
Nodes (4): Building and installing, Drivers on hardware, Upstream, Windows ARM64 drivers for Nintendo Switch Lite

### Community 196 - "test_media_preflight.sh"
Cohesion: 0.83
Nodes (3): check_disk(), check_image(), test_media_preflight.sh script

### Community 197 - "check_kit.sh"
Cohesion: 1.00
Nodes (3): code(), has(), check_kit.sh script

## Knowledge Gaps
- **116 isolated node(s):** `m_BaseXferPeriods`, `m_BufBytes`, `m_DmaPa`, `m_DmaVa`, `m_Mdl` (+111 more)
  These have ≤1 connection - possible missing edges or undocumented components. (Counts symbols only; 1251 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **129 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `VOID` connect `VOID` to `SwitchAudio`, `SwitchBattery`, `ntddk`, `TegraUartSerCx.c`, `SwitchJoyConRail.c`, `BOOLEAN`, `SwitchBtHci.c`, `SwitchTouchFtm4.c`, `station_data.c`, `SwitchWifiNet.c`, `Ehci.c`, `BaseMemoryLib.h`, `WinbootSpyDxe.c`, `SdMmc.c`, `uefi`, `NTSTATUS`, `Pmic.c`, `ULONG`, `ntddk.h`, `ClockManagementDxe/clock.c`, `control.c`, `PVOID`, `PciEmulation.c`, `MouseCursorDxe.c`, `Rd`, `join.c`, `Hoag/power.h`, `SidebandButtons.c`, `EhcDumpQh`, `i2c_recv_buf_small`, `uefilib`, `ClockManagement.c`, `Max77620RealTimeClockLib.c`, `WifiMsgbuf.h`, `USHORT`, `scan.c`, `BOOLEAN`, `requests.c`, `LiteHomeBoot.c`, `UsbPowerAudit.c`, `test-msgbuf.c`, `test_wifi_prepare.c`, `SwitchFan`, `TouchPanel.c`, `UINT32`, `PlatformBm.c`, `UINT8`, `GpuHandoffApp.c`, `transport.c`, `FreePool`, `LitePerformanceDxe.c`, `SwitchVisuals.c`, `Ftm4Protocol.h`, `Tegra8250SerialPortLib.c`, `sensor-log.h`, `crash-log.c`, `SmBiosTableDxe.c`, `station_filter.c`, `PrePiMain`, `SwitchBootMenu.c`, `WriteBackDataCacheRange`, `TegraI2cPacketTransfer`, `PexEnum`, `SwitchBootEntries.c`, `R366GpioSet`, `LiteUsbPrepareMain`, `PsCreateSystemThread`?**
  _High betweenness centrality (0.281) - this node is a cross-community bridge._
- **What connects `m_BaseXferPeriods`, `m_BufBytes`, `m_DmaPa` to the rest of the system?**
  _116 weakly-connected nodes found - possible documentation gaps or missing edges._
- **Should `CIowaWaveStream` be split into smaller, more focused modules?**
  _Cohesion score 0.12631578947368421 - nodes in this community are weakly interconnected._
- **Why does `NTSTATUS` connect `NTSTATUS` to `SwitchAudio`, `SwitchBattery`, `ntddk`, `TegraUartSerCx.c`, `SwitchJoyConRail.c`, `SwitchBtHci.c`, `SwitchTouchFtm4.c`, `station_data.c`, `SwitchWifiNet.c`, `Candidates`, `ULONG`, `ntddk.h`, `control.c`, `PVOID`, `join.c`, `.NewStream`, `USHORT`, `scan.c`, `requests.c`, `SwitchFan`, `test_uart_driver.c`, `transport.c`, `UCHAR`, `Ftm4Protocol.h`, `crash-log.c`, `station_filter.c`, `test_bt_driver.c`, `test_touch_driver.c`, `test_joycon_driver.c`, `memset`, `SwAudStartDevice`, `TegraI2cPacketTransfer`, `capabilities.c`, `host_start`, `PsCreateSystemThread`?**
  _High betweenness centrality (0.088) - this node is a cross-community bridge._
- **Should `SwitchIowaDrivers.sln` be split into smaller, more focused modules?**
  _Cohesion score 0.09686609686609686 - nodes in this community are weakly interconnected._
- **Why does `memset()` connect `memset` to `test-pmic.c`, `test_intx.c`, `station_data.c`, `performance-check.c`, `PVOID`, `station_frame.c`, `test_drivers.c`, `Hoag/power.h`, `memcpy`, `test_ring.c`, `BOOLEAN`, `test-msgbuf.c`, `test_uart_driver.c`, `GpuHandoffApp.c`, `sensor-log.h`, `test_bt_driver.c`, `test_touch_driver.c`, `WifiEscan.h`, `test_joycon_driver.c`, `PexNvramBuild`, `host_start`?**
  _High betweenness centrality (0.076) - this node is a cross-community bridge._
- **Should `SwitchBattery` be split into smaller, more focused modules?**
  _Cohesion score 0.10631229235880399 - nodes in this community are weakly interconnected._