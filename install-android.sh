#!/usr/bin/env bash
# install-android-tv.sh — Connect to an Android TV and install the newest matching APK.
#
# Usage:
#   ./install-android-tv.sh [TV_IP] [TV_PORT]
#
# Environment overrides:
#   TV_IP      TV address (default: 10.0.104.122)
#   TV_PORT    ADB TCP port (default: 5555)
#   TV_ABI     APK ABI tag override: armv7, arm64, x86_64, or x86

set -Eeuo pipefail

ROOT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT_DIR"

# Match build.sh: colors are enabled on TTYs and GitHub Actions unless TERM=dumb.
if [[ -t 1 || -n "${GITHUB_ACTIONS:-}" ]] && [[ "${TERM:-}" != "dumb" ]]; then
  C_RESET=$'\033[0m'
  C_BOLD=$'\033[1m'
  C_DIM=$'\033[2m'
  C_RED=$'\033[1;31m'
  C_GREEN=$'\033[1;32m'
  C_YELLOW=$'\033[1;33m'
  C_BLUE=$'\033[1;34m'
  C_CYAN=$'\033[1;36m'
  C_WHITE=$'\033[1;37m'
else
  C_RESET="" C_BOLD="" C_DIM="" C_RED="" C_GREEN="" C_YELLOW=""
  C_BLUE="" C_CYAN="" C_WHITE=""
fi

info()    { printf "%s[INFO]%s %s\n" "${C_BLUE}" "${C_RESET}" "$1"; }
warn()    { printf "%s[WARN]%s %s\n" "${C_YELLOW}" "${C_RESET}" "$1" >&2; }
error()   { printf "%s[ERROR]%s %s\n" "${C_RED}" "${C_RESET}" "$1" >&2; }
success() { printf "%s[SUCCESS]%s %s\n" "${C_GREEN}" "${C_RESET}" "$1"; }

usage() {
  cat <<EOF
${C_BOLD}${C_CYAN}Kinetiqo Trainer Android TV installer${C_RESET}

Usage:
  ./install-android-tv.sh [TV_IP] [TV_PORT]

Defaults:
  TV_IP:   ${TV_IP:-10.0.104.122}
  TV_PORT: ${TV_PORT:-5555}
  TV_ABI:   ${TV_ABI:-auto}

The device ABI is detected automatically. The newest matching file under
dist/tv/ is selected by modification time.
EOF
}

if [[ "${1:-}" == "-h" || "${1:-}" == "--help" ]]; then
  usage
  exit 0
fi
if (($# > 2)); then
  error "Usage: $0 [TV_IP] [TV_PORT]"
  exit 2
fi

TV_IP="${1:-${TV_IP:-10.0.104.122}}"
TV_PORT="${2:-${TV_PORT:-5555}}"
ADB_DEVICE="${TV_IP}:${TV_PORT}"
TV_PACKAGE="org.kinetiqo.trainer.tv"
TV_ABI="${TV_ABI:-}"

[[ -n "$TV_IP" ]] || { error "TV IP cannot be empty."; exit 2; }
[[ "$TV_PORT" =~ ^[1-9][0-9]{0,4}$ ]] || { error "TV port must be a valid TCP port: $TV_PORT"; exit 2; }
((TV_PORT <= 65535)) || { error "TV port must be between 1 and 65535: $TV_PORT"; exit 2; }
command -v adb >/dev/null 2>&1 || { error "ADB is required but was not found in PATH."; exit 1; }

info "Connecting to Android TV ${C_WHITE}${ADB_DEVICE}${C_RESET}..."
adb connect "$ADB_DEVICE"
adb -s "$ADB_DEVICE" wait-for-device

if [[ -z "$TV_ABI" ]]; then
  device_abi_list="$(adb -s "$ADB_DEVICE" shell getprop ro.product.cpu.abilist 2>/dev/null | tr -d '\r')"
  if [[ -z "$device_abi_list" ]]; then
    device_abi_list="$(adb -s "$ADB_DEVICE" shell getprop ro.product.cpu.abi 2>/dev/null | tr -d '\r')"
  fi

  IFS=',' read -ra device_abis <<< "$device_abi_list"
  for device_abi in "${device_abis[@]}"; do
    case "$device_abi" in
      armeabi-v7a) TV_ABI="armv7"; break ;;
      arm64-v8a)   TV_ABI="arm64"; break ;;
      x86_64)      TV_ABI="x86_64"; break ;;
      x86)         TV_ABI="x86"; break ;;
    esac
  done
fi

case "$TV_ABI" in
  armv7|arm64|x86_64|x86) ;;
  "")
    error "Could not determine a supported TV ABI. Set TV_ABI to armv7, arm64, x86_64, or x86."
    exit 1
    ;;
  *)
    error "Unsupported TV_ABI '$TV_ABI'. Use armv7, arm64, x86_64, or x86."
    exit 2
    ;;
esac

shopt -s nullglob
apk_candidates=("$ROOT_DIR"/dist/tv/kinetiqo-trainer-android-tv-"$TV_ABI"-*.apk)
shopt -u nullglob
if ((${#apk_candidates[@]} == 0)); then
  error "No ${TV_ABI} Android TV APK found under dist/tv/. Build one with './build.sh android-tv --abi ${TV_ABI}'."
  exit 1
fi

latest_apk="$(ls -1t -- "${apk_candidates[@]}" 2>/dev/null | head -n 1)"
[[ -n "$latest_apk" && -f "$latest_apk" ]] || { error "Could not determine the newest Android TV APK."; exit 1; }

info "TV ABI: ${C_WHITE}${TV_ABI}${C_RESET}"
info "Selected APK: ${C_WHITE}${latest_apk#"$ROOT_DIR/"}${C_RESET}"
for package in "$TV_PACKAGE"; do
  info "Uninstalling ${C_WHITE}${package}${C_RESET} if present..."
  if ! adb -s "$ADB_DEVICE" uninstall "$package"; then
    warn "Direct uninstall of ${package} failed; trying package-manager removal..."
    if adb -s "$ADB_DEVICE" shell pm uninstall --user 0 "$package"; then
      success "Removed ${package} using the package-manager fallback."
    else
      warn "${package} was not installed or could not be removed; continuing."
    fi
  fi
done

info "Installing Android TV APK..."
adb -s "$ADB_DEVICE" install "$latest_apk"
success "Installed ${latest_apk#"$ROOT_DIR/"} on ${ADB_DEVICE}."
