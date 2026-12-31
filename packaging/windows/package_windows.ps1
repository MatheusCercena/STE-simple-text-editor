[CmdletBinding()]
param(
    [string]$BuildDir = "build/win-release",
    [string]$OutDir = "dist/windows",
    [string]$Version = "1.0.0",
    [string]$QtBinDir = "",
    [string]$FontsDir = "",
    [string]$DictionariesDir = ""
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$ResolvedBuildDir = if ([System.IO.Path]::IsPathRooted($BuildDir)) { $BuildDir } else { Join-Path $RepoRoot $BuildDir }
$ResolvedOutDir = if ([System.IO.Path]::IsPathRooted($OutDir)) { $OutDir } else { Join-Path $RepoRoot $OutDir }

$ExePath = Join-Path $ResolvedBuildDir "simple-text-editor.exe"
if (-not (Test-Path -LiteralPath $ExePath)) {
    throw "Executable not found at '$ExePath'. Build the win-release preset first."
}

# Locate windeployqt.exe
$WinDeployQt = $null
if (-not [string]::IsNullOrWhiteSpace($QtBinDir)) {
    $Candidate = Join-Path $QtBinDir "windeployqt.exe"
    if (Test-Path -LiteralPath $Candidate) {
        $WinDeployQt = $Candidate
    }
}
if (-not $WinDeployQt) {
    $Cmd = Get-Command "windeployqt.exe" -ErrorAction SilentlyContinue
    if ($Cmd) {
        $WinDeployQt = $Cmd.Source
    }
}
if (-not $WinDeployQt) {
    throw "windeployqt.exe not found. Pass -QtBinDir or add Qt6 bin directory to PATH."
}

$StageName = "simple-text-editor-$Version-win64-portable"
$StageDir = Join-Path $ResolvedOutDir $StageName
$ZipPath = Join-Path $ResolvedOutDir "$StageName.zip"

if (Test-Path -LiteralPath $StageDir) {
    Remove-Item -LiteralPath $StageDir -Recurse -Force
}
if (Test-Path -LiteralPath $ZipPath) {
    Remove-Item -LiteralPath $ZipPath -Force
}

New-Item -ItemType Directory -Path $StageDir -Force | Out-Null

Write-Host "[package_windows] Staging executable and license into $StageDir"
Copy-Item -LiteralPath $ExePath -Destination $StageDir
Copy-Item -LiteralPath (Join-Path $RepoRoot "LICENSE") -Destination (Join-Path $StageDir "LICENSE.txt")

# Deploy minimal Qt 6 Widgets + SVG runtime (CPU-first, no QML/WebEngine/translations/SQL)
Write-Host "[package_windows] Running windeployqt: $WinDeployQt"
& $WinDeployQt `
    --release `
    --no-translations `
    --no-opengl-sw `
    --no-system-d3d-compiler `
    --no-quick-import `
    --no-compiler-runtime `
    --dir $StageDir `
    (Join-Path $StageDir "simple-text-editor.exe")
if ($LASTEXITCODE -ne 0) {
    throw "windeployqt failed with exit code $LASTEXITCODE"
}

# Remove unneeded Qt plugin categories to enforce offline / zero-QtSql invariants
foreach ($PruneDir in @("sqldrivers", "tls", "networkinformation", "generic")) {
    $PrunePath = Join-Path $StageDir $PruneDir
    if (Test-Path -LiteralPath $PrunePath) {
        Remove-Item -LiteralPath $PrunePath -Recurse -Force
    }
}

# Copy native runtime DLLs (vcpkg applocal + installed bin)
$DllSearchDirs = @(
    $ResolvedBuildDir,
    (Join-Path $ResolvedBuildDir "vcpkg_installed\x64-windows\bin")
)
foreach ($Dir in $DllSearchDirs) {
    if (Test-Path -LiteralPath $Dir) {
        Get-ChildItem -LiteralPath $Dir -Filter "*.dll" -File | ForEach-Object {
            # Skip Qt test or debug DLLs if present
            if ($_.Name -notmatch "^Qt6Test" -and $_.Name -notmatch "d\.dll$") {
                Copy-Item -LiteralPath $_.FullName -Destination $StageDir -Force
            }
        }
    }
}

# Copy app-local MSVC C++ runtime DLLs so the portable ZIP runs on clean Windows installations
if (-not [string]::IsNullOrWhiteSpace($env:VCToolsRedistDir)) {
    $CrtDirs = Get-ChildItem -LiteralPath (Join-Path $env:VCToolsRedistDir "x64") -Directory -Filter "Microsoft.VC*.CRT" -ErrorAction SilentlyContinue
    foreach ($CrtDir in $CrtDirs) {
        Write-Host "[package_windows] Bundling MSVC CRT runtime from $($CrtDir.FullName)"
        Get-ChildItem -LiteralPath $CrtDir.FullName -Filter "*.dll" -File | ForEach-Object {
            Copy-Item -LiteralPath $_.FullName -Destination $StageDir -Force
        }
    }
}

# Bundle curated Noto fonts (ADR 0006, ADR 0011)
if (-not [string]::IsNullOrWhiteSpace($FontsDir) -and (Test-Path -LiteralPath $FontsDir)) {
    $TargetFontsDir = Join-Path $StageDir "fonts"
    New-Item -ItemType Directory -Path $TargetFontsDir -Force | Out-Null
    Copy-Item -Path (Join-Path $FontsDir "*") -Destination $TargetFontsDir -Recurse -Force
    Write-Host "[package_windows] Bundled fonts into $TargetFontsDir"
}

# Bundle base Hunspell dictionaries (en_US / pt_BR, ADR 0011)
if (-not [string]::IsNullOrWhiteSpace($DictionariesDir) -and (Test-Path -LiteralPath $DictionariesDir)) {
    $TargetDictsDir = Join-Path $StageDir "dictionaries"
    New-Item -ItemType Directory -Path $TargetDictsDir -Force | Out-Null
    Copy-Item -Path (Join-Path $DictionariesDir "*") -Destination $TargetDictsDir -Recurse -Force
    Write-Host "[package_windows] Bundled dictionaries into $TargetDictsDir"
}

# Verify expected core files exist before archiving
foreach ($RequiredFile in @("simple-text-editor.exe", "Qt6Core.dll", "Qt6Gui.dll", "Qt6Widgets.dll")) {
    if (-not (Test-Path -LiteralPath (Join-Path $StageDir $RequiredFile))) {
        throw "Expected runtime file missing from stage: $RequiredFile"
    }
}

Write-Host "[package_windows] Creating portable archive: $ZipPath"
Compress-Archive -Path $StageDir -DestinationPath $ZipPath -CompressionLevel Optimal

$Hash = (Get-FileHash -LiteralPath $ZipPath -Algorithm SHA256).Hash.ToLowerInvariant()
$SumsPath = Join-Path $ResolvedOutDir "SHA256SUMS.txt"
"$Hash  $(Split-Path -Leaf $ZipPath)" | Set-Content -LiteralPath $SumsPath -Encoding Ascii

Write-Host "[package_windows] Portable package ready:"
Write-Host "  Stage : $StageDir"
Write-Host "  Zip   : $ZipPath"
Write-Host "  SHA256: $Hash"
