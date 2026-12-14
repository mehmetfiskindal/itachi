#!/usr/bin/env bash
set -euo pipefail

BIN_DIR="$HOME/.local/bin"
DATA_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/itachi"
APPS_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
SYSTEMD_USER_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user"
DESKTOP_FILE="$APPS_DIR/itachi-screen-saver.desktop"
SERVICE_FILE="$SYSTEMD_USER_DIR/itachi-wallpaper.service"

echo "==> Stopping and disabling systemd user service..."
if command -v systemctl >/dev/null 2>&1 && systemctl --user show-environment >/dev/null 2>&1; then
  systemctl --user disable --now itachi-wallpaper.service >/dev/null 2>&1 || true
fi

if [[ -x "$BIN_DIR/itachi-wallpaper" ]]; then
  "$BIN_DIR/itachi-wallpaper" stop >/dev/null 2>&1 || true
fi

echo "==> Removing installed files..."
rm -f "$BIN_DIR/itachi-app" "$BIN_DIR/itachi-saver" "$BIN_DIR/itachi-wallpaper"
rm -f "$DESKTOP_FILE" "$SERVICE_FILE"
rm -rf "$DATA_DIR"

if command -v systemctl >/dev/null 2>&1 && systemctl --user show-environment >/dev/null 2>&1; then
  systemctl --user daemon-reload >/dev/null 2>&1 || true
fi

if command -v update-desktop-database >/dev/null 2>&1; then
  update-desktop-database "$APPS_DIR" >/dev/null 2>&1 || true
fi

echo "Uninstalled Itachi Linux app, live wallpaper, and screen saver."
echo "You can pick your preferred wallpaper in Ubuntu Settings -> Appearance."
