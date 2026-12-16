[CmdletBinding()]
param(
    [ValidateSet('all', 'app', 'wallpaper', 'saver', 'still', 'setup')]
    [string]$Target = 'all',
    [string]$OutDir = '',
    [switch]$Run,
    [switch]$InstallSaver,
    [string[]]$PassThruArgs = @()
)

$ErrorActionPreference = 'Stop'

$RootDir = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$WinSrcDir = Join-Path $RootDir 'windows'
$BuildDir = Join-Path $RootDir 'dist\windows-build'
if ([string]::IsNullOrWhiteSpace($OutDir)) {
    $OutDir = Join-Path $RootDir 'dist\windows'
}

function Find-ToolchainBinDir {
    $candidates = New-Object System.Collections.Generic.List[string]
    $wingetPkgs = Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Packages'
    if (Test-Path -LiteralPath $wingetPkgs -PathType Container) {
        $winlibs = Get-ChildItem -LiteralPath $wingetPkgs -Directory -Filter 'BrechtSanders.WinLibs*' -ErrorAction SilentlyContinue |
            Sort-Object LastWriteTime -Descending
        foreach ($dir in $winlibs) {
            $bin = Join-Path $dir.FullName 'mingw64\bin'
            if (Test-Path -LiteralPath (Join-Path $bin 'g++.exe') -PathType Leaf) {
                $candidates.Add($bin)
            }
        }
    }
    foreach ($p in @('C:\msys64\ucrt64\bin', 'C:\msys64\mingw64\bin', 'C:\mingw64\bin')) {
        if (Test-Path -LiteralPath (Join-Path $p 'g++.exe') -PathType Leaf) {
            $candidates.Add($p)
        }
    }
    if ($candidates.Count -gt 0) {
        return $candidates[0]
    }
    return $null
}

$extraBin = Find-ToolchainBinDir
if ($extraBin -and ($env:PATH -notlike "*$extraBin*")) {
    $env:PATH = "$extraBin;$env:PATH"
}
$wingetLinks = Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Links'
if ((Test-Path -LiteralPath $wingetLinks -PathType Container) -and ($env:PATH -notlike "*$wingetLinks*")) {
    $env:PATH = "$wingetLinks;$env:PATH"
}

$cmakeCmd = Get-Command cmake -ErrorAction SilentlyContinue
if (-not $cmakeCmd) {
    throw "cmake not found. Install WinLibs (winget install BrechtSanders.WinLibs.POSIX.UCRT) or Visual Studio Build Tools."
}

$gppCmd = Get-Command g++ -ErrorAction SilentlyContinue
$ninjaCmd = Get-Command ninja -ErrorAction SilentlyContinue
$clCmd = Get-Command cl -ErrorAction SilentlyContinue

New-Item -ItemType Directory -Path $OutDir -Force | Out-Null
New-Item -ItemType Directory -Path $BuildDir -Force | Out-Null

$cacheFile = Join-Path $BuildDir 'CMakeCache.txt'
if (-not (Test-Path -LiteralPath $cacheFile -PathType Leaf)) {
    $cfgArgs = New-Object System.Collections.Generic.List[string]
    $cfgArgs.Add('-S')
    $cfgArgs.Add($WinSrcDir)
    $cfgArgs.Add('-B')
    $cfgArgs.Add($BuildDir)
    $cfgArgs.Add('-DCMAKE_BUILD_TYPE=Release')
    $cfgArgs.Add("-DCMAKE_RUNTIME_OUTPUT_DIRECTORY=$OutDir")
    $cfgArgs.Add("-DCMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE=$OutDir")

    if ($gppCmd) {
        if ($ninjaCmd) {
            $cfgArgs.Add('-G')
            $cfgArgs.Add('Ninja')
        } else {
            $cfgArgs.Add('-G')
            $cfgArgs.Add('MinGW Makefiles')
        }
        $cfgArgs.Add("-DCMAKE_CXX_COMPILER=$($gppCmd.Source)")
    } elseif (-not $clCmd) {
        throw "No C++ compiler (g++ or cl) found in PATH or WinLibs."
    }

    & $cmakeCmd.Source @cfgArgs
    if ($LASTEXITCODE -ne 0) {
        throw "CMake configuration failed (exit code $LASTEXITCODE)."
    }
}

$cmakeTargets = switch ($Target) {
    'all'       { @('LiveApp', 'LiveWallpaper', 'LiveSaver', 'LiveStill', 'LiveSetup') }
    'app'       { @('LiveApp') }
    'wallpaper' { @('LiveWallpaper') }
    'saver'     { @('LiveSaver') }
    'still'     { @('LiveStill') }
    'setup'     { @('LiveSetup') }
}

