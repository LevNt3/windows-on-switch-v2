# Graph Report - windows-on-switch-v2  (2027-01-01)

## Corpus Check
- 567 files · ~432,297 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 152 file(s) not represented in the graph (top: .inf 57, .cmd 14, (none) 13)
- WARNING: 152 of 725 files seen (21%) have no supported extractor and are missing from this graph entirely. It may look complete while representing only part of the codebase.

## Summary
- 5055 nodes · 13765 edges · 343 communities (187 shown, 156 thin omitted)
- Extraction: 87% EXTRACTED · 13% INFERRED · 0% AMBIGUOUS · INFERRED: 1805 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `e1a65d62`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- CIowaWaveStream
- msgbuf_data.c
- SwitchIowaDrivers.sln
- SwitchBattery
- SwitchTouchFtm4.c
- TegraUartSerCx.c
- SwitchJoyConRail.c
- NintendoSwitchAcpiTables (AcpiTables.inf)
- SwitchBtHci.c
- TouchPanel.c
- station_data.c
- station_data.h
- prepare_win11_23h2_iowa.sh
- build_drivers_arm64.ps1
- Ehci.c
- BaseMemoryLib.h
- WinbootSpyDxe.c
- prepare_win11_23h2_iowa.ps1
- SdMmc.c
- _SB.SDM3 (SDMMC3 SDIO Wireless Slot)
- Sio.asl Compatibility Entry Point
- LiteResetInitialize
- NTSTATUS
- Max77620RealTimeClockLib.c
- ULONG
- ntddk.h
- test_mock.py
- pidxe
- LiteTouch/touch-check.c
- Patcher.RunAsync
- performance-check.c
- regmodel.cpp
- control.c
- PVOID
- Updater.cs
- PciEmulation.c
- WifiBt.c
- Max7762xPmicLib.c
- test_buttons.c
- Rd
- Log
- join.c
- test_drivers.c
- TrayApp
- AutoScreen
- Hoag/power.h
- MainForm
- stdio
- SidebandButtons.c
- memcpy
- Updater
- subprocess
- PVOID
- ClockManagement.c
- JoyConNwcp.h
- EfiBlkDeviceOp.c
- WifiMsgbuf.h
- USHORT
- struct
- test_ring.c
- scan.c
- BOOLEAN
- TegraI2cSpb.c
- LiteHomeBoot.c
- test_usb_drives.c
- re
- test_wifi_prepare.c
- subprocess
- DllImport
- SwitchFan
- pinmux-common.c
- TouchPanel.c
- MainForm
- windows
- UINT32
- FreePool
- HANDLE
- test_uart_driver.c
- common.sh
- README.md
- GpuHandoffApp.c
- WdfObjectDelete
- ParentDisk
- LitePerformanceDxe.c
- UCHAR
- Switch コントロールセンター
- SwitchVisuals.c
- SsPortOn
- Tegra8250SerialPortLib.c
- sensor-log.h
- PollMouse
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
- memcpy
- console/README.md
- SwAudStartDevice
- TegraI2cPacketTransfer
- PexNvramBuild
- Log
- SimpleFbDxe.c
- AGENTS.md — Windows 11 ARM64 on Nintendo Switch V2 (`Iowa` / `T210b01`)
- CONST
- SwitchBootEntries.c
- Switch Lite HDH-001
- make_cat.py
- blk_desc
- CIowaMiniportWaveRT
- VOID
- LiteUsbPrepareMain
- Original WinX notes for Nintendo Switch T210 (Erista)
- host_start
- SwitchAudio Driver Specification
- if_type
- Write-Host
- Windows 11 ARM64 on Nintendo Switch V2 (`Iowa` / `T210b01`)
- Switch Wi-Fi
- PsCreateSystemThread
- SwitchScreenshot.c
- test-pmic.c
- trace-export.c
- GpuHandoffApp.c
- SystemUsage
- Switch コントロールセンター：設計
- test_intx.c
- OnReadyToBoot
- EhcDumpQh
- build-full.sh
- compare.py
- CPU のクロック切り替え：設計（タスクバー常駐）
- rx_metadata.c
- CreateQueue
- test_usb_clocks.c
- test_dry_run.py
- Copy-ElfImages
- SwitchBoardDetect.h
- WinPE (ARM64) USB テスト計画(テスト用・未検証)
- バッテリー表示：Nintendo Switch のバッテリーのドライバー（battc）
- verify_backups.py
- Contributing to Windows on Switch V2 (`Iowa` / `T210b01`)
- The way to an installed Windows
- NintendoSwitchPkg/README.md
- 前提（調査結果）
- SwitchPatcher（PC で SD の Windows にドライバーを入れる道具）：設計
- 段階1：Tegra210 GPIO コントローラーのドライバー
- IowaUsbPrepareClocks
- DefaultExceptionHandler
- run-build.sh
- _SWAUD_HW
- GhWrite32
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
- swifi_filter_list
- 音声（スピーカー）ドライバ `switchaudio`（試験中）
- Bluetooth：Nintendo Switch の Bluetooth ドライバー
- 電源ボタン：Nintendo Switch の電源ボタンドライバー
- 時計（RTC）：Nintendo Switch の RTC ドライバー
- 明るさセンサーと傾きセンサー：Nintendo Switch のセンサードライバー
- タッチパネル：Nintendo Switch のタッチスクリーンドライバー
- Clean-Room Specification: `SwitchFan` (fan and temperature for `Iowa`)
- EhciComponentNameGetControllerName
- Clean-Room Specification: `TegraGpio` (`GpioClx` driver for the `T210b01` GPIO controller)
- PexEromParse
- LiteEmcRequiredMv
- CpuClock.ps1
- USB の診断：抜き差しで認識しなくなる原因を調べる
- PE
- T214 PSCI power and BL33 entry patches
- WinX for Nintendo Switch
- SwitchPatcher
- test-pci-layout.c
- test-power.c
- 取り込み一覧と使い道（2026-11-13）
- ntddk
- Bluetooth.ps1
- PowerButton.ps1
- Rtc.ps1
- Windows ARM64 drivers for Nintendo Switch Lite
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
- EFI_STATUS
- BatteryInfo
- PrintR260EndSummary
- PrepareWindowsDevice
- swifi_select_intx
- Source notices
- Next session on the console
- i2c_recv_buf_small
- UefiMain
- i2c_send_byte
- Build and test
- SerialPortWrite

## God Nodes (most connected - your core abstractions)
1. `VOID` - 433 edges
2. `NTSTATUS` - 273 edges
3. `ULONG` - 154 edges
4. `BOOLEAN` - 113 edges
5. `UCHAR` - 70 edges
6. `Log()` - 67 edges
7. `memset()` - 66 edges
8. `memcpy()` - 65 edges
9. `PVOID` - 65 edges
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
- `host_vhf_new()` --calls--> `memset()`  [INFERRED]
  tools/test_touch_driver.c → edk2-switch-iowa/NintendoSwitchPkg/Tools/LitePerformanceCheck/performance-check.c

