#!/usr/bin/env bash
# In-container driver for Kinetiqo Trainer Windows x64 cross-builds.
# Expects:
#   /workspace : source checkout (may be read-only)
#   /build     : writable build/intermediate directory
#   /output    : writable artifact export directory
#   /cache/cargo : writable Cargo registry/git cache
set -Eeuo pipefail

WORKSPACE_DIR="${KINETIQO_WORKSPACE_DIR:-/workspace}"
BUILD_DIR="${KINETIQO_BUILD_DIR:-/build}"
OUTPUT_DIR="${KINETIQO_OUTPUT_DIR:-/output}"
CONFIG="Release"
JOBS="2"
VERSION_OVERRIDE=""
SKIP_TESTS=false
SKIP_PACKAGE=false
WINDOWS_TESTS="compile"
CLEAN=false

usage() {
  cat <<'EOF'
Usage: build-windows-cross.sh [OPTIONS]
  --config NAME          Build configuration (Release only)
  --jobs N               Parallel build jobs (positive integer)
  --version VER          Explicit application version
  --skip-tests           Skip test compilation and Wine execution
  --skip-package         Skip runtime packaging and ZIP creation
  --windows-tests MODE   compile (default) or wine
  --clean                Clean /build and /output/windows-cross before building
  -h, --help             Show this help
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --config)
      CONFIG="${2:-}"
      shift 2
      ;;
    --jobs)
      JOBS="${2:-}"
      shift 2
      ;;
    --version)
      VERSION_OVERRIDE="${2:-}"
      shift 2
      ;;
    --skip-tests)
      SKIP_TESTS=true
      shift
      ;;
    --skip-package)
      SKIP_PACKAGE=true
      shift
      ;;
    --windows-tests)
      WINDOWS_TESTS="${2:-}"
      shift 2
      ;;
    --clean)
      CLEAN=true
      shift
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      echo "[ERROR] Unknown option: $1" >&2
      exit 2
      ;;
  esac
done

if [[ "${CONFIG}" != "Release" ]]; then
  echo "[ERROR] Only --config Release is supported for windows-x64 (got '${CONFIG}')." >&2
  exit 2
fi
if [[ ! "${JOBS}" =~ ^[1-9][0-9]*$ ]]; then
  echo "[ERROR] --jobs must be a positive integer (got '${JOBS}')." >&2
  exit 2
fi
if [[ "${WINDOWS_TESTS}" != "compile" && "${WINDOWS_TESTS}" != "wine" ]]; then
  echo "[ERROR] --windows-tests must be 'compile' or 'wine' (got '${WINDOWS_TESTS}')." >&2
  exit 2
fi
if [[ "${SKIP_TESTS}" == true && "${WINDOWS_TESTS}" == "wine" ]]; then
  echo "[ERROR] --skip-tests cannot be combined with --windows-tests wine." >&2
  exit 2
fi

if [[ "$(uname -m)" != "x86_64" ]]; then
  echo "[ERROR] windows-x64 cross-build requires linux/amd64 container architecture." >&2
  exit 1
fi

for dir_var in WORKSPACE_DIR BUILD_DIR OUTPUT_DIR; do
  dir_val="${!dir_var}"
  if [[ -z "${dir_val}" || "${dir_val}" == "/" ]]; then
    echo "[ERROR] Unsafe ${dir_var} path: '${dir_val}'" >&2
    exit 1
  fi
done

mkdir -p "${BUILD_DIR}" "${OUTPUT_DIR}" "${CARGO_HOME:-/cache/cargo}"

# Clean only owned cross-build/output paths before acquiring lock.
if [[ "${CLEAN}" == true ]]; then
  echo "[INFO] Cleaning cross-build directory ${BUILD_DIR} and ${OUTPUT_DIR}/windows-x64..."
  find "${BUILD_DIR}" -mindepth 1 -maxdepth 1 ! -name '.windows-cross.lock' -exec rm -rf -- {} +
  rm -rf -- "${OUTPUT_DIR}/windows-x64"
