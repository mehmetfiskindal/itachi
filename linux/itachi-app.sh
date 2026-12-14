#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEFAULT_DATA_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/itachi"

resolve_data_dir() {
  if [[ -n "${ITACHI_DATA_DIR:-}" && -d "$ITACHI_DATA_DIR" ]]; then
    printf '%s\n' "$ITACHI_DATA_DIR"
  elif [[ -f "$SCRIPT_DIR/../assets/video.mp4" && -f "$SCRIPT_DIR/hud.lua" ]]; then
    printf '%s\n' "$SCRIPT_DIR"
  elif [[ -f "$DEFAULT_DATA_DIR/video.mp4" ]]; then
    printf '%s\n' "$DEFAULT_DATA_DIR"
  else
    printf '%s\n' "$DEFAULT_DATA_DIR"
  fi
}

DATA_DIR="$(resolve_data_dir)"

if [[ -f "$DATA_DIR/video.mp4" ]]; then
  VIDEO_PATH="$DATA_DIR/video.mp4"
elif [[ -f "$DATA_DIR/../assets/video.mp4" ]]; then
  VIDEO_PATH="$DATA_DIR/../assets/video.mp4"
else
  echo "Error: video.mp4 not found in $DATA_DIR or repo assets/." >&2
  exit 1
fi

HUD_SCRIPT="$DATA_DIR/hud.lua"
INPUT_CONF="$DATA_DIR/input.conf"

if ! command -v mpv >/dev/null 2>&1; then
  echo "Error: 'mpv' is not installed. Install it on Ubuntu with:" >&2
  echo "  sudo apt update && sudo apt install -y mpv" >&2
  exit 1
fi

exec mpv \
  --no-config \
  --fs \
  --loop-file=inf \
  --mute=yes \
  --no-osc \
  --no-osd-bar \
  --osd-level=0 \
  --panscan=1.0 \
  --hwdec=auto-safe \
  --cursor-autohide=1500 \
  --title="Itachi — Mangekyou Sharingan" \
  --input-conf="$INPUT_CONF" \
  --script="$HUD_SCRIPT" \
  "$@" \
  "$VIDEO_PATH"
