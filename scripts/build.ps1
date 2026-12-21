#!/usr/bin/env pwsh
# Shrike Browser — one-shot build script.
# Sets up the x64 Visual Studio environment, configures CMake, and builds shrike into build/.

$ErrorActionPreference = "Stop"
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Definition
$repoRoot = Resolve-Path (Join-Path $scriptDir "..")

# --- Locate Visual Studio vcvarsall.bat ---
$vsRoots = "D:\VisualStudio2026", "C:\Program Files\Microsoft Visual Studio\2022", "C:\Program Files (x86)\Microsoft Visual Studio\2022", "C:\Program Files\Microsoft Visual Studio\2019", "C:\Program Files (x86)\Microsoft Visual Studio\2019"

$vcvars = $null
foreach ($root in $vsRoots) {
    $c1 = Join-Path $root "VC\Auxiliary\Build\vcvarsall.bat"
    $c2 = Join-Path $root "VC\Auxiliary\Build\vcvars64.bat"
    if (Test-Path $c1) { $vcvars = $c1; break }
    if (Test-Path $c2) { $vcvars = $c2; break }
}

if (-not $vcvars) {
    Write-Error "vcvarsall.bat not found. Install Visual Studio with C++ workload."
}

Write-Host "Using VS toolchain: $vcvars"
Write-Host "Repo root: $repoRoot"

# Ensure the bundled AdGuard filter lists have been downloaded.
$adguardFilters = Join-Path $repoRoot "third_party\adguard\filters"
if (-not (Test-Path $adguardFilters)) {
    & (Join-Path $scriptDir "setup-adguard.ps1")
}

# --- Write a temporary .cmd that runs everything in one cmd session (so env vars persist) ---
$cmdContent = @'
cd /d "REPO_ROOT_PLACEHOLDER"
call "VCVARS_PLACEHOLDER" x64
if not exist build mkdir build
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DUSE_SANDBOX=OFF
cmake --build build --target shrike
'@

$cmdContent = $cmdContent -replace 'REPO_ROOT_PLACEHOLDER', $repoRoot
$cmdContent = $cmdContent -replace 'VCVARS_PLACEHOLDER', $vcvars

$cmdFile = Join-Path $scriptDir ".build-tmp.cmd"
Set-Content -Path $cmdFile -Value $cmdContent -Encoding UTF8

& "cmd.exe" /c """$cmdFile""" 2>&1
$exitCode = $LASTEXITCODE

Remove-Item $cmdFile -Force -ErrorAction SilentlyContinue

if ($exitCode -ne 0) {
    Write-Error "Build failed with exit code $exitCode."
}

Write-Host "Build complete. Executable: $repoRoot\build\shrike.exe"
