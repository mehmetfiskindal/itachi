#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_DIR="$ROOT_DIR/dist/saver"
BUNDLE_DIR="$OUT_DIR/Itachi.saver"
MACOS_DIR="$BUNDLE_DIR/Contents/MacOS"
RES_MEDIA_DIR="$BUNDLE_DIR/Contents/Resources/media"
ARCH="$(uname -m)"

rm -rf "$BUNDLE_DIR"
mkdir -p "$MACOS_DIR" "$RES_MEDIA_DIR"

cp "$ROOT_DIR/saver/Info.plist" "$BUNDLE_DIR/Contents/Info.plist"

shopt -s nullglob
VIDEO_FOUND=0
for f in "$ROOT_DIR"/assets/*.mp4 "$ROOT_DIR"/assets/*.mov "$ROOT_DIR"/assets/*.m4v; do
  cp "$f" "$RES_MEDIA_DIR/"
  VIDEO_FOUND=1
done
shopt -u nullglob

if [[ "$VIDEO_FOUND" -eq 0 ]]; then
  echo "Error: No .mp4/.mov/.m4v file found in $ROOT_DIR/assets" >&2
  exit 1
fi

SDK_PATH="$(xcrun --sdk macosx --show-sdk-path)"
xcrun swiftc \
  -O \
  -parse-as-library \
  -emit-library \
  -Xlinker -bundle \
  -target "${ARCH}-apple-macos13.0" \
  -sdk "$SDK_PATH" \
  -framework ScreenSaver \
  -framework AVFoundation \
  -framework CoreMedia \
  -framework QuartzCore \
  -framework AppKit \
  "$ROOT_DIR/saver/ItachiSaverView.swift" \
  -o "$MACOS_DIR/Itachi"

codesign --force --sign - "$BUNDLE_DIR" >/dev/null 2>&1 || true

echo "Built: $BUNDLE_DIR"

if [[ "${1:-}" == "--install" ]]; then
  INSTALL_DIR="$HOME/Library/Screen Savers"
  mkdir -p "$INSTALL_DIR"
  rm -rf "$INSTALL_DIR/Itachi.saver"
  cp -R "$BUNDLE_DIR" "$INSTALL_DIR/Itachi.saver"
  echo "Installed to: $INSTALL_DIR/Itachi.saver"
  echo "Open System Settings -> Screen Saver and select 'Itachi'."
fi
