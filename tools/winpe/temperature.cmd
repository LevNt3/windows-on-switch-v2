@echo off
rem startnet.cmd of heat.wim (make_regression.py). The driver is already running: it is a system-start service.
cd /d "%SystemRoot%\iowa"
echo IOWA temperature test, nothing else is switched on
start "" /b wpeinit.exe
log start
echo.| log
echo [1] temperature test, Windows is up| log
type version.txt | log
echo [2] waiting for the time limit| log
