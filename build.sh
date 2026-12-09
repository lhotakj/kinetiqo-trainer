#!/usr/bin/env bash
# Kinetiqo Trainer local build driver. Linux targets use one shared multi-arch
# Qt 6 builder image; Windows x64 is built natively on Windows with Qt/MSVC.
set -Eeuo pipefail

ROOT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT_DIR"

IMAGE="${KINETIQO_BUILDER_IMAGE:-ghcr.io/lhotakj/kinetiqo-trainer-builder:ubuntu24.04-qt6-v3-candidate}"
PLATFORM="linux/amd64"
BUILD_DIR="build"
CONFIG="Release"
REBUILD_IMAGE=false
NO_PULL=false
CLEAN=false
JOBS="${BUILD_JOBS:-2}"
VERSION_OVERRIDE=""

usage() {
  cat <<'EOF'
Kinetiqo Trainer build

Usage: ./build.sh [options]

Options:
  -p, --platform <target>  linux-x64 (default) or linux-arm64
      --image <ref>        Shared builder image reference
      --rebuild-image      Rebuild the v3 candidate builder image locally before compiling
      --no-pull            Do not pull the image; require it to exist locally
  -b, --build-dir <path>   Host build directory (default: build / build-arm64)
  -c, --config <name>      CMake configuration (default: Release)
      --jobs <n>           Parallel compile jobs (default: 2)
      --version <version>  Explicit version override (Cmdiqo-compatible)
      --clean              Remove the selected build directory first
  -h, --help               Show this help

Examples:
  ./build.sh
  ./build.sh --platform linux-arm64
  ./build.sh --clean --platform linux-x64
  ./build.sh --rebuild-image
  KINETIQO_BUILDER_IMAGE=ghcr.io/lhotakj/kinetiqo-trainer-builder:tag ./build.sh

Windows x64 GUI builds are native MSVC/Qt builds and are currently provided
by the Windows GitHub Actions job. See docs/BUILDING.md.
EOF
}

