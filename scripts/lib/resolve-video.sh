#!/usr/bin/env bash
# Shared by the desktop installers and source-tree launchers.
resolve_video() {
  node "$1/scripts/assets.mjs" resolve --target desktop
}
