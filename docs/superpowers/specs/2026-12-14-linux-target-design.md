# Linux (Ubuntu X11/Wayland) Target Design

**Date:** 2026-12-14  
**Status:** Approved

## Intent & Goal

Prepare the `itachi-screen-saver` project for desktop Linux — specifically targeting **Ubuntu (GNOME Wayland & Xorg)** with general X11/wlroots compatibility — providing parity with the macOS setup:
1. Standalone HUD app (video loop + clock + keyboard/mouse shortcuts).
2. Screen saver mode (fullscreen looping video, exits on key/mouse input).
3. Persistent live wallpaper + static fallback wallpaper + `systemd --user` auto-start.
4. Clean one-command install, uninstall, and dependency check scripts without breaking any existing macOS workflows.

## Approaches Considered

1. **Lightweight `mpv` + X11/Wayland + `systemd --user` layer (Selected):** Zero C/C++ build toolchain required, automatic hardware video decode (`vaapi`/`vdpau`/`nvdec`), native Wayland and X11 support for the app and screensaver, and clean multi-backend wallpaper handling for Ubuntu.
2. **Native GTK4 + GStreamer + `gtk4-layer-shell` binary:** Would require heavy `-dev` dependencies on Ubuntu, still cannot render desktop-layer wallpaper on GNOME Wayland (Mutter does not support `wlr-layer-shell`), and cannot be compiled/tested from macOS. Rejected.

## Design

### 1. Cross-Platform Manifest Cleanup (`package.json`)
- Move `native/itachi_video.mm` from top-level `gea.nativeSources` into `gea.targets.macos.nativeSources` so non-macOS targets are not polluted by Objective-C++/AppKit sources.
- Add Linux npm scripts alongside existing macOS scripts:
  - `run:linux` — launch standalone HUD app (`linux/itachi-app.sh`)
  - `run:wallpaper:linux` — start live wallpaper (`linux/itachi-wallpaper.sh`)
  - `run:saver:linux` — launch screen saver (`linux/itachi-saver.sh`)
  - `install:system:linux` — install everything for current Ubuntu/Linux user (`scripts/linux/install-system.sh`)
  - `uninstall:system:linux` — cleanly remove all user-level files & services (`scripts/linux/uninstall-system.sh`)
  - `check:linux` — validate Linux scripts syntax (`bash -n`) and check runtime dependencies

### 2. Standalone HUD App (`linux/itachi-app.sh` + `linux/hud.lua`)
- Runs `assets/video.mp4` via `mpv` in fullscreen hardware-accelerated loop (`--loop-file=inf`, `--no-osc`, `--no-osd-bar`, `--mute=yes`, `--keepaspect=no` / pan-scan fill).
- Custom `mpv` Lua script (`linux/hud.lua`) renders the macOS-equivalent bottom-left HUD using ASS overlay:
  - Eyebrow: `UCHIHA ITACHI · MANGEKYOU SHARINGAN`
  - Live `HH:MM` clock updated every second
  - Hint line: `ESC çıkış · M ses · SPACE duraklat · F tam ekran · tıkla HUD gizle`
- Input bindings (`linux/input.conf`): `ESC`/`q` quit, `m` toggle mute, `SPACE` toggle pause, `f` toggle fullscreen, left click toggles HUD visibility.
- Works identically on **Ubuntu Wayland** and **Ubuntu X11**.

### 3. Screen Saver (`linux/itachi-saver.sh`)
- Fullscreen looping `mpv` with no HUD, muted, cursor hidden, exits immediately on any key press or mouse movement/click (via a lightweight Lua script `linux/saver.lua`).
- Supports optional `--window-id <wid>` so it can also plug into `xscreensaver` on X11, and works standalone with `gnome-screensaver` / idle scripts / keyboard shortcut.

### 4. Live Wallpaper & Static Fallback (`linux/itachi-wallpaper.sh` + `scripts/linux/set-still-wallpaper.sh`)
- **Static fallback wallpaper (Ubuntu GNOME + X11/Wayland):** Extracts a high-quality frame from `assets/video.mp4` via `ffmpeg` to `~/.local/share/itachi/wallpaper-still.png`, then applies it via:
  - GNOME/Ubuntu: `gsettings set org.gnome.desktop.background picture-uri` and `picture-uri-dark` (plus `org.gnome.desktop.screensaver picture-uri`).
  - KDE / wlroots / X11 fallbacks (`plasma-apply-wallpaperimage`, `swww`, `feh`) when GNOME is not active.
- **Live wallpaper session auto-detection:**
  - **X11 (Ubuntu on Xorg, i3, XFCE, etc.):** Uses `xwinwrap` + `mpv` per monitor (discovered via `xrandr`) with IPC socket (`$XDG_RUNTIME_DIR/itachi-wallpaper.sock`) for `pause`/`resume`/`mute`/`stop` control; falls back to `mpv --wid=0` if `xwinwrap` is absent.
  - **Wayland wlroots (Sway/Hyprland):** Uses `mpvpaper` across outputs (`*`).
  - **Ubuntu GNOME Wayland:** Mutter does not implement `wlr-layer-shell`, so a bare `mpv` process cannot sit behind desktop icons without a GNOME Shell extension. The script detects GNOME Wayland cleanly: if `hidamari` is installed it can hand off or otherwise keeps the extracted static wallpaper active and logs clear Ubuntu instructions (either switch login session to **Ubuntu on Xorg** for native `xwinwrap + mpv`, or use the GNOME **Hanabi** extension / **Hidamari**).
- **Control CLI (`itachi-wallpaper-ctl` or subcommands on `itachi-wallpaper`):** `play`, `pause`, `toggle-pause`, `toggle-mute`, `stop`, `status` via `mpv` JSON IPC (`socat` / `python3`).

### 5. User-Level System Install & Uninstall (`scripts/linux/install-system.sh`, `scripts/linux/uninstall-system.sh`)
- Installs without `sudo` into XDG user directories:
  - `~/.local/share/itachi/` (`video.mp4`, `hud.lua`, `saver.lua`, `input.conf`, `wallpaper-still.png`)
  - `~/.local/bin/itachi-app`, `itachi-saver`, `itachi-wallpaper`
  - `~/.local/share/applications/itachi-screen-saver.desktop` (so Ubuntu app launcher shows **Itachi Screen Saver**)
  - `~/.config/systemd/user/itachi-wallpaper.service` (enabled & started via `systemctl --user enable --now`)
- Checks required Ubuntu packages (`mpv`, `ffmpeg`, and `xwinwrap`/`socat` on X11) and prints the exact `sudo apt install ...` command for any missing package.
- `uninstall-system.sh` stops/disables `itachi-wallpaper.service`, kills running instances, and removes all installed files under `~/.local/bin`, `~/.local/share/itachi`, `~/.local/share/applications`, and `~/.config/systemd/user`.

### 6. Documentation (`README.md`)
- Update `README.md` with concise macOS and Ubuntu/Linux setup, dependencies, and usage instructions.

## Constraints & Non-Goals

- Must not require `sudo` for user-level installation (only `apt` dependency installation needs `sudo` if packages are missing).
- Must not break or alter macOS build/install behavior (`npm run build:macos`, `install:system`, etc.).
- Cannot run live X11/Wayland GUI tests on this macOS host; verification here covers `bash -n` syntax checks, `tsc --noEmit`, `npx gea inspect --json`, and dry-run/structural checks.
