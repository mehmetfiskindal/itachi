[CmdletBinding()]
param(
    [string]$VideoPath = '',
    [switch]$SkipStart
)

$ErrorActionPreference = 'Stop'

$RootDir = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$BuildDir = Join-Path $RootDir 'dist\windows'
$InstallDir = Join-Path $env:LOCALAPPDATA 'Live'
$StartMenuDir = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs'
$StillPath = Join-Path $InstallDir 'wallpaper-still.png'
$RunKeyPath = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$DesktopKeyPath = 'HKCU:\Control Panel\Desktop'

if ([string]::IsNullOrWhiteSpace($VideoPath)) {
    $VideoSrc = & (Join-Path $PSScriptRoot 'resolve-video.ps1') -RootDir $RootDir
} else {
    $VideoSrc = & (Join-Path $PSScriptRoot 'resolve-video.ps1') -RootDir $RootDir -VideoOverride $VideoPath
}

Write-Host "==> Stopping existing LiveWallpaper instances..."
$installedWallpaperExe = Join-Path $InstallDir 'LiveWallpaper.exe'
$distWallpaperExe = Join-Path $BuildDir 'LiveWallpaper.exe'
foreach ($wpExe in @($installedWallpaperExe, $distWallpaperExe)) {
    if (Test-Path -LiteralPath $wpExe -PathType Leaf) {
        & $wpExe 'stop' 2>$null | Out-Null
        Start-Sleep -Milliseconds 300
    }
}
foreach ($procName in @('LiveWallpaper', 'LiveApp', 'Live', 'LiveSetup')) {
    Get-Process -Name $procName -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
}
Start-Sleep -Milliseconds 250

Write-Host "==> Building Windows targets..."
& (Join-Path $PSScriptRoot 'build-windows.ps1') -Target all

Write-Host "==> Installing binaries and media to $InstallDir..."
New-Item -ItemType Directory -Path $InstallDir -Force | Out-Null

foreach ($bin in @('LiveApp.exe', 'LiveWallpaper.exe', 'Live.scr', 'LiveStill.exe', 'LiveSetup.exe')) {
    Copy-Item -LiteralPath (Join-Path $BuildDir $bin) -Destination (Join-Path $InstallDir $bin) -Force
}

$fontSrc = Join-Path $RootDir 'assets\fonts\Inter-Regular.ttf'
if (Test-Path -LiteralPath $fontSrc -PathType Leaf) {
    Copy-Item -LiteralPath $fontSrc -Destination (Join-Path $InstallDir 'Inter-Regular.ttf') -Force
}

$videoExt = [System.IO.Path]::GetExtension($VideoSrc).ToLowerInvariant()
$installedVideo = Join-Path $InstallDir ("video" + $videoExt)
foreach ($ext in @('.mp4', '.mov', '.m4v')) {
    $old = Join-Path $InstallDir ("video" + $ext)
    if ($old -ne $installedVideo -and (Test-Path -LiteralPath $old)) {
        Remove-Item -LiteralPath $old -Force
    }
}
Copy-Item -LiteralPath $VideoSrc -Destination $installedVideo -Force

Write-Host "==> Extracting and applying static fallback wallpaper & lock screen..."
& (Join-Path $InstallDir 'LiveStill.exe') $installedVideo $StillPath '--all'
if ($LASTEXITCODE -ne 0) {
    Write-Warning "Could not extract/apply fallback wallpaper or lock screen automatically."
}

Write-Host "==> Registering Live.scr as active Windows screen saver..."
$scrPath = Join-Path $InstallDir 'Live.scr'
Set-ItemProperty -Path $DesktopKeyPath -Name 'SCRNSAVE.EXE' -Value $scrPath
Set-ItemProperty -Path $DesktopKeyPath -Name 'ScreenSaveActive' -Value '1'
$existingTimeout = (Get-ItemProperty -Path $DesktopKeyPath -Name 'ScreenSaveTimeOut' -ErrorAction SilentlyContinue).ScreenSaveTimeOut
if ([string]::IsNullOrWhiteSpace($existingTimeout)) {
    Set-ItemProperty -Path $DesktopKeyPath -Name 'ScreenSaveTimeOut' -Value '300'
}
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class LiveWinSpi {
    [DllImport("user32.dll", SetLastError = true)]
    public static extern bool SystemParametersInfo(uint uiAction, uint uiParam, IntPtr pvParam, uint fWinIni);
}
"@ -ErrorAction SilentlyContinue
[LiveWinSpi]::SystemParametersInfo(0x0011, 1, [IntPtr]::Zero, 0x0003) | Out-Null

Write-Host "==> Enabling auto-start at Windows login..."
if (-not (Test-Path -LiteralPath $RunKeyPath)) {
    New-Item -Path $RunKeyPath -Force | Out-Null
}
Set-ItemProperty -Path $RunKeyPath -Name 'LiveWallpaper' -Value ('"' + $installedWallpaperExe + '"')

Write-Host "==> Creating Start Menu shortcuts..."
try {
    $wsh = New-Object -ComObject WScript.Shell

    $appLnk = $wsh.CreateShortcut((Join-Path $StartMenuDir 'Live.lnk'))
    $appLnk.TargetPath = Join-Path $InstallDir 'LiveApp.exe'
    $appLnk.WorkingDirectory = $InstallDir
    $appLnk.Description = 'Live Screen Saver & HUD'
    $appLnk.Save()

    $wpLnk = $wsh.CreateShortcut((Join-Path $StartMenuDir 'Live Wallpaper.lnk'))
    $wpLnk.TargetPath = $installedWallpaperExe
    $wpLnk.WorkingDirectory = $InstallDir
    $wpLnk.Description = 'Live Desktop Wallpaper'
    $wpLnk.Save()
} catch {
    Write-Warning "Could not create Start Menu shortcuts: $($_.Exception.Message)"
}

if (-not $SkipStart) {
    Write-Host "==> Starting LiveWallpaper..."
    Start-Process -FilePath $installedWallpaperExe -WorkingDirectory $InstallDir
}

Write-Host ""
Write-Host "Done!"
Write-Host "  Install dir        : $InstallDir"
Write-Host "  HUD app            : $(Join-Path $InstallDir 'LiveApp.exe')"
Write-Host "  Live wallpaper     : $installedWallpaperExe"
Write-Host "  Screen saver       : $scrPath"
Write-Host "  Fallback wallpaper : $StillPath"
Write-Host "  Startup entry      : $RunKeyPath\LiveWallpaper"
