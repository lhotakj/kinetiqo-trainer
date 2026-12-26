#!/usr/bin/env bash
# build.sh — Unified Docker build, test, packaging, and publishing driver for
# Kinetiqo Trainer.
#
# Uses one unified multi-architecture builder image on Docker Hub:
#   <DOCKER_ORG>/<BUILDER_REPO>:<version_builder.txt>
#   (default: kinetiqo/trainer-builder-multiplatform:<ver>)
#   - linux/amd64: Ubuntu 24.04, Qt 6.12.1 desktop, Rust, linuxdeploy, PLUS
#                  OpenJDK 21, Android SDK/NDK, all 4 Qt 6.12.1 Android ABI kits,
#                  static Android OpenSSL, Gradle seed cache, AND Windows x64
#                  cross-toolchain (LLVM 19 clang-cl/lld-link, xwin sysroot,
#                  Qt 6.12.1 win64_msvc2022_64).
#   - linux/arm64: Ubuntu 24.04, Qt 6.12.1 desktop (ARM64), Rust, linuxdeploy.
#
# Usage:
#   ./build.sh [TARGET...] [OPTIONS]
#   ./build.sh                  (defaults to linux-x64 for backward compatibility)
#   ./build.sh --help           (full target, option, and environment reference)
#
# Key environment variables (see `./build.sh --help` for full list):
#   DOCKER_ORG, BUILDER_REPO, BUILDER_TAG, KINETIQO_BUILDER_IMAGE
#   DOCKER_USERNAME / DOCKERHUB_USERNAME, DOCKER_TOKEN / DOCKERHUB_TOKEN
#   BUILD_JOBS, KINETIQO_ANDROID_VERSION_CODE, DRY_RUN
#   QT_ANDROID_KEYSTORE_PATH, QT_ANDROID_KEYSTORE_ALIAS,
#   QT_ANDROID_KEYSTORE_STORE_PASS, QT_ANDROID_KEYSTORE_KEY_PASS
#
# Persistent host directories:
#   .cache/cargo/               Rust registry & target cache (Linux)
#   .cache/cargo-windows-x64/   Rust registry & target cache (Windows cross)
#   .cache/ccache/              C++ compiler cache (Linux & Android)
#   .cache/gradle/              Writable Gradle cache (seeded from image)
#   .cache/android/             Reusable local Android dev keystore
#   dist/                       Packaged deliverables (linux/, phone/, tv/, play/, windows-x64/)
set -Eeuo pipefail

# ---------------------------------------------------------------------------
# Failure Tracking & Rollback
# ---------------------------------------------------------------------------
# Tracks temporary Buildx builders and pre-existing local image tags so a
# failed `builder` build restores prior tags and cleans up partial state.

CURRENT_STAGE="startup"
BUILDX_BUILDER_CREATED=false
FAILURE_CLEANUP_DONE=false
CLEANUP_IMAGE_REFS=()
CLEANUP_IMAGE_IDS=()

snapshot_builder_image_refs() {
  local ref
  for ref in "$@"; do
    CLEANUP_IMAGE_REFS+=("$ref")
    CLEANUP_IMAGE_IDS+=("$(docker image inspect --format '{{.Id}}' "$ref" 2>/dev/null || true)")
  done
}

cleanup_failure_resources() {
  [[ "$FAILURE_CLEANUP_DONE" == false ]] || return 0
  FAILURE_CLEANUP_DONE=true
  [[ "${DRY_RUN:-false}" == false ]] || return 0
  command -v docker >/dev/null 2>&1 || return 0

  if [[ "$BUILDX_BUILDER_CREATED" == true ]]; then
    warn "Removing Buildx builder 'kinetiqo-builder' and its associated container/cache volume..."
    docker buildx rm --force kinetiqo-builder >/dev/null 2>&1 || warn "Could not remove the failed Buildx builder; inspect it with 'docker buildx ls'."
  fi

  local i ref previous_id current_id
  for i in "${!CLEANUP_IMAGE_REFS[@]}"; do
    ref="${CLEANUP_IMAGE_REFS[$i]}"
    previous_id="${CLEANUP_IMAGE_IDS[$i]}"
    current_id="$(docker image inspect --format '{{.Id}}' "$ref" 2>/dev/null || true)"
    [[ -n "$current_id" && "$current_id" != "$previous_id" ]] || continue
    if [[ -n "$previous_id" ]]; then
      docker image tag "$previous_id" "$ref" >/dev/null 2>&1 || warn "Could not restore pre-build image tag '$ref'."
    else
      docker image rm "$ref" >/dev/null 2>&1 || warn "Could not remove failed-build image '$ref'."
    fi
  done
}

ACTIVE_CONTAINER_NAME=""

kill_active_container() {
  local cname="${ACTIVE_CONTAINER_NAME:-}"
  ACTIVE_CONTAINER_NAME=""
  if [[ -n "$cname" ]]; then
    warn "Stopping running container '${cname}'..."
    docker rm -f "$cname" >/dev/null 2>&1 || docker kill "$cname" >/dev/null 2>&1 || true
  fi
}

on_interrupt() {
  local sig="$1"
  warn "Build interrupted (${sig}). Cleaning up..."
  kill_active_container
  exit 130
}
trap 'on_interrupt INT' INT
trap 'on_interrupt TERM' TERM
trap 'on_interrupt HUP' HUP

on_error() {
  local status="$1" line="$2"
  error "${CURRENT_STAGE} failed near build.sh:${line} (exit ${status}). Scroll up for the command output."
  exit "$status"
}
trap 'on_error "$?" "$LINENO"' ERR
on_exit() {
  local status=$?
  if ((status != 0)); then
    kill_active_container
    cleanup_failure_resources
  fi
}
trap on_exit EXIT

ROOT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT_DIR"

# ---------------------------------------------------------------------------
# ANSI Colors (enabled on TTY and GitHub Actions unless TERM=dumb)
# ---------------------------------------------------------------------------
if [[ -t 1 || -n "${GITHUB_ACTIONS:-}" ]] && [[ "${TERM:-}" != "dumb" ]]; then
  C_RESET=$'\033[0m'
  C_BOLD=$'\033[1m'
  C_DIM=$'\033[2m'
  C_RED=$'\033[1;31m'
  C_GREEN=$'\033[1;32m'
  C_YELLOW=$'\033[1;33m'
  C_BLUE=$'\033[1;34m'
  C_MAGENTA=$'\033[1;35m'
  C_CYAN=$'\033[1;36m'
  C_WHITE=$'\033[1;37m'
  C_GRAY=$'\033[0;90m'
else
  C_RESET="" C_BOLD="" C_DIM="" C_RED="" C_GREEN="" C_YELLOW=""
  C_BLUE="" C_MAGENTA="" C_CYAN="" C_WHITE="" C_GRAY=""
fi

info()    { printf "%s[INFO]%s %s\n" "${C_BLUE}" "${C_RESET}" "$1"; }
warn()    { printf "%s[WARN]%s %s\n" "${C_YELLOW}" "${C_RESET}" "$1" >&2; }
error()   { printf "%s[ERROR]%s %s\n" "${C_RED}" "${C_RESET}" "$1" >&2; }
success() {
  local message="$1"
  [[ "${DRY_RUN:-false}" != true ]] || message="[DRY-RUN] ${message} (planned only)"
  printf "%s[SUCCESS]%s %s\n" "${C_GREEN}" "${C_RESET}" "$message"
}
target_header() {
  echo ""
  printf "%s━━━ [TARGET: %s%s%s] ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━%s\n" \
    "${C_BOLD}${C_CYAN}" "${C_WHITE}" "$1" "${C_CYAN}" "${C_RESET}"
}

# ---------------------------------------------------------------------------
# Defaults
# ---------------------------------------------------------------------------
DOCKER_ORG="${DOCKER_ORG:-kinetiqo}"
BUILDER_REPO="${BUILDER_REPO:-trainer-builder-multiplatform}"
BUILDER_VERSION_FILE="${ROOT_DIR}/version_builder.txt"
if [[ -z "${BUILDER_TAG:-}" ]]; then
  if [[ ! -f "$BUILDER_VERSION_FILE" ]]; then
    echo "[ERROR] Missing ${BUILDER_VERSION_FILE}" >&2
    exit 1
  fi
  BUILDER_VERSION="$(tr -d ' \t\r\n' < "$BUILDER_VERSION_FILE")"
  if [[ -z "$BUILDER_VERSION" ]]; then
    echo "[ERROR] version_builder.txt must not be empty" >&2
    exit 1
  fi
  BUILDER_TAG="${BUILDER_VERSION}"
fi
WINDOWS_TESTS_MODE="compile"
IMAGE_OVERRIDE="${KINETIQO_BUILDER_IMAGE:-}"
DOCKER_USERNAME="${DOCKER_USERNAME:-${DOCKERHUB_USERNAME:-}}"
DOCKER_TOKEN="${DOCKER_TOKEN:-${DOCKERHUB_TOKEN:-${DOCKER_PASSWORD:-}}}"

detect_jobs() {
  if [[ -n "${BUILD_JOBS:-}" ]]; then
    printf '%s' "${BUILD_JOBS}"
    return
  fi
  local cores=""
  cores="$(nproc 2>/dev/null || getconf _NPROCESSORS_ONLN 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || true)"
  if [[ "${cores}" =~ ^[1-9][0-9]*$ ]]; then
    printf '%s' "${cores}"
  else
    printf '2'
  fi
}

TARGETS=()
PLATFORM_OVERRIDE=""
CONFIG="Release"
BUILD_DIR_OVERRIDE=""
JOBS="$(detect_jobs)"
VERSION_OVERRIDE=""
ANDROID_VERSION_CODE="${KINETIQO_ANDROID_VERSION_CODE:-${GITHUB_RUN_NUMBER:-1}}"
ANDROID_ABIS_ARG="all"
ANDROID_ABIS_SET=false
ANDROID_VERSION_CODE_SET=false
BUILD_AAB=false
PUSH_IMAGE=false
NO_PULL=false
NO_CACHE=false
NO_VERIFY=false
CLEAN=false
SKIP_TESTS=false
SKIP_PACKAGE=false
DRY_RUN="${DRY_RUN:-false}"
REBUILD_IMAGE_LEGACY=false

