@echo off
rem startnet.cmd of regress.wim (make_regression.py): battery and touch, no user needed.
cd /d "%SystemRoot%\iowa"
echo IOWA regression test
start "" /b wpeinit.exe
ping -n 15 127.0.0.1 >nul
reg import trust.reg >nul
log start
echo.| log
echo [1] regression test, Windows is up| log
type version.txt | log
echo [2] loading the I2C driver| log
drvload TegraI2cSpb.inf 2>&1 | log
call :show SWOA0201\1
call :show SWOA0201\3
if exist SwitchFan.inf call :fan
echo [3] loading the battery driver| log
drvload SwitchBattery.inf 2>&1 | log
call :show IOWA0301\0
battery-info.exe 2>&1 | log
echo [4] loading the touch driver| log
drvload SwitchTouchFtm4.inf 2>&1 | log
call :show IOWA0501\0
reg query HKLM\HARDWARE\DEVICEMAP\IowaTouch /v ModeStatus 2>&1 | log
echo [5] starting the touch keyboard, then waiting 15 seconds| log
start "" /b touch-keys.exe
ping -n 16 127.0.0.1 >nul
pnputil /enum-devices /class HIDClass 2>&1 | log
echo [6] reading both again| log
battery-info.exe 2>&1 | log
call :show IOWA0501\0
pnputil /enum-drivers 2>&1 | log
if exist SwitchFan.inf reg query HKLM\HARDWARE\DEVICEMAP\IowaFan 2>&1 | log
echo [7] done, still running| log
goto :eof
:show
echo %1| log
pnputil /enum-devices /instanceid "ACPI\%1" > %TEMP%\dev.txt
find "Status" < %TEMP%\dev.txt | log
find "Problem" < %TEMP%\dev.txt | log
find "Driver Name" < %TEMP%\dev.txt | log
goto :eof

:fan
drvload TegraGpio.inf 2>&1 | log
call :show SWOA0101\0
echo Loading the fan driver| log
drvload SwitchFan.inf 2>&1 | log
ping -n 6 127.0.0.1 >nul
call :show IOWA0401\0
reg query HKLM\HARDWARE\DEVICEMAP\IowaFan /v StartupRPM >nul 2>&1
if errorlevel 1 echo StartupRPM not measured| log
reg query HKLM\HARDWARE\DEVICEMAP\IowaFan 2>&1 | log
goto :eof
