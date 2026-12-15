<#
.SYNOPSIS
    Builds the per-user FaceRecognitionObjectDetection MSI.
.DESCRIPTION
    1. Copies Client_L3.exe and ClientL3Guard.exe from the client's Release build into bin\
    2. Copies the app-local VC++ runtime DLLs from Visual Studio's redist folder into bin\
    3. Runs wix build -> ClientL3Setup.msi
.NOTES
    Build the client first:  cmake --build build/Win_x64-release --config Release
    Requires: WiX v4 CLI with WixToolset.UI.wixext, Visual Studio 2022 (for the CRT redist)
#>

param(
    # Folder with Client_L3.exe and ClientL3Guard.exe
    [string]$ClientBuildDir = (Join-Path $PSScriptRoot "..\..\build\Win_x64-release\Release")
)

$ErrorActionPreference = "Stop"
$Root = Split-Path $PSScriptRoot   # msi-builder
$Bin  = Join-Path $Root "bin"
New-Item -ItemType Directory -Force $Bin | Out-Null

Write-Host "=== Step 1: Client executables ===" -ForegroundColor Cyan
foreach ($f in "Client_L3.exe", "ClientL3Guard.exe") {
    $src = Join-Path $ClientBuildDir $f
    if (-not (Test-Path $src)) { throw "$f not found in $ClientBuildDir - build the client in Release first." }
    Copy-Item $src $Bin -Force
    Write-Host "  [OK] $f"
}

Write-Host "=== Step 2: VC++ runtime (app-local) ===" -ForegroundColor Cyan
$crtDlls = "msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll", "concrt140.dll"
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$crtDir = $null
if (Test-Path $vswhere) {
    $vs = & $vswhere -latest -property installationPath
    $crtDir = Get-ChildItem "$vs\VC\Redist\MSVC\*\x64\Microsoft.VC14*.CRT" -Directory -ErrorAction SilentlyContinue |
              Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
}
foreach ($f in $crtDlls) {
    if ($crtDir -and (Test-Path (Join-Path $crtDir $f))) { Copy-Item (Join-Path $crtDir $f) $Bin -Force }
    if (-not (Test-Path (Join-Path $Bin $f))) { throw "$f missing: put it in $Bin (VC\Redist\MSVC\<ver>\x64\Microsoft.VC143.CRT)." }
    Write-Host "  [OK] $f"
}

Write-Host "=== Step 3: Building MSI ===" -ForegroundColor Cyan
$outMsi = Join-Path $Root "ClientL3Setup.msi"
Push-Location (Join-Path $Root "src")
try {
    wix build Product.wxs Components.wxs CustomActions.wxs UI.wxs `
        -arch x64 `
        -ext WixToolset.UI.wixext `
        -o $outMsi 2>&1 | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "wix build failed with exit code $LASTEXITCODE." }
} finally {
    Pop-Location
}

Write-Host "=== SUCCESS ===" -ForegroundColor Green
Write-Host "MSI: $outMsi" -ForegroundColor Yellow