## Import Cycles
- None detected.

## Hyperedges (group relationships)
- **NintendoSwitchPkg ACPI Table Bundle** — edk2_switch_iowa_nintendoswitchpkg_acpitables_acpitables_nintendoswitchacpitables, edk2_switch_iowa_nintendoswitchpkg_acpitables_dbg2_dbg2, edk2_switch_iowa_nintendoswitchpkg_acpitables_facs_facs, edk2_switch_iowa_nintendoswitchpkg_acpitables_fadt_fadt, edk2_switch_iowa_nintendoswitchpkg_acpitables_gtdt_gtdt, edk2_switch_iowa_nintendoswitchpkg_acpitables_madt_madt, edk2_switch_iowa_nintendoswitchpkg_acpitables_pptt_pptt, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_dsdttable [EXTRACTED 1.00]
- **I2C1 Shared Peripheral Bus (Iowa)** — drivers_iowa_tegrai2cspb_spec_i2c1, drivers_iowa_switchbattery_spec_max17050, drivers_iowa_switchbattery_spec_bq24193, drivers_iowa_switchbattery_spec_bm92t36, drivers_iowa_switchaudio_spec_alc5639 [EXTRACTED 1.00]
- **SwitchIowaDrivers Clean-Room Driver Suite** — drivers_iowa_switchiowadrivers, drivers_iowa_tegrai2cspb_spec_tegrai2cspb, drivers_iowa_switchbattery_spec_switchbattery, drivers_iowa_switchtouchftm4_spec_switchtouchftm4, drivers_iowa_tegrauartsercx_spec_tegrauartsercx, drivers_iowa_switchjoyconrail_spec_switchjoyconrail, drivers_iowa_switchwireless_spec_switchwireless, drivers_iowa_switchaudio_spec_switchaudio [EXTRACTED 1.00]
- **Tegra SerCx2 3 Mbaud Peripheral UART Flow** — drivers_iowa_tegrauartsercx_spec_uar2, drivers_iowa_tegrauartsercx_spec_uar3, drivers_iowa_tegrauartsercx_spec_uar4, drivers_iowa_switchjoyconrail_spec_nwcp_protocol, drivers_iowa_switchwireless_spec_bth0_patchram_h4 [EXTRACTED 1.00]
- **USB-C Dual-Controller Visibility Multiplexing** — edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_ubsl, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_xhc0, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_xfw0, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_ehc0 [EXTRACTED 1.00]
- **Tegra Quad-Core Cortex-A57 ACPI Topology** — edk2_switch_iowa_nintendoswitchpkg_acpitables_madt_madt, edk2_switch_iowa_nintendoswitchpkg_acpitables_pptt_pptt, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_cpu0, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_cpu1, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_cpu2, edk2_switch_iowa_nintendoswitchpkg_acpitables_dsdt_dsdt_cpu3 [INFERRED 0.95]

## Communities (343 total, 156 thin omitted)

### Community 0 - "CIowaWaveStream"
Cohesion: 0.07
Nodes (14): AdmaCalcPeriodBytes(), CIowaMiniportTopology::NonDelegatingQueryInterface(), CIowaMiniportWaveRT::NonDelegatingQueryInterface(), CIowaWaveStream, m_BaseXferPeriods, m_BufBytes, m_DmaPa, m_DmaVa (+6 more)

### Community 1 - "msgbuf_data.c"
Cohesion: 0.14
Nodes (35): dma_range(), find_slot(), flow_at(), get16(), get32(), put16(), put32(), put_address() (+27 more)

### Community 2 - "SwitchIowaDrivers.sln"
Cohesion: 0.10
Nodes (18): \_SB.JCNL (IOWA0A01) & \_SB.JCNR (IOWA0A02) Rail Bindings, Nintendo Wired Control Protocol (NWCP), VHF HID Gamepad Translation (0x30 Input Report), STMicroelectronics FTM4 Touch Controller (I2C3 0x49), Iowa 6.2-inch VHF HID Multitouch Descriptor, SwitchTouchFtm4 Driver Specification, \_SB.TCH0 (ACPI\IOWA0501 / SWOA0501), Broadcom BCM4356A3 Combo Wi-Fi / BT 4.1 (+10 more)

### Community 3 - "SwitchBattery"
Cohesion: 0.11
Nodes (29): Max17050KnownOrUsual(), Max17050MahToMwh(), Max17050RawSocToPercent(), Max17050RawToMah(), Max17050RawToMv(), Max17050RawToTenthsKelvin(), Max17050RawToUa(), Max17050ReadCapacity() (+21 more)

### Community 4 - "SwitchTouchFtm4.c"
Cohesion: 0.10
Nodes (25): Ftm4AnyActive(), Ftm4ApplyEvent(), Ftm4BuildReport(), Ftm4ChipRestarted(), Ftm4DecodeEvent(), Ftm4EventsLost(), Ftm4LiftDoubtful(), Ftm4LiftReplaced() (+17 more)

### Community 5 - "TegraUartSerCx.c"
Cohesion: 0.14
Nodes (28): TegraUartCalcDivisor(), TegraUartCarFromPhys(), TegraUartClockSource(), CarRd(), CarWr(), DriverEntry(), TegraUartEnableClock(), TegraUartEvtApplyConfig() (+20 more)

### Community 6 - "SwitchJoyConRail.c"
Cohesion: 0.09
Nodes (47): SwBatReadReg16(), JcRailPower(), DriverEntry(), JcAttachLevel(), JcDelay(), JcLogLine(), JcLoopback(), JcOpenConnection() (+39 more)

### Community 7 - "NintendoSwitchAcpiTables (AcpiTables.inf)"
Cohesion: 0.07
Nodes (33): NintendoSwitchAcpiTables (AcpiTables.inf), Dbg2 (Debug Port 2 Table), EFI_ACPI_DBG2_DDI_STRUCT, EFI_ACPI_DEBUG_PORT_2_TABLE, _SB.CPU0, _SB.CPU1, _SB.CPU2, _SB.CPU3 (+25 more)

### Community 8 - "SwitchBtHci.c"
Cohesion: 0.06
Nodes (36): BcmBuildBaudUpdateCmd(), BcmBuildHciCommand(), BcmH4Feed(), BcmIsCommandOk(), BcmValidateHcdStream(), BtPowerOn(), BtDeliverPacket(), BtLoadAndFlashHcd() (+28 more)

### Community 9 - "TouchPanel.c"
Cohesion: 0.16
Nodes (19): AbsPtrGetState(), AbsPtrReset(), AbsPtrWaitForInput(), MousePtrGetState(), MousePtrReset(), MousePtrWaitForInput(), TouchCmd(), TouchEventCount() (+11 more)

