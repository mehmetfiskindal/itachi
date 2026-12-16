[CmdletBinding()]
param(
    [string]$RootDir = (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)),
    [string]$ProfileName = $(if ($env:LIVE_PROFILE) { $env:LIVE_PROFILE } else { 'desktop' }),
    [string]$VideoOverride = $env:LIVE_VIDEO,
    [switch]$AllowMissing
)

$ErrorActionPreference = 'Stop'

function Test-SupportedVideo {
    param([string]$Path)
    if ([string]::IsNullOrWhiteSpace($Path)) { return $false }
    return $Path -match '\.(mp4|mov|m4v)$'
}

function Find-VideoInDir {
    param([string]$Dir)
    if ([string]::IsNullOrWhiteSpace($Dir) -or -not (Test-Path -LiteralPath $Dir -PathType Container)) {
        return $null
    }
    foreach ($ext in @('.mp4', '.mov', '.m4v')) {
        $preferred = Join-Path $Dir ("video" + $ext)
        if (Test-Path -LiteralPath $preferred -PathType Leaf) {
            return (Resolve-Path -LiteralPath $preferred).Path
        }
    }
    $files = Get-ChildItem -LiteralPath $Dir -File -ErrorAction SilentlyContinue | Sort-Object Name
    foreach ($file in $files) {
        if (Test-SupportedVideo $file.Name) {
            return $file.FullName
        }
    }
    return $null
}

if (-not [string]::IsNullOrWhiteSpace($VideoOverride)) {
    $resolvedOverride = [System.IO.Path]::GetFullPath($VideoOverride)
    if (-not (Test-Path -LiteralPath $resolvedOverride -PathType Leaf)) {
        if ($AllowMissing) { return }
        throw "No video for ${ProfileName}: $resolvedOverride"
    }
    if (-not (Test-SupportedVideo $resolvedOverride)) {
        throw "Expected MP4, MOV or M4V: $resolvedOverride"
    }
    Write-Output $resolvedOverride
    exit 0
}

if (-not [string]::IsNullOrWhiteSpace($env:LIVE_DATA_DIR)) {
    $fromDataDir = Find-VideoInDir $env:LIVE_DATA_DIR
    if ($fromDataDir) {
        Write-Output $fromDataDir
        exit 0
    }
}

$profilesPath = Join-Path $RootDir 'assets\profiles.json'
$assetsDir = Join-Path $RootDir 'assets'
$checked = New-Object System.Collections.Generic.List[string]

if (Test-Path -LiteralPath $profilesPath -PathType Leaf) {
    $catalog = Get-Content -LiteralPath $profilesPath -Raw -Encoding UTF8 | ConvertFrom-Json
    $prop = $catalog.PSObject.Properties[$ProfileName]
    if (-not $prop) {
        throw "Unknown asset profile: $ProfileName"
    }
    $profile = $prop.Value
    if ($profile.target -and $profile.target -ne 'desktop') {
        throw "$ProfileName is not a desktop profile"
    }
    foreach ($src in $profile.sources) {
        $candidate = Join-Path $assetsDir $src
        $checked.Add($candidate)
        if (Test-Path -LiteralPath $candidate -PathType Leaf) {
            if (-not (Test-SupportedVideo $candidate)) {
                throw "Expected MP4, MOV or M4V: $candidate"
            }
            Write-Output (Resolve-Path -LiteralPath $candidate).Path
            exit 0
        }
    }
}

$fromAssets = Find-VideoInDir $assetsDir
if ($fromAssets) {
    Write-Output $fromAssets
    exit 0
}

$installedDir = Join-Path $env:LOCALAPPDATA 'Live'
$fromInstalled = Find-VideoInDir $installedDir
if ($fromInstalled) {
    Write-Output $fromInstalled
    exit 0
}

if ($AllowMissing) {
    exit 0
}

$checkedList = if ($checked.Count -gt 0) { $checked -join ', ' } else { Join-Path $assetsDir 'video.mp4' }
throw "No video for ${ProfileName}: $checkedList (place assets\video.mp4 or set `$env:LIVE_VIDEO)"
