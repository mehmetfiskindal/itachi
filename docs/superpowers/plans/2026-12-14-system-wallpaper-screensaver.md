# System Wallpaper & Screen Saver Replacement Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Persist `LiveWallpaper.app` across logins, set a static video-frame fallback wallpaper for lock screen/boot, install and activate `Live.saver` as the macOS screen saver, and provide one-command `install:system` and `uninstall:system` scripts.

**Architecture:** Build on the existing Swift targets (`wallpaper/LiveWallpaperApp.swift` and `saver/LiveSaverView.swift`). Add a small Swift utility using built-in `AVFoundation`/`AppKit` to extract a frame from `assets/video.mp4` and apply it via `NSWorkspace`, plus two bash orchestration scripts (`install-system.sh` and `uninstall-system.sh`) wired into `package.json`.

**Tech Stack:** Bash, Swift (`AVFoundation`, `AppKit`), macOS `launchctl` (`LaunchAgents`), `defaults` (`com.apple.screensaver`).

**Spec:** `docs/superpowers/specs/2026-12-14-system-wallpaper-screensaver-design.md`

## Global Constraints

- Must not require `sudo` or SIP changes.
- Must not depend on third-party tools like `ffmpeg` (use built-in macOS `swift` / `AVFoundation` / `AppKit`).
- Must keep `LiveWallpaper.app` in `~/Applications/LiveWallpaper.app` and `Live.saver` in `~/Library/Screen Savers/Live.saver`.
- Must be cleanly reversible via `npm run uninstall:system`.
- If macOS 27's `WallpaperAgent` requires a one-click confirmation in System Settings for third-party `.saver` bundles, verify actual state and report clearly.

## Review Focus

- Missing `assets/video.mp4` -> `install-system.sh` fails early with a clear error before modifying system state.
- Re-running `install:system` when the LaunchAgent is already loaded -> cleanly `bootout`s old agent before `bootstrap`ping so it is idempotent.
- Multi-monitor setups -> `set-still-wallpaper.swift` iterates all `NSScreen.screens`, not only `NSScreen.main`.
- Running `uninstall:system` when nothing is installed -> exits 0 cleanly without failing on missing files or unloaded agents.
- `LiveWallpaper` already running manually from `dist/wallpaper/` -> `install-system.sh` kills the old instance before starting the `~/Applications/` LaunchAgent copy so two instances don't stack.

---

### Task 1: Static Fallback Wallpaper Helper (`scripts/set-still-wallpaper.swift`)

**Files:**
- Create: `scripts/set-still-wallpaper.swift`

**Interfaces:**
- Consumes: CLI args `<video-path> <output-png-path>`
- Produces: PNG image at `<output-png-path>` and applies it as desktop image on all `NSScreen.screens` via `NSWorkspace.shared.setDesktopImageURL`.

- [ ] **Step 1: Create `scripts/set-still-wallpaper.swift`**
  Implement CLI script taking `videoPath` and `outputPath` (`CommandLine.arguments[1..2]`), extracting a frame at `CMTime(seconds: 1.0, preferredTimescale: 600)` (falling back to `.zero` if video is shorter) via `AVAssetImageGenerator` with `appliesPreferredTrackTransform = true`, encoding to PNG via `NSBitmapImageRep`, creating parent directories if needed, writing to `outputPath`, and applying to every screen in `NSScreen.screens` using `NSWorkspace.shared.setDesktopImageURL(url, for: screen, options: [:])`.
- [ ] **Step 2: Verify Swift compilation**
  Run: `xcrun swiftc -typecheck scripts/set-still-wallpaper.swift`
  Expected: Exit code 0 with no errors.
- [ ] **Step 3: Commit**
  `git add scripts/set-still-wallpaper.swift && git commit -m "feat: add Swift helper for still fallback wallpaper"`

---

### Task 2: System Install & Uninstall Scripts

**Files:**
- Create: `scripts/install-system.sh`
- Create: `scripts/uninstall-system.sh`
- Modify: `package.json:6-14`

**Interfaces:**
- Consumes: `scripts/build-wallpaper.sh`, `scripts/build-saver.sh`, `scripts/set-still-wallpaper.swift`, `assets/video.mp4`.
- Produces:
  - `npm run install:system` (`bash scripts/install-system.sh`)
  - `npm run uninstall:system` (`bash scripts/uninstall-system.sh`)
  - `~/Applications/LiveWallpaper.app`
  - `~/Library/LaunchAgents/com.live.wallpaper.plist`
  - `~/Library/Application Support/Live/wallpaper-still.png`
  - `~/Library/Screen Savers/Live.saver`

