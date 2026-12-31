@echo off
rem startnet.cmd of run7.wim: somebody presses what the screen names. No long waits, because the test firmware restarts after 180 s.
cd /d "%SystemRoot%\iowa"
start "" /b wpeinit.exe
reg import trust.reg >nul
log start
echo [1] rails test, Windows is up %time%| log
echo Please wait. The button test starts in about 20 seconds.
type version.txt | log
drvload TegraI2cSpb.inf 2>&1 | log
drvload TegraGpio.inf 2>&1 | log
drvload SwitchBattery.inf 2>&1 | log
drvload SwitchFan.inf 2>&1 | log
for /l %%i in (1,1,15) do reg query HKLM\HARDWARE\DEVICEMAP\IowaFan /v Duty >nul 2>&1 || log wait 1
reg query HKLM\HARDWARE\DEVICEMAP\IowaFan 2>&1 | log
drvload TegraUartSerCx.inf 2>&1 | log
echo [2] Power before the rails %time%| log
battery-info.exe 1 > power.txt
set before=%errorlevel%
type power.txt | log
if %before%==0 goto off
echo [3] Powering both rails, as in runs 2 to 5 %time%| log
drvload SwitchJoyConRail.inf 2>&1 | log
battery-info.exe %before% > power.txt
set now=%errorlevel%
type power.txt | log
if %now%==0 goto off
reg query HKLM\HARDWARE\DEVICEMAP\IowaRails 2>&1 | log
pnputil /enum-drivers 2>&1 | log
echo [4] Button test %time%| log
buttons.exe | log
reg query HKLM\HARDWARE\DEVICEMAP\IowaRails 2>&1 | log
:end
reg query HKLM\HARDWARE\DEVICEMAP\IowaFan 2>&1 | log
echo [5] done, still running %time%| log
goto :eof
:off
echo POWER CHECK FAILED, both rails off %time%| log
pnputil /disable-device "ACPI\IOWA0A01\0" 2>&1 | log
pnputil /disable-device "ACPI\IOWA0A02\1" 2>&1 | log
reg query HKLM\HARDWARE\DEVICEMAP\IowaRails 2>&1 | log
goto end