# Release any file locks held by binaries currently running from $OutDir before linking.
$outDirFull = [System.IO.Path]::GetFullPath($OutDir).TrimEnd('\')
$outWallpaperExe = Join-Path $outDirFull 'LiveWallpaper.exe'
$lockedWallpaper = Get-Process -Name 'LiveWallpaper' -ErrorAction SilentlyContinue | Where-Object {
    $_.Path -and [string]::Equals([System.IO.Path]::GetFullPath($_.Path), $outWallpaperExe, [System.StringComparison]::OrdinalIgnoreCase)
}
if ($lockedWallpaper) {
    if (Test-Path -LiteralPath $outWallpaperExe -PathType Leaf) {
        & $outWallpaperExe 'stop' 2>$null | Out-Null
        Start-Sleep -Milliseconds 350
    }
    $lockedWallpaper | Stop-Process -Force -ErrorAction SilentlyContinue
    Start-Sleep -Milliseconds 200
}
foreach ($procName in @('LiveApp', 'Live', 'LiveSetup', 'LiveStill')) {
    Get-Process -Name $procName -ErrorAction SilentlyContinue | Where-Object {
        $_.Path -and [System.IO.Path]::GetFullPath($_.Path).StartsWith($outDirFull + '\', [System.StringComparison]::OrdinalIgnoreCase)
    } | Stop-Process -Force -ErrorAction SilentlyContinue
}

$buildArgs = New-Object System.Collections.Generic.List[string]
$buildArgs.Add('--build')
$buildArgs.Add($BuildDir)
$buildArgs.Add('--config')
$buildArgs.Add('Release')
$buildArgs.Add('--parallel')
$buildArgs.Add('--target')
foreach ($t in $cmakeTargets) {
    $buildArgs.Add($t)
}

& $cmakeCmd.Source @buildArgs
if ($LASTEXITCODE -ne 0) {
    throw "C++ build failed (exit code $LASTEXITCODE)."
}

$outputMap = @{
    'LiveApp'       = 'LiveApp.exe'
    'LiveWallpaper' = 'LiveWallpaper.exe'
    'LiveSaver'     = 'Live.scr'
    'LiveStill'     = 'LiveStill.exe'
    'LiveSetup'     = 'LiveSetup.exe'
}
foreach ($t in $cmakeTargets) {
    $outFile = Join-Path $OutDir $outputMap[$t]
    if (-not (Test-Path -LiteralPath $outFile -PathType Leaf)) {
        throw "Expected build artifact missing: $outFile"
    }
    Write-Host "Built: $outFile"
}

# Copy Inter font alongside built binaries so HUD renders cleanly from dist\windows too.
$fontSrc = Join-Path $RootDir 'assets\fonts\Inter-Regular.ttf'
if (Test-Path -LiteralPath $fontSrc -PathType Leaf) {
    Copy-Item -LiteralPath $fontSrc -Destination (Join-Path $OutDir 'Inter-Regular.ttf') -Force
}

if ($InstallSaver) {
    $installDir = Join-Path $env:LOCALAPPDATA 'Live'
    New-Item -ItemType Directory -Path $installDir -Force | Out-Null

    $videoSrc = & (Join-Path $PSScriptRoot 'resolve-video.ps1') -RootDir $RootDir
    $videoExt = [System.IO.Path]::GetExtension($videoSrc).ToLowerInvariant()
    foreach ($ext in @('.mp4', '.mov', '.m4v')) {
        $old = Join-Path $installDir ("video" + $ext)
        if ($ext -ne $videoExt -and (Test-Path -LiteralPath $old)) {
            Remove-Item -LiteralPath $old -Force
        }
    }
    Copy-Item -LiteralPath $videoSrc -Destination (Join-Path $installDir ("video" + $videoExt)) -Force
    $scrDest = Join-Path $installDir 'Live.scr'
    Copy-Item -LiteralPath (Join-Path $OutDir 'Live.scr') -Destination $scrDest -Force

    Set-ItemProperty -Path 'HKCU:\Control Panel\Desktop' -Name 'SCRNSAVE.EXE' -Value $scrDest
    Set-ItemProperty -Path 'HKCU:\Control Panel\Desktop' -Name 'ScreenSaveActive' -Value '1'
    Write-Host "Installed screen saver: $scrDest"
}

if ($Run) {
    $videoSrc = & (Join-Path $PSScriptRoot 'resolve-video.ps1') -RootDir $RootDir
    switch ($Target) {
        'app' {
            $exe = Join-Path $OutDir 'LiveApp.exe'
            $launchArgs = @('--video', $videoSrc) + $PassThruArgs
            & $exe @launchArgs
        }
        'wallpaper' {
            $exe = Join-Path $OutDir 'LiveWallpaper.exe'
            if ($PassThruArgs.Count -gt 0 -and $PassThruArgs[0] -in @('stop', 'play', 'pause', 'toggle-pause', 'toggle-mute', 'refresh', 'status')) {
                $out = & $exe @PassThruArgs | Out-String
                if (-not [string]::IsNullOrWhiteSpace($out)) { Write-Output $out.TrimEnd() }
                exit $LASTEXITCODE
            } else {
                & $exe 'stop' 2>$null | Out-Null
                Start-Sleep -Milliseconds 250
                $quotedParts = New-Object System.Collections.Generic.List[string]
                $quotedParts.Add('start')
                $quotedParts.Add('--video')
                $quotedParts.Add('"' + ($videoSrc -replace '"', '\"') + '"')
                foreach ($a in $PassThruArgs) {
                    if ($a -match '\s') { $quotedParts.Add('"' + ($a -replace '"', '\"') + '"') } else { $quotedParts.Add($a) }
                }
                Start-Process -FilePath $exe -ArgumentList ($quotedParts -join ' ')
                Write-Host "Started LiveWallpaper.exe ($videoSrc)"
            }
        }
        'saver' {
            $exe = Join-Path $OutDir 'Live.scr'
            $launchArgs = if ($PassThruArgs.Count -gt 0) { $PassThruArgs + @('--video', $videoSrc) } else { @('/s', '--video', $videoSrc) }
            & $exe @launchArgs
        }
        default {
            $exe = Join-Path $OutDir 'LiveApp.exe'
            & $exe '--video' $videoSrc
        }
    }
}