### Community 10 - "station_data.c"
Cohesion: 0.11
Nodes (33): swifi_prekey_ethernet(), swifi_clear_eapol_allowed(), AdvanceRx(), AdvanceTx(), CanSubmit(), DropReady(), Gather(), IsEapol() (+25 more)

### Community 11 - "station_data.h"
Cohesion: 0.13
Nodes (7): StationBindingCleanup(), AddPhy(), Build(), MakeBand(), SameCapabilities(), SwifiPublishRadioCaps(), WDFOBJECT

### Community 12 - "prepare_win11_23h2_iowa.sh"
Cohesion: 0.23
Nodes (13): check_tools(), die(), disk_identity(), log(), part_path(), resolve_wim_path(), prepare_win11_23h2_iowa.sh script, usage() (+5 more)

### Community 14 - "Ehci.c"
Cohesion: 0.07
Nodes (74): EhcAsyncInterruptTransfer(), EhcAsyncIsochronousTransfer(), EhcBulkTransfer(), EhcClearRootHubPortFeature(), EhcControlTransfer(), EhcCreateUsb2Hc(), EhcDriverBindingStart(), EhcDriverBindingStop() (+66 more)

### Community 16 - "WinbootSpyDxe.c"
Cohesion: 0.07
Nodes (49): UINT64(), ConsoleSummary(), Event(), FindBlk(), FindFil(), Flush(), HAllocatePages(), HAllocatePool() (+41 more)

### Community 17 - "prepare_win11_23h2_iowa.ps1"
Cohesion: 0.20
Nodes (4): Assert-Armv80CompatibleImage(), Clear-Disk(), Get-Disk(), Read-Host()

### Community 18 - "SdMmc.c"
Cohesion: 0.06
Nodes (55): mmc_bread(), mmc_bwrite(), mmc_complete_op_cond(), mmc_go_idle(), mmc_read_blocks(), mmc_read_blocks_once(), mmc_select_hwpart(), mmc_send_if_cond() (+47 more)

### Community 23 - "NTSTATUS"
Cohesion: 0.06
Nodes (59): GpioEvtDeviceAdd(), GpioEvtUnload(), GpioPrepare(), GpioStop(), Device startup, power and radio capabilities, SwifiCreateAdapter(), SwifiControlBind(), DeviceAdd() (+51 more)

### Community 24 - "Max77620RealTimeClockLib.c"
Cohesion: 0.14
Nodes (24): BcdToBin(), BuildDateEpochSeconds(), CivilFromDays(), DaysFromCivil(), EnsureSynced(), HwReadEpoch(), HwWriteEpoch(), LibGetTime() (+16 more)

### Community 25 - "ULONG"
Cohesion: 0.09
Nodes (45): FanTachEdge(), BpRead(), BpWrite(), CoreDisable(), CoreReset(), DelayMs(), ProbeBar(), ReadImage() (+37 more)

### Community 26 - "ntddk.h"
Cohesion: 0.04
Nodes (46): BATTERY_INFORMATION, BATTERY_MINIPORT_INFO_V1_1, BATTERY_SET_INFORMATION_LEVEL, BCLASS_DISABLE_STATUS_NOTIFY_CALLBACK, BCLASS_QUERY_INFORMATION_CALLBACK, BCLASS_QUERY_STATUS_CALLBACK, BCLASS_QUERY_TAG_CALLBACK, BCLASS_SET_INFORMATION_CALLBACK (+38 more)

### Community 27 - "test_mock.py"
Cohesion: 0.07
Nodes (28): basics(), check_backups(), check_kit(), every_call(), firmware(), card(), petest(), refused() (+20 more)

### Community 28 - "pidxe"
Cohesion: 0.04
Nodes (60): adjust_periph_pll(), clk_get_divider(), clock_adjust_periph_pll_div(), clock_disable(), clock_early_init_done(), clock_enable(), clock_get_periph_parent(), clock_get_periph_rate() (+52 more)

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
Cohesion: 0.12
Nodes (20): Windows command execution and event workers, CreateWorker(), EventWorker(), MailboxWorker(), ProtocolStatus(), ReportFault(), Submit(), SwifiControlCreate() (+12 more)

### Community 34 - "PVOID"
Cohesion: 0.10
Nodes (25): GpioClearActive(), GpioConnectPins(), GpioDisableInterrupt(), GpioEnableInterrupt(), GpioMaskInterrupts(), GpioQueryActive(), GpioQueryEnabled(), GpioReadPins() (+17 more)

### Community 35 - "Updater.cs"
Cohesion: 0.12
Nodes (5): SwitchCenter, SwitchPatcher, Program, ImageEdition, IsArm64

### Community 36 - "PciEmulation.c"
Cohesion: 0.14
Nodes (32): Bm92tCheck(), Bm92tEnableSource(), Bm92tPollTimer(), Bm92tRead16(), Bm92tReapply(), ClkWr(), ConfigController(), ConfigureUSBHost() (+24 more)

### Community 37 - "WifiBt.c"
Cohesion: 0.18
Nodes (37): Ms(), BOOLEAN(), BtName(), BtReport(), BtScan(), CoreDisable(), CoreReset(), EFI_STATUS() (+29 more)

### Community 38 - "Max7762xPmicLib.c"
Cohesion: 0.08
Nodes (29): DisableRegulator(), EnableRegulator(), PmicDxeInitialize(), QueryPowerButton(), SetRegulatorVoltage(), get_tmr(), get_tmr_ms(), get_tmr_s() (+21 more)

### Community 39 - "test_buttons.c"
Cohesion: 0.05
Nodes (43): SelectObject(), CharLowerA(), CM_Get_Device_ID_ListA(), CM_Get_Device_Interface_ListA(), CreateFileA(), CreateFontA(), CreateThread(), DispatchMessageA() (+35 more)

### Community 40 - "Rd"
Cohesion: 0.18
Nodes (33): T214PcieLaneDefaults(), T214UphyManagementEnable(), T214UphyPllDefaults(), PadctlUp(), PexIsB01(), PlleEnable(), PlleHwSequence(), UphyCalibrate() (+25 more)

### Community 41 - "Log"
Cohesion: 0.17
Nodes (34): AcpiFindUbsl(), AcpiRd32(), AcpiRd64(), AcpiSelect(), AcpiSelectArm(), AcpiSelectOnExitBootServices(), BOOLEAN(), CsbWr() (+26 more)

### Community 42 - "join.c"
Cohesion: 0.11
Nodes (41): AbortConnect(), Arm(), AssocResult(), AuthMask(), BeginLeave(), Candidates(), ChangeKeys(), Connect() (+33 more)

### Community 43 - "test_drivers.c"
Cohesion: 0.10
Nodes (38): Alc5639Read(), Alc5639Write(), audio(), battery_start(), BtSetPins(), BtWaitMs(), bus_chip_read(), bus_chip_write() (+30 more)

### Community 44 - "TrayApp"
Cohesion: 0.08
Nodes (3): HistoryChart, TrayApp, AppTitle