- [ ] **Step 1: Create `scripts/install-system.sh`**
  Implement `set -euo pipefail` script that:
  1. Verifies `assets/video.mp4` exists.
  2. Builds wallpaper (`bash "$ROOT_DIR/scripts/build-wallpaper.sh"`) and installs saver (`bash "$ROOT_DIR/scripts/build-saver.sh" --install`).
  3. Stops any running `LiveWallpaper` and unloads `gui/$(id -u)/com.live.wallpaper` if present (`launchctl bootout ... || true`).
  4. Copies `dist/wallpaper/LiveWallpaper.app` to `~/Applications/LiveWallpaper.app`.
  5. Runs `swift "$ROOT_DIR/scripts/set-still-wallpaper.swift" "$ROOT_DIR/assets/video.mp4" "$HOME/Library/Application Support/Live/wallpaper-still.png"`.
  6. Writes `~/Library/LaunchAgents/com.live.wallpaper.plist` with `Label` = `com.live.wallpaper`, `ProgramArguments` = `["$HOME/Applications/LiveWallpaper.app/Contents/MacOS/LiveWallpaper"]`, `RunAtLoad` = `true`, `KeepAlive` = `true`, `ProcessType` = `Interactive`.
  7. Bootstraps and kickstarts the agent via `launchctl bootstrap "gui/$(id -u)" "$PLIST_PATH"` and `launchctl kickstart -k "gui/$(id -u)/com.live.wallpaper"`.
  8. Configures `com.apple.screensaver`:
     `defaults -currentHost write com.apple.screensaver moduleDict -dict moduleName "Live" path "$HOME/Library/Screen Savers/Live.saver" type -int 0`
     `defaults -currentHost write com.apple.screensaver cleanExit -bool YES`
     and restarts `cfprefsd` (`killall cfprefsd || true`).
  9. Prints a clear summary of installed paths and status.
- [ ] **Step 2: Create `scripts/uninstall-system.sh`**
  Implement `set -euo pipefail` script that idempotently:
  1. Unloads `gui/$(id -u)/com.live.wallpaper` (`launchctl bootout ... || true`).
  2. Kills `LiveWallpaper` (`pkill -x LiveWallpaper || true`).
  3. Removes `~/Library/LaunchAgents/com.live.wallpaper.plist`, `~/Applications/LiveWallpaper.app`, `~/Library/Screen Savers/Live.saver`, and `~/Library/Application Support/Live`.
  4. Removes custom `moduleDict` from `com.apple.screensaver` (`defaults -currentHost delete com.apple.screensaver moduleDict || true`) and reloads `cfprefsd`.
- [ ] **Step 3: Wire npm scripts in `package.json`**
  Add `"install:system": "bash scripts/install-system.sh"` and `"uninstall:system": "bash scripts/uninstall-system.sh"` to `scripts` in `package.json`.
- [ ] **Step 4: Syntax-check bash scripts**
  Run: `bash -n scripts/install-system.sh && bash -n scripts/uninstall-system.sh`
  Expected: Exit code 0 with no syntax errors.
- [ ] **Step 5: Commit**
  `git add scripts/install-system.sh scripts/uninstall-system.sh package.json && git commit -m "feat: add system install and uninstall scripts for wallpaper and screensaver"`

---

### Task 3: Execute System Installation & Verify on This Mac

**Files:**
- None (verification & activation on host macOS)

- [ ] **Step 1: Run `npm run install:system`**
  Expected: Builds both bundles, installs `LiveWallpaper.app` and `Live.saver`, sets static fallback frame, loads LaunchAgent, and sets `com.apple.screensaver`.
- [ ] **Step 2: Verify live state**
  Check:
  - `pgrep -fl LiveWallpaper` shows `~/Applications/LiveWallpaper.app/Contents/MacOS/LiveWallpaper` running.
  - `launchctl print "gui/$(id -u)/com.live.wallpaper"` shows loaded & running.
  - `ls -la "$HOME/Library/Application Support/Live/wallpaper-still.png"` exists and is non-empty.
  - `ls -la "$HOME/Library/Screen Savers/Live.saver"` exists.
  - `defaults -currentHost read com.apple.screensaver moduleDict` shows `Live`.
  - Check whether macOS 27's `WallpaperAgent` picks up `Live.saver` automatically or requires opening System Settings -> Screen Saver for one-click selection, and report exact verified status.
