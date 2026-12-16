#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."

device=${1:-${SAILFISH_DEVICE:-}}
if [[ ! "$device" =~ ^[a-zA-Z0-9_][a-zA-Z0-9_-]*@[a-zA-Z0-9][a-zA-Z0-9.-]*$ ]]; then
  echo 'Usage: npm run install:sailfish -- user@device' >&2
  exit 2
fi

version=$(node -p 'require("./package.json").version')
package="harbour-gea-live-$version-1.aarch64.rpm"
rpm="dist/sailfish/RPMS/$package"
if [[ ! -s "$rpm" ]]; then
  echo "Missing $rpm. Run npm run build:sailfish first." >&2
  exit 1
fi

# Keep authentication in OpenSSH and the device's own privilege prompt.
socket_dir=$(mktemp -d /tmp/live-ssh.XXXXXXXX)
cleanup() {
  ssh -S "$socket_dir/control" -O exit "$device" >/dev/null 2>&1 || true
  rmdir "$socket_dir" 2>/dev/null || true
}
trap cleanup EXIT
ssh_args=(-o ConnectTimeout=8 -o ServerAliveInterval=15 -o ControlMaster=auto -o ControlPersist=60 -S "$socket_dir/control")
ssh "${ssh_args[@]}" "$device" 'grep -qi sailfish /etc/os-release && test "$(uname -m)" = aarch64' || {
  echo 'Cannot verify an ARM64 Sailfish OS device.' >&2
  exit 1
}

digest=$(shasum -a 256 "$rpm" | cut -d' ' -f1)
remote="Downloads/live-${digest:0:12}/$package"
if [[ "${2:-}" != --resume ]]; then
ssh "${ssh_args[@]}" "$device" "set -e
  mkdir -p 'Downloads/live-${digest:0:12}'
  tmp=\$(mktemp Downloads/live-XXXXXXXX)
  trap 'rm -f \"\$tmp\"' EXIT
  cat > \"\$tmp\"
  echo '$digest  '\"\$tmp\" | sha256sum -c -
  mv \"\$tmp\" '$remote'
  echo 'RPM aktarımı doğrulandı.'" < "$rpm"
fi
ssh -t "${ssh_args[@]}" "$device" "set -e
  echo '$digest  $remote' | sha256sum -c -
  devel-su pkcon -y install-local \"\$HOME/$remote\""
ssh "${ssh_args[@]}" "$device" "
  rpm -q 'harbour-gea-live-$version-1.aarch64' &&
  rpm -V harbour-gea-live &&
  echo 'Live kurulumu doğrulandı.'"
