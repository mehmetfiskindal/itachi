#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
arch=${SAILFISH_ARCH:-aarch64}
case "$arch" in aarch64|armv7hl|i486) ;; *) echo "Invalid SAILFISH_ARCH" >&2; exit 2 ;; esac

# Use an isolated app manifest so the Apple Objective-C++ bridge stays macOS-only.
work="$PWD/dist/sailfish/$arch"
app="$work/app"
target="$work/linux/targets/sailfish-os"
mkdir -p "$app/assets" "$work/linux/targets" "$work/core"
ln -sfn "$PWD/node_modules" "$work/linux/node_modules"
ln -sfn "$PWD/node_modules/@geastack" "$work/core/packages"
cp -R node_modules/@geastack/linux/targets/sailfish-os "$work/linux/targets/"
cp -R src "$app/"
cat linux/sailfish/styles.css >> "$app/src/styles.css"
cp -R assets/fonts "$app/assets/"
cp linux/sailfish/icon.png "$app/"
cp tsconfig.json "$app/"
node - "$app" <<'NODE'
const pkg = require('./package.json')
delete pkg.gea.nativeSources
pkg.gea.icons = {512: 'icon.png'}
require('fs').writeFileSync(process.argv[2] + '/package.json', JSON.stringify(pkg))
NODE

animation=$(node scripts/assets.mjs prepare --target sailfish)
cp "$animation" "$app/assets/live.gif"
echo "export const background = 'assets/live.gif'" > "$app/src/background.ts"
node "$target/prepare.mjs" "$app" "$arch" "$work/core"
project="$target/build/live-$arch/project"
node scripts/linux/sailfish-playback.mjs "$project" "$app/assets/live.gif"
if [[ ${1:-} == --prepare ]]; then exit 0; fi
if [[ "$arch" == aarch64 ]] && ! command -v "${SFDK_BIN:-sfdk}" >/dev/null; then
  exec bash scripts/linux/sailfish-podman.sh "$project"
fi
cd "$project"
"${SFDK_BIN:-sfdk}" -c "target=SailfishOS-5.1.0.11-$arch" build
