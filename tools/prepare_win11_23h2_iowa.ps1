<#
.SYNOPSIS
    Prepares a Windows 11 23H2 ARM64 (Build 22631) boot disk (microSD or USB-C SSD)
    for bare-metal Nintendo Switch V2 (Iowa / HAD-001 / T210b01).

.DESCRIPTION
    Enforces Switch V2 ARMv8.0-A ISA constraints (rejects Windows 11 24H2+ Build 26100+),
    partitions the target disk with a GPT layout (FAT32 ESP + NTFS Windows), deploys
    install.wim/esd via DISM, configures offline BCD flags (testsigning, nointegritychecks,
    hypervisorlaunchtype off, UART-A 115200 baud serial kernel debugging over DBG2),
    tunes the offline SYSTEM hive for the 4 GiB LPDDR4X ceiling (fixed 3 GiB pagefile,
    VBS/HVCI/Hibernate disabled, first-boot Memory Compression), and optionally stages
    edk2-switch-iowa bootloader artifacts.

.EXAMPLE
    .\prepare_win11_23h2_iowa.ps1 -DiskNumber 2 -ImagePath D:\sources\install.wim -FirmwareOutDir .\edk2-switch-iowa\out -TargetMedia USB
#>

#Requires -Version 5.1
#Requires -RunAsAdministrator

