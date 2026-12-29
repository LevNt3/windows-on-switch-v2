#Requires -RunAsAdministrator
<#
.SYNOPSIS
    Injects compiled Switch V2 (Iowa) ARM64 driver packages into an offline Windows 11 partition.
.DESCRIPTION
    Runs DISM /Add-Driver /ForceUnsigned for each driver in -Drivers against a mounted Windows 11 23H2 ARM64
    system partition, optionally stages console-extracted Broadcom BCM4356A3 Bluetooth HCD
    firmware, and verifies/enables testsigning + nointegritychecks in the ESP BCD store.
.EXAMPLE
    .\inject_drivers_offline.ps1 -WindowsRoot W:\ -DriverDir .\out\ARM64 -EspRoot S:\
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$WindowsRoot,

    [string]$DriverDir = ".\out\ARM64",

    # Only these are installed. The others start with Windows and switch pins, 5 V or clocks, or are unfinished:
    # add one only after it has been approved and tested on the console (AGENTS.md).
    [string[]]$Drivers = @("TegraI2cSpb", "SwitchBattery", "SwitchTouchFtm4"),

    [string]$EspRoot = "",

    [string]$BcmFirmwareHcd = ""
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

function Resolve-ScriptPath {
    param([string]$PathValue)
    if ([System.IO.Path]::IsPathRooted($PathValue)) {
        return $PathValue
    }
    return [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot $PathValue))
}

$WinRootClean = $WindowsRoot.TrimEnd('\', '/')
$KernelCheck = Join-Path $WinRootClean "Windows\System32\ntoskrnl.exe"
if (-not (Test-Path $KernelCheck)) {
    throw "Target volume '$WindowsRoot' does not look like an offline Windows installation (missing Windows\System32\ntoskrnl.exe)."
}

$DriverDirFull = Resolve-ScriptPath $DriverDir
if (-not (Test-Path $DriverDirFull)) {
    throw "Driver staging directory not found: $DriverDirFull (run build_drivers_arm64.ps1 first)."
}

foreach ($name in $Drivers) {
    if (-not (Test-Path (Join-Path $DriverDirFull "$name\$name.inf"))) {
        throw "Driver package not found: $DriverDirFull\$name\$name.inf"
    }
}

Write-Host "[1/4] Injecting $($Drivers -join ', ') from $DriverDirFull via DISM..."
foreach ($name in $Drivers) {
    & dism.exe /English "/Image:$WinRootClean\" /Add-Driver "/Driver:$DriverDirFull\$name\$name.inf" /ForceUnsigned | Out-Host
    if ($LASTEXITCODE -ne 0) {
        throw "DISM /Add-Driver failed for $name with exit code $LASTEXITCODE"
    }
}

Write-Host "[2/4] Listing injected third-party drivers in offline image..."
& dism.exe /English "/Image:$WinRootClean\" /Get-Drivers | Out-Host

if (-not [string]::IsNullOrWhiteSpace($BcmFirmwareHcd)) {
    if (-not (Test-Path $BcmFirmwareHcd)) {
        throw "Specified BCM4356A3 .hcd firmware file does not exist: $BcmFirmwareHcd"
    }
    $BtFwDestDir = Join-Path $WinRootClean "Windows\System32\drivers\SwitchBt"
    New-Item -ItemType Directory -Path $BtFwDestDir -Force | Out-Null
    $BtFwDest = Join-Path $BtFwDestDir "BCM4356A3.hcd"
    Copy-Item -Path $BcmFirmwareHcd -Destination $BtFwDest -Force
    Write-Host "[3/4] Staged console-extracted Broadcom BT firmware: $BtFwDest"
} else {
    Write-Host "[3/4] Skipping BCM4356A3.hcd copy (pass -BcmFirmwareHcd if extracted from your console)."
}
Write-Warning "Reminder: NEVER commit or distribute proprietary Broadcom .hcd/.bin firmware blobs in this repository."

if (-not [string]::IsNullOrWhiteSpace($EspRoot)) {
    $EspClean = $EspRoot.TrimEnd('\', '/')
    $BcdPath = Join-Path $EspClean "EFI\Microsoft\Boot\BCD"
    if (-not (Test-Path $BcdPath)) {
        throw "Offline BCD store not found at: $BcdPath"
    }
    Write-Host "[4/4] Enabling testsigning & nointegritychecks on offline BCD ($BcdPath)..."
    & bcdedit.exe /store "$BcdPath" /set "{default}" testsigning on | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "bcdedit testsigning on failed ($LASTEXITCODE)" }
    & bcdedit.exe /store "$BcdPath" /set "{default}" nointegritychecks on | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "bcdedit nointegritychecks on failed ($LASTEXITCODE)" }
    & bcdedit.exe /store "$BcdPath" /enum "{default}" | Out-Host
} else {
    Write-Host "[4/4] EspRoot omitted; ensure testsigning on was set by tools\prepare_win11_23h2_iowa.ps1."
}

$CerCandidate = Join-Path $DriverDirFull "SwitchIowaTestSign.cer"
Write-Host ""
Write-Host "=== Offline Driver Injection Complete ==="
if (Test-Path $CerCandidate) {
    Write-Host "Note: Because testsigning is ON, test-signed .cat/.sys packages load at boot."
    Write-Host "To remove publisher prompts in Windows, optionally trust $CerCandidate in LocalMachine\Root & LocalMachine\TrustedPublisher (e.g., certutil -addstore Root `"$CerCandidate`" on first boot or via offline SOFTWARE registry hive)."
}
