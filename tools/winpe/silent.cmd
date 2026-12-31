@echo off
cd /d "%SystemRoot%\iowa"
start "" /b wpeinit.exe
ping -n 15 127.0.0.1 >nul
reg import trust.reg >nul
log start
echo [1] silent test, Wi-Fi handoff and silent audio| log
type version.txt | log
pnputil /enum-devices /instanceid "ACPI\SWOA0D01\0" 2>&1 | log
pnputil /enum-devices /class USB 2>&1 | log
drvload TegraI2cSpb.inf 2>&1 | log
drvload TegraGpio.inf 2>&1 | log
drvload SwitchFan.inf 2>&1 | log
ping -n 5 127.0.0.1 >nul
rem The driver fills this in at its first measurement. Runs 2 and 3 probably looked before that.
reg query HKLM\HARDWARE\DEVICEMAP\IowaFan /v Duty >nul 2>&1
if errorlevel 1 ping -n 6 127.0.0.1 >nul
pnputil /enum-devices /instanceid "ACPI\SWOA0101\0" 2>&1 | log
reg query HKLM\HARDWARE\DEVICEMAP\IowaFan 2>&1 | log
echo Loading silent audio | log
drvload SwitchAudio.inf 2>&1 | log
ping -n 6 127.0.0.1 >nul
pnputil /enum-devices /instanceid "ACPI\IOWA0C01\0" 2>&1 | log
reg query HKLM\HARDWARE\DEVICEMAP\IowaFan 2>&1 | log
pnputil /enum-drivers 2>&1 | log
echo [2] done, silent test finished| log
