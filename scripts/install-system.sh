#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=lib/resolve-video.sh
source "$ROOT_DIR/scripts/lib/resolve-video.sh"
VIDEO_SRC="$(resolve_video "$ROOT_DIR")"

APP_INSTALL_DIR="$HOME/Applications"
APP_INSTALL_PATH="$APP_INSTALL_DIR/ItachiWallpaper.app"
SUPPORT_DIR="$HOME/Library/Application Support/Itachionmac"
STILL_PATH="$SUPPORT_DIR/wallpaper-still.png"
LAUNCH_AGENTS_DIR="$HOME/Library/LaunchAgents"
AGENT_LABEL="com.itachionmac.wallpaper"
AGENT_PLIST="$LAUNCH_AGENTS_DIR/${AGENT_LABEL}.plist"
SAVER_INSTALL_PATH="$HOME/Library/Screen Savers/Itachi.saver"
USER_UID="$(id -u)"

echo "==> Building ItachiWallpaper.app..."
bash "$ROOT_DIR/scripts/build-wallpaper.sh"

echo "==> Building and installing Itachi.saver..."
bash "$ROOT_DIR/scripts/build-saver.sh" --install

echo "==> Stopping existing ItachiWallpaper instances..."
launchctl bootout "gui/${USER_UID}/${AGENT_LABEL}" >/dev/null 2>&1 || true
pkill -x ItachiWallpaper >/dev/null 2>&1 || true

echo "==> Installing ItachiWallpaper.app to $APP_INSTALL_PATH..."
mkdir -p "$APP_INSTALL_DIR"
rm -rf "$APP_INSTALL_PATH"
cp -R "$ROOT_DIR/dist/wallpaper/ItachiWallpaper.app" "$APP_INSTALL_PATH"

echo "==> Extracting and setting static fallback wallpaper..."
mkdir -p "$SUPPORT_DIR"
swift "$ROOT_DIR/scripts/set-still-wallpaper.swift" "$VIDEO_SRC" "$STILL_PATH"

echo "==> Installing LaunchAgent ($AGENT_PLIST)..."
mkdir -p "$LAUNCH_AGENTS_DIR"
cat > "$AGENT_PLIST" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>Label</key>
  <string>${AGENT_LABEL}</string>
  <key>ProgramArguments</key>
  <array>
    <string>${APP_INSTALL_PATH}/Contents/MacOS/ItachiWallpaper</string>
  </array>
  <key>RunAtLoad</key>
  <true/>
  <key>KeepAlive</key>
  <true/>
  <key>ProcessType</key>
  <string>Interactive</string>
</dict>
</plist>
EOF

launchctl bootstrap "gui/${USER_UID}" "$AGENT_PLIST"
launchctl kickstart -k "gui/${USER_UID}/${AGENT_LABEL}"

echo "==> Selecting Itachi as the active screen saver..."
defaults -currentHost write com.apple.screensaver moduleDict -dict \
  moduleName -string "Itachi" \
  path -string "$SAVER_INSTALL_PATH" \
  type -int 0
defaults -currentHost write com.apple.screensaver cleanExit -bool YES
killall cfprefsd >/dev/null 2>&1 || true

echo ""
echo "Done!"
echo "  Live wallpaper app : $APP_INSTALL_PATH"
echo "  LaunchAgent        : $AGENT_PLIST"
echo "  Fallback wallpaper : $STILL_PATH"
echo "  Screen saver       : $SAVER_INSTALL_PATH"
