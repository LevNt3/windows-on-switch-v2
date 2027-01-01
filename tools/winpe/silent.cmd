@echo off
cd /d "%SystemRoot%\iowa"
start "" /b wpeinit.exe
log wait 14
reg import trust.reg >nul
log start
echo [1] silent test, Wi-Fi handoff and silent audio| log
type version.txt | log
pnputil /enum-devices /instanceid "ACPI\SWOA0D01\0" 2>&1 | log
pnputil /enum-devices /class USB 2>&1 | log
drvload TegraI2cSpb.inf 2>&1 | log
drvload TegraGpio.inf 2>&1 | log
drvload SwitchFan.inf 2>&1 | log
rem The driver fills this in at its first measurement. Runs 2 to 4 looked before that.
for /l %%i in (1,1,15) do reg query HKLM\HARDWARE\DEVICEMAP\IowaFan /v Duty >nul 2>&1 || log wait 1
pnputil /enum-devices /instanceid "ACPI\SWOA0101\0" 2>&1 | log
reg query HKLM\HARDWARE\DEVICEMAP\IowaFan 2>&1 | log
echo Loading silent audio | log
drvload SwitchAudio.inf 2>&1 | log
log wait 5
pnputil /enum-devices /instanceid "ACPI\IOWA0C01\0" 2>&1 | log
pnputil /enum-interfaces /class {6994AD04-93EF-11D0-A3CC-00A0C9223196} 2>&1 | log
play-silence.exe | log
reg query HKLM\HARDWARE\DEVICEMAP\IowaAudio 2>&1 | log
reg query HKLM\HARDWARE\DEVICEMAP\IowaFan 2>&1 | log
pnputil /enum-drivers 2>&1 | log
echo [2] done, silent test finished| log