### Community 45 - "AutoScreen"
Cohesion: 0.11
Nodes (11): AutoScreen, AutoBrightness, AutoRotate, Last, LastError, RotateReverse, Watching, Display (+3 more)

### Community 46 - "Hoag/power.h"
Cohesion: 0.18
Nodes (5): EristaPciePmicRead(), EristaPcieSupplyObserve(), EristaPcieSupplyRestore(), EristaRestoreAdapter(), WifiPrepareMain()

### Community 47 - "MainForm"
Cohesion: 0.11
Nodes (4): MainForm, AppVersion, Beta, DiagnosticReport

### Community 48 - "stdio"
Cohesion: 0.09
Nodes (7): MicroSecondDelay(), Print(), GpuReadPmic(), GpuWritePmic(), LiteGpuPowerCheck(), main(), main()

### Community 49 - "SidebandButtons.c"
Cohesion: 0.10
Nodes (22): FanApplyDuty(), FanDxeInitialize(), FanPower5vOn(), FanPwmClockEnable(), FanPwmClockRunning(), SdPowerOn(), ConfigureVolumeButtonInputs(), KeyboardReadKeyStroke() (+14 more)

### Community 50 - "memcpy"
Cohesion: 0.11
Nodes (33): memset(), finish_command(), get16(), get32(), post_buffer(), put16(), put32(), swifi_control_command() (+25 more)

### Community 51 - "Updater"
Cohesion: 0.11
Nodes (10): ManifestDriver, Release, ReleaseClient, SdBoot, DriverRow, DriverStatus, Updater, UpdateRoot (+2 more)

### Community 52 - "subprocess"
Cohesion: 0.14
Nodes (12): patch(), main(), stage(), b_target(), build_stub(), check_fd(), check_sd(), check_stub() (+4 more)

### Community 53 - "PVOID"
Cohesion: 0.13
Nodes (11): GpioDisconnectPins(), GpioQueryInfo(), GpioRelease(), CommandComplete(), EventComplete(), Dispatch(), Mailbox(), Notify() (+3 more)

### Community 54 - "ClockManagement.c"
Cohesion: 0.12
Nodes (26): ClockManagementDxeInitialize(), EnableClDvfs(), EnableI2c(), EnableUart(), SdMmcClockConfigSource(), SdMmcClockDisable(), SdMmcClockEnable(), SdMmcClockGetParams() (+18 more)

### Community 55 - "JoyConNwcp.h"
Cohesion: 0.29
Nodes (11): JcCommand(), JcHandshake(), NwcpBuildPacket(), NwcpCrc8(), NwcpGetPayload(), NwcpNormalizeAxis(), NwcpReplyLength(), NwcpUnpackStick12() (+3 more)

### Community 56 - "EfiBlkDeviceOp.c"
Cohesion: 0.21
Nodes (13): BioInstanceContructor(), LitePrepareWindowsDisk(), MMCHSFlushBlocks(), MMCHSReadBlocks(), MMCHSReset(), MMCHSWriteBlocks(), MmcReadInternal(), SdAddIfFat() (+5 more)

### Community 57 - "WifiMsgbuf.h"
Cohesion: 0.11
Nodes (47): address_at(), BpWr32(), bus_pointer(), complete(), DmaAllocateBuffer(), DmaFreeBuffer(), DmaMap(), DmaUnmap() (+39 more)

### Community 58 - "USHORT"
Cohesion: 0.12
Nodes (29): GetBandwidth(), Iovar(), OptionalU32(), QueryInfo(), StringQuery(), SwifiChannelFrequencyMhz(), SwifiFirmwareCommand(), SwifiFirmwareGetU32() (+21 more)

### Community 59 - "struct"
Cohesion: 0.12
Nodes (17): main(), packages(), problems(), sections(), uefi_writes(), uses_controller(), volume(), volumes() (+9 more)

### Community 60 - "test_ring.c"
Cohesion: 0.11
Nodes (21): swifi_ring_drain(), swifi_ring_init(), swifi_ring_submit(), swifi_ring_submit_batch(), submit(), consume(), device_read(), device_write() (+13 more)

### Community 61 - "scan.c"
Cohesion: 0.08
Nodes (40): SwifiRouteFirmwareEvent(), FirmwareEvent(), CommandWorker(), ConfigureAdapter(), Handle(), RadioStatus(), SendCommand(), SetSoftwareRadio() (+32 more)

### Community 62 - "BOOLEAN"
Cohesion: 0.17
Nodes (16): armed(), charging(), check(), i2c_init(), is_off(), is_on(), main(), ok() (+8 more)

### Community 63 - "TegraI2cSpb.c"
Cohesion: 0.21
Nodes (11): CopyFromRequestMdl(), CopyToRequestMdl(), DriverEntry(), TegraI2cEvtDeviceAdd(), TegraI2cEvtIoRead(), TegraI2cEvtIoSequence(), TegraI2cEvtIoWrite(), TegraI2cEvtPrepareHardware() (+3 more)

### Community 64 - "LiteHomeBoot.c"
Cohesion: 0.20
Nodes (9): BootCheckMode(), BootWindows(), BootWindowsFromMenu(), CaptureWifiOutput(), CheckBootFile(), CheckPowerBeforeWindows(), CheckWifiBeforeWindows(), IsWindowsPartition() (+1 more)

### Community 65 - "test_usb_drives.c"
Cohesion: 0.15
Nodes (8): IowaUsbCount(), IowaUsbDrives(), Case(), Connect(), Handle(), Locate(), main(), RegisterNonDiscoverableMmioDevice()

### Community 67 - "re"
Cohesion: 0.13
Nodes (14): battery(), buttons(), installed(), judge(), new_pins(), rail_bytes(), rail_registers(), section() (+6 more)

### Community 68 - "test_wifi_prepare.c"
Cohesion: 0.18
Nodes (24): board(), cell(), check_powered(), chip_reset(), config_of(), FileHandleFlush(), FileHandleWrite(), i2c_init() (+16 more)

### Community 69 - "subprocess"
Cohesion: 0.12
Nodes (15): routine(), routine(), approved(), main(), build(), check(), extract(), listing() (+7 more)

### Community 70 - "DllImport"
Cohesion: 0.15
Nodes (9): CpuClock, Profile, Default, Experimental, Status, Native, Sensors, Status (+1 more)

### Community 71 - "SwitchFan"
Cohesion: 0.15
Nodes (20): FanCurve(), FanPoll(), FanPwmValue(), FanRpm(), FanSensorSetup(), FanTempValid(), FanUpdate(), SwitchFan (+12 more)

### Community 72 - "pinmux-common.c"
Cohesion: 0.12
Nodes (27): pinmux_clear_tristate_input_clamping(), pinmux_config_drvgrp(), pinmux_config_drvgrp_table(), pinmux_config_mipipadctrlgrp(), pinmux_config_mipipadctrlgrp_table(), pinmux_config_pingrp(), pinmux_config_pingrp_table(), pinmux_mipipadctrl_set_func() (+19 more)