fi

# Acquire per-build lock.
exec 9>"${BUILD_DIR}/.windows-cross.lock"
if command -v flock >/dev/null 2>&1; then
  flock -n 9 || { echo "[ERROR] Another windows-x64-cross build is already using ${BUILD_DIR}." >&2; exit 1; }
fi

if [[ -f "${WORKSPACE_DIR}/scripts/windows-cross-env.sh" ]]; then
  source "${WORKSPACE_DIR}/scripts/windows-cross-env.sh"
else
  source /opt/windows-cross/windows-cross-env.sh
fi
PYTHON_BIN="/opt/aqt-venv/bin/python"
if [[ ! -x "${PYTHON_BIN}" ]]; then
  PYTHON_BIN="$(command -v python3)"
fi

if [[ "${WINDOWS_TESTS}" == "wine" ]] && ! command -v wine64 >/dev/null 2>&1; then
  echo "[ERROR] --windows-tests wine requires a Wine-capable builder image (wine64 not found)." >&2
  exit 1
fi

# Validate repository Rust pin agrees with image Rust toolchain.
if [[ -f "${WORKSPACE_DIR}/rust-toolchain.toml" ]]; then
  repo_rust="$("${PYTHON_BIN}" -c "import re, pathlib; m = re.search(r'channel\s*=\s*\"([^\"]+)\"', pathlib.Path('${WORKSPACE_DIR}/rust-toolchain.toml').read_text()); print(m.group(1) if m else '')")"
  img_rust="$(rustc --version | awk '{print $2}')"
  if [[ -n "${repo_rust}" && "${repo_rust}" != "${img_rust}" ]]; then
    echo "[ERROR] Repository rust-toolchain.toml (${repo_rust}) != image rustc (${img_rust}). Update docker/windows-builder.lock.json and rebuild the image." >&2
    exit 1
  fi
fi

# Resolve application version once without mutating /workspace.
if [[ -n "${VERSION_OVERRIDE}" ]]; then
  APP_VERSION="$("${PYTHON_BIN}" "${WORKSPACE_DIR}/development/update_version.py" --version "${VERSION_OVERRIDE}" --print-version)"
else
  APP_VERSION="$("${PYTHON_BIN}" "${WORKSPACE_DIR}/development/update_version.py" --print-version)"
fi
echo "[INFO] Resolved application version: ${APP_VERSION}"

# Generate Windows ICO into writable /build/packaging/kinetiqo-trainer.ico.
ICON_OUT="${BUILD_DIR}/packaging/kinetiqo-trainer.ico"
mkdir -p "$(dirname "${ICON_OUT}")"
"${PYTHON_BIN}" - "${WORKSPACE_DIR}/packaging/kinetiqo-trainer.png" "${ICON_OUT}" <<'PY'
import sys
from pathlib import Path
from PIL import Image

src = Path(sys.argv[1])
dst = Path(sys.argv[2])
if not src.exists():
    raise SystemExit(f"Missing source icon: {src}")
img = Image.open(src).convert("RGBA")
sizes = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]
img.save(dst, format="ICO", sizes=sizes)
PY

# Cross-build Rust ANT+ bridge into isolated /build/cargo-target.
CARGO_TARGET_DIR="${BUILD_DIR}/cargo-target"
export CARGO_TARGET_DIR
echo "[INFO] Cross-building antplus-bridge for x86_64-pc-windows-msvc..."
cargo build \
  --manifest-path "${WORKSPACE_DIR}/antplus-bridge/Cargo.toml" \
  --target x86_64-pc-windows-msvc \
  --release \
  --locked \
  -j "${JOBS}"

BRIDGE_EXE="${CARGO_TARGET_DIR}/x86_64-pc-windows-msvc/release/antplus-bridge.exe"
if [[ ! -f "${BRIDGE_EXE}" ]]; then
  echo "[ERROR] Expected bridge executable not found: ${BRIDGE_EXE}" >&2
  exit 1
