# Itachi Screen Saver & Live Wallpaper

Uchiha Itachi — Mangekyou Sharingan animated screen saver, HUD app, and live wallpaper for **macOS** and **Ubuntu Linux (GNOME Wayland & Xorg)**.

## Video (gerekli)

Repo lisans nedeniyle video içermez. Kendi videonu `assets/video.mp4` olarak koy
veya `ITACHI_VIDEO=/yol/video.mp4` ile ver. Ayrıntılar: [docs/ASSETS.md](docs/ASSETS.md).

## macOS

```sh
# Build & run standalone GeaStack HUD app
npm run build:macos
npm run run:macos

# Install persistent live wallpaper, fallback wallpaper & .saver bundle
npm run install:system

# Uninstall
npm run uninstall:system
```

## Ubuntu / Linux (GNOME)

### Prerequisites

```sh
sudo apt update && sudo apt install -y mpv ffmpeg socat x11-xserver-utils
```

*(For multi-monitor X11 live wallpaper behind desktop icons, optionally install `xwinwrap`; otherwise `mpv --wid=0` is used automatically.)*

### Run from repo

```sh
# Standalone HUD app (GNOME Wayland & Xorg)
npm run run:linux

# Fullscreen screen saver (exits on any key or mouse movement)
npm run run:saver:linux

# Live wallpaper controller
npm run run:wallpaper:linux
```

### User-level System Install (no `sudo`)

```sh
npm run install:system:linux
```

This installs:
- `~/.local/bin/itachi-app`, `itachi-saver`, `itachi-wallpaper`
- `~/.local/share/itachi/` (`video.mp4`, `hud.lua`, `saver.lua`, `input.conf`, `wallpaper-still.png`)
- GNOME desktop & lock-screen static fallback wallpaper via `gsettings`
- `~/.local/share/applications/itachi-screen-saver.desktop` (Ubuntu app launcher)
- `~/.config/systemd/user/itachi-wallpaper.service` (auto-start on graphical login)

### Live Wallpaper Controls (IPC)

```sh
itachi-wallpaper toggle-pause
itachi-wallpaper toggle-mute
itachi-wallpaper status
itachi-wallpaper stop
```

### GNOME Wayland vs. Ubuntu on Xorg Note

- **`itachi-app`** (HUD app) and **`itachi-saver`** (screen saver) work natively on both **GNOME Wayland** and **Ubuntu on Xorg**.
- **Static wallpaper & lock screen** are applied automatically on GNOME via `gsettings`.
- **Live video wallpaper:** GNOME's Wayland compositor (Mutter) does not implement `wlr-layer-shell`. On **Ubuntu on Xorg**, `itachi-wallpaper` runs live video natively behind desktop icons. On **GNOME Wayland**, it automatically uses **Hidamari** if installed, or keeps the static GNOME wallpaper active with instructions for **Ubuntu on Xorg** / **Hidamari** / **Hanabi**.

### Uninstall (Linux)

```sh
npm run uninstall:system:linux
```
