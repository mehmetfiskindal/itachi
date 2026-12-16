[CmdletBinding()]
param(
    [switch]$SkipBuild
)

$ErrorActionPreference = 'Stop'

$RootDir = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

$Scripts = @(
    (Join-Path $PSScriptRoot 'resolve-video.ps1'),
    (Join-Path $PSScriptRoot 'build-windows.ps1'),
    (Join-Path $PSScriptRoot 'live-wallpaper.ps1'),
    (Join-Path $PSScriptRoot 'set-still-wallpaper.ps1'),
    (Join-Path $PSScriptRoot 'install-system.ps1'),
    (Join-Path $PSScriptRoot 'uninstall-system.ps1'),
    (Join-Path $PSScriptRoot 'check-windows.ps1')
)

$Sources = @(
    (Join-Path $RootDir 'windows\CMakeLists.txt'),
    (Join-Path $RootDir 'windows\live_common.hpp'),
    (Join-Path $RootDir 'windows\live_common.cpp'),
    (Join-Path $RootDir 'windows\live_app.cpp'),
    (Join-Path $RootDir 'windows\live_wallpaper.cpp'),
    (Join-Path $RootDir 'windows\live_saver.cpp'),
    (Join-Path $RootDir 'windows\live_still.cpp'),
    (Join-Path $RootDir 'windows\live_setup.cpp')
)

Write-Host "==> Checking PowerShell script syntax..."
foreach ($script in $Scripts) {
    if (-not (Test-Path -LiteralPath $script -PathType Leaf)) {
        throw "Missing script: $script"
    }
    $tokens = $null
    $errors = $null
    [System.Management.Automation.Language.Parser]::ParseFile($script, [ref]$tokens, [ref]$errors) | Out-Null
    if ($errors -and $errors.Count -gt 0) {
        $msg = ($errors | ForEach-Object { "$($_.Extent.StartLineNumber): $($_.Message)" }) -join "`n"
        throw "Syntax error in ${script}:`n$msg"
    }
}

Write-Host "==> Checking Windows C++20 source files..."
foreach ($src in $Sources) {
    if (-not (Test-Path -LiteralPath $src -PathType Leaf)) {
        throw "Missing source file: $src"
    }
}

if (-not $SkipBuild) {
    Write-Host "==> Compiling native C++20 Windows targets..."
    & (Join-Path $PSScriptRoot 'build-windows.ps1') -Target all
}

Write-Host "==> Checking desktop video asset..."
$video = & (Join-Path $PSScriptRoot 'resolve-video.ps1') -RootDir $RootDir -AllowMissing
if ($video) {
    Write-Host "Resolved desktop video: $video"
} else {
    Write-Warning "No desktop video found yet. Place assets\video.mp4 or set `$env:LIVE_VIDEO before running/installing."
}

Write-Host "Windows target check passed."
