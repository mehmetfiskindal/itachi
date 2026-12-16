[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'

$InstallDir = Join-Path $env:LOCALAPPDATA 'Live'
$StartMenuDir = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs'
$RunKeyPath = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$DesktopKeyPath = 'HKCU:\Control Panel\Desktop'
$InstalledWallpaperExe = Join-Path $InstallDir 'LiveWallpaper.exe'
$InstalledScr = Join-Path $InstallDir 'Live.scr'

Write-Host "==> Stopping running Live processes..."
if (Test-Path -LiteralPath $InstalledWallpaperExe -PathType Leaf) {
    & $InstalledWallpaperExe 'stop' 2>$null | Out-Null
    Start-Sleep -Milliseconds 350
}
foreach ($procName in @('LiveWallpaper', 'LiveApp', 'Live')) {
    Get-Process -Name $procName -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
}
Start-Sleep -Milliseconds 250

Write-Host "==> Removing startup registry entry..."
if (Test-Path -LiteralPath $RunKeyPath) {
    Remove-ItemProperty -Path $RunKeyPath -Name 'LiveWallpaper' -ErrorAction SilentlyContinue
}

Write-Host "==> Unregistering Live screen saver if active..."
$currentScr = (Get-ItemProperty -Path $DesktopKeyPath -Name 'SCRNSAVE.EXE' -ErrorAction SilentlyContinue).'SCRNSAVE.EXE'
if ($currentScr -and [string]::Equals($currentScr, $InstalledScr, [System.StringComparison]::OrdinalIgnoreCase)) {
    Remove-ItemProperty -Path $DesktopKeyPath -Name 'SCRNSAVE.EXE' -ErrorAction SilentlyContinue
    Set-ItemProperty -Path $DesktopKeyPath -Name 'ScreenSaveActive' -Value '0'
    Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class LiveWinSpi {
    [DllImport("user32.dll", SetLastError = true)]
    public static extern bool SystemParametersInfo(uint uiAction, uint uiParam, IntPtr pvParam, uint fWinIni);
}
"@ -ErrorAction SilentlyContinue
    [LiveWinSpi]::SystemParametersInfo(0x0011, 0, [IntPtr]::Zero, 0x0003) | Out-Null
}

Write-Host "==> Removing Start Menu shortcuts..."
foreach ($lnk in @('Live.lnk', 'Live Wallpaper.lnk')) {
    $path = Join-Path $StartMenuDir $lnk
    if (Test-Path -LiteralPath $path) {
        Remove-Item -LiteralPath $path -Force -ErrorAction SilentlyContinue
    }
}

Write-Host "==> Removing $InstallDir..."
if (Test-Path -LiteralPath $InstallDir) {
    Remove-Item -LiteralPath $InstallDir -Recurse -Force
}

Write-Host ""
Write-Host "Uninstalled Live Windows wallpaper, HUD app, and screen saver."
Write-Host "Note: If you want a different static wallpaper, pick one in Windows Settings -> Personalization -> Background."
