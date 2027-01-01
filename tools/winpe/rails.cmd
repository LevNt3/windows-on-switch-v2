@echo off
cd /d "%SystemRoot%\iowa"
start "" /b wpeinit.exe
log wait 14
reg import trust.reg >nul
log start
echo [1] rails test, Windows is up %time%| log
type version.txt | log
drvload TegraI2cSpb.inf 2>&1 | log
drvload TegraGpio.inf 2>&1 | log
drvload SwitchBattery.inf 2>&1 | log
drvload SwitchFan.inf 2>&1 | log
rem The driver fills this in at its first measurement. Runs 2 to 4 looked before that.
for /l %%i in (1,1,15) do reg query HKLM\HARDWARE\DEVICEMAP\IowaFan /v Duty >nul 2>&1 || log wait 1
reg query HKLM\HARDWARE\DEVICEMAP\IowaFan 2>&1 | log
echo [2] Starting UART-B and C only %time%| log
drvload TegraUartSerCx.inf 2>&1 | log
pnputil /enum-devices /instanceid "ACPI\NVDA0100\1" 2>&1 | log
pnputil /enum-devices /instanceid "ACPI\NVDA0100\2" 2>&1 | log
echo Power before the rails %time%| log
battery-info.exe 1 > power.txt
set before=%errorlevel%
type power.txt | log
if %before%==0 goto off
rem The driver switches 5 V on when its device starts, so the right side stays disabled at first.
pnputil /disable-device "ACPI\IOWA0A02\1" 2>&1 | log
echo [3] Powering the left rail %time%| log
drvload SwitchJoyConRail.inf 2>&1 | log
pnputil /enum-devices /instanceid "ACPI\IOWA0A02\1" 2>&1 | log
battery-info.exe %before% > power.txt
set now=%errorlevel%
type power.txt | log
if %now%==0 goto off
log wait 8
echo Powering the right rail %time%| log
pnputil /enable-device "ACPI\IOWA0A02\1" 2>&1 | log
battery-info.exe %before% > power.txt
set now=%errorlevel%
type power.txt | log
if %now%==0 goto off
rem Three tries at 3 Mbaud, then 1 Mbaud: about 6 seconds.
log wait 8
pnputil /enum-devices /instanceid "ACPI\IOWA0A01\0" 2>&1 | log
pnputil /enum-devices /instanceid "ACPI\IOWA0A02\1" 2>&1 | log
reg query HKLM\HARDWARE\DEVICEMAP\IowaRails 2>&1 | log
log wait 12
reg query HKLM\HARDWARE\DEVICEMAP\IowaRails 2>&1 | log
reg query HKLM\HARDWARE\DEVICEMAP\IowaRails /v LeftReports >nul 2>&1
if errorlevel 1 echo Left missing or no valid reports| log
reg query HKLM\HARDWARE\DEVICEMAP\IowaRails /v RightReports >nul 2>&1
if errorlevel 1 echo Right missing or no valid reports| log
if exist SwitchAudio.inf call :audio
:end
reg query HKLM\HARDWARE\DEVICEMAP\IowaFan 2>&1 | log
pnputil /enum-drivers 2>&1 | log
echo [5] done, still running %time%| log
goto :eof
:off
echo POWER CHECK FAILED, both rails off %time%| log
pnputil /disable-device "ACPI\IOWA0A01\0" 2>&1 | log
pnputil /disable-device "ACPI\IOWA0A02\1" 2>&1 | log
reg query HKLM\HARDWARE\DEVICEMAP\IowaRails 2>&1 | log
goto end
:audio
echo [4] The Joy-Con result is complete, loading silent audio %time%| log
drvload SwitchAudio.inf 2>&1 | log
log wait 5
pnputil /enum-devices /instanceid "ACPI\IOWA0C01\0" 2>&1 | log
pnputil /enum-interfaces /class {6994AD04-93EF-11D0-A3CC-00A0C9223196} 2>&1 | log
reg query HKLM\HARDWARE\DEVICEMAP\IowaRails 2>&1 | log
play-silence.exe | log
reg query HKLM\HARDWARE\DEVICEMAP\IowaAudio 2>&1 | log
goto :eof