# Print CLI usage, targets, options, environment variables, and examples.
usage() {
  cat <<EOF
${C_BOLD}${C_CYAN}╔══════════════════════════════════════════════════════════════════════════════╗
║                     ${C_WHITE}KINETIQO TRAINER UNIFIED BUILD${C_CYAN}                           ║
╚══════════════════════════════════════════════════════════════════════════════╝${C_RESET}

${C_BOLD}${C_YELLOW}USAGE:${C_RESET}
  ${C_BOLD}./build.sh${C_RESET} ${C_GREEN}[TARGET...]${C_RESET} ${C_CYAN}[OPTIONS]${C_RESET}

${C_BOLD}${C_MAGENTA}TARGETS:${C_RESET} ${C_DIM}(defaults to linux-x64 if omitted)${C_RESET}
  ${C_BOLD}${C_GREEN}builder${C_RESET}          Build the unified Docker builder image (verify with verify-builder)
                   ${C_DIM}With --push: build multi-arch (linux/amd64,linux/arm64) & push to Docker Hub${C_RESET}
                   ${C_DIM}Without --push: load one local architecture (default linux/amd64)${C_RESET}
  ${C_BOLD}${C_GREEN}linux-x64${C_RESET}        Compile, test, and package Linux x64 AppImage  -> dist/linux/
                   ${C_DIM}Aliases: linux, linux64, amd64, x86_64${C_RESET}
  ${C_BOLD}${C_GREEN}linux-arm64${C_RESET}      Compile, test, and package Linux ARM64 AppImage -> dist/linux/
                   ${C_DIM}Aliases: arm64, aarch64${C_RESET}
  ${C_BOLD}${C_GREEN}android-phone${C_RESET}    Compile, sign, and verify Android phone APKs     -> dist/phone/
  ${C_BOLD}${C_GREEN}android-tv${C_RESET}       Compile, sign, and verify Android TV APKs        -> dist/tv/
  ${C_BOLD}${C_GREEN}android${C_RESET}          Build both Android targets (android-phone + android-tv)
  ${C_BOLD}${C_GREEN}windows-x64${C_RESET}      Cross-compile & package Windows x64 GUI/bridge/tests -> dist/windows-x64/
  ${C_BOLD}${C_GREEN}app${C_RESET}              Build all local deliverables (linux-x64, linux-arm64, android, windows-x64)
  ${C_BOLD}${C_GREEN}all${C_RESET}              Build builder (pushing if --push), then build all deliverables

${C_BOLD}${C_MAGENTA}DOCKER HUB / BUILDER OPTIONS:${C_RESET}
  ${C_BOLD}${C_CYAN}--push${C_RESET}                 Authenticate and push multi-arch builder to Docker Hub (builder/all only)
  ${C_BOLD}${C_CYAN}-u, --username${C_RESET} ${C_YELLOW}USER${C_RESET}    Docker Hub username (default: \$DOCKER_USERNAME or '${DOCKER_ORG}')
  ${C_BOLD}${C_CYAN}-t, --token${C_RESET} ${C_YELLOW}TOKEN${C_RESET}      Docker Hub token/password (default: \$DOCKER_TOKEN)
  ${C_BOLD}${C_CYAN}--org${C_RESET} ${C_YELLOW}ORG${C_RESET}              Docker Hub namespace/org (default: '${DOCKER_ORG}')
  ${C_BOLD}${C_CYAN}--tag${C_RESET} ${C_YELLOW}TAG${C_RESET}              Builder image tag (default: '${BUILDER_TAG}')
  ${C_BOLD}${C_CYAN}--image${C_RESET} ${C_YELLOW}REF${C_RESET}            Override full builder image reference (\$KINETIQO_BUILDER_IMAGE)
  ${C_BOLD}${C_CYAN}--no-pull${C_RESET}              Use local image only; never pull from Docker Hub
  ${C_BOLD}${C_CYAN}--no-cache${C_RESET}             Build builder image with --no-cache
  ${C_BOLD}${C_CYAN}--no-verify${C_RESET}            Skip verify-builder check after local builder build
  ${C_BOLD}${C_CYAN}--rebuild-image${C_RESET}        Legacy alias: build the local builder before the default Linux target

${C_BOLD}${C_MAGENTA}BUILD OPTIONS:${C_RESET}
  ${C_BOLD}${C_CYAN}-p, --platform${C_RESET} ${C_YELLOW}TARGET${C_RESET}  Default Linux target or local builder architecture (linux-x64 or linux-arm64)
  ${C_BOLD}${C_CYAN}--abi${C_RESET} ${C_YELLOW}LIST${C_RESET}             Android ABIs: 'all' (default), 'none' (with --aab), or comma list (armv7,arm64,x86_64,x86)
  ${C_BOLD}${C_CYAN}--aab${C_RESET}                  Also build signed multi-ABI Play App Bundle (.aab) -> dist/play/
  ${C_BOLD}${C_CYAN}-b, --build-dir${C_RESET} ${C_YELLOW}PATH${C_RESET}   Custom build directory (single desktop target: linux-x64, linux-arm64, or windows-x64)
  ${C_BOLD}${C_CYAN}-c, --config${C_RESET} ${C_YELLOW}NAME${C_RESET}      CMake build type (default: Release; windows-x64 supports Release only)
  ${C_BOLD}${C_CYAN}--jobs${C_RESET} ${C_YELLOW}N${C_RESET}               Parallel compile jobs (default: ${JOBS}; env: BUILD_JOBS)
  ${C_BOLD}${C_CYAN}-v, --version${C_RESET} ${C_YELLOW}VER${C_RESET}      Explicit version override (Cmdiqo-compatible)
  ${C_BOLD}${C_CYAN}--version-code${C_RESET} ${C_YELLOW}N${C_RESET}       Android versionCode (default: KINETIQO_ANDROID_VERSION_CODE, GITHUB_RUN_NUMBER, or 1)
  ${C_BOLD}${C_CYAN}--clean${C_RESET}                Remove target build/dist directories before building
  ${C_BOLD}${C_CYAN}--skip-tests${C_RESET}           Skip ctest/smoke tests (Linux) or test compilation/Wine run (windows-x64)
  ${C_BOLD}${C_CYAN}--skip-package${C_RESET}         Skip AppImage packaging (Linux) or runtime/ZIP packaging (windows-x64)
  ${C_BOLD}${C_CYAN}--windows-tests${C_RESET} ${C_YELLOW}MODE${C_RESET}   Windows cross tests: 'compile' (default) or 'wine'
  ${C_BOLD}${C_CYAN}--dry-run${C_RESET}              Print planned operations without Docker or filesystem changes
  ${C_BOLD}${C_CYAN}-h, --help${C_RESET}             Show this help

${C_BOLD}${C_MAGENTA}ENVIRONMENT VARIABLES:${C_RESET}
  ${C_BOLD}${C_CYAN}DOCKER_ORG${C_RESET}                    Docker Hub namespace (default: '${DOCKER_ORG}')
  ${C_BOLD}${C_CYAN}BUILDER_REPO${C_RESET}                  Builder repository name (default: '${BUILDER_REPO}')
  ${C_BOLD}${C_CYAN}BUILDER_TAG${C_RESET}                   Builder image tag (default: <version_builder.txt>)
  ${C_BOLD}${C_CYAN}KINETIQO_BUILDER_IMAGE${C_RESET}        Full builder image reference override
  ${C_BOLD}${C_CYAN}DOCKER_USERNAME / DOCKER_TOKEN${C_RESET} Docker Hub credentials (also DOCKERHUB_USERNAME / DOCKERHUB_TOKEN)
  ${C_BOLD}${C_CYAN}BUILD_JOBS${C_RESET}                    Default parallel compile jobs when --jobs is omitted
  ${C_BOLD}${C_CYAN}QT_ANDROID_KEYSTORE_PATH${C_RESET}      Custom Android signing keystore (auto-generates .cache/android/ dev key if unset)
  ${C_BOLD}${C_CYAN}QT_ANDROID_KEYSTORE_ALIAS${C_RESET}     Keystore alias (default: 'kinetiqo-dev')
  ${C_BOLD}${C_CYAN}QT_ANDROID_KEYSTORE_STORE_PASS${C_RESET} / ${C_BOLD}${C_CYAN}_KEY_PASS${C_RESET}  Keystore and key passwords

${C_BOLD}${C_MAGENTA}EXAMPLES:${C_RESET}
  ${C_DIM}# Build unified builder locally and verify desktop + Android toolchains:${C_RESET}
  ${C_WHITE}./build.sh builder${C_RESET}

  ${C_DIM}# Build multi-arch builder (amd64 + arm64) and push to Docker Hub:${C_RESET}
  ${C_WHITE}./build.sh builder --push${C_RESET} ${C_DIM}(prompts for Docker Hub token if needed)${C_RESET}

  ${C_DIM}# Build all local deliverables (Linux x64, Linux ARM64, Phone APKs, TV APKs, Windows x64):${C_RESET}
  ${C_WHITE}./build.sh app${C_RESET}

  ${C_DIM}# Build Windows x64 GUI, ANT+ bridge, and portable ZIP on Linux:${C_RESET}
  ${C_WHITE}./build.sh windows-x64${C_RESET}

  ${C_DIM}# Clean Windows x64 build with explicit version and parallel jobs:${C_RESET}
  ${C_WHITE}./build.sh windows-x64 --clean --version 0.24.0 --jobs 8${C_RESET}

  ${C_DIM}# Build Linux x64 AppImage only (skipping tests for fast iteration):${C_RESET}
  ${C_WHITE}./build.sh linux-x64 --skip-tests${C_RESET}

  ${C_DIM}# Build Linux ARM64 builder and AppImage:${C_RESET}
  ${C_WHITE}./build.sh builder --platform linux-arm64 && ./build.sh linux-arm64 --no-pull${C_RESET}

  ${C_DIM}# Build only ARMv7 + ARM64 Android TV APKs:${C_RESET}
  ${C_WHITE}./build.sh android-tv --abi armv7,arm64${C_RESET}

  ${C_DIM}# Full release workflow: build & push builder, then compile all deliverables:${C_RESET}
  ${C_WHITE}DOCKER_TOKEN=... ./build.sh all --push${C_RESET} ${C_DIM}(or use an existing docker login)${C_RESET}

  ${C_DIM}# Preview planned Docker commands without executing them:${C_RESET}
  ${C_WHITE}./build.sh all --dry-run${C_RESET}
EOF
}

