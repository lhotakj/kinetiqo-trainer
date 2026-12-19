#!/usr/bin/env bash
# Verify the Kinetiqo Windows x64 cross-builder image (M1 + M2 + M3 toolchain probes).
set -Eeuo pipefail

source /opt/windows-cross/windows-cross-env.sh

echo "[1/6] Checking host architecture and pinned tool binaries..."
[[ "$(uname -m)" == "x86_64" ]] || { echo "::error::Expected x86_64 Linux host"; exit 1; }
for tool in clang-cl lld-link llvm-lib llvm-rc llvm-cvtres llvm-readobj llvm-objdump cmake ninja rustc cargo cargo-xwin xwin; do
  command -v "$tool" >/dev/null 2>&1 || { echo "::error::Missing required tool: $tool"; exit 1; }
done

clang-cl --version | head -n1
lld-link --version | head -n1
cmake --version | head -n1
ninja --version
rustc --version
cargo-xwin --version
xwin --version
"${QT_HOST_PATH}/libexec/moc" --version || "${QT_HOST_PATH}/bin/moc" --version

echo "[2/6] Checking Qt host/target kits and required target plugins..."
test -f "${QT_HOST_PATH}/lib/cmake/Qt6/Qt6Config.cmake"
test -f "${QT_TARGET_ROOT}/lib/cmake/Qt6/Qt6Config.cmake"
test -f "${QT_TARGET_ROOT}/lib/cmake/Qt6Widgets/Qt6WidgetsConfig.cmake"
test -f "${QT_TARGET_ROOT}/lib/cmake/Qt6Sql/Qt6SqlConfig.cmake"
test -f "${QT_TARGET_ROOT}/lib/cmake/Qt6Xml/Qt6XmlConfig.cmake"
test -f "${QT_TARGET_ROOT}/lib/cmake/Qt6Bluetooth/Qt6BluetoothConfig.cmake"
test -f "${QT_TARGET_ROOT}/lib/cmake/Qt6Network/Qt6NetworkConfig.cmake"
test -f "${QT_TARGET_ROOT}/lib/cmake/Qt6TextToSpeech/Qt6TextToSpeechConfig.cmake"
test -f "${QT_TARGET_ROOT}/lib/cmake/Qt6Multimedia/Qt6MultimediaConfig.cmake"
test -f "${QT_TARGET_ROOT}/plugins/platforms/qwindows.dll"
test -f "${QT_TARGET_ROOT}/plugins/sqldrivers/qsqlite.dll"
if ! compgen -G "${QT_TARGET_ROOT}/plugins/texttospeech/*sapi*.dll" >/dev/null && \
   ! compgen -G "${QT_TARGET_ROOT}/plugins/texttospeech/*winrt*.dll" >/dev/null; then
  echo "::error::Missing production SAPI/WinRT speech plugin in ${QT_TARGET_ROOT}/plugins/texttospeech"
  exit 1
fi

echo "[3/6] Checking Rust x86_64-pc-windows-msvc target..."
rustup target list --installed | grep -Fx "x86_64-pc-windows-msvc" >/dev/null || {
  echo "::error::Missing Rust target x86_64-pc-windows-msvc"
  exit 1
}

echo "[4/6] Running CMake + clang-cl + xwin + Qt6 host/target probe..."
PROBE_BUILD="/tmp/kinetiqo-win-probe-build"
rm -rf "${PROBE_BUILD}"
cmake -S /opt/windows-cross/probe -B "${PROBE_BUILD}" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=/opt/windows-cross/windows-x64-clang-cl.cmake \
  -DCMAKE_BUILD_TYPE=Release
cmake --build "${PROBE_BUILD}" --parallel 2

for exe in raw-probe.exe qt-probe.exe; do
  test -f "${PROBE_BUILD}/${exe}" || { echo "::error::Probe did not produce ${exe}"; exit 1; }
  /opt/aqt-venv/bin/python - "${PROBE_BUILD}/${exe}" <<'PY'
import sys, pefile
pe = pefile.PE(sys.argv[1])
assert pe.FILE_HEADER.Machine == 0x8664, f"Expected AMD64 PE, got 0x{pe.FILE_HEADER.Machine:x}"
assert pe.OPTIONAL_HEADER.Subsystem == 2, f"Expected WINDOWS_GUI subsystem (2), got {pe.OPTIONAL_HEADER.Subsystem}"
imports = [entry.dll.decode("ascii", "replace").lower() for entry in getattr(pe, "DIRECTORY_ENTRY_IMPORT", [])]
print(f"{sys.argv[1]}: AMD64 GUI PE, imports={imports}")
if sys.argv[1].endswith("qt-probe.exe"):
    for req in ("qt6core.dll", "qt6widgets.dll", "qt6bluetooth.dll", "qt6texttospeech.dll"):
        assert req in imports, f"Missing expected import {req} in {imports}"
PY
done

echo "[5/6] Checking Rust x86_64-pc-windows-msvc probe with pinned sysroot..."
RUST_PROBE="/tmp/kinetiqo-rust-probe"
rm -rf "${RUST_PROBE}"
mkdir -p "${RUST_PROBE}/src"
cat > "${RUST_PROBE}/Cargo.toml" <<'EOF'
[package]
name = "kinetiqo-win-rust-probe"
version = "0.1.0"
edition = "2021"
EOF
cat > "${RUST_PROBE}/src/main.rs" <<'EOF'
fn main() {
    println!("kinetiqo-win-rust-probe");
}
EOF
CARGO_HOME="/tmp/kinetiqo-probe-cargo" \
  cargo build --manifest-path "${RUST_PROBE}/Cargo.toml" --target x86_64-pc-windows-msvc --release
test -f "${RUST_PROBE}/target/x86_64-pc-windows-msvc/release/kinetiqo-win-rust-probe.exe"
/opt/aqt-venv/bin/python - "${RUST_PROBE}/target/x86_64-pc-windows-msvc/release/kinetiqo-win-rust-probe.exe" <<'PY'
import sys, pefile
pe = pefile.PE(sys.argv[1])
assert pe.FILE_HEADER.Machine == 0x8664, f"Expected AMD64 PE, got 0x{pe.FILE_HEADER.Machine:x}"
print(f"{sys.argv[1]}: AMD64 PE verified")
PY
rm -rf "${PROBE_BUILD}" "${RUST_PROBE}" /tmp/kinetiqo-probe-cargo

echo "[6/6] Checking optional Wine availability..."
if command -v wine64 >/dev/null 2>&1; then
  wine64 --version
else
  echo "wine64 not installed in this stage (tools-only builder)."
fi

echo "[OK] Windows x64 cross-builder verification passed."