### Community 73 - "TouchPanel.c"
Cohesion: 0.12
Nodes (12): CE(), Diff(), GBlt(), HP(), LHB(), LP(), main(), RS() (+4 more)

### Community 74 - "MainForm"
Cohesion: 0.11
Nodes (6): Lang, English, InstallForm, Result, MainForm, Program

### Community 75 - "windows"
Cohesion: 0.10
Nodes (10): Record(), start(), fan(), main(), main(), property(), report(), summary() (+2 more)

### Community 76 - "UINT32"
Cohesion: 0.21
Nodes (26): BeginTransfer(), R288BeginI2c(), R288Read16(), R288Read8(), R288WaitI2c(), R288Write16(), R288Write8(), R363ConfigureSink() (+18 more)

### Community 77 - "FreePool"
Cohesion: 0.20
Nodes (7): FilterAndProcess(), IowaPrepare(), PlatformBootManagerAfterConsole(), PlatformBootManagerBeforeConsole(), PlatformRegisterFvBootOption(), PlatformRegisterOptionsAndKeys(), WinxVisualsShowFirmwareSplash()

### Community 78 - "HANDLE"
Cohesion: 0.13
Nodes (9): new(), ZwCreateFile(), ZwDeviceIoControlFile(), ZwWriteFile(), host_codec(), host_fails(), host_map(), host_read() (+1 more)

### Community 79 - "test_uart_driver.c"
Cohesion: 0.19
Nodes (25): host_add(), arrive(), baud(), car(), control(), data(), dpc(), drain() (+17 more)

### Community 80 - "common.sh"
Cohesion: 0.21
Nodes (22): awake(), call(), connected(), failed(), finish(), has_entry(), kill_child(), note() (+14 more)

### Community 82 - "GpuHandoffApp.c"
Cohesion: 0.18
Nodes (11): gh_drain_mc(), gh_is_cold(), gh_update32(), gpu_handoff_prepare(), GpuHandoffOnExitBootServices(), GpuHandoffText(), PlatformGpuHandoffBeforeBoot(), main() (+3 more)

### Community 83 - "WdfObjectDelete"
Cohesion: 0.14
Nodes (18): SwifiAfiInterruptMask(), ServiceInterrupt(), SwifiBarrier(), SwifiDisable(), SwifiDpc(), SwifiEnable(), SwifiIndexRead(), SwifiIsr() (+10 more)

### Community 84 - "ParentDisk"
Cohesion: 0.17
Nodes (4): BeginWinPeGptView(), ParentDisk(), ReadWindowsView(), NextDevicePathNode()

### Community 85 - "LitePerformanceDxe.c"
Cohesion: 0.12
Nodes (10): EFI_STATUS(), EnvNumber(), LitePerformanceInitialize(), PublishEmcChannel(), WaitChannel(), LiteDfllClockMKhz(), LiteEmcHandoffValid(), LiteEmcMailRegion() (+2 more)

### Community 86 - "UCHAR"
Cohesion: 0.26
Nodes (6): Apply(), Identify(), KeyMask(), SwifiKeysChange(), SwifiKeysClear(), SwifiKeysHaveGroup()

### Community 87 - "Switch コントロールセンター"
Cohesion: 0.08
Nodes (24): PC での確認, PC での確認（2026-10-26）, Switch での結果（2026-10-26、ユーザー報告）, Switch での結果（2026-10-27、ユーザー報告）, Switch コントロールセンター, SwitchClock との違い, v0.2.1（2026-10-26）: 使用率とメモリ, v0.3.0（2026-10-26）: 言語の設定 (+16 more)

### Community 88 - "SwitchVisuals.c"
Cohesion: 0.35
Nodes (16): AllocateScreenBuffer(), ConnectRemovableStorage(), ContainsAsciiInsensitive(), CopyScreenRegion(), EFI_STATUS(), LoadBitmap(), LoadBitmapFromRoot(), PresentScreen() (+8 more)

### Community 89 - "SsPortOn"
Cohesion: 0.29
Nodes (5): XusbEnableSsPort0(), BOOLEAN(), SsPlleHwSeq(), SsPortOn(), StepSs()

### Community 90 - "Tegra8250SerialPortLib.c"
Cohesion: 0.07
Nodes (30): BaseDebugLibSerialPortConstructor(), DebugAssert(), DebugAssertEnabled(), DebugClearMemoryEnabled(), DebugCodeEnabled(), DebugPrint(), DebugPrintEnabled(), DebugPrintLevelEnabled() (+22 more)

### Community 91 - "sensor-log.h"
Cohesion: 0.13
Nodes (30): crash_log(), SensorFlush(), AddLoadedModules(), AddModule(), CrashLogAddress(), CrashLogBytes(), CrashLogHex(), CrashLogText() (+22 more)

### Community 92 - "PollMouse"
Cohesion: 0.26
Nodes (10): Accel(), CursorDraw(), CursorErase(), GetMouseCursorState(), IsTouchPointerHandle(), MouseCursorEntry(), PollMouse(), RecFind() (+2 more)

### Community 93 - "SmBiosTableDxe.c"
Cohesion: 0.20
Nodes (15): BIOSInfoUpdateSmbiosType0(), BoardInfoUpdateSmbiosType2(), BootInfoUpdateSmbiosType32(), CacheInfoUpdateSmbiosType7(), CpuDependentAdds(), EnclosureInfoUpdateSmbiosType3(), LogSmbiosData(), MeasureCpuMhz() (+7 more)

### Community 94 - "station_filter.c"
Cohesion: 0.23
Nodes (9): Change(), Program(), Publish(), SetReceiveFilter(), SwifiFilterRegister(), SwifiFilterResetList(), SwifiFilterStart(), SwifiFilterWdi() (+1 more)

### Community 95 - "test_bt_driver.c"
Cohesion: 0.24
Nodes (22): answer(), ask_now(), boot(), command(), complete(), data_comes_back(), fresh(), host_ask_children() (+14 more)

### Community 96 - "PrePiMain"
Cohesion: 0.06
Nodes (14): AddHob(), InitMmu(), MemoryPeim(), ArmPlatformGetBootMode(), ArmPlatformGetPlatformPpiList(), ArmPlatformInitialize(), ArmPlatformInitializeSystemMemory(), PrePeiCoreGetMpCoreInfo() (+6 more)

### Community 97 - "SwitchBootMenu.c"
Cohesion: 0.27
Nodes (17): BootManagerMenu(), ClassifyBootOption(), ContainsAsciiNoCase(), CountProtocolHandles(), DrawBootMenu(), DrawDiagnostics(), FormatItemName(), GetConsoleDimensions() (+9 more)

### Community 98 - "test_touch_driver.c"
Cohesion: 0.36
Nodes (19): host_release(), host_resume(), anything(), chip_event(), chip_reset(), dice(), down(), fresh() (+11 more)