while (($#)); do
  case "$1" in
    builder|linux-x64|linux-arm64|android-phone|android-tv|android|app|all|windows-x64)
      TARGETS+=("$1"); shift ;;
    linux|linux64|amd64|x86_64)
      TARGETS+=(linux-x64); shift ;;
    arm64|aarch64)
      TARGETS+=(linux-arm64); shift ;;
    -p|--platform)
      [[ $# -ge 2 ]] || { error "Missing value for $1"; exit 2; }
      case "${2,,}" in
        linux|linux-x64|linux64|amd64|x86_64|linux/amd64) PLATFORM_OVERRIDE="linux-x64" ;;
        linux-arm64|arm64|aarch64|linux/arm64) PLATFORM_OVERRIDE="linux-arm64" ;;
        *) error "Unsupported platform: $2"; exit 2 ;;
      esac
      shift 2 ;;
    --push) PUSH_IMAGE=true; shift ;;
    -u|--username)
      [[ $# -ge 2 ]] || { error "Missing value for $1"; exit 2; }
      DOCKER_USERNAME="$2"; shift 2 ;;
    -t|--token)
      [[ $# -ge 2 ]] || { error "Missing value for $1"; exit 2; }
      DOCKER_TOKEN="$2"; shift 2 ;;
    --org)
      [[ $# -ge 2 ]] || { error "Missing value for $1"; exit 2; }
      DOCKER_ORG="$2"; shift 2 ;;
    --tag)
      [[ $# -ge 2 ]] || { error "Missing value for $1"; exit 2; }
      BUILDER_TAG="$2"; shift 2 ;;
    --image)
      [[ $# -ge 2 ]] || { error "Missing value for $1"; exit 2; }
      IMAGE_OVERRIDE="$2"; shift 2 ;;
    --abi)
      [[ $# -ge 2 ]] || { error "Missing value for $1"; exit 2; }
      ANDROID_ABIS_ARG="$2"; ANDROID_ABIS_SET=true; shift 2 ;;
    --aab) BUILD_AAB=true; shift ;;
    --rebuild-image) REBUILD_IMAGE_LEGACY=true; shift ;;
    --no-pull) NO_PULL=true; shift ;;
    --no-cache) NO_CACHE=true; shift ;;
    --no-verify) NO_VERIFY=true; shift ;;
    -b|--build-dir)
      [[ $# -ge 2 ]] || { error "Missing value for $1"; exit 2; }
      BUILD_DIR_OVERRIDE="$2"; shift 2 ;;
    -c|--config)
      [[ $# -ge 2 ]] || { error "Missing value for $1"; exit 2; }
      CONFIG="$2"; shift 2 ;;
    --jobs)
      [[ $# -ge 2 ]] || { error "Missing value for $1"; exit 2; }
      JOBS="$2"; shift 2 ;;
    --version|-v)
      [[ $# -ge 2 ]] || { error "Missing value for $1"; exit 2; }
      VERSION_OVERRIDE="$2"; shift 2 ;;
    --version-code)
      [[ $# -ge 2 ]] || { error "Missing value for $1"; exit 2; }
      ANDROID_VERSION_CODE="$2"; ANDROID_VERSION_CODE_SET=true; shift 2 ;;
    --clean) CLEAN=true; shift ;;
    --skip-tests) SKIP_TESTS=true; shift ;;
    --skip-package) SKIP_PACKAGE=true; shift ;;
    --windows-tests)
      [[ $# -ge 2 ]] || { error "Missing value for $1"; exit 2; }
      WINDOWS_TESTS_MODE="$2"; shift 2 ;;
    --dry-run) DRY_RUN=true; shift ;;
    -h|--help) usage; exit 0 ;;
    *) error "Unknown option or target: $1"; echo ""; usage >&2; exit 2 ;;
  esac
done

DOCKER_USERNAME="${DOCKER_USERNAME:-$DOCKER_ORG}"

# Default target selection (preserves legacy `./build.sh [--platform ...]` behavior)
HAD_EXPLICIT_TARGETS=false
(( ${#TARGETS[@]} == 0 )) || HAD_EXPLICIT_TARGETS=true
if [[ ${#TARGETS[@]} -eq 0 ]]; then
  default_desktop="${PLATFORM_OVERRIDE:-linux-x64}"
  if [[ "$REBUILD_IMAGE_LEGACY" == true ]]; then
    TARGETS=(builder "$default_desktop")
  else
    TARGETS=("$default_desktop")
  fi
elif [[ "$REBUILD_IMAGE_LEGACY" == true ]]; then
  TARGETS=(builder "${TARGETS[@]}")
fi

IMAGE="${IMAGE_OVERRIDE:-${DOCKER_ORG}/${BUILDER_REPO}:${BUILDER_TAG}}"
IMAGE_LATEST="${DOCKER_ORG}/${BUILDER_REPO}:latest"
[[ -z "$IMAGE_OVERRIDE" ]] || IMAGE_LATEST=""
LOCAL_BUILDER_PLATFORM=""
LOCAL_BUILDER_IMAGE=""
IMAGE_FOR_TARGET="$IMAGE"

# Expand composite targets (`android`, `app`, `all`) while deduplicating order.
EXPANDED_TARGETS=()
add_target_once() {
  local candidate="$1" existing
  for existing in "${EXPANDED_TARGETS[@]:-}"; do
    [[ "$existing" == "$candidate" ]] && return 0
  done
  EXPANDED_TARGETS+=("$candidate")
}
for t in "${TARGETS[@]}"; do
  case "$t" in
    android) add_target_once android-phone; add_target_once android-tv ;;
    app)     add_target_once linux-x64; add_target_once linux-arm64; add_target_once android-phone; add_target_once android-tv; add_target_once windows-x64 ;;
    all)     add_target_once builder; add_target_once linux-x64; add_target_once linux-arm64; add_target_once android-phone; add_target_once android-tv; add_target_once windows-x64 ;;
    *)       add_target_once "$t" ;;
  esac
done

if [[ "$HAD_EXPLICIT_TARGETS" == true && -n "$PLATFORM_OVERRIDE" ]]; then
  if ((${#EXPANDED_TARGETS[@]} != 1)) || { [[ "${EXPANDED_TARGETS[0]}" != "builder" && "${EXPANDED_TARGETS[0]}" != "$PLATFORM_OVERRIDE" ]]; }; then
    if [[ "${EXPANDED_TARGETS[0]}" == "windows-x64" ]]; then
      if [[ "$PLATFORM_OVERRIDE" != "linux-x64" ]]; then
        error "--platform ${PLATFORM_OVERRIDE} is unsupported for ${EXPANDED_TARGETS[0]} (requires linux/amd64)."
        exit 2
      fi
    else
      error "--platform can only be used with a matching single Linux target or builder. Use the explicit target name for multi-target builds."
      exit 2
    fi
  fi
fi

contains_target() {
  local wanted="$1" item
  for item in "${EXPANDED_TARGETS[@]}"; do
    [[ "$item" == "$wanted" ]] && return 0
  done
  return 1
}
if [[ ! "$JOBS" =~ ^[1-9][0-9]*$ ]]; then
  error "--jobs must be a positive integer; got '${JOBS}'."
  exit 2
fi
if { contains_target android-phone || contains_target android-tv; } && { [[ ! "$ANDROID_VERSION_CODE" =~ ^[1-9][0-9]*$ ]] || ((${#ANDROID_VERSION_CODE} > 10)) || (( 10#$ANDROID_VERSION_CODE > 2147483647 )); }; then
  error "Android versionCode must be an integer from 1 to 2147483647; got '${ANDROID_VERSION_CODE}'."
  exit 2
fi
if [[ "$PUSH_IMAGE" == true ]] && ! contains_target builder; then
  error "--push requires the builder or all target; it only publishes the Docker builder image."
  exit 2
fi
if [[ "$PUSH_IMAGE" == true && "$NO_PULL" == true ]] && { contains_target linux-x64 || contains_target linux-arm64 || contains_target android-phone || contains_target android-tv || contains_target windows-x64; }; then
  error "--no-pull conflicts with --push when building artifacts; the pushed multi-arch image must be pulled for local builds."
  exit 2
fi
if [[ "$BUILD_AAB" == true ]] && ! contains_target android-phone && ! contains_target android-tv; then
  error "--aab requires an Android target."
  exit 2
fi
if [[ "$ANDROID_ABIS_SET" == true || "$ANDROID_VERSION_CODE_SET" == true ]] && ! contains_target android-phone && ! contains_target android-tv; then
  error "--abi and --version-code require an Android target."
  exit 2
fi
if [[ -n "$BUILD_DIR_OVERRIDE" ]] && { ((${#EXPANDED_TARGETS[@]} != 1)) || { [[ "${EXPANDED_TARGETS[0]}" != "linux-x64" && "${EXPANDED_TARGETS[0]}" != "linux-arm64" && "${EXPANDED_TARGETS[0]}" != "windows-x64" ]]; }; }; then
  error "--build-dir can only be used with one desktop target (linux-x64, linux-arm64, or windows-x64)."
  exit 2
fi
if contains_target windows-x64; then
  if [[ "$WINDOWS_TESTS_MODE" != "compile" && "$WINDOWS_TESTS_MODE" != "wine" ]]; then
    error "--windows-tests must be 'compile' or 'wine' (got '${WINDOWS_TESTS_MODE}')."
    exit 2
  fi
  if [[ "$SKIP_TESTS" == true && "$WINDOWS_TESTS_MODE" == "wine" ]]; then
    error "--skip-tests cannot be combined with --windows-tests wine."
    exit 2
  fi
fi
if contains_target windows-x64 && [[ "$CONFIG" != "Release" ]]; then
  error "windows-x64 currently supports --config Release only (got '${CONFIG}')."
  exit 2
fi
if contains_target windows-builder && [[ "$PUSH_IMAGE" == true ]]; then
  error "Pushing the Windows cross-builder image is disabled by default (local-only-pending-microsoft-sdk-redistribution-review)."
  exit 2
fi
if [[ "$ANDROID_ABIS_ARG" == "none" && "$BUILD_AAB" != true ]] && { contains_target android-phone || contains_target android-tv; }; then
  error "--abi none requires --aab; otherwise no Android artifact would be built."
  exit 2
fi
if [[ "$ANDROID_ABIS_ARG" != "all" && "$ANDROID_ABIS_ARG" != "none" ]]; then
  IFS=',' read -ra _requested_abis <<< "$ANDROID_ABIS_ARG"
  ((${#_requested_abis[@]} > 0)) || { error "--abi requires at least one ABI."; exit 2; }
fi

# ---------------------------------------------------------------------------
# Path & Command Helpers
# ---------------------------------------------------------------------------
# Convert host paths to Docker-compatible mount paths (handles MSYS/Git Bash on Windows).
to_docker_path() {
  local p="$1"
  if command -v cygpath >/dev/null 2>&1; then
    cygpath -m "$p"
  else
    printf '%s' "$p"
  fi
}

if command -v cygpath >/dev/null 2>&1; then
  export MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL='*'
fi

HOST_PATH="$(to_docker_path "$ROOT_DIR")"

# Execute a docker command, or print a redacted command line when --dry-run is active.
run_docker() {
  if [[ "$DRY_RUN" == true ]]; then
    local -a display_args=("$@")
    local i rendered
    for i in "${!display_args[@]}"; do
      case "${display_args[$i]}" in
        QT_ANDROID_KEYSTORE_STORE_PASS=*|QT_ANDROID_KEYSTORE_KEY_PASS=*)
          display_args[$i]="${display_args[$i]%%=*}=<redacted>" ;;
      esac
    done
    printf -v rendered '%q ' docker "${display_args[@]}"
    info "${C_YELLOW}[DRY-RUN]${C_RESET} ${C_DIM}${rendered% }${C_RESET}"
    return 0
  fi
  if [[ "${1:-}" == "run" ]]; then
    local has_name=false arg
    for arg in "$@"; do
      if [[ "$arg" == "--name" || "$arg" == --name=* ]]; then
        has_name=true
        break
      fi
    done
    local -a cmd_args=("$@")
    if [[ "$has_name" == false ]]; then
      local cname="kinetiqo-build-$$-${RANDOM}"
      cmd_args=("run" "--name" "$cname" "${@:2}")
      ACTIVE_CONTAINER_NAME="$cname"
    fi
    local rc=0
    docker "${cmd_args[@]}" &
    local docker_pid=$!
    wait "$docker_pid" || rc=$?
    ACTIVE_CONTAINER_NAME=""
    return "$rc"
  fi
  docker "$@"
}

# Verify that the Docker CLI and daemon are available (skipped in --dry-run mode).
ensure_docker() {
  if [[ "$DRY_RUN" == true ]]; then
    return 0
  fi
  command -v docker >/dev/null 2>&1 || { error "Docker CLI is required."; exit 1; }
  docker info >/dev/null 2>&1 || { error "Docker daemon is not running. Start Docker Desktop or Docker Engine."; exit 1; }
}

ensure_arm64_emulation() {
  # Running an ARM64 builder on an x86_64 Linux host requires binfmt_misc/QEMU.
  # Without it Docker may pull the correct image successfully but fail at
  # container startup with: exec /usr/bin/bash: exec format error.
  local host_arch
  host_arch="$(uname -m)"
  [[ "$host_arch" != "x86_64" ]] && return 0

  if [[ "$DRY_RUN" == true ]]; then
    info "${C_YELLOW}[DRY-RUN]${C_RESET} Check/register QEMU binfmt support for linux/arm64 if needed."
    return 0
  fi

  if [[ -r /proc/sys/fs/binfmt_misc/qemu-aarch64 ]] &&
     grep -qE '^enabled' /proc/sys/fs/binfmt_misc/qemu-aarch64; then
    return 0
  fi

  info "ARM64 emulation is not registered; installing QEMU binfmt handler..."
  if ! docker run --privileged --rm tonistiigi/binfmt:latest --install arm64; then
    error "Could not register ARM64 emulation. Enable binfmt_misc/QEMU on the Docker host, or run: docker run --privileged --rm tonistiigi/binfmt:latest --install arm64"
    exit 1
  fi

  if [[ "${1:-}" != "--no-probe" ]]; then
    if ! docker run --rm --platform linux/arm64 "$IMAGE_FOR_TARGET" bash -lc 'true'; then
      error "ARM64 container startup still fails after QEMU registration. Check that the Docker daemon supports linux/arm64 emulation."
      exit 1
    fi
  fi
  success "ARM64 QEMU emulation is ready."
}

find_python() {
  local candidate
  for candidate in python3 python; do
    if command -v "$candidate" >/dev/null 2>&1; then
      if "$candidate" --version 2>/dev/null | grep -qE '^Python 3\.'; then
        PYTHON_CMD=("$candidate")
        return 0
      fi
    fi
  done
  if command -v py >/dev/null 2>&1; then
    if py -3 --version 2>/dev/null | grep -qE '^Python 3\.'; then
      PYTHON_CMD=(py -3)
      return 0
    fi
  fi
  error "Python 3 is required to resolve the build version."
  exit 1
}

# Resolve the application version string once via development/update_version.py.
resolve_version() {
  if [[ -n "${VERSION:-}" ]]; then
    return 0
  fi
  find_python
  local version_args=(--print-version)
  [[ -z "$VERSION_OVERRIDE" ]] || version_args+=(--version "$VERSION_OVERRIDE")
  VERSION="$("${PYTHON_CMD[@]}" development/update_version.py "${version_args[@]}")"
  info "Resolved build version: ${C_WHITE}${VERSION}${C_RESET} (Android versionCode: ${C_YELLOW}${ANDROID_VERSION_CODE}${C_RESET})"
}

# Authenticate to Docker Hub using env token, interactive TTY prompt, or existing session.
docker_login() {
  info "Preparing Docker Hub authentication..."
  if [[ "$DRY_RUN" == true ]]; then
    info "${C_YELLOW}[DRY-RUN]${C_RESET} Simulated docker login for user '${C_WHITE}${DOCKER_USERNAME}${C_RESET}'"
    return 0
  fi
  if [[ -n "$DOCKER_TOKEN" ]]; then
    info "Logging in to Docker Hub as '${C_WHITE}${DOCKER_USERNAME}${C_RESET}'..."
    if printf '%s\n' "$DOCKER_TOKEN" | docker login -u "$DOCKER_USERNAME" --password-stdin; then
      success "Docker Hub login successful."
    else
      error "Docker Hub login failed. Check DOCKER_USERNAME and DOCKER_TOKEN."
      exit 1
    fi
  elif [[ -t 0 ]]; then
    warn "DOCKER_TOKEN not set in environment."
    read -r -p "Enter Docker Hub username [${DOCKER_USERNAME}]: " input_user
    [[ -z "$input_user" ]] || DOCKER_USERNAME="$input_user"
    read -r -s -p "Enter Docker Hub access token or password: " DOCKER_TOKEN
    echo ""
    if [[ -z "$DOCKER_TOKEN" ]]; then
      error "Docker token/password cannot be empty when pushing."
      exit 1
    fi
    if printf '%s\n' "$DOCKER_TOKEN" | docker login -u "$DOCKER_USERNAME" --password-stdin; then
      success "Docker Hub login successful."
    else
      error "Docker Hub login failed."
      exit 1
    fi
  elif [[ -n "${GITHUB_ACTIONS:-}" ]]; then
    info "Running in GitHub Actions without explicit DOCKER_TOKEN; using workflow Docker session."
  else
    warn "DOCKER_TOKEN not set and shell is non-interactive; proceeding with existing Docker credentials."
  fi
}

# Ensure the multi-arch Buildx builder 'kinetiqo-builder' exists and is bootstrapped.
ensure_multiarch_builder() {
  if [[ "$DRY_RUN" == true ]]; then
    info "${C_YELLOW}[DRY-RUN]${C_RESET} Ensure buildx builder 'kinetiqo-builder' (docker-container driver)"
    return 0
  fi
  if ! docker buildx inspect kinetiqo-builder >/dev/null 2>&1; then
    info "Creating buildx builder 'kinetiqo-builder' (docker-container) for multi-arch builds..."
    docker buildx create --name kinetiqo-builder --driver docker-container >/dev/null
    BUILDX_BUILDER_CREATED=true
  fi
  docker buildx inspect kinetiqo-builder --bootstrap >/dev/null
}

# Select and pull (unless --no-pull or locally built) the builder image for the given platform.
ensure_image_for_platform() {
  local platform="$1"
  if [[ "$LOCAL_BUILDER_PLATFORM" == "$platform" ]]; then
    IMAGE_FOR_TARGET="$LOCAL_BUILDER_IMAGE"
    if [[ "$DRY_RUN" == true ]] || docker image inspect "$IMAGE_FOR_TARGET" >/dev/null 2>&1; then
      info "Using locally built builder image for ${platform}."
      return 0
    fi
  fi
  IMAGE_FOR_TARGET="$IMAGE"
  if [[ "$DRY_RUN" == true ]]; then
    if [[ "$NO_PULL" == false ]]; then
      info "${C_YELLOW}[DRY-RUN]${C_RESET} docker pull --platform $platform $IMAGE"
    fi
    return 0
  fi
  if [[ "$NO_PULL" == false ]]; then
    info "Pulling builder image ${C_WHITE}${IMAGE}${C_RESET} (${platform})..."
    if ! docker pull --platform "$platform" "$IMAGE"; then
      local cached_platform=""
      cached_platform="$(docker image inspect --format '{{.Os}}/{{.Architecture}}' "$IMAGE" 2>/dev/null || true)"
      if [[ "$cached_platform" == "$platform" ]]; then
        warn "Could not pull '${IMAGE}'; falling back to local cached image."
      else
        error "Could not pull '${IMAGE}' for ${platform}; cached image platform is '${cached_platform:-missing}'. Run './build.sh builder --platform ${platform##*/}'."
        exit 1
      fi
    fi
  else
    local cached_platform=""
    cached_platform="$(docker image inspect --format '{{.Os}}/{{.Architecture}}' "$IMAGE" 2>/dev/null || true)"
    [[ "$cached_platform" == "$platform" ]] || {
      if [[ -n "$LOCAL_BUILDER_PLATFORM" && "$LOCAL_BUILDER_PLATFORM" != "$platform" ]]; then
        error "Local builder is for ${LOCAL_BUILDER_PLATFORM}, but ${platform} is required. Build/pull the matching image or remove --no-pull."
      else
        error "Image '${IMAGE}' for ${platform} is not available locally (found '${cached_platform:-missing}'); remove --no-pull or build/pull the matching architecture."
      fi
      exit 1
    }
  fi
}

# ---------------------------------------------------------------------------
# Target: builder
# ---------------------------------------------------------------------------
# Build the unified Docker builder image (local single-arch or multi-arch --push).
build_builder() {
  CURRENT_STAGE="builder image build/push"
  target_header "builder"
  local cache_args=()
  [[ "$NO_CACHE" == true ]] && cache_args+=(--no-cache)

  if [[ "$PUSH_IMAGE" == true ]]; then
    docker_login
    ensure_multiarch_builder
    info "Building & pushing multi-arch unified builder (${C_CYAN}linux/amd64,linux/arm64${C_RESET})..."
    info "Publishing tag: ${C_WHITE}${IMAGE}${C_RESET}${IMAGE_LATEST:+ and ${C_WHITE}${IMAGE_LATEST}${C_RESET}}"
    local push_tags=(-t "$IMAGE")
    [[ -z "$IMAGE_LATEST" ]] || push_tags+=(-t "$IMAGE_LATEST")
    run_docker buildx build \
      --builder kinetiqo-builder \
      --platform linux/amd64,linux/arm64 \
      "${cache_args[@]}" \
      -f docker/Dockerfile \
      "${push_tags[@]}" \
      --push \
      .
    success "Pushed multi-arch builder to Docker Hub: ${IMAGE}"
    LOCAL_BUILDER_PLATFORM=""
    return 0
  fi

  local local_platform="linux/amd64"
  if [[ "$PLATFORM_OVERRIDE" == "linux-arm64" ]]; then
    local_platform="linux/arm64"
    ensure_arm64_emulation --no-probe
  fi
  LOCAL_BUILDER_PLATFORM="$local_platform"
  LOCAL_BUILDER_IMAGE="${IMAGE}-local-${local_platform##*/}"
  info "Building unified builder locally for ${C_CYAN}${local_platform}${C_RESET} -> ${C_WHITE}${IMAGE}${C_RESET}"
  local local_tags=(-t "$IMAGE")
  local_tags+=(-t "$LOCAL_BUILDER_IMAGE")
  [[ -z "$IMAGE_LATEST" ]] || local_tags+=(-t "$IMAGE_LATEST")
  local image_refs=("$IMAGE" "$LOCAL_BUILDER_IMAGE")
  [[ -z "$IMAGE_LATEST" ]] || image_refs+=("$IMAGE_LATEST")
  if [[ "$DRY_RUN" == false ]]; then
    snapshot_builder_image_refs "${image_refs[@]}"
  fi
  run_docker buildx build \
    --platform "$local_platform" \
    "${cache_args[@]}" \
    -f docker/Dockerfile \
    "${local_tags[@]}" \
    --load \
    .

  if [[ "$NO_VERIFY" == false ]]; then
    info "Verifying builder toolchain with /usr/local/bin/verify-builder..."
    run_docker run --rm --platform "$local_platform" \
      -v "$HOST_PATH:/workspace" -w /workspace \
      "$LOCAL_BUILDER_IMAGE" /usr/local/bin/verify-builder
  fi
  IMAGE_FOR_TARGET="$LOCAL_BUILDER_IMAGE"
  success "Local builder ready: ${IMAGE} (${local_platform})"
}

# ---------------------------------------------------------------------------
# Target: Linux desktop (x64 / arm64)
# ---------------------------------------------------------------------------
# Build, test, and package a Linux desktop AppImage target.
# Args: <target_name> <docker_platform> <default_build_dir> <arch_label>
build_linux_target() {
  CURRENT_STAGE="Linux target ${1}"
  local target_name="$1"
  local platform="$2"
  local build_dir="$3"
  local arch_label="$4"
  [[ -z "$BUILD_DIR_OVERRIDE" ]] || build_dir="$BUILD_DIR_OVERRIDE"
  case "$build_dir" in
    ""|/|/*|.|..|../*|*/../*|*/..)
      error "Build directory must be a relative path inside the repository: '${build_dir}'."
      exit 2
      ;;
  esac

  target_header "$target_name"
  resolve_version
  ensure_image_for_platform "$platform"
  [[ "$platform" != "linux/arm64" ]] || ensure_arm64_emulation

  if [[ "$CLEAN" == true && "$DRY_RUN" == false ]]; then
    info "Cleaning $build_dir and dist/linux/${arch_label} artifacts"
    rm -rf -- "$build_dir"
    rm -f -- "dist/linux/kinetiqo-trainer-${arch_label}-"*.AppImage 2>/dev/null || true
  elif [[ "$CLEAN" == true ]]; then
    info "[DRY-RUN] Would clean ${build_dir} and matching dist/linux/${arch_label} AppImages."
  fi

  if [[ "$DRY_RUN" == false ]]; then
    mkdir -p "$build_dir" "$ROOT_DIR/.cache/cargo" "$ROOT_DIR/.cache/ccache" "$ROOT_DIR/dist/linux"
  fi
  local build_path cargo_cache_path ccache_path
  build_path="$(to_docker_path "$ROOT_DIR/$build_dir")"
  cargo_cache_path="$(to_docker_path "$ROOT_DIR/.cache/cargo")"
  ccache_path="$(to_docker_path "$ROOT_DIR/.cache/ccache")"

  local uid_gid
  uid_gid="$(id -u):$(id -g)"

  info "Testing and building ANT+ bridge (${platform})..."
  run_docker run --rm --platform "$platform" \
    --user "$uid_gid" \
    -e HOME=/tmp -e CARGO_HOME=/workspace/.cache/cargo \
    -v "$HOST_PATH:/workspace" \
    -v "$cargo_cache_path:/workspace/.cache/cargo" \
    -w /workspace "$IMAGE_FOR_TARGET" \
    bash -lc 'set -euo pipefail; cargo test --locked --manifest-path antplus-bridge/Cargo.toml; cargo build --locked --release --manifest-path antplus-bridge/Cargo.toml'

  info "Configuring CMake (${target_name}, ${CONFIG})..."
  run_docker run --rm --platform "$platform" \
    --user "$uid_gid" \
    -e HOME=/tmp \
    -e "KINETIQO_TRAINER_VERSION=$VERSION" \
    -v "$HOST_PATH:/workspace" \
    -v "$build_path:/workspace/$build_dir" \
    -v "$ccache_path:/workspace/.cache/ccache" \
    -w /workspace "$IMAGE_FOR_TARGET" \
    cmake -S . -B "$build_dir" -G Ninja -DCMAKE_BUILD_TYPE="$CONFIG" -DCMAKE_CXX_COMPILER_LAUNCHER=ccache -DKINETIQO_TRAINER_VERSION="$VERSION"

  info "Compiling Kinetiqo Trainer (${target_name})..."
  run_docker run --rm --platform "$platform" \
    --user "$uid_gid" \
    -e HOME=/tmp \
    -v "$HOST_PATH:/workspace" \
    -v "$build_path:/workspace/$build_dir" \
    -v "$ccache_path:/workspace/.cache/ccache" \
    -w /workspace "$IMAGE_FOR_TARGET" \
    cmake --build "$build_dir" --parallel "$JOBS"

  if [[ "$SKIP_TESTS" == false ]]; then
    info "Running C++ test suite (${target_name})..."
    run_docker run --rm --platform "$platform" \
      --user "$uid_gid" \
      -e HOME=/tmp \
      -v "$HOST_PATH:/workspace" \
      -v "$build_path:/workspace/$build_dir" \
      -w /workspace "$IMAGE_FOR_TARGET" \
      ctest --test-dir "$build_dir" --output-on-failure

    info "Running offscreen startup & ANT+ bridge smoke tests (${target_name})..."
    run_docker run --rm --platform "$platform" \
      --user "$uid_gid" \
      -e HOME=/tmp -e QT_QPA_PLATFORM=offscreen \
      -v "$HOST_PATH:/workspace" \
      -v "$build_path:/workspace/$build_dir" \
      -w /workspace "$IMAGE_FOR_TARGET" \
      bash -lc "
        set -euo pipefail
        ./${build_dir}/antplus-bridge --self-test
        set +e
        timeout 5s ./${build_dir}/kinetiqo-trainer
        status=\$?
        if [[ \"\$status\" -ne 124 ]]; then
          echo \"Application exited unexpectedly during smoke test (exit: \$status).\" >&2
          exit \"\$status\"
        fi
      "
  fi

  if [[ "$SKIP_PACKAGE" == false ]]; then
    local appimage_name="kinetiqo-trainer-${arch_label}-${VERSION}.AppImage"
    info "Packaging AppImage -> dist/linux/${appimage_name}"
    run_docker run --rm --platform "$platform" \
      --user "$uid_gid" \
      -e HOME=/tmp \
      -e APPIMAGE_EXTRACT_AND_RUN=1 \
      -e "KINETIQO_TRAINER_VERSION=$VERSION" \
      -e "BUILD_DIR=$build_dir" \
      -e "APPIMAGE_OUT=dist/linux/${appimage_name}" \
      -v "$HOST_PATH:/workspace" \
      -v "$build_path:/workspace/$build_dir" \
      -w /workspace "$IMAGE_FOR_TARGET" \
      bash -euo pipefail -c '
        export LANG=C.UTF-8 LC_ALL=C.UTF-8
        export QMAKE="$(command -v qmake6)"
        export LINUXDEPLOY_OUTPUT_VERSION="$KINETIQO_TRAINER_VERSION"
        LINUXDEPLOY_CMD="$(command -v linuxdeploy)"
        if [[ "$(uname -m)" == "aarch64" ]]; then
          # The builder image historically ships the x86_64 linuxdeploy binary.
          # AppImage packaging tools must run natively for the target architecture.
          TOOL_DIR="/tmp/kinetiqo-appimage-tools-${BASHPID}"
          mkdir -p "$TOOL_DIR"
          curl --fail --location --retry 3 --silent --show-error \
            "https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-aarch64.AppImage" \
            -o "$TOOL_DIR/linuxdeploy-aarch64.AppImage"
          curl --fail --location --retry 3 --silent --show-error \
            "https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-aarch64.AppImage" \
            -o "$TOOL_DIR/linuxdeploy-plugin-qt"
          curl --fail --location --retry 3 --silent --show-error \
            "https://github.com/linuxdeploy/linuxdeploy-plugin-appimage/releases/download/continuous/linuxdeploy-plugin-appimage-aarch64.AppImage" \
            -o "$TOOL_DIR/linuxdeploy-plugin-appimage"
          chmod +x "$TOOL_DIR/"*.AppImage "$TOOL_DIR/linuxdeploy-plugin-qt" "$TOOL_DIR/linuxdeploy-plugin-appimage"

          # AppImage Type-2 files carry the "AI" marker at byte offset 8.
          # Under nested QEMU/binfmt emulation, that marker can cause the
          # host binfmt handler to treat the ARM64 AppImage as an opaque
          # AppImage format instead of dispatching its embedded AArch64 ELF
          # runtime to qemu-aarch64, resulting in:
          #   cannot execute binary file: Exec format error
          # Clear the three-byte AppImage marker in the temporary tool copies.
          # This leaves the ELF header and embedded SquashFS payload intact,
          # while allowing binfmt_misc to recognize and dispatch the ELF.
          for tool in "$TOOL_DIR/linuxdeploy-aarch64.AppImage" "$TOOL_DIR/linuxdeploy-plugin-qt" "$TOOL_DIR/linuxdeploy-plugin-appimage"; do
            # Use /dev/zero rather than printf: this script is passed as a
            # single-quoted bash -c argument, so nested single quotes would be
            # consumed by the outer shell and silently turn the format into
            # ordinary text instead of three NUL bytes.
            dd if=/dev/zero of="$tool" bs=1 count=3 seek=8 conv=notrunc status=none
            marker="$(od -An -tx1 -N3 -j8 "$tool")"
            marker="${marker// /}"
            if [[ "$marker" != "000000" ]]; then
              echo "[ERROR] Failed to clear AppImage marker in $tool (bytes at offset 8: $marker)." >&2
              exit 1
            fi
          done

          # Validate downloaded release assets before execution. curl -f also
          # accepts some proxy/error pages returned with HTTP 200; those would
          # otherwise surface as the misleading "Exec format error".
          for tool in "$TOOL_DIR/linuxdeploy-aarch64.AppImage" "$TOOL_DIR/linuxdeploy-plugin-qt" "$TOOL_DIR/linuxdeploy-plugin-appimage"; do
            if ! readelf -h "$tool" >/dev/null 2>&1; then
              echo "[ERROR] Downloaded AppImage is not a valid ELF executable: $tool" >&2
              file "$tool" >&2 || true
              exit 1
            fi
            if ! readelf -h "$tool" | grep -q "Machine:.*AArch64"; then
              echo "[ERROR] Downloaded AppImage is not an AArch64 executable: $tool" >&2
              file "$tool" >&2 || true
              readelf -h "$tool" >&2 || true
              exit 1
            fi
          done

          LINUXDEPLOY_CMD="$TOOL_DIR/linuxdeploy-aarch64.AppImage"
          # The builder image also has linuxdeploy plugins under /opt/kinetiqo-tools/bin.
          # Remove that directory from PATH so the ARM64 AppImage cannot discover
          # those stale plugins before the matching plugins downloaded above.
          CLEAN_PATH=""
          IFS=: read -r -a PATH_ENTRIES <<< "$PATH"
          for path_entry in "${PATH_ENTRIES[@]}"; do
            if [[ "$path_entry" == "/opt/kinetiqo-tools/bin" ]]; then
              continue
            fi
            if [[ -z "$CLEAN_PATH" ]]; then
              CLEAN_PATH="$path_entry"
            else
              CLEAN_PATH="$CLEAN_PATH:$path_entry"
            fi
          done
          export PATH="$TOOL_DIR:$CLEAN_PATH"

          # Use plugin binaries from the same continuous release as linuxdeploy.
          # The builder image plugins can expose a different plugin API
          # from the freshly downloaded linuxdeploy binary.
          if ! "$TOOL_DIR/linuxdeploy-plugin-qt" --plugin-api-version; then
            echo "[ERROR] ARM64 linuxdeploy Qt plugin failed its API-version check." >&2
            exit 1
          fi
          if ! "$TOOL_DIR/linuxdeploy-plugin-appimage" --plugin-api-version; then
            echo "[ERROR] ARM64 linuxdeploy AppImage plugin failed its API-version check." >&2
            exit 1
          fi

          # Exercise the runtime now, so architecture/emulation problems are
          # reported before Qt staging and dependency collection begin.
          "$LINUXDEPLOY_CMD" --appimage-extract-and-run --version
        fi
        STAGE="/tmp/kinetiqo-appdir-${BASHPID}"
        QT_SOURCE="$(qmake6 -query QT_INSTALL_PREFIX)"
        QT_COPY="/tmp/kinetiqo-qt-$$"
        rm -rf "$STAGE" "$QT_COPY"
        mkdir -p "$QT_COPY"
        cp -a "$QT_SOURCE/." "$QT_COPY/"
        # The application does not link Qt Multimedia. Keep the Qt
        # multimedia GStreamer backend out of the AppImage dependency scan:
        # bundling the system GStreamer plugin directory pulls in optional
        # codecs, WebRTC, visualization and desktop-integration plugins that
        # are unrelated to Kinetiqo Trainer and create an unbounded host-
        # distro dependency chain on ARM64.
        if [[ "$(uname -m)" == "aarch64" ]]; then
          QT_GSTREAMER_PLUGIN="$QT_COPY/plugins/multimedia/libgstmediaplayer.so"
          if [[ -d "$QT_COPY/plugins/multimedia" ]]; then
            rm -rf "$QT_COPY/plugins/multimedia"
          fi
          # Qt TextToSpeech remains enabled; only the unused Multimedia plugin
          # tree is excluded from linuxdeploy.
        fi
        # Keep only SQLite in the writable packaging copy: optional SQL
        # drivers may require external vendor libraries not shipped here.
        QT_SQL_DRIVERS="$QT_COPY/plugins/sqldrivers"
        if [[ -d "$QT_SQL_DRIVERS" ]]; then
          find "$QT_SQL_DRIVERS" -maxdepth 1 -type f -name "libqsql*.so" ! -name "libqsqlite.so" -delete
        fi
        export QMAKE="$QT_COPY/bin/qmake"
        export QT_PLUGIN_PATH="$QT_COPY/plugins"
        export QT_QPA_PLATFORM_PLUGIN_PATH="$QT_COPY/plugins/platforms"
        export GST_PLUGIN_SYSTEM_PATH_1_0=""
        export GST_PLUGIN_PATH_1_0=""
        export LD_LIBRARY_PATH="$QT_COPY/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
        trap "rm -rf \"$STAGE\" \"$QT_COPY\" \"${TOOL_DIR:-}\"" EXIT
        # Keep only the Speech Dispatcher TextToSpeech backend. Qt
        # plugin deployer scans every backend in the Qt installation, including
        # optional Flite and mock plugins that this application never selects.
        SPEECH_PLUGIN_DIR="$QT_COPY/plugins/texttospeech"
        SPEECH_PLUGIN="$SPEECH_PLUGIN_DIR/libqtexttospeech_speechd.so"
        test -f "$SPEECH_PLUGIN" || { echo "[ERROR] Qt speech-dispatcher plugin missing" >&2; exit 1; }
        find "$SPEECH_PLUGIN_DIR" -maxdepth 1 -type f -name "libqtexttospeech_*.so" ! -name "libqtexttospeech_speechd.so" -delete
        mkdir -p "$STAGE/usr/plugins/texttospeech"
        cp "$SPEECH_PLUGIN" "$STAGE/usr/plugins/texttospeech/"
        "$LINUXDEPLOY_CMD" --appimage-extract-and-run --appdir "$STAGE" \
          --executable "${BUILD_DIR}/kinetiqo-trainer" \
          --executable "${BUILD_DIR}/antplus-bridge" \
          --deploy-deps-only "$STAGE/usr/plugins/texttospeech/libqtexttospeech_speechd.so" \
          --desktop-file packaging/kinetiqo-trainer.desktop \
          --icon-file packaging/kinetiqo-trainer.png \
          --plugin qt
        test -f "$STAGE/usr/plugins/texttospeech/libqtexttospeech_speechd.so"
        # Ensure Qt GL integration plugin is deployed while host GPU drivers stay external.
        test -d "$STAGE/usr/plugins/xcbglintegrations" || {
          echo "[ERROR] AppImage missing Qt xcbglintegrations plugin directory." >&2
          exit 1
        }
        BUNDLED_GPU_LIBS="$(find "$STAGE/usr/lib" -maxdepth 2 \
          \( -name "libGL.so*" -o -name "libEGL.so*" -o -name "libGLX.so*" \
             -o -name "libvulkan.so*" -o -name "libdrm.so*" \
             -o -name "libcuda*.so*" -o -name "libnvidia*.so*" \) 2>/dev/null || true)"
        if [[ -n "$BUNDLED_GPU_LIBS" ]]; then
          echo "[ERROR] AppImage unexpectedly bundles host GPU/driver libraries:" >&2
          echo "$BUNDLED_GPU_LIBS" >&2
          exit 1
        fi
        LDAI_OUTPUT="$APPIMAGE_OUT" "$LINUXDEPLOY_CMD" --appimage-extract-and-run --appdir "$STAGE" --output appimage
        test -s "$APPIMAGE_OUT"
      '
    success "Built Linux package: dist/linux/${appimage_name}"
  else
    success "Build completed: ${build_dir}/kinetiqo-trainer"
  fi
}

# ---------------------------------------------------------------------------
# Target: Android (phone / tv)
# ---------------------------------------------------------------------------
# Expand --abi into internal "<tag>|<android_abi>|<qt_arch>" specs in ANDROID_ABI_SPECS.
resolve_android_abis() {
  local raw="$ANDROID_ABIS_ARG"
  if [[ "$raw" == "none" ]]; then
    ANDROID_ABI_SPECS=()
    return 0
  fi
  if [[ "$raw" == "all" ]]; then
    ANDROID_ABI_SPECS=("armv7|armeabi-v7a|android_armv7" "arm64|arm64-v8a|android_arm64_v8a" "x86_64|x86_64|android_x86_64" "x86|x86|android_x86")
    return 0
  fi
  ANDROID_ABI_SPECS=()
  local item
  IFS=',' read -ra items <<< "$raw"
  for item in "${items[@]}"; do
    case "${item,,}" in
      armv7|armeabi-v7a) ANDROID_ABI_SPECS+=("armv7|armeabi-v7a|android_armv7") ;;
      arm64|arm64-v8a)   ANDROID_ABI_SPECS+=("arm64|arm64-v8a|android_arm64_v8a") ;;
      x86_64)            ANDROID_ABI_SPECS+=("x86_64|x86_64|android_x86_64") ;;
      x86)               ANDROID_ABI_SPECS+=("x86|x86|android_x86") ;;
      *) error "Unsupported Android ABI '${item}'. Use: all, none, or comma list of armv7,arm64,x86_64,x86"; exit 2 ;;
    esac
  done
}

# Load an explicit Android keystore or generate/reuse a persistent dev keystore in .cache/android/.
prepare_android_keystore() {
  if [[ -n "${QT_ANDROID_KEYSTORE_PATH:-}" ]]; then
    if [[ "$DRY_RUN" == false && ! -f "$QT_ANDROID_KEYSTORE_PATH" ]]; then
      error "QT_ANDROID_KEYSTORE_PATH does not exist: $QT_ANDROID_KEYSTORE_PATH"
      exit 1
    fi
    ANDROID_KEYSTORE_HOST_DIR="$(cd -- "$(dirname -- "$QT_ANDROID_KEYSTORE_PATH")" && pwd)"
    ANDROID_KEYSTORE_FILENAME="$(basename -- "$QT_ANDROID_KEYSTORE_PATH")"
    ANDROID_KEYSTORE_ALIAS="${QT_ANDROID_KEYSTORE_ALIAS:-kinetiqo-dev}"
    ANDROID_KEYSTORE_STORE_PASS="${QT_ANDROID_KEYSTORE_STORE_PASS:-}"
    ANDROID_KEYSTORE_KEY_PASS="${QT_ANDROID_KEYSTORE_KEY_PASS:-$ANDROID_KEYSTORE_STORE_PASS}"
    return 0
  fi

  local ks_dir="$ROOT_DIR/.cache/android"
  local ks_file="$ks_dir/kinetiqo-android-dev.jks"
  local ks_env="$ks_dir/keystore.env"
  if [[ "$DRY_RUN" == true ]]; then
    info "[DRY-RUN] Would generate or reuse the local development keystore under .cache/android/."
    ANDROID_KEYSTORE_HOST_DIR="$ks_dir"
    ANDROID_KEYSTORE_FILENAME="kinetiqo-android-dev.jks"
    ANDROID_KEYSTORE_ALIAS="kinetiqo-dev"
    ANDROID_KEYSTORE_STORE_PASS="<dry-run-pass>"
    ANDROID_KEYSTORE_KEY_PASS="<dry-run-pass>"
    return 0
  fi
  mkdir -p "$ks_dir"
  if [[ -f "$ks_file" && -f "$ks_env" ]]; then
    # shellcheck disable=SC1090
    source "$ks_env"
  else
    local pass
    command -v openssl >/dev/null 2>&1 || { error "OpenSSL is required to generate a secure local Android development keystore password."; exit 1; }
    pass="$(openssl rand -hex 24)"
    info "Generating reusable local Android development keystore at .cache/android/kinetiqo-android-dev.jks"
    local ks_dir_docker
    ks_dir_docker="$(to_docker_path "$ks_dir")"
    export QT_ANDROID_KEYSTORE_STORE_PASS="$pass" QT_ANDROID_KEYSTORE_KEY_PASS="$pass"
    run_docker run --rm --platform linux/amd64 \
      --user "$(id -u):$(id -g)" \
      -e QT_ANDROID_KEYSTORE_STORE_PASS -e QT_ANDROID_KEYSTORE_KEY_PASS \
      -v "$ks_dir_docker:/ks" \
      "$IMAGE_FOR_TARGET" \
      keytool -genkeypair -v -storetype PKCS12 \
        -keystore /ks/kinetiqo-android-dev.jks \
        -alias kinetiqo-dev \
        -keyalg RSA -keysize 3072 -validity 3650 \
        -storepass:env QT_ANDROID_KEYSTORE_STORE_PASS -keypass:env QT_ANDROID_KEYSTORE_KEY_PASS \
        -dname "CN=Kinetiqo Trainer Development, OU=Development, O=Kinetiqo, L=Prague, ST=Prague, C=CZ"
    if [[ "$DRY_RUN" == false ]]; then
      cat > "$ks_env" <<EOF
QT_ANDROID_KEYSTORE_ALIAS=kinetiqo-dev
QT_ANDROID_KEYSTORE_STORE_PASS=$pass
QT_ANDROID_KEYSTORE_KEY_PASS=$pass
EOF
      chmod 600 "$ks_env" 2>/dev/null || true
    fi
    QT_ANDROID_KEYSTORE_ALIAS="kinetiqo-dev"
    QT_ANDROID_KEYSTORE_STORE_PASS="$pass"
    QT_ANDROID_KEYSTORE_KEY_PASS="$pass"
  fi
  ANDROID_KEYSTORE_HOST_DIR="$ks_dir"
  ANDROID_KEYSTORE_FILENAME="kinetiqo-android-dev.jks"
  ANDROID_KEYSTORE_ALIAS="$QT_ANDROID_KEYSTORE_ALIAS"
  ANDROID_KEYSTORE_STORE_PASS="$QT_ANDROID_KEYSTORE_STORE_PASS"
  ANDROID_KEYSTORE_KEY_PASS="$QT_ANDROID_KEYSTORE_KEY_PASS"
}

# Build, sign, and verify Android APKs (and optional Play AAB) for a flavor ('phone' or 'tv').
build_android_flavor() {
  CURRENT_STAGE="Android target android-${1}"
  local flavor="$1"
  local expected_pkg="org.kinetiqo.trainer"
  [[ "$flavor" == "tv" ]] && expected_pkg="org.kinetiqo.trainer.tv"

  target_header "android-${flavor}"
  resolve_version
  resolve_android_abis
  ensure_image_for_platform "linux/amd64"
  prepare_android_keystore

  if [[ "$CLEAN" == true && "$DRY_RUN" == false ]]; then
    info "Cleaning build-android-${flavor}-* and dist/${flavor}"
    rm -rf -- "$ROOT_DIR"/build-android-"$flavor"-* "$ROOT_DIR/dist/$flavor"
  elif [[ "$CLEAN" == true ]]; then
    info "[DRY-RUN] Would clean build-android-${flavor}-* and dist/${flavor}."
  fi

  if [[ "$DRY_RUN" == false ]]; then
    mkdir -p "$ROOT_DIR/dist/$flavor" "$ROOT_DIR/.cache/gradle" "$ROOT_DIR/.cache/ccache"
  fi
  local ks_host_docker gradle_cache_docker ccache_docker
  ks_host_docker="$(to_docker_path "$ANDROID_KEYSTORE_HOST_DIR")"
  gradle_cache_docker="$(to_docker_path "$ROOT_DIR/.cache/gradle")"
  ccache_docker="$(to_docker_path "$ROOT_DIR/.cache/ccache")"

  local uid_gid
  uid_gid="$(id -u):$(id -g)"

  local abi_list_joined=""
  local spec
  for spec in "${ANDROID_ABI_SPECS[@]}"; do
    abi_list_joined="${abi_list_joined:+$abi_list_joined;}${spec}"
  done

  export QT_ANDROID_KEYSTORE_ALIAS="$ANDROID_KEYSTORE_ALIAS"
  export QT_ANDROID_KEYSTORE_STORE_PASS="$ANDROID_KEYSTORE_STORE_PASS"
  export QT_ANDROID_KEYSTORE_KEY_PASS="$ANDROID_KEYSTORE_KEY_PASS"

  info "Building ${flavor} APKs (${ANDROID_ABIS_ARG}) inside ${C_WHITE}${IMAGE}${C_RESET}..."
  run_docker run --rm --platform linux/amd64 \
    --user "$uid_gid" \
    -e HOME=/tmp \
    -e LANG=C.UTF-8 \
    -e LC_ALL=C.UTF-8 \
    -e GRADLE_USER_HOME=/workspace/.cache/gradle \
    -e "APP_VERSION=$VERSION" \
    -e "ANDROID_FLAVOR=$flavor" \
    -e "EXPECTED_PKG=$expected_pkg" \
    -e "ANDROID_VERSION_CODE=$ANDROID_VERSION_CODE" \
    -e "CMAKE_CONFIG=$CONFIG" \
    -e "BUILD_JOBS=$JOBS" \
    -e "ABI_SPECS=$abi_list_joined" \
    -e "BUILD_AAB=$BUILD_AAB" \
    -e "QT_ANDROID_KEYSTORE_PATH=/keystore/$ANDROID_KEYSTORE_FILENAME" \
    -e QT_ANDROID_KEYSTORE_ALIAS \
    -e QT_ANDROID_KEYSTORE_STORE_PASS \
    -e QT_ANDROID_KEYSTORE_KEY_PASS \
    -v "$HOST_PATH:/workspace" \
    -v "$ks_host_docker:/keystore:ro" \
    -v "$gradle_cache_docker:/workspace/.cache/gradle" \
    -v "$ccache_docker:/workspace/.cache/ccache" \
    -w /workspace "$IMAGE_FOR_TARGET" \
    bash -euo pipefail -c '
      if [[ ! -d /workspace/.cache/gradle/wrapper && -d "${GRADLE_SEED_HOME:-/opt/gradle-cache}/wrapper" ]]; then
        echo "[INFO] Seeding writable Gradle cache from ${GRADLE_SEED_HOME:-/opt/gradle-cache}..."
        cp -a "${GRADLE_SEED_HOME:-/opt/gradle-cache}/." /workspace/.cache/gradle/
      fi

      APKSIGNER="${ANDROID_SDK_ROOT}/build-tools/${ANDROID_BUILD_TOOLS_VERSION:-36.0.0}/apksigner"
      AAPT="${ANDROID_SDK_ROOT}/build-tools/${ANDROID_BUILD_TOOLS_VERSION:-36.0.0}/aapt"
      test -x "$APKSIGNER"
      test -x "$AAPT"

      ws_fstype="$(stat -f -c %T /workspace 2>/dev/null || true)"
      android_build_root="."
      case "$ws_fstype" in
        v9fs|9p|drvfs|fuseblk) android_build_root="/tmp" ;;
      esac

      IFS=";" read -ra specs <<< "$ABI_SPECS"
      for spec in "${specs[@]}"; do
        IFS="|" read -r abi_tag abi qt_arch <<< "$spec"
        qt_root="${QT_ANDROID_BASE}/${qt_arch}"
        export QT_ROOT_DIR="$qt_root"
        export Qt6_DIR="${qt_root}/lib/cmake/Qt6"
        export CMAKE_PREFIX_PATH="$qt_root"
        build_dir="${android_build_root}/build-android-${ANDROID_FLAVOR}-${abi_tag}"

        echo "[INFO] Configuring ${ANDROID_FLAVOR} (${abi}) using ${qt_root}..."
        "${qt_root}/bin/qt-cmake" \
          -DANDROID_SDK_ROOT="$ANDROID_SDK_ROOT" \
          -DANDROID_NDK_ROOT="$ANDROID_NDK_ROOT" \
          -S . -B "$build_dir" -G Ninja \
          -DCMAKE_BUILD_TYPE="$CMAKE_CONFIG" \
          -DCMAKE_CXX_COMPILER_LAUNCHER=ccache \
          -DKINETIQO_TRAINER_VERSION="$APP_VERSION" \
          -DKINETIQO_ANDROID_FLAVOR="$ANDROID_FLAVOR" \
          -DKINETIQO_ANDROID_ABI="$abi" \
          -DKINETIQO_ANDROID_OPENSSL_ROOT="${KINETIQO_ANDROID_OPENSSL_ROOT:-/opt/android-openssl}" \
          -DKINETIQO_ANDROID_VERSION_CODE="$ANDROID_VERSION_CODE" \
          -DBUILD_TESTING=OFF \
          -DQT_ANDROID_SIGN_APK=ON

        cmake --build "$build_dir" --target apk --parallel "$BUILD_JOBS"
        APK="$(bash scripts/android-artifact-path.sh apk "$build_dir" "$CMAKE_CONFIG")"
        OUT_APK="dist/${ANDROID_FLAVOR}/kinetiqo-trainer-android-${ANDROID_FLAVOR}-${abi_tag}-${APP_VERSION}.apk"
        cp "$APK" "$OUT_APK"

        "$APKSIGNER" verify --verbose --print-certs "$OUT_APK" >/dev/null
        BADGING="$("$AAPT" dump badging "$OUT_APK")"
        SQUOTE="$(printf "\\047")"
        grep -F "package: name=${SQUOTE}${EXPECTED_PKG}${SQUOTE}" <<< "$BADGING" >/dev/null
        grep -F "versionCode=${SQUOTE}${ANDROID_VERSION_CODE}${SQUOTE} versionName=${SQUOTE}${APP_VERSION}${SQUOTE}" <<< "$BADGING" >/dev/null
        grep -E "sdkVersion:.28." <<< "$BADGING" >/dev/null
        grep -E "targetSdkVersion:.36." <<< "$BADGING" >/dev/null
        grep -E "native-code: .${abi}." <<< "$BADGING" >/dev/null
        APK_CONTENTS="$(unzip -Z1 "$OUT_APK")"
        grep -F "lib/${abi}/libplugins_texttospeech_qttexttospeech_android_${abi}.so" <<< "$APK_CONTENTS" >/dev/null
        if grep -F "texttospeech_mock" <<< "$APK_CONTENTS" >/dev/null; then
          echo "[ERROR] Android APK contains the Qt mock speech engine" >&2
          exit 1
        fi
        APK_MANIFEST="$("$AAPT" dump xmltree "$OUT_APK" AndroidManifest.xml)"
        grep -F "android.intent.action.TTS_SERVICE" <<< "$APK_MANIFEST" >/dev/null
        APK_CHECK_DIR="$(mktemp -d)"
        unzip -q "$OUT_APK" "lib/${abi}/*.so" -d "$APK_CHECK_DIR"
        NM_BIN="${ANDROID_NDK_ROOT}/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-nm"
        [[ -x "$NM_BIN" ]] || NM_BIN="nm"
        python3 - "$APK_CHECK_DIR/lib/${abi}" "$NM_BIN" <<'"'"'PY'"'"'
import glob, os, subprocess, sys
lib_dir, nm_bin = sys.argv[1], sys.argv[2]
cxx_so = os.path.join(lib_dir, "libc++_shared.so")
defined = {
    line.split()[-1]
    for line in subprocess.check_output([nm_bin, "-D", "--defined-only", cxx_so], text=True).splitlines()
    if line.strip()
}
missing = []
for so in sorted(glob.glob(os.path.join(lib_dir, "*.so"))):
    undef = {
        line.split()[-1]
        for line in subprocess.check_output([nm_bin, "-D", "-u", so], text=True).splitlines()
        if "_ZNSt6__ndk1" in line
    }
    for sym in sorted(undef - defined):
        missing.append(f"{os.path.basename(so)}: {sym}")
if missing:
    print("[ERROR] APK has C++ symbols missing from libc++_shared.so (NDK mismatch):", file=sys.stderr)
    for item in missing[:20]:
        print(f"  {item}", file=sys.stderr)
    sys.exit(1)
PY
        rm -rf "$APK_CHECK_DIR"
        echo "[OK] Verified ${OUT_APK}"
      done

      if [[ "$BUILD_AAB" == "true" ]]; then
        mkdir -p dist/play
        qt_root="${QT_ANDROID_BASE}/android_arm64_v8a"
        export QT_ROOT_DIR="$qt_root"
        export Qt6_DIR="${qt_root}/lib/cmake/Qt6"
        export CMAKE_PREFIX_PATH="$qt_root"
        aab_dir="${android_build_root}/build-android-play-${ANDROID_FLAVOR}"
        "${qt_root}/bin/qt-cmake" \
          -DANDROID_SDK_ROOT="$ANDROID_SDK_ROOT" \
          -DANDROID_NDK_ROOT="$ANDROID_NDK_ROOT" \
          -S . -B "$aab_dir" -G Ninja \
          -DCMAKE_BUILD_TYPE="$CMAKE_CONFIG" \
          -DCMAKE_CXX_COMPILER_LAUNCHER=ccache \
          -DKINETIQO_TRAINER_VERSION="$APP_VERSION" \
          -DKINETIQO_ANDROID_FLAVOR="$ANDROID_FLAVOR" \
          -DKINETIQO_ANDROID_OPENSSL_ROOT="${KINETIQO_ANDROID_OPENSSL_ROOT:-/opt/android-openssl}" \
          -DQT_ANDROID_MULTI_ABI_FORWARD_VARS=KINETIQO_ANDROID_OPENSSL_ROOT \
          "-DKINETIQO_ANDROID_ABIS=armeabi-v7a;arm64-v8a;x86_64;x86" \
          "-DQT_PATH_ANDROID_ABI_armeabi-v7a=${QT_ANDROID_BASE}/android_armv7" \
          "-DQT_PATH_ANDROID_ABI_arm64-v8a=${QT_ANDROID_BASE}/android_arm64_v8a" \
          "-DQT_PATH_ANDROID_ABI_x86_64=${QT_ANDROID_BASE}/android_x86_64" \
          "-DQT_PATH_ANDROID_ABI_x86=${QT_ANDROID_BASE}/android_x86" \
          -DKINETIQO_ANDROID_VERSION_CODE="$ANDROID_VERSION_CODE" \
          -DBUILD_TESTING=OFF \
          -DQT_ANDROID_SIGN_AAB=ON
        cmake --build "$aab_dir" --target aab --parallel "$BUILD_JOBS"
        AAB="$(bash scripts/android-artifact-path.sh aab "$aab_dir" "$CMAKE_CONFIG")"
        OUT_AAB="dist/play/kinetiqo-trainer-android-${ANDROID_FLAVOR}-multi-abi-${APP_VERSION}.aab"
        cp "$AAB" "$OUT_AAB"
        jarsigner -verify -certs "$OUT_AAB" | grep -F "jar verified." >/dev/null
        AAB_CONTENTS="$(unzip -Z1 "$OUT_AAB")"
        for abi in armeabi-v7a arm64-v8a x86_64 x86; do
          grep -F "base/lib/${abi}/" <<< "$AAB_CONTENTS" >/dev/null
          grep -F "base/lib/${abi}/libplugins_texttospeech_qttexttospeech_android_${abi}.so" <<< "$AAB_CONTENTS" >/dev/null
        done
        if grep -F "texttospeech_mock" <<< "$AAB_CONTENTS" >/dev/null; then
          echo "[ERROR] Android bundle contains the Qt mock speech engine" >&2
          exit 1
        fi
        echo "[OK] Verified ${OUT_AAB}"
      fi
    '
  success "Android ${flavor} packages ready in dist/${flavor}/"
}

# Cross-compile, test, and package the Windows x64 deliverable inside the linux/amd64 builder.
build_windows_x64() {
  CURRENT_STAGE="windows-x64"
  target_header "windows-x64"
  ensure_image_for_platform "linux/amd64"
  local cross_build_dir="${BUILD_DIR_OVERRIDE:-${ROOT_DIR}/build-windows-x64}"
  case "$cross_build_dir" in
    ""|"/"|"$ROOT_DIR")
      error "Refusing unsafe --build-dir for windows-x64: '${cross_build_dir}'"
      exit 2 ;;
  esac
  local cross_output_dir="${ROOT_DIR}/dist"
  local cross_cargo_cache="${ROOT_DIR}/.cache/cargo-windows-x64"

  if [[ "$DRY_RUN" == false ]]; then
    mkdir -p "$cross_build_dir" "$cross_output_dir" "$cross_cargo_cache"
  fi

  local -a inner_args=(
    bash
    /workspace/scripts/build-windows-cross.sh
    --config "$CONFIG"
    --jobs "$JOBS"
    --windows-tests "$WINDOWS_TESTS_MODE"
  )
  [[ -n "$VERSION_OVERRIDE" ]] && inner_args+=(--version "$VERSION_OVERRIDE")
  [[ "$CLEAN" == true ]] && inner_args+=(--clean)
  [[ "$SKIP_TESTS" == true ]] && inner_args+=(--skip-tests)
  [[ "$SKIP_PACKAGE" == true ]] && inner_args+=(--skip-package)

  local -a run_args=(
    run --rm --platform linux/amd64
    -v "${HOST_PATH}:/workspace:ro"
    -v "$(to_docker_path "$cross_build_dir"):/build"
    -v "$(to_docker_path "$cross_output_dir"):/output"
    -v "$(to_docker_path "$cross_cargo_cache"):/cache/cargo"
    -w /workspace
    "$IMAGE_FOR_TARGET"
    "${inner_args[@]}"
  )
  info "Running Windows x64 cross-build via ${IMAGE_FOR_TARGET}..."
  run_docker "${run_args[@]}"
  success "Windows x64 outputs ready in dist/windows-x64/"
}

# ---------------------------------------------------------------------------
# Execution
# ---------------------------------------------------------------------------
ensure_docker

for target in "${EXPANDED_TARGETS[@]}"; do
  case "$target" in
    builder)       build_builder ;;
    linux-x64)     build_linux_target "linux-x64" "linux/amd64" "build" "linux-x64" ;;
    linux-arm64)   build_linux_target "linux-arm64" "linux/arm64" "build-arm64" "linux-arm64" ;;
    android-phone) build_android_flavor "phone" ;;
    android-tv)    build_android_flavor "tv" ;;
    windows-x64)   build_windows_x64 ;;
  esac
done

echo ""
success "All requested build targets completed: ${EXPANDED_TARGETS[*]}"
if [[ "$DRY_RUN" == false && -d "$ROOT_DIR/dist" ]]; then
  info "Generated artifacts under dist/:"
  find "$ROOT_DIR/dist" -maxdepth 2 -type f | sort | while IFS= read -r f; do
    printf "  %s- %s%s\n" "${C_DIM}" "${f#"$ROOT_DIR/"}" "${C_RESET}"
  done
fi
