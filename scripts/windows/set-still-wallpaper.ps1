[CmdletBinding()]
param(
    [Parameter(Mandatory = $true, Position = 0)]
    [string]$VideoPath,
    [Parameter(Mandatory = $true, Position = 1)]
    [string]$OutputPngPath,
    [switch]$NoApply
)

$ErrorActionPreference = 'Stop'

$RootDir = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$StillExe = Join-Path $RootDir 'dist\windows\LiveStill.exe'

if (-not (Test-Path -LiteralPath $StillExe -PathType Leaf)) {
    & (Join-Path $PSScriptRoot 'build-windows.ps1') -Target still | Out-Null
}

$argsList = @($VideoPath, $OutputPngPath)
if (-not $NoApply) {
    $argsList += '--all'
}

& $StillExe @argsList
if ($LASTEXITCODE -ne 0) {
    throw "Failed to extract/apply static fallback wallpaper (exit code $LASTEXITCODE)."
}