### Community 99 - "touch-keys.c"
Cohesion: 0.15
Nodes (9): LONG, addService(), isModifier(), keyRect(), paint(), press(), proc(), sendKey() (+1 more)

### Community 100 - "WifiEscan.h"
Cohesion: 0.34
Nodes (11): SwifiDecodeScan(), SwifiEncodeScan(), SwifiEncodeScanAbort(), SwifiScanBe32(), SwifiScanChanspec(), SwifiScanLe16(), SwifiScanLe32(), SwifiScanPrimary() (+3 more)

### Community 101 - "test_joycon_driver.c"
Cohesion: 0.22
Nodes (20): host_poll(), host_sleep(), all_buttons(), fresh(), held(), hold(), host_read(), host_reg() (+12 more)

### Community 102 - "WriteBackDataCacheRange"
Cohesion: 0.25
Nodes (6): LiteAudioInitialize(), LiteBluetoothInitialize(), R386MaskGpioIrq(), UsbPowerAuditEntryPoint(), WinXAudioStop(), WinXAudioWritePcm16()

### Community 103 - "memcpy"
Cohesion: 0.17
Nodes (22): memcpy(), special_type(), swifi_clear_eapol(), swifi_ether_eapol(), swifi_station_rx(), swifi_station_tx(), has_suite(), le16() (+14 more)

### Community 104 - "console/README.md"
Cohesion: 0.17
Nodes (12): Check the backups and read the restore report, If something goes wrong, Move an older copy of these scripts to the later nx-connect, One at a time, Reports, Run a test, Set up for a real console, Test the scripts (+4 more)

### Community 105 - "SwAudStartDevice"
Cohesion: 0.13
Nodes (14): Alc5639DecodeBe16(), Alc5639EncodeBe16(), Alc5639Silence(), Alc5639SpeakerOn(), Alc5639Read(), Alc5639Write(), ReadPhys32(), SWAUD_HW (+6 more)

### Community 106 - "TegraI2cPacketTransfer"
Cohesion: 0.31
Nodes (11): TegraI2cBuildHeader2(), TegraI2cEvtD0Entry(), RegRead(), RegWrite(), TegraI2cBusClear(), TegraI2cFlushFifos(), TegraI2cPacketTransfer(), TegraI2cPushHeader() (+3 more)

### Community 107 - "PexNvramBuild"
Cohesion: 0.18
Nodes (8): expect(), main(), reject(), PexFirmwareRamSize(), PexNvramBuild(), expect(), main(), reject()

### Community 108 - "Log"
Cohesion: 0.18
Nodes (14): Log(), WifiProbeMain(), PexAfiErr(), PexBarSize(), PexCfgDump(), PexChip(), PexConsole(), PexEnum() (+6 more)

### Community 109 - "SimpleFbDxe.c"
Cohesion: 0.18
Nodes (14): 5. Consolidated `T210b01` (`Iowa`) Hardware, ACPI & Bring-Up Traps, ACPI 6.x, Display & XUSB Handoff, Peripheral, Bus & OS Constraints, PMIC, Clocks & UEFI Memory Map, DisplayBlt(), DisplayBltRotated(), DisplayQueryMode(), DisplaySetMode() (+6 more)

### Community 110 - "AGENTS.md — Windows 11 ARM64 on Nintendo Switch V2 (`Iowa` / `T210b01`)"
Cohesion: 0.15
Nodes (13): 1. Project Mission & Strict Constraints, 2. Workspace Directory Map & Code Graph, 3. Exact Build, Packaging & Verification Commands, 4. Current Status & Immediate Next Milestones (Handoff State), AGENTS.md — Windows 11 ARM64 on Nintendo Switch V2 (`Iowa` / `T210b01`), Completed & Verified on Linux Host, Drivers in `drivers-iowa/` (`SwitchIowaDrivers.sln`), Finding code with graphify (`./graphify-out/`) (+5 more)

### Community 111 - "CONST"
Cohesion: 0.23
Nodes (13): R363Le32(), R373I2cXfer(), R373TouchCommand(), R373TouchEventCount(), R373TouchPowerOn(), R373TouchReadEvent(), R373TouchWaitReady(), R379ClockOn() (+5 more)

### Community 112 - "SwitchBootEntries.c"
Cohesion: 0.34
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

### Community 116 - "CIowaMiniportWaveRT"
Cohesion: 0.11
Nodes (6): CIowaMiniportTopology, CIowaMiniportWaveRT, m_Port, SwAudAddFilter(), PIRP, OnIrp()

### Community 117 - "VOID"
Cohesion: 0.09
Nodes (69): LiteAudioPreparePads(), LiteUsbClocks(), CaptureR292CarFileSnapshot(), CaptureR293Car(), CaptureR294Usb2(), CloseResultLog(), DumpR260ProtocolPortMap(), DumpXusb() (+61 more)

### Community 118 - "LiteUsbPrepareMain"
Cohesion: 0.09
Nodes (26): IowaBmSet(), IowaBqSet(), IowaPortPower(), IowaPortPowerOn(), IowaPortRails(), IowaPortWait(), LiteReadXusb(), LiteUsbPads() (+18 more)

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
Cohesion: 0.12
Nodes (16): 1. Firmware (`bl31.bin`, `bl33.bin`, `UsbPrepare.efi`) on Linux, 1. Provision Windows 11 23H2 ARM64 Media, 2. Drivers on Windows (Visual Studio 2022 + Windows 11 WDK ARM64), 2. Stage SD Card Files for `hekate`, Building from Source, Contributing, Current Status, Deploying & Booting (+8 more)

### Community 125 - "Switch Wi-Fi"
Cohesion: 0.15
Nodes (13): Association and keys, Board preparation and resource binding, Implementation and earlier bring-up, On-device status, Packet ownership contract, Receive filters, Receive metadata and link measurements, Shared firmware session (+5 more)

### Community 126 - "PsCreateSystemThread"
Cohesion: 0.31
Nodes (10): DriverEntry(), DriverEntry(), DriverEntry(), DriverUnload(), FixThread(), Rd32(), Wr32(), DriverEntry() (+2 more)

### Community 127 - "SwitchScreenshot.c"
Cohesion: 0.20
Nodes (10): GpuDelay(), GpuRead32(), GpuWrite32(), CaptureOnVolume(), EFI_STATUS(), OpenOrCreateDirectory(), PutLe16(), PutLe32() (+2 more)

### Community 128 - "test-pmic.c"
Cohesion: 0.27
Nodes (10): bus_lines(), master_lines(), wire_falling(), wire_reg_read(), wire_reg_write(), check_reset(), main(), mmio_read_32() (+2 more)

### Community 129 - "trace-export.c"
Cohesion: 0.22
Nodes (7): append(), event(), flush(), read_trace(), start(), WCHAR, host_match()

