<#
.SYNOPSIS
    Builds and test-signs all 10 clean-room Switch V2 (Iowa / T210b01) ARM64 kernel drivers.
.DESCRIPTION
    Locates MSBuild (Visual Studio 2022) and Windows 10/11 WDK tools (inf2cat.exe,
    signtool.exe, makecert.exe / New-SelfSignedCertificate), compiles SwitchIowaDrivers.sln
    for ARM64, stages each driver package (.sys + .inf), generates ARM64 catalog (.cat)
    files, and test-signs all binaries and catalogs for Windows 11 23H2 ARM64 (testsigning on).
.EXAMPLE
    .\build_drivers_arm64.ps1
.EXAMPLE
    .\build_drivers_arm64.ps1 -Configuration Debug -OutputDir .\out\ARM64-Debug -SkipSign
#>
[CmdletBinding()]
param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",

    [ValidateSet("ARM64")]
    [string]$Platform = "ARM64",

    [string]$OutputDir = ".\out\ARM64",

    [string]$CertSubject = "CN=SwitchIowaTestSign",

    [string]$CertStore = "Cert:\CurrentUser\My",

    [switch]$SkipSign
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

function Find-MsBuild {
    $cmd = Get-Command "msbuild.exe" -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }

    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $found = & $vswhere -latest -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe" 2>$null | Select-Object -First 1
        if ($found -and (Test-Path $found)) {
            return $found
        }
    }

    throw "msbuild.exe not found. Run from a VS 2022 Developer PowerShell with Windows 11 WDK installed."
}

function Find-WdkTool {
    param(
        [Parameter(Mandatory = $true)][string]$ToolName,
        [switch]$Optional
    )

    $cmd = Get-Command $ToolName -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }

    $kitsRoots = @(
        (Join-Path ${env:ProgramFiles(x86)} "Windows Kits\10\bin"),
        (Join-Path $env:ProgramFiles "Windows Kits\10\bin")
    )

    foreach ($root in $kitsRoots) {
        if (-not (Test-Path $root)) { continue }
        $versions = Get-ChildItem -Path $root -Directory -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -match '^\d+\.\d+\.\d+\.\d+$' } |
            Sort-Object { [version]$_.Name } -Descending
        foreach ($ver in $versions) {
            foreach ($arch in @("x64", "arm64", "x86")) {
                $candidate = Join-Path $ver.FullName "$arch\$ToolName"
                if (Test-Path $candidate) { return $candidate }
            }
        }
        foreach ($arch in @("x64", "arm64", "x86")) {
            $candidate = Join-Path $root "$arch\$ToolName"
            if (Test-Path $candidate) { return $candidate }
        }
    }

    if ($Optional) { return $null }
    throw "Required WDK tool '$ToolName' not found under Windows Kits\10\bin or PATH."
}

function Get-OrCreateTestCert {
    param(
        [string]$Subject,
        [string]$StorePath,
        [string]$CerExportPath,
        [string]$MakeCertExe
    )

    $existing = Get-ChildItem -Path $StorePath -CodeSigningCert -ErrorAction SilentlyContinue |
        Where-Object { $_.Subject -eq $Subject -and $_.NotAfter -gt (Get-Date).AddDays(7) } |
        Sort-Object NotAfter -Descending |
        Select-Object -First 1

    if (-not $existing) {
        Write-Host "[CERT] Creating SHA-256 test-signing certificate '$Subject' in $StorePath..."
        if (Get-Command "New-SelfSignedCertificate" -ErrorAction SilentlyContinue) {
            $existing = New-SelfSignedCertificate `
                -Type CodeSigningCert `
                -Subject $Subject `
                -KeyAlgorithm RSA `
                -KeyLength 2048 `
                -HashAlgorithm SHA256 `
                -KeyExportPolicy Exportable `
                -CertStoreLocation $StorePath `
                -NotAfter (Get-Date).AddYears(5)
        } elseif ($MakeCertExe) {
            $storeName = ($StorePath -split '\\')[-1]
            & $MakeCertExe -r -pe -ss $storeName -n "$Subject" -eku 1.3.6.1.5.5.7.3.3 -a sha256 "$CerExportPath" | Out-Host
            if ($LASTEXITCODE -ne 0) {
                throw "makecert.exe failed with exit code $LASTEXITCODE"
            }
            $existing = Get-ChildItem -Path $StorePath -CodeSigningCert |
                Where-Object { $_.Subject -eq $Subject } |
                Sort-Object NotAfter -Descending |
                Select-Object -First 1
        } else {
            throw "Neither New-SelfSignedCertificate nor makecert.exe is available to create a test cert."
        }
    } else {
        Write-Host "[CERT] Reusing existing certificate $($existing.Thumbprint) ($Subject)."
    }

    $cerDir = Split-Path -Parent $CerExportPath
    if (-not (Test-Path $cerDir)) {
        New-Item -ItemType Directory -Path $cerDir -Force | Out-Null
    }
    Export-Certificate -Cert $existing -FilePath $CerExportPath -Type CERT -Force | Out-Null
    Write-Host "[CERT] Exported public cert: $CerExportPath"
    return $existing
}

