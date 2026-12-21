#!/usr/bin/env pwsh
# Stages a clean, distributable Shrike Browser directory for Windows.
# Output: dist/shrike/ containing shrike.exe, the CEF runtime, locales and resources.

$ErrorActionPreference = "Stop"

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Definition
$repoRoot = Resolve-Path (Join-Path $scriptDir "..")
$buildDir = Join-Path $repoRoot "build"
$distDir = Join-Path $repoRoot "dist"
$stageDir = Join-Path $distDir "shrike"

if (-not (Test-Path (Join-Path $buildDir "shrike.exe"))) {
    Write-Error "build\shrike.exe not found. Run scripts\build.ps1 first."
}

if (Test-Path $stageDir) {
    Remove-Item -Recurse -Force $stageDir
}
New-Item -ItemType Directory -Force -Path $stageDir | Out-Null

# Copy only runtime files from the build output (skip build system artifacts).
$excludedExtensions = @(
    ".obj", ".lib", ".exp", ".pdb", ".ilk", ".ninja", ".log", ".deps",
    ".cmake", ".txt", ".tlog", ".lastbuildstate", ".recipe", ".cache"
)
$excludedNames = @("shrike.lib", "shrike.exp", "shrike.pdb", "shrike.ilk", "shrike.map")

Get-ChildItem -Path $buildDir -File | ForEach-Object {
    if ($excludedNames -contains $_.Name) { return }
    if ($excludedExtensions -contains $_.Extension.ToLowerInvariant()) { return }
    if ($_.Name -like "CMake*") { return }
    if ($_.Name -like ".ninja*") { return }
    if ($_.Name -eq "build.ninja" -or $_.Name -eq "cmake_install.cmake") { return }
    if ($_.Name -like "*_deps") { return }
    Copy-Item $_.FullName -Destination $stageDir -Force
}

# CEF locales directory.
$localesSrc = Join-Path $buildDir "locales"
if (Test-Path $localesSrc) {
    Copy-Item -Recurse -Force $localesSrc (Join-Path $stageDir "locales")
} else {
    Write-Warning "locales directory not found in build output."
}

# Resources: bundled AdGuard filter lists and application icon.
$resourcesDest = Join-Path $stageDir "resources"
New-Item -ItemType Directory -Force -Path $resourcesDest | Out-Null
$adguardSrc = Join-Path $repoRoot "third_party\adguard\filters"
if (-not (Test-Path $adguardSrc)) {
    $adguardSrc = Join-Path $buildDir "resources\adguard\filters"
}
if (Test-Path $adguardSrc) {
    New-Item -ItemType Directory -Force -Path (Join-Path $resourcesDest "adguard") | Out-Null
    Copy-Item -Recurse -Force $adguardSrc (Join-Path $resourcesDest "adguard\filters")
} else {
    Write-Warning "AdGuard filter lists not found; run scripts\setup-adguard.ps1 before packaging."
}
$pngSrc = Join-Path $repoRoot "resources\shrike.png"
if (Test-Path $pngSrc) {
    Copy-Item -Force $pngSrc $resourcesDest
}
$newTabSrc = Join-Path $repoRoot "resources\newtab.html"
if (Test-Path $newTabSrc) {
    Copy-Item -Force $newTabSrc $resourcesDest
}
foreach ($asset in @("styles.css", "app.js")) {
    $assetSrc = Join-Path $repoRoot "resources\$asset"
    if (Test-Path $assetSrc) {
        Copy-Item -Force $assetSrc $resourcesDest
    }
}

# Sanity check: required runtime files must be present.
$required = @("shrike.exe", "libcef.dll", "icudtl.dat", "resources.pak")
foreach ($file in $required) {
    if (-not (Test-Path (Join-Path $stageDir $file))) {
        Write-Warning "Expected runtime file missing from staging: $file"
    }
}

$fileCount = (Get-ChildItem -Recurse -File $stageDir).Count
Write-Host "Staged $fileCount files into $stageDir" -ForegroundColor Green