### Community 130 - "GpuHandoffApp.c"
Cohesion: 0.32
Nodes (6): AppDelay(), AppRead32(), AppWrite32(), HasArgument(), PrintState(), UefiMain()

### Community 131 - "SystemUsage"
Cohesion: 0.26
Nodes (7): SystemUsage, MemoryStatus, MemoryTotalMb, MemoryUsedMb, PerCore, ProcessorTimes, Total

### Community 132 - "Switch コントロールセンター：設計"
Cohesion: 0.17
Nodes (11): 1. 概要, 2. パフォーマンス, 3. 画面, Switch コントロールセンター：設計, あとの段階で足すタブ, ソースの置き場所, データの取り方, 技術の選択 (+3 more)

### Community 134 - "OnReadyToBoot"
Cohesion: 0.29
Nodes (5): FileExists(), OnReadyToBoot(), PatchDsdt(), Scan(), SdAutoEntry()

### Community 135 - "EhcDumpQh"
Cohesion: 0.80
Nodes (4): EhcDumpBuf(), EhcDumpQh(), EhcDumpQtd(), EhcDumpStatus()

### Community 136 - "build-full.sh"
Cohesion: 0.18
Nodes (8): GCC5_AARCH64_PREFIX, PACKAGES_PATH, build-full.sh script, WORKSPACE, GCC5_AARCH64_PREFIX, PACKAGES_PATH, build-woa.sh script, WORKSPACE

### Community 137 - "compare.py"
Cohesion: 0.14
Nodes (8): check(), effective(), fan_args_duty(), fmt(), main(), run(), scenario(), main()

### Community 138 - "CPU のクロック切り替え：設計（タスクバー常駐）"
Cohesion: 0.18
Nodes (10): 1. UEFI R375: DSDT にデバイス CPUC を追加, 2. ドライバー `switchcpu.sys`（KMDF）, 3. 常駐アプリ `SwitchClock.exe`, CPU のクロック切り替え：設計（タスクバー常駐）, プロファイル案, 今の状態（事実）, 安全策, 構成 (+2 more)

### Community 139 - "rx_metadata.c"
Cohesion: 0.29
Nodes (8): le16(), le32(), swifi_parse_rx_metadata(), swifi_signal_quality(), swifi_station_rates(), main(), test_peer_rates(), test_sideband()

### Community 140 - "CreateQueue"
Cohesion: 0.60
Nodes (3): CreateQueue(), SwifiCreateRxQueue(), SwifiCreateTxQueue()

### Community 141 - "test_usb_clocks.c"
Cohesion: 0.29
Nodes (6): delay(), i2c_recv_buf_small(), i2c_send_byte(), Print(), read_reg(), write_reg()

### Community 142 - "test_dry_run.py"
Cohesion: 0.26
Nodes (7): dry_run(), hive(), fill(), library(), load(), make_wim(), run()

### Community 143 - "Copy-ElfImages"
Cohesion: 0.29
Nodes (3): Copy-ElfImages(), Get-GnuAarch64CrossCollectionPath(), Test-GnuAarch64CrossCollectionVersionRequirements()

### Community 144 - "SwitchBoardDetect.h"
Cohesion: 0.29
Nodes (6): PlatformBootManagerAfterConsole(), VOID(), WinxSwitchBoardName(), WinxSwitchBuildHasPinnedBoard(), WinxSwitchBuildMatchesBoard(), WinxSwitchIsT210B01()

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

### Community 149 - "The way to an installed Windows"
Cohesion: 0.20
Nodes (10): Both ways, Recommendation: first a second microSD card, later a USB SSD, Steps, The way to an installed Windows, Way A: its own microSD card, Way B: USB SSD, What A1 made, What A3 made (+2 more)

### Community 151 - "前提（調査結果）"
Cohesion: 0.22
Nodes (8): GPIO コントローラー, I2C コントローラー（6 本）, Windows ドライバー：GPIO・ボタン・I2C の設計と進め方（2026-10-24）, ビルド環境（この PC）, ボタン（L4T の `running-decompiled.dts` の `gpio-keys`。どれもアクティブ Low）, 前提（調査結果）, 注意, 進め方（段階）

### Community 152 - "SwitchPatcher（PC で SD の Windows にドライバーを入れる道具）：設計"
Cohesion: 0.22
Nodes (8): SwitchPatcher（PC で SD の Windows にドライバーを入れる道具）：設計, Windows を入れる中身, まだやらないこと, パッチの中身, 作り, 前提（今の SD の作り）, 安全のための決まり, 目的

### Community 153 - "段階1：Tegra210 GPIO コントローラーのドライバー"
Cohesion: 0.22
Nodes (8): v4（1.0.0.4、2026-10-29）: 診断用のタイマーを外した, まだ確認できないこと, ドライバーの作り, 中身, 手順, 段階1：Tegra210 GPIO コントローラーのドライバー, 結果（2026-10-25）: 段階1は完了, 結果の見方

### Community 154 - "IowaUsbPrepareClocks"
Cohesion: 0.47
Nodes (7): IowaPmicRead(), IowaUsbCheckClocks(), IowaUsbPrepareClocks(), IowaUsbSupply(), UINT32(), VOID(), main()

### Community 155 - "DefaultExceptionHandler"
Cohesion: 0.18
Nodes (5): BaseName(), DefaultExceptionHandler(), DescribeExceptionSyndrome(), DescribeInstructionOrDataAbort(), GetImageName()

### Community 156 - "run-build.sh"
Cohesion: 0.46
Nodes (7): DevelopmentBuild(), FixPermission(), HelpMsg(), SetupEnv(), SetWorkspace(), run-build.sh script, SourceEnv()

### Community 157 - "_SWAUD_HW"
Cohesion: 0.20
Nodes (9): _SWAUD_HW, Adma, AdmaLen, Ahub, AhubLen, ClocksReady, Lock, SpbId (+1 more)

### Community 158 - "GhWrite32"
Cohesion: 0.60
Nodes (3): GhDelay(), GhRead32(), GhWrite32()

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

### Community 169 - "swifi_filter_list"
Cohesion: 0.60
Nodes (4): swifi_filter_accepts(), swifi_filter_list(), swifi_filter_wire(), main()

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

### Community 176 - "Clean-Room Specification: `SwitchFan` (fan and temperature for `Iowa`)"
Cohesion: 0.29
Nodes (6): 1. What protects the console from heat without this, 2. Three layers, 3. Reading the values, 4. Not known yet, 5. Measured on the console, Clean-Room Specification: `SwitchFan` (fan and temperature for `Iowa`)

### Community 178 - "Clean-Room Specification: `TegraGpio` (`GpioClx` driver for the `T210b01` GPIO controller)"
Cohesion: 0.33
Nodes (6): 1. Pins it may use, 2. Pins it must never touch, 3. Rules, 4. Side effects of having a GPIO driver, Clean-Room Specification: `TegraGpio` (`GpioClx` driver for the `T210b01` GPIO controller), Pads that UEFI sets

