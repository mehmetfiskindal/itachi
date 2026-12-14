#!/usr/bin/env bash
# Kaynak videoyu bulur. Öncelik:
#   1. ITACHI_VIDEO ortam değişkeni (herhangi bir yol, .mp4/.mov/.m4v)
#   2. <repo>/assets/video.mp4
# Video dosyaları lisans nedeniyle repoda tutulmaz; bkz. docs/ASSETS.md
resolve_video() {
  local root="$1"
  if [[ -n "${ITACHI_VIDEO:-}" ]]; then
    if [[ ! -f "$ITACHI_VIDEO" ]]; then
      echo "Error: ITACHI_VIDEO points to a missing file: $ITACHI_VIDEO" >&2
      return 1
    fi
    case "$(printf '%s' "${ITACHI_VIDEO##*.}" | tr '[:upper:]' '[:lower:]')" in
      mp4|mov|m4v) ;;
      *) echo "Error: ITACHI_VIDEO must be .mp4, .mov or .m4v: $ITACHI_VIDEO" >&2; return 1 ;;
    esac
    printf '%s\n' "$ITACHI_VIDEO"
    return 0
  fi
  if [[ -f "$root/assets/video.mp4" ]]; then
    printf '%s\n' "$root/assets/video.mp4"
    return 0
  fi
  echo "Error: no video found." >&2
  echo "  Put your own video at assets/video.mp4, or run with ITACHI_VIDEO=/path/to/video.mp4" >&2
  echo "  Video files are not shipped with the repo (licensing). See docs/ASSETS.md" >&2
  return 1
}
