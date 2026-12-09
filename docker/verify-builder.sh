#!/usr/bin/env bash
set -Eeuo pipefail

for tool in cargo rustc cmake ninja qmake6 file linuxdeploy linuxdeploy-plugin-qt linuxdeploy-plugin-appimage; do
  command -v "$tool" >/dev/null 2>&1 || {
    echo "::error::Builder image is missing required tool: $tool"
    exit 1
  }
done

cargo --version
rustc --version
cmake --version | head -n1
ninja --version
qmake6 -query QT_VERSION
[[ "$(qmake6 -query QT_VERSION)" == "6.12.1" ]]
test -f "${QT_ROOT_DIR}/lib/cmake/Qt6/Qt6Config.cmake"
test -f "${QT_ROOT_DIR}/plugins/sqldrivers/libqsqlite.so"
! find "${QT_ROOT_DIR}/plugins/sqldrivers" -maxdepth 1 -type f -name "libqsql*.so" ! -name "libqsqlite.so" | grep -q .
file --version | head -n1

for tool in linuxdeploy linuxdeploy-plugin-qt linuxdeploy-plugin-appimage; do
  test -x "$(command -v "$tool")"
done

# When run from the repository root, validate the locked ANT+ dependency graph
# and compile/test it using exactly the toolchain embedded in this image.
if [[ -f antplus-bridge/Cargo.toml && -f antplus-bridge/Cargo.lock ]]; then
  cargo metadata --locked --manifest-path antplus-bridge/Cargo.toml --no-deps --format-version 1 >/dev/null
  cargo test --locked --manifest-path antplus-bridge/Cargo.toml
  cargo build --locked --release --manifest-path antplus-bridge/Cargo.toml
fi
