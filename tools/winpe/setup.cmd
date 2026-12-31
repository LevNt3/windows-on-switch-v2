@echo off
rem startnet.cmd of setup.wim: finishes a Windows card on the console, so that no Windows PC is needed. The card comes from
rem prepare_win11_23h2_iowa.sh --media sd --setup-media. This adds the drivers, trusts their certificate and makes the boot
rem settings. It can run again after a failure. The internal storage is hidden by the firmware, and only drives that have
rem both parts of such a card are used.
cd /d "%SystemRoot%\iowa"
echo IOWA Windows setup. Leave the charger connected and the card in.
start "" /b wpeinit.exe
reg import trust.reg >nul
log start
echo [1] Setup, WinPE is up %time%| log
type version.txt | log
drvload nvtsdhc.inf 2>&1 | log
set win=
set boot=
set failed=
for /l %%i in (1,1,30) do call :find
if not defined win goto nocard
if not defined boot goto nocard
echo [2] Windows is on %win%, the start files are on %boot% Adding drivers, this takes some minutes %time%| log
call :do dism /image:%win%\ /scratchdir:%win%\Windows\Temp /add-driver /driver:%SystemRoot%\iowa /forceunsigned
echo [3] Changing the settings of the installed Windows %time%| log
call :do reg load HKLM\IowaSoftware %win%\Windows\System32\config\SOFTWARE
call :do reg copy HKLM\SOFTWARE\Microsoft\SystemCertificates\ROOT\Certificates HKLM\IowaSoftware\Microsoft\SystemCertificates\ROOT\Certificates /s /f
call :do reg copy HKLM\SOFTWARE\Microsoft\SystemCertificates\TrustedPublisher\Certificates HKLM\IowaSoftware\Microsoft\SystemCertificates\TrustedPublisher\Certificates /s /f
call :do reg unload HKLM\IowaSoftware
call :do reg load HKLM\IowaSystem %win%\Windows\System32\config\SYSTEM
for %%s in (nvtsdhc sdbus sdstor) do call :do reg add HKLM\IowaSystem\ControlSet001\Services\%%s /v Start /t REG_DWORD /d 0 /f
call :do reg unload HKLM\IowaSystem
echo [4] Making the boot settings %time%| log
set store=%boot%\EFI\Microsoft\Boot\BCD
call :do bcdboot %win%\Windows /s %boot% /f UEFI
call :do bcdedit /store %store% /set {default} testsigning on
call :do bcdedit /store %store% /set {default} nointegritychecks on
call :do bcdedit /store %store% /set {default} hypervisorlaunchtype off
call :do bcdedit /store %store% /set {default} bootmenupolicy legacy
call :do bcdedit /store %store% /set {bootmgr} displaybootmenu yes
call :do bcdedit /store %store% /set {bootmgr} timeout 5
call :do dism /image:%win%\ /get-drivers /format:table
call :do bcdedit /store %store% /enum all
if defined failed goto failed
echo [5] SETUP PASSED %time%| log
echo The console switches off now. If the screen is still on after a minute, hold POWER for 12 seconds.
log wait 20
wpeutil shutdown
goto :eof
:do
%* > out.txt 2>&1
set result=%errorlevel%
type out.txt | log
if not %result%==0 set failed=1
if not %result%==0 echo FAILED with code %result%: %*| log
goto :eof
:find
if defined win if defined boot goto :eof
for %%d in (C D E F G H I) do if exist %%d:\Windows\Panther\iowa-setup.txt set win=%%d:
for %%d in (C D E F G H I) do if exist %%d:\iowa-setup.txt set boot=%%d:
if defined win if defined boot goto :eof
log wait 1
goto :eof
:nocard
echo No complete Windows card found: Windows "%win%", start files "%boot%"| log
pnputil /enum-devices /instanceid "ACPI\NVDA0101\0" 2>&1 | log
pnputil /enum-devices /class DiskDrive 2>&1 | log
:failed
echo [5] SETUP FAILED %time%| log
echo Take a photo of this screen, then hold POWER for 12 seconds.