while (($#)); do
  case "$1" in
    -p|--platform)
      [[ $# -ge 2 ]] || { echo "Missing value for $1" >&2; exit 2; }
      case "${2,,}" in
        linux|linux-x64|linux64|amd64|x86_64) PLATFORM="linux/amd64"; BUILD_DIR="build" ;;
        linux-arm64|arm64|aarch64) PLATFORM="linux/arm64"; BUILD_DIR="build-arm64" ;;
        *) echo "Unsupported platform: $2" >&2; exit 2 ;;
      esac
      shift 2 ;;
    --image)
      [[ $# -ge 2 ]] || { echo "Missing value for --image" >&2; exit 2; }
      IMAGE="$2"; shift 2 ;;
    --rebuild-image) REBUILD_IMAGE=true; shift ;;
    --no-pull) NO_PULL=true; shift ;;
    -b|--build-dir)
      [[ $# -ge 2 ]] || { echo "Missing value for $1" >&2; exit 2; }
      BUILD_DIR="$2"; shift 2 ;;
    -c|--config)
      [[ $# -ge 2 ]] || { echo "Missing value for $1" >&2; exit 2; }
      CONFIG="$2"; shift 2 ;;
    --jobs)
      [[ $# -ge 2 ]] || { echo "Missing value for --jobs" >&2; exit 2; }
      JOBS="$2"; shift 2 ;;
    --version|-v)
      [[ $# -ge 2 ]] || { echo "Missing value for $1" >&2; exit 2; }
      VERSION_OVERRIDE="$2"; shift 2 ;;
    --clean) CLEAN=true; shift ;;
    -h|--help) usage; exit 0 ;;
    *) echo "Unknown option: $1" >&2; usage >&2; exit 2 ;;
  esac
done

command -v docker >/dev/null 2>&1 || { echo "Docker CLI is required." >&2; exit 1; }
docker info >/dev/null 2>&1 || { echo "Docker daemon is not running. Start Docker Desktop or Docker Engine." >&2; exit 1; }
command -v python3 >/dev/null 2>&1 || { echo "Python 3 is required to resolve the build version." >&2; exit 1; }
VERSION_ARGS=(--print-version)
[[ -z "$VERSION_OVERRIDE" ]] || VERSION_ARGS+=(--version "$VERSION_OVERRIDE")
VERSION="$(python3 development/update_version.py "${VERSION_ARGS[@]}")"
echo "[INFO] Build version: $VERSION"

if [[ "$CLEAN" == true ]]; then
  echo "[INFO] Cleaning $BUILD_DIR"
  rm -rf -- "$BUILD_DIR"
fi

if [[ "$REBUILD_IMAGE" == true ]]; then
  echo "[INFO] Building shared builder image for $PLATFORM"
  docker buildx build --platform "$PLATFORM" -f docker/Dockerfile -t kinetiqo-trainer-builder:local-v3 --load .
  IMAGE="kinetiqo-trainer-builder:local-v3"
elif [[ "$NO_PULL" == false ]]; then
  echo "[INFO] Pulling shared multi-architecture image: $IMAGE"
  docker pull --platform "$PLATFORM" "$IMAGE"
else
  docker image inspect "$IMAGE" >/dev/null 2>&1 || {
    echo "Image '$IMAGE' is not available locally; remove --no-pull or build it with --rebuild-image." >&2
    exit 1
  }
fi

mkdir -p "$BUILD_DIR"
HOST_PATH="$ROOT_DIR"
BUILD_PATH="$ROOT_DIR/$BUILD_DIR"
if command -v cygpath >/dev/null 2>&1; then
  HOST_PATH="$(cygpath -m "$HOST_PATH")"
  BUILD_PATH="$(cygpath -m "$BUILD_PATH")"
  export MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL='*'
fi


mkdir -p "$ROOT_DIR/.cache/cargo" "$ROOT_DIR/.cache/ccache"
CARGO_CACHE_PATH="$ROOT_DIR/.cache/cargo"
if command -v cygpath >/dev/null 2>&1; then
  CARGO_CACHE_PATH="$(cygpath -m "$CARGO_CACHE_PATH")"
fi

echo "[INFO] Testing and building the ANT+ bridge with the v3 image for $PLATFORM"
docker run --rm --platform "$PLATFORM" \
  --user "$(id -u):$(id -g)" \
  -e HOME=/tmp -e CARGO_HOME=/workspace/.cache/cargo \
  -v "$HOST_PATH:/workspace" \
  -v "$CARGO_CACHE_PATH:/workspace/.cache/cargo" \
  -w /workspace "$IMAGE" \
  bash -lc 'set -euo pipefail; cargo test --locked --manifest-path antplus-bridge/Cargo.toml; cargo build --locked --release --manifest-path antplus-bridge/Cargo.toml'
echo "[INFO] Configuring $PLATFORM using $IMAGE"
docker run --rm --platform "$PLATFORM" \
  --user "$(id -u):$(id -g)" \
  -e HOME=/tmp \
  -e "KINETIQO_TRAINER_VERSION=$VERSION" \
  -v "$HOST_PATH:/workspace" \
  -v "$BUILD_PATH:/workspace/$BUILD_DIR" \
  -w /workspace "$IMAGE" \
  cmake -S . -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE="$CONFIG" -DCMAKE_CXX_COMPILER_LAUNCHER=ccache -DKINETIQO_TRAINER_VERSION="$VERSION"

echo "[INFO] Compiling Kinetiqo Trainer ($PLATFORM)"
docker run --rm --platform "$PLATFORM" \
  --user "$(id -u):$(id -g)" \
  -e HOME=/tmp \
  -v "$HOST_PATH:/workspace" \
  -v "$BUILD_PATH:/workspace/$BUILD_DIR" \
  -w /workspace "$IMAGE" \
  cmake --build "$BUILD_DIR" --parallel "$JOBS"

echo "[SUCCESS] Build completed: $BUILD_DIR/kinetiqo-trainer"