### Community 179 - "PexEromParse"
Cohesion: 0.25
Nodes (3): main(), PexEromParse(), main()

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

### Community 188 - "test-power.c"
Cohesion: 0.10
Nodes (7): T214PciePmicRead(), T214PcieSupplyEnable(), T214PcieSupplyRestore(), T214RestoreAdapter(), WifiPrepareMain(), main(), reset()

### Community 189 - "取り込み一覧と使い道（2026-11-13）"
Cohesion: 0.50
Nodes (3): 入れなかったもの, 取り込み一覧と使い道（2026-11-13）, 次にやるとよいこと（未実施）

### Community 190 - "ntddk"
Cohesion: 0.16
Nodes (13): DriverEntry(), SwWifiEvtCreateRxQueue(), SwWifiEvtCreateTxQueue(), SwWifiEvtDeviceAdd(), SwWifiEvtPrepareHardware(), SwWifiEvtQueueNotify(), SwWifiEvtReleaseHardware(), SwWifiEvtRxAdvance() (+5 more)

### Community 193 - "PowerButton.ps1"
Cohesion: 1.00
Nodes (3): Log(), Show-Action(), Show-Status()

### Community 194 - "Rtc.ps1"
Cohesion: 0.83
Nodes (3): FromBcd(), Log(), Show-Status()

### Community 195 - "Windows ARM64 drivers for Nintendo Switch Lite"
Cohesion: 0.50
Nodes (4): Building and installing, Drivers on hardware, Upstream, Windows ARM64 drivers for Nintendo Switch Lite

### Community 197 - "check_kit.sh"
Cohesion: 1.00
Nodes (3): code(), has(), check_kit.sh script

### Community 304 - "EFI_STATUS"
Cohesion: 0.22
Nodes (4): CheckMarker(), EFI_STATUS(), PlatformBootManagerAfterConsole(), EndWinPeGptView()

### Community 328 - "BatteryInfo"
Cohesion: 0.25
Nodes (6): BatteryInfo, PowerText, UsbcText, DriverTrace, FanInfo, Percent

### Community 329 - "PrintR260EndSummary"
Cohesion: 0.29
Nodes (4): PrintR260EndSummary(), R260PadctlStatusText(), R300GateName(), R300StageStatus()

### Community 332 - "Source notices"
Cohesion: 0.40
Nodes (4): Hekate: Joy-Con rail sequence, Source notices, steck0714's audio driver: topology filter, Switchroot Linux: Bluetooth and headphone pins

### Community 333 - "Next session on the console"
Cohesion: 0.40
Nodes (5): Next session on the console, Procedure, Results of 31 December 2026, What could come next, What only the owner can approve

### Community 337 - "Build and test"
Cohesion: 0.50
Nodes (4): ACPI interrupt fixture (0.5.0.0), ARM64 Windows load regression, Build and test, Station adapter startup on HDH-001

## Knowledge Gaps
- **116 isolated node(s):** `Ahub`, `AhubLen`, `Adma`, `AdmaLen`, `SpbId` (+111 more)
  These have ≤1 connection - possible missing edges or undocumented components. (Counts symbols only; 1327 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **156 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `VOID` connect `VOID` to `GpuHandoffApp.c`, `SwitchBattery`, `SwitchTouchFtm4.c`, `TegraUartSerCx.c`, `SwitchJoyConRail.c`, `EhcDumpQh`, `SwitchBtHci.c`, `TouchPanel.c`, `station_data.c`, `station_data.h`, `Ehci.c`, `BaseMemoryLib.h`, `WinbootSpyDxe.c`, `SwitchBoardDetect.h`, `SdMmc.c`, `NTSTATUS`, `Max77620RealTimeClockLib.c`, `ULONG`, `ntddk.h`, `DefaultExceptionHandler`, `pidxe`, `GhWrite32`, `control.c`, `PciEmulation.c`, `Max7762xPmicLib.c`, `Rd`, `join.c`, `Hoag/power.h`, `stdio`, `SidebandButtons.c`, `EFI_STATUS`, `PVOID`, `ClockManagement.c`, `JoyConNwcp.h`, `WifiMsgbuf.h`, `USHORT`, `test-power.c`, `scan.c`, `ntddk`, `TegraI2cSpb.c`, `LiteHomeBoot.c`, `test_usb_drives.c`, `test_wifi_prepare.c`, `SwitchFan`, `PrintR260EndSummary`, `UINT32`, `FreePool`, `GpuHandoffApp.c`, `WdfObjectDelete`, `ParentDisk`, `LitePerformanceDxe.c`, `SwitchVisuals.c`, `SsPortOn`, `Tegra8250SerialPortLib.c`, `sensor-log.h`, `PollMouse`, `SmBiosTableDxe.c`, `station_filter.c`, `PrePiMain`, `SwitchBootMenu.c`, `SwAudStartDevice`, `TegraI2cPacketTransfer`, `Log`, `CONST`, `SwitchBootEntries.c`, `LiteUsbPrepareMain`, `PsCreateSystemThread`?**
  _High betweenness centrality (0.299) - this node is a cross-community bridge._
- **What connects `Ahub`, `AhubLen`, `Adma` to the rest of the system?**
  _116 weakly-connected nodes found - possible documentation gaps or missing edges._
- **Should `CIowaWaveStream` be split into smaller, more focused modules?**
  _Cohesion score 0.06565656565656566 - nodes in this community are weakly interconnected._
- **Why does `ULONG` connect `ULONG` to `CIowaWaveStream`, `trace-export.c`, `TegraUartSerCx.c`, `SwitchJoyConRail.c`, `SwitchBtHci.c`, `station_data.c`, `station_data.h`, `NTSTATUS`, `ntddk.h`, `_SWAUD_HW`, `control.c`, `test_buttons.c`, `join.c`, `test_drivers.c`, `PVOID`, `USHORT`, `scan.c`, `TegraI2cSpb.c`, `SwitchFan`, `windows`, `HANDLE`, `test_uart_driver.c`, `WdfObjectDelete`, `UCHAR`, `sensor-log.h`, `station_filter.c`, `test_bt_driver.c`, `test_joycon_driver.c`, `SwAudStartDevice`, `TegraI2cPacketTransfer`, `host_start`, `PsCreateSystemThread`?**
  _High betweenness centrality (0.113) - this node is a cross-community bridge._
- **Should `msgbuf_data.c` be split into smaller, more focused modules?**
  _Cohesion score 0.13719806763285025 - nodes in this community are weakly interconnected._
- **Why does `CM_Get_Device_Interface_ListA()` connect `test_buttons.c` to `ULONG`, `memcpy`, `DllImport`?**
  _High betweenness centrality (0.102) - this node is a cross-community bridge._
- **Should `SwitchIowaDrivers.sln` be split into smaller, more focused modules?**
  _Cohesion score 0.09538461538461539 - nodes in this community are weakly interconnected._