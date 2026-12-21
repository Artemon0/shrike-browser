#!/usr/bin/env pwsh
# Shrike Browser — Inno Setup installer build script.
# Stages a clean distribution (if needed) and compiles installer/shrike-installer.iss
# into dist/shrike-browser-<version>-windows-x64-setup.exe.

$ErrorActionPreference = "Stop"

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Definition
$repoRoot = Resolve-Path (Join-Path $scriptDir "..")
$issScript = Join-Path $scriptDir "shrike-installer.iss"

$isccPaths = @(
    "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe",
    "C:\Program Files (x86)\Inno Setup 6\ISCC.exe",
    "C:\Program Files\Inno Setup 6\ISCC.exe"
)
$iscc = $null
foreach ($p in $isccPaths) {
    if (Test-Path $p) { $iscc = $p; break }
}

if (-not $iscc) {
    $cmd = Get-Command ISCC.exe -ErrorAction SilentlyContinue
    if ($cmd) { $iscc = $cmd.Source }
}

if (-not $iscc) {
    Write-Warning "Inno Setup Compiler (ISCC.exe) was not found."
    Write-Host "Install Inno Setup 6: https://jrsoftware.org/isinfo.php"
    Write-Host "Or run: winget install JRSoftware.InnoSetup"
    exit 1
}

Write-Host "=== Shrike Browser Installer Builder (Inno Setup) ===" -ForegroundColor Cyan
Write-Host "ISCC: $iscc"
Write-Host "Repo root: $repoRoot"

$buildDir = Join-Path $repoRoot "build"
$distDir = Join-Path $repoRoot "dist\shrike"
if (-not (Test-Path (Join-Path $distDir "shrike.exe"))) {
    $packager = Join-Path $repoRoot "scripts\package-windows.ps1"
    if (-not (Test-Path (Join-Path $buildDir "shrike.exe"))) {
        Write-Warning "build\shrike.exe was not found. Build the browser first:"
        Write-Host "  .\scripts\build.ps1"
        exit 1
    }
    Write-Host "Staging distribution into dist\shrike ..."
    & $packager
    if ($LASTEXITCODE -ne 0) {
        Write-Error "Failed to stage the distribution (exit code $LASTEXITCODE)."
    }
}

Write-Host "Compiling installer..." -ForegroundColor Cyan
& $iscc $issScript
$exitCode = $LASTEXITCODE

$appVersion = (Select-String -Path $issScript -Pattern '^#define\s+MyAppVersion\s+"([^"]+)"').Matches[0].Groups[1].Value
$out = Join-Path $repoRoot "dist\shrike-browser-$appVersion-windows-x64-setup.exe"
if ($exitCode -eq 0) {
    Write-Host "Done: $out" -ForegroundColor Green
} else {
    Write-Error "Installer build failed (exit code $exitCode)."
}