fi

RUST_TEST_INVENTORY="${BUILD_DIR}/rust-tests.json"
if [[ "${SKIP_TESTS}" == false ]]; then
  echo "[INFO] Compiling Windows-target Rust bridge tests (--no-run)..."
  cargo test \
    --manifest-path "${WORKSPACE_DIR}/antplus-bridge/Cargo.toml" \
    --target x86_64-pc-windows-msvc \
    --locked \
    --no-run \
    --message-format=json \
    -j "${JOBS}" > "${BUILD_DIR}/cargo-test-messages.jsonl"
  "${PYTHON_BIN}" - "${BUILD_DIR}/cargo-test-messages.jsonl" "${RUST_TEST_INVENTORY}" <<'PY'
import json, sys
from pathlib import Path

exes = []
for line in Path(sys.argv[1]).read_text(encoding="utf-8", errors="replace").splitlines():
    line = line.strip()
    if not line.startswith("{"):
        continue
    msg = json.loads(line)
    if msg.get("reason") == "compiler-artifact" and msg.get("profile", {}).get("test"):
        exe = msg.get("executable")
        if exe and exe.endswith(".exe"):
            exes.append({"name": msg["target"]["name"], "executable": exe})
Path(sys.argv[2]).write_text(json.dumps({"schema_version": 1, "tests": exes}, indent=2), encoding="utf-8")
PY
else
  echo '{"schema_version": 1, "tests": []}' > "${RUST_TEST_INVENTORY}"
fi

# Configure & build CMake Qt application + C++ tests.
CMAKE_BUILD_DIR="${BUILD_DIR}/cmake"
if [[ -f "${CMAKE_BUILD_DIR}/CMakeCache.txt" ]]; then
  cached_host_path="$(grep -E '^QT_HOST_PATH:PATH=' "${CMAKE_BUILD_DIR}/CMakeCache.txt" | head -n1 | cut -d= -f2- || true)"
  if [[ -n "${cached_host_path}" && "${cached_host_path}" != "${QT_HOST_PATH}" ]]; then
    echo "[INFO] Invalidating stale CMake cache (QT_HOST_PATH=${cached_host_path} != ${QT_HOST_PATH})..."
    rm -rf -- "${CMAKE_BUILD_DIR}"
  fi
fi
BUILD_TESTING_FLAG="ON"
if [[ "${SKIP_TESTS}" == true ]]; then
  BUILD_TESTING_FLAG="OFF"
fi

# On WSL/Windows bind mounts, FetchContent repositories cloned into /build can
# appear owned by the host UID rather than the container user.
if command -v git >/dev/null 2>&1; then
  git config --global --add safe.directory "${CMAKE_BUILD_DIR}/_deps/kinetiqo_zlib-src"
  git config --global --add safe.directory "${CMAKE_BUILD_DIR}/_deps/kinetiqo_libtiff-src"
fi

echo "[INFO] Configuring CMake (Ninja + clang-cl + xwin)..."
cmake -S "${WORKSPACE_DIR}" -B "${CMAKE_BUILD_DIR}" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=/opt/windows-cross/windows-x64-clang-cl.cmake \
  -DCMAKE_BUILD_TYPE="${CONFIG}" \
  -DKINETIQO_TRAINER_VERSION="${APP_VERSION}" \
  -DKINETIQO_ANTPLUS_BRIDGE_EXECUTABLE="${BRIDGE_EXE}" \
  -DKINETIQO_ICON_PATH="${ICON_OUT}" \
  -DBUILD_TESTING="${BUILD_TESTING_FLAG}"

echo "[INFO] Building C++ targets..."
cmake --build "${CMAKE_BUILD_DIR}" --parallel "${JOBS}"

APP_EXE="${CMAKE_BUILD_DIR}/kinetiqo-trainer.exe"
if [[ ! -f "${APP_EXE}" ]]; then
  echo "[ERROR] Expected GUI executable not found: ${APP_EXE}" >&2
  exit 1
