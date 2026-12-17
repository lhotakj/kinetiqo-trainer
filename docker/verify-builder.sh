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
[[ "$(qmake6 -query QT_VERSION)" == "${QT_VERSION:-6.12.1}" ]]
test -f "${QT_ROOT_DIR}/lib/cmake/Qt6/Qt6Config.cmake"
test -f "${QT_ROOT_DIR}/lib/cmake/Qt6Bluetooth/Qt6BluetoothConfig.cmake"
test -f "${QT_ROOT_DIR}/lib/cmake/Qt6TextToSpeech/Qt6TextToSpeechConfig.cmake"
test -f "${QT_ROOT_DIR}/plugins/texttospeech/libqtexttospeech_speechd.so"
test -f "${QT_ROOT_DIR}/lib/cmake/Qt6Multimedia/Qt6MultimediaConfig.cmake"
test -f "${QT_ROOT_DIR}/plugins/sqldrivers/libqsqlite.so"
file --version | head -n1

for tool in linuxdeploy linuxdeploy-plugin-qt linuxdeploy-plugin-appimage; do
  test -x "$(command -v "$tool")"
done

# On x86_64, verify the embedded Android toolchain and all 4 Qt Android kits.
if [[ "$(uname -m)" == "x86_64" ]]; then
  for tool in java keytool jarsigner adb; do
    command -v "$tool" >/dev/null 2>&1 || {
      echo "::error::Android builder image is missing required tool: $tool"
      exit 1
    }
  done
  java -version 2>&1 | head -n1
  test -d "${ANDROID_SDK_ROOT}"
  test -d "${ANDROID_NDK_ROOT}"
  test -x "${ANDROID_SDK_ROOT}/build-tools/${ANDROID_BUILD_TOOLS_VERSION:-36.0.0}/apksigner"
  test -x "${ANDROID_SDK_ROOT}/build-tools/${ANDROID_BUILD_TOOLS_VERSION:-36.0.0}/aapt"
  test -d "${GRADLE_SEED_HOME:-/opt/gradle-cache}/wrapper"
  for abi in armeabi-v7a arm64-v8a x86_64 x86; do
    test -s "/opt/android-openssl/${abi}/include/openssl/evp.h"
    test -s "/opt/android-openssl/${abi}/lib/libcrypto.a"
  done

  for android_arch in android_arm64_v8a android_armv7 android_x86_64 android_x86; do
    kit_dir="${QT_ANDROID_BASE}/${android_arch}"
    test -x "${kit_dir}/bin/qt-cmake" || {
      echo "::error::Missing or non-executable qt-cmake in ${kit_dir}"
      exit 1
    }
    test -f "${kit_dir}/lib/cmake/Qt6Bluetooth/Qt6BluetoothConfig.cmake" || {
      echo "::error::Missing Qt6Bluetooth in ${kit_dir}"
      exit 1
    }
    test -f "${kit_dir}/lib/cmake/Qt6TextToSpeech/Qt6TextToSpeechConfig.cmake" || {
      echo "::error::Missing Qt6TextToSpeech in ${kit_dir}"
      exit 1
    }
    test -f "${kit_dir}/lib/cmake/Qt6Multimedia/Qt6MultimediaConfig.cmake" || {
      echo "::error::Missing Qt6Multimedia in ${kit_dir}"
      exit 1
    }
    case "$android_arch" in
      android_arm64_v8a) abi=arm64-v8a ;;
      android_armv7) abi=armeabi-v7a ;;
      android_x86_64) abi=x86_64 ;;
      android_x86) abi=x86 ;;
    esac
    test -f "${kit_dir}/plugins/texttospeech/libplugins_texttospeech_qttexttospeech_android_${abi}.so" || {
      echo "::error::Missing Android speech plugin in ${kit_dir}"
      exit 1
    }
  done
  echo "[OK] Verified Android SDK/NDK, JDK 21, Gradle cache, OpenSSL and all 4 Qt Android ABI kits."
fi

# When run from the repository root, validate the locked ANT+ dependency graph
# and compile/test it using exactly the toolchain embedded in this image.
if [[ -f antplus-bridge/Cargo.toml && -f antplus-bridge/Cargo.lock ]]; then
  export CARGO_TARGET_DIR="${CARGO_TARGET_DIR:-/tmp/kinetiqo-antplus-target}"
  cargo metadata --locked --manifest-path antplus-bridge/Cargo.toml --no-deps --format-version 1 >/dev/null
  cargo test --locked --manifest-path antplus-bridge/Cargo.toml
  cargo build --locked --release --manifest-path antplus-bridge/Cargo.toml
fi