[CmdletBinding(SupportsShouldProcess = $true)]
param(
    [Parameter(Mandatory = $true)]
    [int]$DiskNumber,

    [Parameter(Mandatory = $true)]
    [string]$ImagePath,

    [ValidateRange(1, 2147483647)]
    [int]$ImageIndex = 1,

    [ValidateRange(1, 2147483647)]
    [int]$EspSizeMB = 512,

    [string]$FirmwareOutDir = "",

    [string]$DriverDir = "",

    # Only these are installed. The others start with Windows and switch pins, 5 V or clocks, or are unfinished:
    # add one only after it has been approved and tested on the console (AGENTS.md).
    [string[]]$Drivers = @("TegraI2cSpb", "SwitchBattery", "SwitchTouchFtm4"),

    [ValidateSet("SD", "USB")]
    [string]$TargetMedia = "USB"
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

function Resolve-WimFile {
    param([string]$InputPath)
    if (-not (Test-Path -LiteralPath $InputPath)) {
        throw "ImagePath does not exist: $InputPath"
    }
    $item = Get-Item -LiteralPath $InputPath
    if ($item.PSIsContainer) {
        foreach ($candidate in @("sources\install.wim", "sources\install.esd", "install.wim", "install.esd")) {
            $full = Join-Path $item.FullName $candidate
            if (Test-Path -LiteralPath $full) {
                return $full
            }
        }
        throw "No install.wim or install.esd found under directory: $InputPath"
    }
    return $item.FullName
}

function Assert-Armv80CompatibleImage {
    param([string]$WimFile, [int]$Index)

    Write-Host "[1/6] Inspecting Windows image metadata ($WimFile, index $Index)..." -ForegroundColor Cyan
    $dismOut = & dism.exe /English /Get-WimInfo /WimFile:"$WimFile" /Index:$Index 2>&1
    if ($LASTEXITCODE -ne 0) {
        throw "DISM Get-WimInfo failed:`n$($dismOut -join "`n")"
    }

    $text = $dismOut -join "`n"
    # Ignore DISM's own Version line above the image metadata.
    $sections = $text -split '(?im)^[ \t]*Index[ \t]*:[ \t]*\d+[ \t]*\r?$', 2
    if ($sections.Count -ne 2) { throw 'DISM did not return an image index.' }
    $text = $sections[1]
    $archMatch = [regex]::Match($text, "(?im)^\s*Architecture\s*:\s*(\S+)")
    $verMatch = [regex]::Match($text, '(?im)^[ \t]*Version[ \t]*:[ \t]*10\.0\.(\d+)(?:\.\d+)?[ \t]*\r?$')
    $nameMatch = [regex]::Match($text, "(?im)^\s*Name\s*:\s*(.+)$")

    if (-not $archMatch.Success) {
        throw "Could not parse Architecture from DISM output.`n$text"
    }
    $arch = $archMatch.Groups[1].Value.Trim().ToLowerInvariant()
    if ($arch -ne "arm64") {
        throw "Unsupported architecture '$arch'. Switch V2 (Iowa) requires ARM64 (AArch64)."
    }

    if (-not $verMatch.Success) {
        throw "Could not parse DISM image Version."
    }
    $buildNumber = [int]$verMatch.Groups[1].Value

    $imageName = if ($nameMatch.Success) { $nameMatch.Groups[1].Value.Trim() } else { "Unknown Edition" }
    Write-Host "      Edition      : $imageName"
    Write-Host "      Architecture : $arch"
    Write-Host "      OS Build     : $buildNumber"

    if ($buildNumber -notin 22621, 22631) {
        throw "Unsupported build $buildNumber. Use ARM64 build 22621 or 22631."
    }
}

function Get-UnusedDriveLetter {
    $used = (Get-Volume | Where-Object { $_.DriveLetter } | ForEach-Object { [string]$_.DriveLetter })
    foreach ($letter in [char[]]([char]'Z'..[char]'E')) {
        if ($used -notcontains [string]$letter) {
            return [string]$letter
        }
    }
    throw "No free drive letters available."
}

$WimFile = Resolve-WimFile -InputPath $ImagePath
Assert-Armv80CompatibleImage -WimFile $WimFile -Index $ImageIndex

if ($FirmwareOutDir) {
    foreach ($fw in @("bl31.bin", "bl33.bin")) {
        $src = Join-Path $FirmwareOutDir $fw
        if (-not (Test-Path -LiteralPath $src -PathType Leaf) -or (Get-Item -LiteralPath $src).Length -eq 0) {
            throw "Missing or empty firmware: $src"
        }
    }
    # Needs Python. Without it, or if the file cannot be read, nothing is proven and the script stops.
    & python (Join-Path $PSScriptRoot "winpe\console\check_sd_protection.py") (Join-Path $FirmwareOutDir "bl33.bin")
    if ($TargetMedia -eq "USB" -and $LASTEXITCODE -ne 0) {
        throw "This firmware is not proven to protect the SD card with your games and saves. Build it without SWITCH_UNPROTECTED_SD."
    }
    if ($TargetMedia -ne "USB" -and $LASTEXITCODE -ne 1) {
        throw "Windows cannot start from microSD with this firmware: it hides the card, or could not be read. Build it with -D SWITCH_UNPROTECTED_SD=TRUE."
    }
}
if ($DriverDir) {
    foreach ($name in $Drivers) {
        if (-not (Test-Path -LiteralPath (Join-Path $DriverDir "$name\$name.inf") -PathType Leaf)) {
            throw "Driver package not found: $DriverDir\$name\$name.inf"
        }
    }
}

Write-Host "[2/6] Verifying target disk #$DiskNumber..." -ForegroundColor Cyan
$disk = Get-Disk -Number $DiskNumber -ErrorAction Stop
if ($disk.IsSystem -or $disk.IsBoot -or $DiskNumber -eq 0) {
    throw "Refusing Disk #$DiskNumber (System=$($disk.IsSystem), Boot=$($disk.IsBoot)). Select an external/target SD or USB disk."
}

$media = (Get-CimInstance -ClassName Win32_DiskDrive -Filter "Index=$DiskNumber").MediaType
Write-Host ("      Target Disk : #{0} | {1} | Bus={2} | {3} | Size={4:N2} GiB" -f `
    $disk.Number, $disk.FriendlyName, $disk.BusType, $media, ($disk.Size / 1GB)) -ForegroundColor Yellow
if ($TargetMedia -eq "USB") {
    if ($disk.BusType -ne "USB") {
        throw "Not a USB drive (Bus=$($disk.BusType)). Internal disks are never erased."
    }
    # A card reader is a USB drive too, and the card in it may be the one with the games and saves.
    if ($media -notin "External hard disk media", "Fixed hard disk media") {
        throw "This is a card reader or a USB stick. Use an external USB SSD or hard disk."
    }
}
elseif ($disk.BusType -ne "SD" -and -not ($disk.BusType -eq "USB" -and $media -like "Removable media*")) {
    throw "Not an SD card (Bus=$($disk.BusType)). Internal disks are never erased."
}

if (-not $PSCmdlet.ShouldProcess("Disk #$DiskNumber ($($disk.FriendlyName))", "Erase and provision Windows")) {
    return
}
$answer = Read-Host "ALL DATA ON DISK #$DiskNumber ($($disk.FriendlyName)) WILL BE ERASED. Type 'IOWA' to continue"
if ($answer -cne "IOWA") {
    throw "Aborted by user."
}
$now = Get-Disk -Number $DiskNumber -ErrorAction Stop
if ($now.UniqueId -ne $disk.UniqueId -or $now.Size -ne $disk.Size) {
    throw "Disk #$DiskNumber is a different disk now. Nothing was erased."
}

Write-Host "[3/6] Creating GPT partition layout ($EspSizeMB MiB FAT32 ESP + NTFS Windows)..." -ForegroundColor Cyan
Clear-Disk -Number $DiskNumber -RemoveData -RemoveOEM -Confirm:$false
Initialize-Disk -Number $DiskNumber -PartitionStyle GPT

$espPart = New-Partition -DiskNumber $DiskNumber -Size ($EspSizeMB * 1MB) `
    -GptType "{c12a7328-f81f-11d2-ba4b-00a0c93ec93b}" -AssignDriveLetter
Format-Volume -Partition $espPart -FileSystem FAT32 -NewFileSystemLabel "SWITCHESP" -Confirm:$false | Out-Null

$winPart = New-Partition -DiskNumber $DiskNumber -UseMaximumSize `
    -GptType "{ebd0a0a2-b9e5-4433-87c0-68b6b72699c7}" -AssignDriveLetter
Format-Volume -Partition $winPart -FileSystem NTFS -NewFileSystemLabel "WIN11IOWA" -Confirm:$false | Out-Null

$EspDrive = $espPart.DriveLetter
$WinDrive = $winPart.DriveLetter
if (-not $EspDrive) {
    $EspDrive = Get-UnusedDriveLetter
    Set-Partition -InputObject $espPart -NewDriveLetter $EspDrive
}
if (-not $WinDrive) {
    $WinDrive = Get-UnusedDriveLetter
    Set-Partition -InputObject $winPart -NewDriveLetter $WinDrive
}
$EspRoot = "${EspDrive}:"
$WinRoot = "${WinDrive}:"
Write-Host "      ESP Partition     : $EspRoot\ (FAT32, $EspSizeMB MiB)"
Write-Host "      Windows Partition : $WinRoot\ (NTFS)"

Write-Host "[4/6] Applying Windows 11 23H2 ARM64 image to $WinRoot\..." -ForegroundColor Cyan
& dism.exe /English /Apply-Image /ImageFile:"$WimFile" /Index:$ImageIndex /ApplyDir:"$WinRoot\"
if ($LASTEXITCODE -ne 0) {
    throw "DISM Apply-Image failed with exit code $LASTEXITCODE"
}

if ($DriverDir) {
    Write-Host "      Injecting unsigned/test-signed ARM64 KMDF drivers from ${DriverDir}: $($Drivers -join ', ')..."
    foreach ($name in $Drivers) {
        & dism.exe /English /Image:"$WinRoot\" /Add-Driver /Driver:"$DriverDir\$name\$name.inf" /ForceUnsigned
        if ($LASTEXITCODE -ne 0) {
            throw "DISM Add-Driver failed for $name with exit code $LASTEXITCODE"
        }
    }
}

Write-Host "[5/6] Installing UEFI boot manager and hardening offline BCD (UART-A serial debug)..." -ForegroundColor Cyan
& bcdboot.exe "$WinRoot\Windows" /s $EspRoot /f UEFI
if ($LASTEXITCODE -ne 0) {
    throw "bcdboot failed with exit code $LASTEXITCODE"
}

$BcdStore = "$EspRoot\EFI\Microsoft\Boot\BCD"
$bcdCommands = @(
    @("/store", $BcdStore, "/set", "{default}", "testsigning", "on"),
    @("/store", $BcdStore, "/set", "{default}", "nointegritychecks", "on"),
    @("/store", $BcdStore, "/set", "{default}", "hypervisorlaunchtype", "off"),
    @("/store", $BcdStore, "/set", "{default}", "debug", "on"),
    @("/store", $BcdStore, "/dbgsettings", "serial", "debugport:1", "baudrate:115200"),
    @("/store", $BcdStore, "/set", "{default}", "bootmenupolicy", "legacy"),
    @("/store", $BcdStore, "/set", "{default}", "bootlog", "yes"),
    @("/store", $BcdStore, "/set", "{default}", "sos", "on"),
    @("/store", $BcdStore, "/set", "{bootmgr}", "displaybootmenu", "yes"),
    @("/store", $BcdStore, "/set", "{bootmgr}", "timeout", "5")
)
foreach ($cmdArgs in $bcdCommands) {
    & bcdedit.exe @cmdArgs
    if ($LASTEXITCODE -ne 0) {
        throw "bcdedit failed: $($cmdArgs -join ' ')"
    }
}

Write-Host "[6/6] Tuning 4 GiB LPDDR4X memory management (fixed 3 GiB pagefile + compression)..." -ForegroundColor Cyan
$SystemHive = "$WinRoot\Windows\System32\config\SYSTEM"
$MountName  = "HKLM\IOWA_OFFLINE_SYS"

& reg.exe load $MountName $SystemHive | Out-Null
if ($LASTEXITCODE -ne 0) {
    throw "Failed to load offline SYSTEM hive: $SystemHive"
}

try {
    $currentIdx = (Get-ItemProperty -Path "Registry::HKEY_LOCAL_MACHINE\IOWA_OFFLINE_SYS\Select" -Name "Current").Current
    $csName = ("ControlSet{0:D3}" -f [int]$currentIdx)
    $csRoot = "Registry::HKEY_LOCAL_MACHINE\IOWA_OFFLINE_SYS\$csName"

    # Fixed 3072 MiB pagefile on C: to protect 4 GiB LPDDR4X without dynamic resize thrashing
    $mmPath = "$csRoot\Control\Session Manager\Memory Management"
    if (-not (Test-Path -LiteralPath $mmPath)) { New-Item -Path $mmPath -Force | Out-Null }
    Set-ItemProperty -Path $mmPath -Name "PagingFiles" -Type MultiString -Value @("C:\pagefile.sys 3072 3072")
    Set-ItemProperty -Path $mmPath -Name "ClearPageFileAtShutdown" -Type DWord -Value 0

    # Disable Hibernate (S4 unsupported; avoids hiberfil.sys eating flash capacity)
    $pwrPath = "$csRoot\Control\Power"
    if (-not (Test-Path -LiteralPath $pwrPath)) { New-Item -Path $pwrPath -Force | Out-Null }
    Set-ItemProperty -Path $pwrPath -Name "HibernateEnabled" -Type DWord -Value 0

    # Ensure VBS / HVCI stay disabled (ARMv8.0-A lacks Nested Virt + preserves 4 GiB RAM)
    $dgPath = "$csRoot\Control\DeviceGuard"
    if (-not (Test-Path -LiteralPath $dgPath)) { New-Item -Path $dgPath -Force | Out-Null }
    Set-ItemProperty -Path $dgPath -Name "EnableVirtualizationBasedSecurity" -Type DWord -Value 0
    $hvciPath = "$dgPath\Scenarios\HypervisorEnforcedCodeIntegrity"
    if (-not (Test-Path -LiteralPath $hvciPath)) { New-Item -Path $hvciPath -Force | Out-Null }
    Set-ItemProperty -Path $hvciPath -Name "Enabled" -Type DWord -Value 0
}
finally {
    [GC]::Collect()
    [GC]::WaitForPendingFinalizers()
    & reg.exe unload $MountName | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "Failed to unload $MountName" }
}

# First-boot setup script to enforce Windows Memory Compression & Page Combining
$SetupScriptsDir = "$WinRoot\Windows\Setup\Scripts"
New-Item -ItemType Directory -Path $SetupScriptsDir -Force | Out-Null

$ConfigureMemPs1 = @'
# Enforce memory compression & page combining for 4 GiB LPDDR4X Switch V2
try {
    powercfg /h off | Out-Null
    Enable-MMAgent -MemoryCompression -PageCombining -ErrorAction SilentlyContinue
} catch {
}
'@
Set-Content -Path "$SetupScriptsDir\Configure-IowaMemory.ps1" -Value $ConfigureMemPs1 -Encoding ASCII

$SetupCompleteCmd = @'
@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%SystemRoot%\Setup\Scripts\Configure-IowaMemory.ps1"
'@
Set-Content -Path "$SetupScriptsDir\SetupComplete.cmd" -Value $SetupCompleteCmd -Encoding ASCII

if ($FirmwareOutDir) {
    Write-Host "      Staging Switch V2 firmware from $FirmwareOutDir onto ESP ($EspRoot\)..."
    $WinxDir = "$EspRoot\switchroot\winx-iowa"
    $IniDir  = "$EspRoot\bootloader\ini"
    New-Item -ItemType Directory -Path $WinxDir -Force | Out-Null
    New-Item -ItemType Directory -Path $IniDir -Force | Out-Null

    foreach ($fw in @("bl31.bin", "bl33.bin")) {
        $src = Join-Path $FirmwareOutDir $fw
        Copy-Item -LiteralPath $src -Destination (Join-Path $WinxDir $fw) -Force
    }

    $iniSrc = Join-Path $FirmwareOutDir "hekate_ipl_iowa.ini"
    if (Test-Path -LiteralPath $iniSrc) {
        Copy-Item -LiteralPath $iniSrc -Destination (Join-Path $IniDir "win11_iowa.ini") -Force
    }

    $usbPrepSrc = Join-Path $FirmwareOutDir "UsbPrepare.efi"
    if ((Test-Path -LiteralPath $usbPrepSrc) -and ($TargetMedia -eq "USB")) {
        $usbDestDir = "$EspRoot\SwitchWOA\Usb"
        New-Item -ItemType Directory -Path $usbDestDir -Force | Out-Null
        Copy-Item -LiteralPath $usbPrepSrc -Destination (Join-Path $usbDestDir "UsbPrepare.efi") -Force
        Write-Warning "The console reads switchroot, bootloader and SwitchWOA from its SD card, not from this drive. SwitchWOA\Usb there also needs tegra210b01_xusb_firmware."
    }
}

Write-Host "`nDONE: Switch V2 (Iowa) Windows 11 23H2 ARM64 media prepared on Disk #$DiskNumber." -ForegroundColor Green
Write-Host "Verify sdmc:/bootloader/sys/l4t/bpmpfw_b01.bin and mtc_tbl_b01.bin are present on your Hekate SD card." -ForegroundColor Yellow