fi

WINE_RESULTS_JSON="${BUILD_DIR}/wine-test-results.json"
if [[ "${WINDOWS_TESTS}" == "wine" ]]; then
  echo "[INFO] Running supported Windows tests under isolated Wine prefix..."
  WINE_PREFIX_TMP="$(mktemp -d /tmp/kinetiqo-wine-XXXXXX)"
  trap 'rm -rf -- "${WINE_PREFIX_TMP}"' EXIT
  export WINEPREFIX="${WINE_PREFIX_TMP}"
  export WINEDEBUG="-all"
  "${PYTHON_BIN}" - "${CMAKE_BUILD_DIR}/kinetiqo-windows-tests.json" "${CMAKE_BUILD_DIR}" "${QT_TARGET_ROOT}" "${WINE_RESULTS_JSON}" <<'PY'
import json, os, subprocess, sys
from pathlib import Path

meta = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
build_dir = Path(sys.argv[2])
qt_target = Path(sys.argv[3])
results = []
skip_in_wine = {"speechservice", "rr-recording"}
for item in meta.get("tests", []):
    name = item["name"]
    exe = build_dir / item["executable"]
    if name in skip_in_wine:
        results.append({"name": name, "status": "skipped", "reason": "Requires Windows SAPI/BLE/hardware"})
        continue
    env = os.environ.copy()
    env.update(item.get("env", {}))
    env["WINEPATH"] = f"{qt_target / 'bin'};{build_dir}"
    env["QT_PLUGIN_PATH"] = str(qt_target / "plugins")
    proc = subprocess.run(["timeout", "60", "wine64", str(exe)], env=env, capture_output=True, text=True, errors="replace")
    status = "passed" if proc.returncode == 0 else "failed"
    results.append({"name": name, "status": status, "returncode": proc.returncode})
    if proc.returncode != 0:
        print(proc.stdout)
        print(proc.stderr, file=sys.stderr)
        Path(sys.argv[4]).write_text(json.dumps({"results": results}, indent=2), encoding="utf-8")
        raise SystemExit(f"Wine test failed: {name}")
Path(sys.argv[4]).write_text(json.dumps({"results": results}, indent=2), encoding="utf-8")
PY
else
  echo '{"results": [], "status": "compiled-not-run"}' > "${WINE_RESULTS_JSON}"
fi

if [[ "${SKIP_PACKAGE}" == false ]]; then
  echo "[INFO] Packaging Windows x64 cross runtime and test bundle..."
  "${PYTHON_BIN}" "${WORKSPACE_DIR}/scripts/package-windows-cross.py" \
    --workspace "${WORKSPACE_DIR}" \
    --build-dir "${CMAKE_BUILD_DIR}" \
    --output-dir "${OUTPUT_DIR}" \
    --qt-target "${QT_TARGET_ROOT}" \
    --version "${APP_VERSION}" \
    --bridge-exe "${BRIDGE_EXE}" \
    --rust-tests "${RUST_TEST_INVENTORY}" \
    --wine-results "${WINE_RESULTS_JSON}" \
    --lock-file /opt/windows-cross/windows-builder.lock.json

  echo "[INFO] Verifying packaged Windows runtime and metadata..."
  "${PYTHON_BIN}" "${WORKSPACE_DIR}/scripts/verify-windows-package.py" \
    --package-dir "${OUTPUT_DIR}/windows-x64/${APP_VERSION}/runtime" \
    --zip-path "${OUTPUT_DIR}/windows-x64/kinetiqo-trainer-windows-x64-${APP_VERSION}.zip" \
    --manifest "${OUTPUT_DIR}/windows-x64/${APP_VERSION}/reports/package-manifest.json"
else
  echo "[INFO] --skip-package set; skipping runtime staging and ZIP creation."
fi

echo "[SUCCESS] windows-x64 build complete (version ${APP_VERSION})."