$SolutionPath = Join-Path $PSScriptRoot "SwitchIowaDrivers.sln"
if (-not (Test-Path $SolutionPath)) {
    throw "Solution file not found: $SolutionPath"
}

$OutRoot = Resolve-ScriptPath $OutputDir
$MsBuildExe = Find-MsBuild
$Inf2CatExe = Find-WdkTool -ToolName "inf2cat.exe"
$SignToolExe = if (-not $SkipSign) { Find-WdkTool -ToolName "signtool.exe" } else { $null }
$MakeCertExe = if (-not $SkipSign) { Find-WdkTool -ToolName "makecert.exe" -Optional } else { $null }

Write-Host "[1/4] Building SwitchIowaDrivers.sln ($Configuration|$Platform) with MSBuild..."
& $MsBuildExe $SolutionPath `
    /m `
    "/p:Configuration=$Configuration" `
    "/p:Platform=$Platform" `
    /p:SignMode=Off `
    /p:EnableInf2cat=false | Out-Host

if ($LASTEXITCODE -ne 0) {
    throw "MSBuild failed with exit code $LASTEXITCODE"
}

$Drivers = @(
    @{ Name = "TegraI2cSpb";      Inf = "TegraI2cSpb.inf" },
    @{ Name = "TegraGpio";        Inf = "TegraGpio.inf" },
    @{ Name = "SwitchFan";        Inf = "SwitchFan.inf" },
    @{ Name = "SwitchBattery";    Inf = "SwitchBattery.inf" },
    @{ Name = "SwitchTouchFtm4";  Inf = "SwitchTouchFtm4.inf" },
    @{ Name = "TegraUartSerCx";   Inf = "TegraUartSerCx.inf" },
    @{ Name = "SwitchJoyConRail"; Inf = "SwitchJoyConRail.inf" },
    @{ Name = "SwitchBtHci";      Inf = "SwitchBtHci.inf" },
    @{ Name = "SwitchWifiNet";    Inf = "SwitchWifiNet.inf" },
    @{ Name = "SwitchAudio";      Inf = "SwitchAudio.inf" }
)

$TestCert = $null
$CertCn = ($CertSubject -replace '^\s*CN\s*=\s*', '').Trim()
if (-not $SkipSign) {
    $CerPath = Join-Path $OutRoot "SwitchIowaTestSign.cer"
    $TestCert = Get-OrCreateTestCert -Subject $CertSubject -StorePath $CertStore -CerExportPath $CerPath -MakeCertExe $MakeCertExe
}

Write-Host "[2/4] Staging driver packages into $OutRoot..."
$Packaged = @()
foreach ($drv in $Drivers) {
    $name = $drv.Name
    $buildDir = Join-Path $PSScriptRoot "build\$Platform\$Configuration\$name"
    $sysPath = Join-Path $buildDir "$name.sys"
    $infPath = Join-Path $buildDir $drv.Inf
    if (-not (Test-Path $sysPath)) {
        throw "Expected compiled binary missing: $sysPath"
    }
    if (-not (Test-Path $infPath)) {
        throw "Expected INF file missing in build output: $infPath"
    }

    $pkgDir = Join-Path $OutRoot $name
    New-Item -ItemType Directory -Path $pkgDir -Force | Out-Null
    Copy-Item -Path $sysPath -Destination $pkgDir -Force
    Copy-Item -Path $infPath -Destination $pkgDir -Force

    $pdbPath = Join-Path $buildDir "$name.pdb"
    if (Test-Path $pdbPath) {
        Copy-Item -Path $pdbPath -Destination $pkgDir -Force
    }

    Write-Host "[3/4] Generating ARM64 catalog for $name..."
    & $Inf2CatExe "/driver:$pkgDir" /os:10_VB_ARM64 /uselocaltime | Out-Host
    if ($LASTEXITCODE -ne 0) {
        throw "inf2cat failed for $name with exit code $LASTEXITCODE"
    }

    $catFiles = Get-ChildItem -Path $pkgDir -Filter "*.cat"
    if (-not $SkipSign) {
        Write-Host "[4/4] Test-signing $name (.sys + .cat)..."
        $targets = @((Join-Path $pkgDir "$name.sys"))
        foreach ($cat in $catFiles) { $targets += $cat.FullName }
        foreach ($t in $targets) {
            & $SignToolExe sign /fd SHA256 /s My /n "$CertCn" /sha1 $TestCert.Thumbprint "$t" | Out-Host
            if ($LASTEXITCODE -ne 0) {
                throw "signtool failed for $t with exit code $LASTEXITCODE"
            }
        }
    }

    $Packaged += [PSCustomObject]@{
        Driver  = $name
        Package = $pkgDir
        Catalog = ($catFiles | Select-Object -First 1 -ExpandProperty Name)
        Signed  = (-not $SkipSign)
    }
}

Write-Host ""
Write-Host "=== Packaged Switch V2 (Iowa) ARM64 Drivers ==="
$Packaged | Format-Table -AutoSize
Write-Host "Next: Run as Administrator to inject into your mounted Windows 11 ARM64 volume:"
Write-Host "  .\inject_drivers_offline.ps1 -WindowsRoot W:\ -DriverDir `"$OutRoot`""
