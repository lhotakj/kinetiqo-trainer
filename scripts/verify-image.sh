#!/usr/bin/env bash
set -euo pipefail

echo "== Toolchain =="
gcc --version | head -n1
cmake --version | head -n1
ninja --version
echo "== Qt =="
qmake6 -query QT_VERSION
pkg-config --modversion Qt6Core
pkg-config --modversion Qt6Widgets
pkg-config --modversion Qt6Bluetooth
pkg-config --modversion Qt6TextToSpeech
echo "== CMake package =="
cmake --find-package -DNAME=Qt6 -DCOMPILER_ID=GNU -DLANGUAGE=CXX -DMODE=EXIST
echo "== Architecture =="
dpkg --print-architecture
