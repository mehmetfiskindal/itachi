#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEFAULT_DATA_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/live"
RUNTIME_DIR="${XDG_RUNTIME_DIR:-/tmp}"
IPC_SOCK="$RUNTIME_DIR/live-wallpaper.sock"
PID_FILE="$RUNTIME_DIR/live-wallpaper.pids"

resolve_video_path() {
  if [[ -n "${LIVE_DATA_DIR:-}" && -f "$LIVE_DATA_DIR/video.mp4" ]]; then
    printf '%s\n' "$LIVE_DATA_DIR/video.mp4"
  elif [[ ( -n "${LIVE_VIDEO:-}" || -n "${LIVE_PROFILE:-}" || -f "$SCRIPT_DIR/../assets/video.mp4" || ! -f "$DEFAULT_DATA_DIR/video.mp4" ) &&
          -f "$SCRIPT_DIR/../scripts/assets.mjs" ]]; then
    node "$SCRIPT_DIR/../scripts/assets.mjs" resolve --target desktop
  elif [[ -f "$DEFAULT_DATA_DIR/video.mp4" ]]; then
    printf '%s\n' "$DEFAULT_DATA_DIR/video.mp4"
  else
    return 1
  fi
}

send_ipc() {
  local payload="$1"
  if [[ ! -S "$IPC_SOCK" ]]; then
    echo "Live wallpaper is not running (no IPC socket at $IPC_SOCK)." >&2
    return 1
  fi
  if command -v socat >/dev/null 2>&1; then
    printf '%s\n' "$payload" | socat - "UNIX-CONNECT:$IPC_SOCK" >/dev/null
  elif command -v python3 >/dev/null 2>&1; then
    python3 - "$IPC_SOCK" "$payload" <<'PY'
import socket, sys
sock_path, msg = sys.argv[1], sys.argv[2]
with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as s:
    s.connect(sock_path)
    s.sendall((msg + "\n").encode("utf-8"))
PY
  else
    echo "Error: install 'socat' or 'python3' to send wallpaper IPC commands." >&2
    return 1
  fi
}

stop_wallpaper() {
  if [[ -f "$PID_FILE" ]]; then
    while IFS= read -r pid; do
      if [[ -n "$pid" ]] && kill -0 "$pid" 2>/dev/null; then
        kill "$pid" 2>/dev/null || true
      fi
    done < "$PID_FILE"
    rm -f "$PID_FILE"
  fi
  rm -f "$IPC_SOCK"
}

status_wallpaper() {
  local running=0
  if [[ -f "$PID_FILE" ]]; then
    while IFS= read -r pid; do
      if [[ -n "$pid" ]] && kill -0 "$pid" 2>/dev/null; then
        running=$((running + 1))
      fi
    done < "$PID_FILE"
  fi
  if [[ $running -gt 0 ]]; then
    echo "Live wallpaper is running ($running process(es), socket: $IPC_SOCK)."
    return 0
  fi
  echo "Live wallpaper is not running."
  return 1
}

