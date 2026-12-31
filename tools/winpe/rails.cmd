@echo off
cd /d "%SystemRoot%\iowa"
start "" /b wpeinit.exe
ping -n 15 127.0.0.1 >nul
reg import trust.reg >nul
log start
echo [1] rails test, Windows is up %time%| log
type version.txt | log
drvload TegraI2cSpb.inf 2>&1 | log
drvload TegraGpio.inf 2>&1 | log
drvload SwitchFan.inf 2>&1 | log
ping -n 5 127.0.0.1 >nul
rem The driver fills this in at its first measurement. Runs 2 and 3 probably looked before that.
reg query HKLM\HARDWARE\DEVICEMAP\IowaFan /v Duty >nul 2>&1
if errorlevel 1 ping -n 6 127.0.0.1 >nul
reg query HKLM\HARDWARE\DEVICEMAP\IowaFan 2>&1 | log
echo [2] Starting UART-B and C only %time%| log
drvload TegraUartSerCx.inf 2>&1 | log
pnputil /enum-devices /instanceid "ACPI\NVDA0100\1" 2>&1 | log
pnputil /enum-devices /instanceid "ACPI\NVDA0100\2" 2>&1 | log
echo [3] Powering the rails %time%| log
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
if exist SwitchAudio.inf call :audio
reg query HKLM\HARDWARE\DEVICEMAP\IowaFan 2>&1 | log
pnputil /enum-drivers 2>&1 | log
echo [5] done, still running %time%| log
goto :eof
:audio
echo [4] The Joy-Con result is complete, loading silent audio %time%| log
drvload SwitchAudio.inf 2>&1 | log
ping -n 6 127.0.0.1 >nul
pnputil /enum-devices /instanceid "ACPI\IOWA0C01\0" 2>&1 | log
pnputil /enum-interfaces /class {6994AD04-93EF-11D0-A3CC-00A0C9223196} 2>&1 | log
reg query HKLM\HARDWARE\DEVICEMAP\IowaRails 2>&1 | log
goto :eof
