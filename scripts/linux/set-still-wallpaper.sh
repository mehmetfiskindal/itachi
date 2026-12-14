#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 2 ]]; then
  echo "Usage: $0 <video-path> <output-png-path>" >&2
  exit 1
fi

VIDEO_SRC="$1"
OUT_PNG="$2"

if [[ ! -f "$VIDEO_SRC" ]]; then
  echo "Error: video not found: $VIDEO_SRC" >&2
  exit 1
fi

if ! command -v ffmpeg >/dev/null 2>&1; then
  echo "Warning: 'ffmpeg' is not installed; skipping static fallback wallpaper extraction." >&2
  echo "  Install on Ubuntu with: sudo apt update && sudo apt install -y ffmpeg" >&2
  exit 0
fi

mkdir -p "$(dirname "$OUT_PNG")"

# Try extracting a representative frame at 1s; fall back to first frame if video is shorter
if ! ffmpeg -y -loglevel error -ss 00:00:01 -i "$VIDEO_SRC" -frames:v 1 -q:v 2 "$OUT_PNG" || [[ ! -s "$OUT_PNG" ]]; then
  ffmpeg -y -loglevel error -ss 00:00:00 -i "$VIDEO_SRC" -frames:v 1 -q:v 2 "$OUT_PNG"
fi

if [[ ! -s "$OUT_PNG" ]]; then
  echo "Error: failed to extract still frame from $VIDEO_SRC" >&2
  exit 1
fi

ABS_PNG="$(cd "$(dirname "$OUT_PNG")" && pwd)/$(basename "$OUT_PNG")"
FILE_URI="file://${ABS_PNG}"

apply_gnome_wallpaper() {
  if ! command -v gsettings >/dev/null 2>&1; then
    return 1
  fi
  if ! gsettings list-schemas 2>/dev/null | grep -qx "org.gnome.desktop.background"; then
    return 1
  fi

  gsettings set org.gnome.desktop.background picture-uri "$FILE_URI" || true
  if gsettings list-keys org.gnome.desktop.background 2>/dev/null | grep -qx "picture-uri-dark"; then
    gsettings set org.gnome.desktop.background picture-uri-dark "$FILE_URI" || true
  fi
  gsettings set org.gnome.desktop.background picture-options "zoom" || true

  if gsettings list-schemas 2>/dev/null | grep -qx "org.gnome.desktop.screensaver"; then
    if gsettings list-keys org.gnome.desktop.screensaver 2>/dev/null | grep -qx "picture-uri"; then
      gsettings set org.gnome.desktop.screensaver picture-uri "$FILE_URI" || true
    fi
  fi
  echo "Applied GNOME wallpaper & lock screen image: $ABS_PNG"
  return 0
}

if apply_gnome_wallpaper; then
  exit 0
fi

if command -v plasma-apply-wallpaperimage >/dev/null 2>&1; then
  plasma-apply-wallpaperimage "$ABS_PNG" || true
  echo "Applied KDE Plasma wallpaper: $ABS_PNG"
elif command -v swww >/dev/null 2>&1; then
  swww img "$ABS_PNG" || true
  echo "Applied swww wallpaper: $ABS_PNG"
elif command -v feh >/dev/null 2>&1; then
  feh --bg-fill "$ABS_PNG" || true
  echo "Applied feh wallpaper: $ABS_PNG"
else
  echo "Extracted static wallpaper to $ABS_PNG (no supported desktop wallpaper setter detected)."
fi
