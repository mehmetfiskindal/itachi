[CmdletBinding()]
param(
    [ValidateSet('start', 'stop', 'play', 'pause', 'toggle-pause', 'toggle-mute', 'refresh', 'status')]
    [string]$Command = 'start',
    [string]$VideoPath = ''
)

$ErrorActionPreference = 'Stop'

$RootDir = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$InstalledExe = Join-Path $env:LOCALAPPDATA 'Live\LiveWallpaper.exe'
$DistExe = Join-Path $RootDir 'dist\windows\LiveWallpaper.exe'

$Exe = if (Test-Path -LiteralPath $DistExe -PathType Leaf) {
    $DistExe
} elseif (Test-Path -LiteralPath $InstalledExe -PathType Leaf) {
    $InstalledExe
} else {
    & (Join-Path $PSScriptRoot 'build-windows.ps1') -Target wallpaper | Out-Null
    $DistExe
}

if ($Command -eq 'start') {
    $resolvedVideo = if (-not [string]::IsNullOrWhiteSpace($VideoPath)) {
        & (Join-Path $PSScriptRoot 'resolve-video.ps1') -RootDir $RootDir -VideoOverride $VideoPath
    } else {
        & (Join-Path $PSScriptRoot 'resolve-video.ps1') -RootDir $RootDir
    }
    $argLine = 'start --video "' + ($resolvedVideo -replace '"', '\"') + '"'
    Start-Process -FilePath $Exe -ArgumentList $argLine
    Write-Host "Started LiveWallpaper.exe ($resolvedVideo)"
    exit 0
}

$out = & $Exe $Command 2>&1 | Out-String
$code = $LASTEXITCODE
if (-not [string]::IsNullOrWhiteSpace($out)) {
    Write-Output $out.TrimEnd()
}
exit $code