start_x11() {
  local video_path="$1"
  if ! command -v mpv >/dev/null 2>&1; then
    echo "Error: 'mpv' is required. Install on Ubuntu with: sudo apt install -y mpv" >&2
    exit 1
  fi

  stop_wallpaper
  local pids=()

  if command -v xwinwrap >/dev/null 2>&1; then
    local geometries=()
    if command -v xrandr >/dev/null 2>&1; then
      while IFS= read -r geom; do
        [[ -n "$geom" ]] && geometries+=("$geom")
      done < <(xrandr --query | grep -E " connected" | grep -oE "[0-9]+x[0-9]+\+[0-9]+\+[0-9]+" || true)
    fi

    if [[ ${#geometries[@]} -eq 0 ]]; then
      geometries=("1920x1080+0+0")
    fi

    local idx=0
    for geom in "${geometries[@]}"; do
      local ipc_arg=()
      if [[ $idx -eq 0 ]]; then
        ipc_arg=(--input-ipc-server="$IPC_SOCK")
      fi
      xwinwrap -ni -b -nf -ov -g "$geom" -- \
        mpv --no-config --wid=WID --loop-file=inf --mute=yes \
        --no-osc --no-osd-bar --osd-level=0 --no-input-default-bindings \
        --panscan=1.0 --hwdec=auto-safe "${ipc_arg[@]}" "$video_path" \
        >/dev/null 2>&1 &
      pids+=("$!")
      idx=$((idx + 1))
    done
  else
    echo "Note: 'xwinwrap' not found; falling back to mpv root-window mode (--wid=0)." >&2
    mpv --no-config --wid=0 --loop-file=inf --mute=yes \
      --no-osc --no-osd-bar --osd-level=0 --no-input-default-bindings \
      --panscan=1.0 --hwdec=auto-safe --input-ipc-server="$IPC_SOCK" \
      "$video_path" >/dev/null 2>&1 &
    pids+=("$!")
  fi

  printf '%s\n' "${pids[@]}" > "$PID_FILE"
  trap 'stop_wallpaper' INT TERM EXIT
  wait "${pids[@]}"
}

start_wayland_wlroots() {
  local video_path="$1"
  stop_wallpaper
  mpvpaper -o "no-audio loop panscan=1.0 hwdec=auto-safe input-ipc-server=$IPC_SOCK" '*' "$video_path" &
  local pid="$!"
  printf '%s\n' "$pid" > "$PID_FILE"
  trap 'stop_wallpaper' INT TERM EXIT
  wait "$pid"
}

start_wallpaper() {
  local video_path
  if ! video_path="$(resolve_video_path)"; then
    echo "Error: video.mp4 not found in $DEFAULT_DATA_DIR or repo assets/." >&2
    exit 1
  fi

  local session_type="${XDG_SESSION_TYPE:-}"
  local desktop="${XDG_CURRENT_DESKTOP:-}"

  if [[ -z "$session_type" ]]; then
    if [[ -n "${WAYLAND_DISPLAY:-}" ]]; then
      session_type="wayland"
    elif [[ -n "${DISPLAY:-}" ]]; then
      session_type="x11"
    fi
  fi

  if [[ "$session_type" == "x11" ]]; then
    start_x11 "$video_path"
    return
  fi

  if [[ "$session_type" == "wayland" ]]; then
    local desktop_lc
    desktop_lc="$(printf '%s' "$desktop" | tr '[:upper:]' '[:lower:]')"
    if [[ "$desktop_lc" == *gnome* ]]; then
      if command -v hidamari >/dev/null 2>&1; then
        exec hidamari
      fi
      echo "Ubuntu GNOME Wayland detected."
      echo "GNOME's Mutter compositor does not support wlr-layer-shell for raw mpv desktop layers."
      echo "Your GNOME static wallpaper & lock screen image remain active, and 'live-app' / 'live-saver' work natively on Wayland."
      echo ""
      echo "For live video wallpaper on Ubuntu GNOME, choose one of:"
      echo "  1) Switch login session to 'Ubuntu on Xorg' (native xwinwrap + mpv live wallpaper)."
      echo "  2) Install Hidamari (flatpak install flathub io.github.jeffshee.Hidamari) or GNOME Hanabi extension"
      echo "     and select: $video_path"
      exit 0
    fi

    if command -v mpvpaper >/dev/null 2>&1; then
      start_wayland_wlroots "$video_path"
      return
    fi

    echo "Error: Wayland session detected ($desktop), but 'mpvpaper' is not installed." >&2
    exit 1
  fi

  echo "Error: no active X11 or Wayland graphical session detected (DISPLAY/WAYLAND_DISPLAY unset)." >&2
  exit 1
}

CMD="${1:-start}"
case "$CMD" in
  start)
    start_wallpaper
    ;;
  stop)
    stop_wallpaper
    echo "Stopped Live wallpaper."
    ;;
  play)
    send_ipc '{"command":["set_property","pause",false]}'
    ;;
  pause)
    send_ipc '{"command":["set_property","pause",true]}'
    ;;
  toggle-pause)
    send_ipc '{"command":["cycle","pause"]}'
    ;;
  toggle-mute)
    send_ipc '{"command":["cycle","mute"]}'
    ;;
  status)
    status_wallpaper
    ;;
  *)
    echo "Usage: $0 [start|stop|play|pause|toggle-pause|toggle-mute|status]" >&2
    exit 1
    ;;
esac
