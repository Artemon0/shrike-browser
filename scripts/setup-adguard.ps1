# Downloads the built-in AdGuard filter lists into third_party/adguard/filters.
# Shrike's native C++ ad blocker parses these text lists directly; the AdGuard
# browser extension is no longer bundled or loaded.

param(
    [string[]]$Filters = @("2", "4", "14")
)

$ErrorActionPreference = "Stop"

$repoRoot = Resolve-Path (Join-Path $PSScriptRoot "..")
$adguardRoot = Join-Path $repoRoot "third_party\adguard"
$filtersDir = Join-Path $adguardRoot "filters"
$marker = Join-Path $adguardRoot ".version"
$filterKey = ($Filters | Sort-Object) -join "-"
$cacheTag = "native-v1-$filterKey"

$allPresent = Test-Path $marker
if ($allPresent) {
    $allPresent = ((Get-Content $marker -Raw).Trim() -eq $cacheTag)
}
if ($allPresent) {
    foreach ($id in $Filters) {
        if (-not (Test-Path (Join-Path $filtersDir "$id.txt"))) {
            $allPresent = $false
            break
        }
    }
}
if ($allPresent) {
    Write-Host "AdGuard filter lists already present at $filtersDir"
    exit 0
}

New-Item -ItemType Directory -Force -Path $filtersDir | Out-Null
Get-ChildItem -Path $filtersDir -Filter "*.txt" -ErrorAction SilentlyContinue | ForEach-Object {
    if ($Filters -notcontains $_.BaseName) {
        Remove-Item -Force $_.FullName
    }
}

# Remove the old extension staging directory if it exists from previous builds.
$oldExtensionDir = Join-Path $adguardRoot "chrome-mv3"
if (Test-Path $oldExtensionDir) {
    Remove-Item -Recurse -Force $oldExtensionDir
}

foreach ($id in $Filters) {
    $url = "https://filters.adtidy.org/extension/chromium/filters/$id.txt"
    $destination = Join-Path $filtersDir "$id.txt"
    $temporary = Join-Path $filtersDir "$id.txt.tmp"
    Write-Host "Downloading AdGuard filter $id from $url ..."
    curl.exe -fL --retry 3 -o $temporary $url
    if ($LASTEXITCODE -ne 0) {
        Remove-Item -Force $temporary -ErrorAction SilentlyContinue
        throw "Failed to download AdGuard filter $id"
    }
    $length = (Get-Item $temporary).Length
    if ($length -lt 1024) {
        Remove-Item -Force $temporary -ErrorAction SilentlyContinue
        throw "Downloaded AdGuard filter $id is unexpectedly small ($length bytes)"
    }
    Move-Item -Force $temporary $destination
    Write-Host "  saved $destination ($length bytes)"
}

[System.IO.File]::WriteAllText($marker, $cacheTag, [System.Text.UTF8Encoding]::new($false))
Write-Host "AdGuard filter lists ready at $filtersDir"
