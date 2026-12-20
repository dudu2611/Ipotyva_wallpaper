# SPDX-License-Identifier: GPL-3.0-or-later
# Builds a signed-ready per-user Ipotyva MSI installer using WiX CLI (v6 or v7).
param(
    [ValidateSet('x64', 'arm64')]
    [string]$Arch = 'x64',
    [string]$Version = '1.0.0',
    [string]$WixExe = '',
    [switch]$AcceptWix7Eula
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$binPath = Join-Path $root "build\$Arch\src\Release\Ipotyva.exe"
if (-not (Test-Path $binPath)) {
    throw "Release binary not found at $binPath. Build '$Arch-release' first."
}

if (-not $WixExe) {
    $cmd = Get-Command wix -ErrorAction SilentlyContinue
    if ($cmd) {
        $WixExe = $cmd.Source
    } else {
        $found = Get-ChildItem 'C:\Program Files\WiX Toolset*' -Recurse -Filter 'wix.exe' -ErrorAction SilentlyContinue |
            Select-Object -First 1 -ExpandProperty FullName
        if ($found) { $WixExe = $found }
    }
}
if (-not $WixExe -or -not (Test-Path $WixExe)) {
    throw "WiX CLI not found. Install WiX v6 ('dotnet tool install --global wix --version 6.0.2') or WiXToolset.WiXCLI."
}

$outDir = Join-Path $root 'build\dist'
New-Item -ItemType Directory -Path $outDir -Force | Out-Null
$outMsi = Join-Path $outDir "Ipotyva-$Version-$Arch.msi"

$args = @(
    'build', (Join-Path $PSScriptRoot 'Ipotyva.wxs'),
    '-arch', $Arch,
    '-d', "Version=$Version",
    '-d', "BinPath=$binPath",
    '-d', "IconPath=$(Join-Path $root 'res\ipotyva.ico')",
    '-d', "LicenseFile=$(Join-Path $root 'LICENSE')",
    '-d', "LicenseRtf=$(Join-Path $PSScriptRoot 'license.rtf')",
    '-d', "BannerTop=$(Join-Path $PSScriptRoot 'banner_top.bmp')",
    '-d', "BannerDialog=$(Join-Path $PSScriptRoot 'banner_dialog.bmp')",
    '-ext', 'WixToolset.UI.wixext',
    '-ext', 'WixToolset.Util.wixext',
    '-o', $outMsi
)
if ($AcceptWix7Eula) {
    $args += @('--acceptEula', 'wix7')
}

& $WixExe @args
if ($LASTEXITCODE -ne 0) {
    throw "wix build failed with exit code $LASTEXITCODE"
}

Write-Output "Built MSI: $outMsi ($([Math]::Round((Get-Item $outMsi).Length / 1KB, 1)) KB)"
