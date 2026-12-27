@echo off
cd /d "%SystemRoot%\System32"
echo IOWA v2 - starting WinPE
ver
echo CPU %PROCESSOR_ARCHITECTURE%    Logical processors %NUMBER_OF_PROCESSORS%
start "" /b wpeinit.exe
if exist "%SystemRoot%\iowa\touch-keys.exe" (
    start "" /b "%SystemRoot%\iowa\touch-keys.exe"
    echo Touch keyboard is starting. Type iowa-info for the hardware report.
    exit /b
)
echo Starting hardware report...
iowa-info.exe
set "report_code=%errorlevel%"
echo IOWA v2 - diagnostics exited with code %report_code%
ver
echo CPU %PROCESSOR_ARCHITECTURE%    Logical processors %NUMBER_OF_PROCESSORS%
echo Photograph this screen including the error above.
