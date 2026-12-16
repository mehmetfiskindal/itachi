#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"

SCRIPTS=(
  "$ROOT_DIR/linux/live-app.sh"
  "$ROOT_DIR/linux/live-saver.sh"
  "$ROOT_DIR/linux/live-wallpaper.sh"
  "$ROOT_DIR/scripts/linux/set-still-wallpaper.sh"
  "$ROOT_DIR/scripts/linux/install-system.sh"
  "$ROOT_DIR/scripts/linux/uninstall-system.sh"
  "$ROOT_DIR/scripts/linux/build-sailfish.sh"
  "$ROOT_DIR/scripts/linux/sailfish-podman.sh"
  "$ROOT_DIR/scripts/linux/check-linux.sh"
)

ASSETS=(
  "$(node "$ROOT_DIR/scripts/assets.mjs" resolve --target desktop)"
  "$ROOT_DIR/linux/hud.lua"
  "$ROOT_DIR/linux/saver.lua"
  "$ROOT_DIR/linux/input.conf"
)

echo "==> Checking Linux shell script syntax (bash -n)..."
for script in "${SCRIPTS[@]}"; do
  if [[ ! -f "$script" ]]; then
    echo "Error: missing script: $script" >&2
    exit 1
  fi
  bash -n "$script"
done

echo "==> Checking required Linux assets and mpv configs..."
for asset in "${ASSETS[@]}"; do
  if [[ ! -f "$asset" ]]; then
    echo "Error: missing required file: $asset" >&2
    exit 1
  fi
done

if [[ "$(uname -s)" == "Linux" ]]; then
  echo "==> Checking Ubuntu/Linux runtime dependencies..."
  MISSING_APT=()
  command -v mpv >/dev/null 2>&1 || MISSING_APT+=(mpv)
  command -v ffmpeg >/dev/null 2>&1 || MISSING_APT+=(ffmpeg)
  if ! command -v socat >/dev/null 2>&1 && ! command -v python3 >/dev/null 2>&1; then
    MISSING_APT+=(socat)
  fi
  if [[ "${XDG_SESSION_TYPE:-}" == "x11" ]]; then
    command -v xrandr >/dev/null 2>&1 || MISSING_APT+=(x11-xserver-utils)
  fi

  if [[ ${#MISSING_APT[@]} -gt 0 ]]; then
    echo "Missing recommended Ubuntu packages: ${MISSING_APT[*]}"
    echo "Install with:"
    echo "  sudo apt update && sudo apt install -y ${MISSING_APT[*]}"
  else
    echo "All core Linux runtime dependencies are installed."
  fi
else
  echo "Note: Running on $(uname -s); syntax and asset checks passed (runtime dependency checks run on Linux)."
fi

echo "Linux target check passed."
