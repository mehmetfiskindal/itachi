# Windows 10/11 Native C++20 Target Design

**Date:** 2026-12-16
**Status:** Implemented

## Intent & Goal

Provide full parity with the macOS and Linux targets on **Windows 10 and Windows 11 (including 24H2+ raised desktop)** using pure native **C++20** with GPU-accelerated video playback and zero runtime dependencies:
1. Standalone HUD app (`LiveApp.exe`) with GPU-decoded looping aspect-fill video, Direct2D/DirectWrite live clock HUD (`Inter-Regular.ttf`), and identical keyboard/mouse shortcuts.
2. Native Windows Screen Saver (`Live.scr`) supporting `/s` (multi-monitor fullscreen), `/p <HWND>` (Settings preview), and `/c` (configuration info).
3. Persistent Live Wallpaper (`LiveWallpaper.exe`) attached behind desktop icons across all monitors, with Win32 system tray controls, lock/sleep auto-pause, Explorer-restart recovery, and Named Pipe IPC CLI control.
4. Zero-dependency static fallback wallpaper extractor (`LiveStill.exe`) using Media Foundation `IMFSourceReader` + WIC PNG encoder + `SystemParametersInfoW`.
5. User-level (no admin/UAC) PowerShell install, uninstall, build, and check scripts plus CMake/Ninja build and `package.json` npm wrappers.

## Architecture

### 1. Video & Graphics Engine (`windows/live_common.hpp`, `windows/live_common.cpp`)
- **D3D11 + Media Foundation (`IMFMediaEngine` + `IMFDXGIDeviceManager`):** Hardware-accelerated H.264/HEVC/MP4/MOV/M4V decoding directly on GPU (automatic WARP fallback if no hardware adapter is exposed).
- **Aspect-Fill Center-Crop:** Computes exact `MFVideoNormalizedRect` per output surface/monitor and blits via `IMFMediaEngine::TransferVideoFrame` onto `DXGI_FORMAT_B8G8R8A8_UNORM` swap chains with VSync (`Present(1, 0)`).
- **Desktop Attachment (`AttachWindowBehindDesktopIcons`):**
  - **Windows 11 24H2+ Raised Desktop:** Sends `0x052C` to `Progman`, detects child `SHELLDLL_DefView` + `WorkerW` (or `WS_EX_NOREDIRECTIONBITMAP`), applies `WS_CHILD | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW` + `LWA_ALPHA = 255`, parents to `Progman`, and sandwiches directly behind `SHELLDLL_DefView` and above child `WorkerW`.
  - **Classic Windows 10 / Windows 11 (<24H2):** Finds the top-level `WorkerW` spawned behind `SHELLDLL_DefView` and parents to it.
  - **Multi-monitor + Recovery:** Single spanning swapchain with per-monitor `EnumDisplayMonitors` aspect-fill blits; automatically re-attaches on `TaskbarCreated` and `WM_DISPLAYCHANGE`.

### 2. Native Binaries (`windows/CMakeLists.txt` → `dist/windows/`)
- `LiveApp.exe` ([live_app.cpp](file:///c:/Users/mfisk/live/windows/live_app.cpp)): Fullscreen borderless HUD app with Direct2D + DirectWrite (`IDWriteFactory5` custom `Inter-Regular.ttf` collection), dark titlebar when windowed (`DwmSetWindowAttribute`), `ESC`/`Q` quit, `M` mute, `SPACE` pause, `F` fullscreen toggle, left click HUD toggle, auto-hiding cursor.
- `LiveWallpaper.exe` ([live_wallpaper.cpp](file:///c:/Users/mfisk/live/windows/live_wallpaper.cpp)): Win32 `Shell_NotifyIconW` tray daemon (`Duraklat`/`Oynat`, `Sesi Aç`/`Sesi Kapat`, `Duvar Kağıdını Yenile`, `Klasörü Aç`, `Çıkış`), `WTSRegisterSessionNotification` + `WM_POWERBROADCAST` auto-pause, single-instance mutex (`Local\LiveWallpaper_SingleInstance`), and Named Pipe IPC (`\\.\pipe\LOCAL\LiveWallpaper_IPC`).
- `Live.scr` ([live_saver.cpp](file:///c:/Users/mfisk/live/windows/live_saver.cpp)): Real Windows screen saver (`/s`, `/p <HWND>`, `/c`) with per-monitor swapchains sharing one `VideoEngine`, 600ms startup grace period, and 8px mouse move exit threshold.
- `LiveStill.exe` ([live_still.cpp](file:///c:/Users/mfisk/live/windows/live_still.cpp)): Media Foundation `IMFSourceReader` (RGB32) + WIC `GUID_ContainerFormatPng` atomic PNG writer + `SystemParametersInfoW(SPI_SETDESKWALLPAPER)` (`WallpaperStyle=10`) + WinRT `Windows.System.UserProfile.LockScreen::SetImageFileAsync` (`--apply`, `--lockscreen`, `--all`).
- `LiveSetup.exe` ([live_setup.cpp](file:///c:/Users/mfisk/live/windows/live_setup.cpp)): Zero-PowerShell native C++20 installer/uninstaller (`install`, `uninstall`, `status`, or interactive double-click dialog) configuring `%LOCALAPPDATA%\Live\`, desktop fallback wallpaper, Windows lock screen, `Live.scr` screen saver, Start Menu shortcuts (`IShellLinkW`), and `HKCU\...\Run\LiveWallpaper`.

### 3. Build & User-Level Install (`scripts/windows/`)
- Supports MinGW-w64 GCC/Ninja (with static `-static-libgcc -static-libstdc++ -Wl,-Bstatic -lwinpthread` linking so output binaries need zero external DLLs) and MSVC via CMake.
- `scripts/windows/install-system.ps1` installs without Administrator privileges into `%LOCALAPPDATA%\Live\`, configures `HKCU\...\Run\LiveWallpaper`, `HKCU\Control Panel\Desktop\SCRNSAVE.EXE`, Start Menu shortcuts, and static fallback wallpaper.
- `scripts/windows/uninstall-system.ps1` cleanly removes all installed artifacts and registry entries.
