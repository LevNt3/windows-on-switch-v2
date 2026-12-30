# Runs the disk checks of prepare_win11_23h2_iowa.ps1 against pretend disks: pwsh -NoProfile -File tools/test_media_disk.ps1
# Every command that could touch a disk is replaced. It also works on Linux, which has none of the real ones.
$ErrorActionPreference = "Stop"
$image = (New-TemporaryFile).FullName
$global:erased = $false

function dism.exe {
    $global:LASTEXITCODE = 0
    "Version: 10.0.1", "Index : 1", "Name : Pretend", "Architecture : arm64", "Version : 10.0.22631"
}
function Get-Disk {
    $global:asked++
    $id = if ($swap -and $global:asked -gt 1) { "other" } else { "same" }
    [pscustomobject]@{ Number = 2; FriendlyName = "Pretend SSD"; BusType = $bus; Size = 1TB; UniqueId = $id; IsSystem = $system; IsBoot = $boot }
}
function Get-CimInstance { [pscustomobject]@{ MediaType = $media } }
function Read-Host { param($Prompt) $global:shown += $Prompt; $answer }
function Write-Host { param($Object, $ForegroundColor) $global:shown += $Object }
function Clear-Disk { $global:erased = $true; throw "ERASED" }
foreach ($name in "Initialize-Disk", "New-Partition", "Format-Volume", "Set-Partition", "bcdboot.exe", "bcdedit.exe", "reg.exe") {
    Set-Item "function:$name" { $global:erased = $true; throw "ERASED" }
}

function Test-Disk {
    param($bus, $media, $expected, $target = "USB", $answer = "IOWA", $number = 2, $system = $false, $boot = $false, $swap = $false)
    $global:erased = $false; $global:asked = 0; $global:shown = ""
    $result = "nothing"
    try { & "$PSScriptRoot/prepare_win11_23h2_iowa.ps1" -DiskNumber $number -ImagePath $image -TargetMedia $target } catch { $result = "$_" }
    if ($result -notlike "*$expected*" -or $global:erased -ne ($expected -eq "ERASED")) {
        throw "$bus, $media, $target, '$answer': got '$result', expected '$expected', erased: $global:erased"
    }
    if ($global:erased -and ($global:shown -notlike "*Pretend SSD*1,024.00 GiB*" -or $global:shown -notlike "*ALL DATA*")) {
        throw "Erased without showing the name and size and asking: $global:shown"
    }
}

$ssd = "External hard disk media"; $fixed = "Fixed hard disk media"; $card = "Removable Media"
Test-Disk USB $ssd "ERASED"
Test-Disk USB $fixed "ERASED"
foreach ($no in "", "iowa", "yes") { Test-Disk USB $ssd "Aborted" -answer $no }
foreach ($bus in "NVMe", "SATA", "RAID", "MMC", "SD", "Unknown") { Test-Disk $bus $fixed "Not a USB drive" }
foreach ($bus in "NVMe", "SATA", "RAID", "MMC", "Unknown") {
    Test-Disk $bus $fixed "Not an SD card" -target SD
    Test-Disk $bus $card "Not an SD card" -target SD
}
Test-Disk USB $card "card reader or a USB stick"
Test-Disk USB $null "card reader or a USB stick"
Test-Disk USB $card "ERASED" -target SD
Test-Disk SD $card "ERASED" -target SD
Test-Disk USB $ssd "Not an SD card" -target SD
Test-Disk USB $ssd "Refusing" -number 0
Test-Disk USB $ssd "Refusing" -system $true
Test-Disk USB $ssd "Refusing" -boot $true
Test-Disk USB $ssd "different disk" -swap $true
Remove-Item $image
"disk checks passed"
