@echo off
cd /d "%SystemRoot%\iowa"
start "" /b wpeinit.exe
ping -n 15 127.0.0.1 >nul
reg import trust.reg >nul
log start
echo [1] rails test, Windows is up| log
type version.txt | log
drvload TegraI2cSpb.inf 2>&1 | log
drvload TegraGpio.inf 2>&1 | log
drvload SwitchFan.inf 2>&1 | log
ping -n 5 127.0.0.1 >nul
reg query HKLM\HARDWARE\DEVICEMAP\IowaFan 2>&1 | log
echo [2] Starting UART-B and C only| log
drvload TegraUartSerCx.inf 2>&1 | log
pnputil /enum-devices /instanceid "ACPI\NVDA0100\1" 2>&1 | log
pnputil /enum-devices /instanceid "ACPI\NVDA0100\2" 2>&1 | log
echo [3] Powering the rails| log
drvload SwitchJoyConRail.inf 2>&1 | log
ping -n 9 127.0.0.1 >nul
pnputil /enum-devices /instanceid "ACPI\IOWA0A01\0" 2>&1 | log
pnputil /enum-devices /instanceid "ACPI\IOWA0A02\1" 2>&1 | log
reg query HKLM\HARDWARE\DEVICEMAP\IowaRails 2>&1 | log
ping -n 11 127.0.0.1 >nul
reg query HKLM\HARDWARE\DEVICEMAP\IowaRails 2>&1 | log
reg query HKLM\HARDWARE\DEVICEMAP\IowaRails /v LeftReports >nul 2>&1
if errorlevel 1 echo Left missing or no valid reports| log
reg query HKLM\HARDWARE\DEVICEMAP\IowaRails /v RightReports >nul 2>&1
if errorlevel 1 echo Right missing or no valid reports| log
reg query HKLM\HARDWARE\DEVICEMAP\IowaFan 2>&1 | log
pnputil /enum-drivers 2>&1 | log
echo [4] done, still running| log
