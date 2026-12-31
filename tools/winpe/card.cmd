@echo off
rem startnet.cmd of card.wim: reads the SD card with a driver that refuses every write. For a card without games and saves
rem and the firmware built with SWITCH_UNPROTECTED_SD. The card needs \iowa-pattern.bin from the folder of this image.
cd /d "%SystemRoot%\iowa"
echo IOWA SD card test, read only
start "" /b wpeinit.exe
reg import trust.reg >nul
log start
echo [1] SD card test, Windows is up %time%| log
type version.txt | log
drvload nvtsdhc.inf 2>&1 | log
echo [2] Reading 32 MB from the card %time%| log
card-check.exe > result.txt
set result=%errorlevel%
type result.txt | log
pnputil /enum-devices /instanceid "ACPI\NVDA0101\0" 2>&1 | log
pnputil /enum-devices /class DiskDrive 2>&1 | log
if %result%==0 echo [3] SD CARD TEST PASSED %time%| log
if not %result%==0 echo [3] SD CARD TEST FAILED %time%| log
