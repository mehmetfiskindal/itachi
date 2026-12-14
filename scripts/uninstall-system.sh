#!/usr/bin/env bash
set -euo pipefail

APP_INSTALL_PATH="$HOME/Applications/ItachiWallpaper.app"
SUPPORT_DIR="$HOME/Library/Application Support/Itachionmac"
AGENT_LABEL="com.itachionmac.wallpaper"
AGENT_PLIST="$HOME/Library/LaunchAgents/${AGENT_LABEL}.plist"
SAVER_INSTALL_PATH="$HOME/Library/Screen Savers/Itachi.saver"
USER_UID="$(id -u)"

echo "==> Stopping and unloading LaunchAgent..."
launchctl bootout "gui/${USER_UID}/${AGENT_LABEL}" >/dev/null 2>&1 || true
pkill -x ItachiWallpaper >/dev/null 2>&1 || true

echo "==> Removing installed files..."
rm -f "$AGENT_PLIST"
rm -rf "$APP_INSTALL_PATH"
rm -rf "$SAVER_INSTALL_PATH"
rm -rf "$SUPPORT_DIR"

echo "==> Clearing Itachi screen saver preference..."
defaults -currentHost delete com.apple.screensaver moduleDict >/dev/null 2>&1 || true
killall cfprefsd >/dev/null 2>&1 || true

echo "Uninstalled Itachi live wallpaper and screen saver."
echo "You can pick your preferred wallpaper/screen saver in System Settings."
