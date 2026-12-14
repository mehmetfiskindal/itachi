# System Wallpaper & Screen Saver Replacement Design

**Date:** 2026-12-14  
**Status:** Approved

## Intent & Goal

Replace the Mac's active wallpaper and screen saver with Live (`assets/video.mp4`) persistently across logins and lock screens, with clean one-command install and uninstall scripts.

## Approaches Considered

1. **Replace macOS built-in Aerial assets (`idleassetsd` / `WallpaperAgent`):** Fragile across macOS updates and constrained by SIP/code-signing. Rejected.
2. **User-level persistent installation (Selected):** Install `LiveWallpaper.app` to `~/Applications/` with a `LaunchAgent` for auto-start, set a static still frame extracted from `assets/video.mp4` as the macOS system desktop wallpaper (for lock screen / boot fallback), and install + activate `Live.saver` in `~/Library/Screen Savers/`. Clean, reversible, and builds directly on the existing Swift targets.

## Design

- **Live Wallpaper:** Build `LiveWallpaper.app`, copy to `~/Applications/LiveWallpaper.app`, install `~/Library/LaunchAgents/com.live.wallpaper.plist` (`RunAtLoad`, `KeepAlive`), and load it via `launchctl`.
- **Static Fallback Wallpaper:** Extract a high-quality frame from `assets/video.mp4` (using `AVAssetImageGenerator` via a small Swift one-liner or `swift` script so no external dependency like `ffmpeg` is required) into `~/Library/Application Support/Live/wallpaper-still.png`, and apply it to all displays via `NSWorkspace.shared.setDesktopImageURL(...)`.
- **Screen Saver:** Build and install `Live.saver` to `~/Library/Screen Savers/Live.saver`, configure `com.apple.screensaver` (`moduleDict` -> `Live`), and update/reload `WallpaperAgent` / `cfprefsd` so `Live` becomes the active screen saver.
- **Install & Uninstall Scripts:**
  - `scripts/install-system.sh` (exposed as `npm run install:system`)
  - `scripts/uninstall-system.sh` (exposed as `npm run uninstall:system`) — stops and unloads the `LaunchAgent`, removes `~/Applications/LiveWallpaper.app`, `~/Library/Screen Savers/Live.saver`, and `~/Library/Application Support/Live`, and restarts `cfprefsd`/`WallpaperAgent`.

## Constraints & Non-Goals

- Must not require `sudo` or SIP changes.
- Must not depend on third-party tools like `ffmpeg` (use built-in macOS `swift` / `AVFoundation` / `AppKit`).
- If macOS 27's `WallpaperAgent` requires a one-click confirmation in System Settings for third-party `.saver` bundles, verify actual state and report clearly to the user.
