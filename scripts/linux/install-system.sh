#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
# shellcheck source=../lib/resolve-video.sh
source "$ROOT_DIR/scripts/lib/resolve-video.sh"
VIDEO_SRC="$(resolve_video "$ROOT_DIR")"

BIN_DIR="$HOME/.local/bin"
DATA_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/itachi"
APPS_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
SYSTEMD_USER_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user"
STILL_PATH="$DATA_DIR/wallpaper-still.png"
DESKTOP_FILE="$APPS_DIR/itachi-screen-saver.desktop"
SERVICE_FILE="$SYSTEMD_USER_DIR/itachi-wallpaper.service"

echo "==> Checking Ubuntu/Linux dependencies..."
MISSING_APT=()
command -v mpv >/dev/null 2>&1 || MISSING_APT+=(mpv)
command -v ffmpeg >/dev/null 2>&1 || MISSING_APT+=(ffmpeg)
if ! command -v socat >/dev/null 2>&1 && ! command -v python3 >/dev/null 2>&1; then
  MISSING_APT+=(socat)
fi

if [[ ${#MISSING_APT[@]} -gt 0 ]]; then
  echo "Warning: Missing packages: ${MISSING_APT[*]}" >&2
  echo "Install them on Ubuntu with:" >&2
  echo "  sudo apt update && sudo apt install -y ${MISSING_APT[*]} x11-xserver-utils" >&2
  echo "" >&2
fi

echo "==> Installing assets and mpv scripts to $DATA_DIR..."
mkdir -p "$DATA_DIR" "$BIN_DIR" "$APPS_DIR" "$SYSTEMD_USER_DIR"
cp "$VIDEO_SRC" "$DATA_DIR/video.mp4"
cp "$ROOT_DIR/linux/hud.lua" "$DATA_DIR/hud.lua"
cp "$ROOT_DIR/linux/saver.lua" "$DATA_DIR/saver.lua"
cp "$ROOT_DIR/linux/input.conf" "$DATA_DIR/input.conf"

echo "==> Installing executables to $BIN_DIR..."
install -m 0755 "$ROOT_DIR/linux/itachi-app.sh" "$BIN_DIR/itachi-app"
install -m 0755 "$ROOT_DIR/linux/itachi-saver.sh" "$BIN_DIR/itachi-saver"
install -m 0755 "$ROOT_DIR/linux/itachi-wallpaper.sh" "$BIN_DIR/itachi-wallpaper"

echo "==> Extracting and applying GNOME static fallback wallpaper..."
bash "$ROOT_DIR/scripts/linux/set-still-wallpaper.sh" "$DATA_DIR/video.mp4" "$STILL_PATH"

echo "==> Installing desktop entry ($DESKTOP_FILE)..."
cat > "$DESKTOP_FILE" <<EOF
[Desktop Entry]
Type=Application
Name=Itachi Screen Saver
Comment=Uchiha Itachi Mangekyou Sharingan animated screen saver & HUD
Exec=$BIN_DIR/itachi-app
Terminal=false
Categories=Utility;AudioVideo;
StartupNotify=false
EOF

if command -v update-desktop-database >/dev/null 2>&1; then
  update-desktop-database "$APPS_DIR" >/dev/null 2>&1 || true
fi

echo "==> Installing systemd user service ($SERVICE_FILE)..."
cat > "$SERVICE_FILE" <<EOF
[Unit]
Description=Itachi Live Wallpaper
PartOf=graphical-session.target
After=graphical-session.target

[Service]
Type=simple
ExecStart=$BIN_DIR/itachi-wallpaper start
ExecStop=$BIN_DIR/itachi-wallpaper stop
Restart=on-failure
RestartSec=3

[Install]
WantedBy=graphical-session.target
EOF

if command -v systemctl >/dev/null 2>&1 && systemctl --user show-environment >/dev/null 2>&1; then
  systemctl --user daemon-reload
  systemctl --user enable --now itachi-wallpaper.service || true
else
  echo "Note: systemd user session not active; enable later with:"
  echo "  systemctl --user daemon-reload && systemctl --user enable --now itachi-wallpaper.service"
fi

echo ""
echo "Done!"
echo "  Data dir           : $DATA_DIR"
echo "  Executables        : $BIN_DIR/itachi-{app,saver,wallpaper}"
echo "  Fallback wallpaper : $STILL_PATH"
echo "  Desktop launcher   : $DESKTOP_FILE"
echo "  Systemd service    : $SERVICE_FILE"
echo ""
if [[ ":${PATH}:" != *":${BIN_DIR}:"* ]]; then
  echo "Tip: Add ~/.local/bin to your PATH if 'itachi-app' is not found:"
  echo "  export PATH=\"\$HOME/.local/bin:\$PATH\""
fi
