# Linux (Ubuntu GNOME X11/Wayland) Target Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add full Ubuntu/GNOME (Wayland + Xorg) desktop Linux support to `itachi-screen-saver` — standalone HUD app, screen saver, live/fallback wallpaper, user-level systemd install/uninstall, and cross-platform manifest cleanup — without breaking existing macOS workflows.

**Architecture:** Use `mpv` with custom Lua OSD/input scripts for the standalone HUD app and screen saver (native on both GNOME Wayland and Xorg), `ffmpeg` + `gsettings` for GNOME static fallback/lock-screen wallpaper, and a session-aware `itachi-wallpaper` controller supporting X11 (`xwinwrap + mpv` / `mpv --wid=0`), wlroots (`mpvpaper`), and GNOME Wayland (`hidamari` or clear fallback guidance). Install cleanly into XDG user directories (`~/.local/bin`, `~/.local/share/itachi`, `~/.local/share/applications`, `~/.config/systemd/user`) without `sudo`.

**Tech Stack:** Bash, `mpv` + Lua (ASS OSD & input), `ffmpeg`, `gsettings`, `systemd --user`, `xrandr`/`xwinwrap`, `socat`/`python3` (IPC), GeaStack `package.json` manifest.

**Spec:** [docs/superpowers/specs/2026-12-14-linux-target-design.md](file:///Users/mehmetfiskindal/itachi/docs/superpowers/specs/2026-12-14-linux-target-design.md)

## Global Constraints

- Must not require `sudo` for user-level installation (only `apt` dependency installation needs `sudo` if packages are missing).
- Must not break or alter existing macOS build/install behavior (`build:macos`, `run:macos`, `build:saver`, `build:wallpaper`, `install:system`, `uninstall:system`).
- All shell scripts must use `#!/usr/bin/env bash` and `set -euo pipefail` and pass `bash -n`.
- HUD copy must match `src/index.tsx`: eyebrow `UCHIHA ITACHI · MANGEKYOU SHARINGAN`, live `HH:MM` clock, hint `ESC çıkış · M ses · SPACE duraklat · F tam ekran · tıkla HUD gizle`.

## Review Focus

- Missing `assets/video.mp4` or installed `~/.local/share/itachi/video.mp4` — every launcher must fail fast with a clear error message instead of launching an empty `mpv` window.
- Instant exit on `itachi-saver` launch due to initial mouse-pos event from `mpv` — `saver.lua` must ignore mouse events for the first ~0.6s after startup and only exit on actual movement delta or key press.
- Spaces in `$HOME` or repo paths — all path expansions in shell scripts, `.desktop`, and `systemd` unit files must be properly quoted/escaped.
- Missing optional tools (`xwinwrap`, `socat`, `hidamari`, `update-desktop-database`, `systemctl`) — scripts must gracefully fall back or print actionable Ubuntu `apt` instructions instead of crashing with `command not found`.
- GNOME Wayland live-wallpaper limitation — `itachi-wallpaper` must not hang or spawn a broken floating window on GNOME Wayland; it must detect GNOME Wayland, use `hidamari` if present, or exit cleanly with static wallpaper + actionable guidance.

---

### Task 1: Cross-Platform `package.json` Cleanup & Linux Scripts

**Files:**
- Modify: `package.json:6-66`

**Interfaces:**
- Produces: npm scripts `run:linux`, `run:wallpaper:linux`, `run:saver:linux`, `install:system:linux`, `uninstall:system:linux`, `check:linux`; `gea.targets.macos.nativeSources` containing `["native/itachi_video.mm"]`.

- [ ] **Step 1: Update `package.json`**
  - Move `native/itachi_video.mm` from top-level `gea.nativeSources` into `gea.targets.macos.nativeSources` (and remove top-level `gea.nativeSources`).
  - Add Linux npm scripts:
    - `"check:linux": "bash scripts/linux/check-linux.sh"`
    - `"run:linux": "bash linux/itachi-app.sh"`
    - `"run:saver:linux": "bash linux/itachi-saver.sh"`
    - `"run:wallpaper:linux": "bash linux/itachi-wallpaper.sh"`
    - `"install:system:linux": "bash scripts/linux/install-system.sh"`
    - `"uninstall:system:linux": "bash scripts/linux/uninstall-system.sh"`

- [ ] **Step 2: Verify GeaStack manifest & TypeScript**
  - Run: `npm run check && npx gea inspect --json`
  - Expected: `tsc --noEmit` exits 0; `gea inspect --json` shows `nativeSources: []` and `targetNativeSourcePaths.macos: ["/Users/mehmetfiskindal/itachi/native/itachi_video.mm"]`.

- [ ] **Step 3: Commit**
  - `git add package.json && git commit -m "chore: scope macOS nativeSources and add Linux npm scripts"`

---

### Task 2: Linux Standalone HUD App & Screen Saver (`linux/`)

**Files:**
- Create: `linux/hud.lua`
- Create: `linux/input.conf`
- Create: `linux/saver.lua`
- Create: `linux/itachi-app.sh`
- Create: `linux/itachi-saver.sh`

**Interfaces:**
- Consumes: `assets/video.mp4` (or installed `~/.local/share/itachi/video.mp4`).
- Produces: Executable scripts `linux/itachi-app.sh` and `linux/itachi-saver.sh`, plus `mpv` scripts `linux/hud.lua`, `linux/saver.lua`, `linux/input.conf` that `scripts/linux/install-system.sh` copies into `~/.local/share/itachi/`.

- [ ] **Step 1: Create `linux/hud.lua` and `linux/input.conf`**
  - `linux/hud.lua`: Uses `mp.create_osd_overlay("ass-events")` to draw bottom-left HUD matching `src/styles.css` & `src/index.tsx`:
    - Eyebrow: `UCHIHA ITACHI · MANGEKYOU SHARINGAN` (`#ef4444`)
    - Live `os.date("%H:%M")` clock (`#f8fafc`, large font) updated every 1s via `mp.add_periodic_timer(1, render)`
    - Hint: `ESC çıkış · M ses · SPACE duraklat · F tam ekran · tıkla HUD gizle`
    - Handles `mp.register_script_message("toggle-hud", ...)` to toggle visibility.
  - `linux/input.conf`: Maps `ESC quit`, `q quit`, `m cycle mute`, `SPACE cycle pause`, `f cycle fullscreen`, `MBTN_LEFT script-message toggle-hud`.

- [ ] **Step 2: Create `linux/saver.lua`**
  - Records startup time (`mp.get_time()`) and initial `mouse-pos`; ignores events during initial 0.6s grace window.
  - Exits `mpv` (`mp.command("quit")`) on any key press (`ANY_UNICODE` / `mp.add_forced_key_binding` for common keys + `MBTN_LEFT`/`MBTN_RIGHT`) or mouse movement exceeding 8px from initial position.

- [ ] **Step 3: Create `linux/itachi-app.sh` and `linux/itachi-saver.sh`**
  - Both scripts resolve data dir (`ITACHI_DATA_DIR`, defaulting to repo root `assets/` & `linux/` when run from repo, or `~/.local/share/itachi` when installed in `~/.local/bin`).
  - Fail fast with clear message if `mpv` or `video.mp4` is missing.
  - `linux/itachi-app.sh`: Launches `mpv --fs --loop-file=inf --mute=yes --no-osc --no-osd-bar --panscan=1.0 --hwdec=auto-safe --title="Itachi — Mangekyou Sharingan" --input-conf=... --script=... "$VIDEO_PATH"`.
  - `linux/itachi-saver.sh`: Supports optional `--window-id <wid>` (passes `--wid=<wid>` to `mpv` for XScreenSaver) or fullscreen standalone mode (`--fs --cursor-autohide=always --script=.../saver.lua`), muted and looping.
  - Make both executable (`chmod +x`).

- [ ] **Step 4: Verify syntax**
  - Run: `bash -n linux/itachi-app.sh linux/itachi-saver.sh`
  - Expected: exit 0 with no errors.

- [ ] **Step 5: Commit**
  - `git add linux/ && git commit -m "feat(linux): add standalone HUD app and screen saver"`

---

### Task 3: Linux Live Wallpaper & GNOME Static Fallback

**Files:**
- Create: `scripts/linux/set-still-wallpaper.sh`
- Create: `linux/itachi-wallpaper.sh`

**Interfaces:**
- Consumes: `assets/video.mp4` (or `~/.local/share/itachi/video.mp4`).
- Produces:
  - `scripts/linux/set-still-wallpaper.sh <video-path> <out-png-path>` — extracts frame via `ffmpeg` and sets GNOME/KDE/X11/Wayland static wallpaper.
  - `linux/itachi-wallpaper.sh [start|stop|play|pause|toggle-pause|toggle-mute|status]` — session-aware live wallpaper runner and IPC controller.

- [ ] **Step 1: Create `scripts/linux/set-still-wallpaper.sh`**
  - Extracts a PNG frame using `ffmpeg -y -ss 00:00:01 -i "$VIDEO_SRC" -frames:v 1 -q:v 2 "$OUT_PNG"` (falls back to `-ss 00:00:00` if output is empty).
  - Applies static wallpaper:
    - If `gsettings` exists and GNOME schema `org.gnome.desktop.background` is present: sets `picture-uri`, `picture-uri-dark`, and `org.gnome.desktop.screensaver picture-uri` to `file://$OUT_PNG`.
    - Else falls back to `plasma-apply-wallpaperimage`, `swww img`, or `feh --bg-fill` when available.
  - `chmod +x scripts/linux/set-still-wallpaper.sh`.

- [ ] **Step 2: Create `linux/itachi-wallpaper.sh`**
  - Resolves `video.mp4` from `ITACHI_DATA_DIR`, repo `assets/`, or `~/.local/share/itachi/`.
  - Uses IPC socket `${XDG_RUNTIME_DIR:-/tmp}/itachi-wallpaper.sock` and PID file `${XDG_RUNTIME_DIR:-/tmp}/itachi-wallpaper.pids`.
  - Implements subcommands: `start` (default), `stop`, `play`, `pause`, `toggle-pause`, `toggle-mute`, `status` (IPC helper tries `socat`, falls back to `python3` Unix socket).
  - On `start`, detects session (`XDG_SESSION_TYPE`, `XDG_CURRENT_DESKTOP`):
    - **X11**: Enumerates connected monitors via `xrandr` and launches `xwinwrap -ni -b -nf -ov -g <W>x<H>+<X>+<Y> -- mpv -wid WID ...` per monitor (attaching IPC socket to the primary instance); falls back to `mpv --wid=0 ...` if `xwinwrap` is missing.
    - **Wayland (wlroots)**: Launches `mpvpaper -o "no-audio loop panscan=1.0 hwdec=auto-safe input-ipc-server=$SOCK" '*' "$VIDEO_PATH"` if `mpvpaper` is installed.
    - **Ubuntu GNOME Wayland**: If `hidamari` is installed, informs/launches cleanly; otherwise exits 0 with a clear Ubuntu message explaining that GNOME Wayland (Mutter) doesn't support `wlr-layer-shell`, confirming the GNOME static wallpaper is active, and giving the exact options (switch to **Ubuntu on Xorg** at login, or install **Hidamari** / **Hanabi** pointing to `$VIDEO_PATH`).
  - `chmod +x linux/itachi-wallpaper.sh`.

- [ ] **Step 3: Verify syntax**
  - Run: `bash -n scripts/linux/set-still-wallpaper.sh linux/itachi-wallpaper.sh`
  - Expected: exit 0 with no errors.

- [ ] **Step 4: Commit**
  - `git add linux/itachi-wallpaper.sh scripts/linux/set-still-wallpaper.sh && git commit -m "feat(linux): add live wallpaper controller and GNOME still fallback"`

---

### Task 4: Ubuntu System Install, Uninstall, Check & README

**Files:**
- Create: `scripts/linux/check-linux.sh`
- Create: `scripts/linux/install-system.sh`
- Create: `scripts/linux/uninstall-system.sh`
- Modify: `README.md`

**Interfaces:**
- Consumes: `linux/itachi-app.sh`, `linux/itachi-saver.sh`, `linux/itachi-wallpaper.sh`, `linux/hud.lua`, `linux/saver.lua`, `linux/input.conf`, `scripts/linux/set-still-wallpaper.sh`, `assets/video.mp4`.
- Produces: User-level XDG installation (`~/.local/bin/itachi-*`, `~/.local/share/itachi/`, `~/.local/share/applications/itachi-screen-saver.desktop`, `~/.config/systemd/user/itachi-wallpaper.service`) and `npm run check:linux`.

- [ ] **Step 1: Create `scripts/linux/check-linux.sh`**
  - Runs `bash -n` on all `linux/*.sh` and `scripts/linux/*.sh` files.
  - Verifies `assets/video.mp4`, `linux/hud.lua`, `linux/saver.lua`, `linux/input.conf` exist.
  - On Linux (`uname -s == Linux`), checks `mpv`, `ffmpeg`, `socat`/`python3`, `gsettings` (GNOME), `xrandr`/`xwinwrap` (X11) and prints exact `sudo apt install` command for any missing packages; on macOS prints a note that syntax & asset checks passed and runtime checks apply on Linux.

- [ ] **Step 2: Create `scripts/linux/install-system.sh`**
  - Validates `assets/video.mp4` exists.
  - Checks Ubuntu dependencies (`mpv`, `ffmpeg`) and warns with exact `sudo apt update && sudo apt install -y mpv ffmpeg socat x11-xserver-utils` command if missing.
  - Copies `assets/video.mp4`, `linux/hud.lua`, `linux/saver.lua`, `linux/input.conf` to `~/.local/share/itachi/`.
  - Copies `linux/itachi-app.sh`, `linux/itachi-saver.sh`, `linux/itachi-wallpaper.sh` to `~/.local/bin/itachi-app`, `itachi-saver`, `itachi-wallpaper` (`chmod +x`).
  - Runs `scripts/linux/set-still-wallpaper.sh` to extract & apply `~/.local/share/itachi/wallpaper-still.png` on GNOME (when `ffmpeg` is present).
  - Writes `~/.local/share/applications/itachi-screen-saver.desktop` (with `Exec=$HOME/.local/bin/itachi-app`) and runs `update-desktop-database` if available.
  - Writes `~/.config/systemd/user/itachi-wallpaper.service` (`ExecStart=$HOME/.local/bin/itachi-wallpaper start`, `ExecStop=$HOME/.local/bin/itachi-wallpaper stop`, `WantedBy=graphical-session.target`) and enables/starts it if `systemctl --user` is available and active.

- [ ] **Step 3: Create `scripts/linux/uninstall-system.sh`**
  - Stops and disables `itachi-wallpaper.service` via `systemctl --user` (ignoring errors if absent).
  - Calls `~/.local/bin/itachi-wallpaper stop` if present.
  - Removes `~/.local/bin/itachi-app`, `itachi-saver`, `itachi-wallpaper`, `~/.local/share/itachi`, `~/.local/share/applications/itachi-screen-saver.desktop`, and `~/.config/systemd/user/itachi-wallpaper.service`.
  - Runs `systemctl --user daemon-reload` and `update-desktop-database` if available.

- [ ] **Step 4: Update `README.md`**
  - Document both macOS and Ubuntu/GNOME setup, `apt` dependencies, npm scripts, wallpaper IPC controls, and the GNOME Wayland vs. Ubuntu on Xorg note.

- [ ] **Step 5: Run full verification**
  - Run: `npm run check && npm run check:linux && npx gea inspect --json`
  - Expected: all exit 0; `check:linux` passes all `bash -n` and asset checks.

- [ ] **Step 6: Commit**
  - `git add scripts/linux/ README.md && git commit -m "feat(linux): add Ubuntu/GNOME install, uninstall, check scripts and docs"`
