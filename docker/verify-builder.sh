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
test -f "${QT_ROOT_DIR}/lib/cmake/Qt6ShaderTools/Qt6ShaderToolsConfig.cmake"
test -f "${QT_ROOT_DIR}/lib/cmake/Qt6GuiPrivate/Qt6GuiPrivateConfig.cmake"
test -x "${QT_ROOT_DIR}/bin/qsb"
test -f "${QT_ROOT_DIR}/plugins/sqldrivers/libqsqlite.so"
"${QT_ROOT_DIR}/bin/qsb" --version
file --version | head -n1

# Graphics toolchain probes (Phase 0: OpenGL/EGL/GLES, Vulkan, Qt QRhi/qsb).
GFX_TMP="/tmp/kinetiqo-gfx-probe"
rm -rf "${GFX_TMP}"
mkdir -p "${GFX_TMP}"
echo "[INFO] Running Linux GL/EGL, GLES3, Vulkan and Qt QRhi probes..."
test -f /usr/include/GL/gl.h
test -f /usr/include/EGL/egl.h
test -f /usr/include/GLES3/gl3.h
test -f /usr/include/vulkan/vulkan.h
gcc /opt/graphics-probe/gl_probe.c -o "${GFX_TMP}/gl_probe" -lGL -lEGL
gcc /opt/graphics-probe/gles_probe.c -o "${GFX_TMP}/gles_probe" -lGLESv2 -lEGL
gcc /opt/graphics-probe/vulkan_probe.c -o "${GFX_TMP}/vulkan_probe" -lvulkan
VK_RUNTIME_JSON="$("${GFX_TMP}/vulkan_probe" r || echo '{"status":"fail","reason":"probe_crashed"}')"
echo "[INFO] Vulkan runtime smoke: ${VK_RUNTIME_JSON}"
command -v glslangValidator >/dev/null 2>&1 || { echo "::error::Missing glslangValidator"; exit 1; }
# qsb always embeds SPIR-V 1.0 alongside the requested GLSL/HLSL/MSL targets.
"${QT_ROOT_DIR}/bin/qsb" --glsl "300 es,330,440" --hlsl 50 --msl 12 \
  -o "${GFX_TMP}/probe.vert.qsb" /opt/graphics-probe/qrhi/probe.vert
test -s "${GFX_TMP}/probe.vert.qsb"
cmake -S /opt/graphics-probe/qrhi -B "${GFX_TMP}/qrhi-build" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "${GFX_TMP}/qrhi-build" --parallel 2
test -x "${GFX_TMP}/qrhi-build/qrhi-probe"
ANDROID_GLES_STATUS="skipped"
D3D11_STATUS="skipped"
D3D12_STATUS="skipped"
WIN_QRHI_STATUS="skipped"

for tool in linuxdeploy linuxdeploy-plugin-qt linuxdeploy-plugin-appimage; do
  test -x "$(command -v "$tool")"
done

# On x86_64, verify the embedded Android toolchain and Windows x64 cross-toolchain.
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
    test -f "${kit_dir}/lib/cmake/Qt6ShaderTools/Qt6ShaderToolsConfig.cmake" || {
      echo "::error::Missing Qt6ShaderTools in ${kit_dir}"
      exit 1
    }
    test -f "${kit_dir}/lib/cmake/Qt6GuiPrivate/Qt6GuiPrivateConfig.cmake" || {
      echo "::error::Missing Qt6GuiPrivate in ${kit_dir}"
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

  # Android NDK GLES3/EGL compile/link probe (arm64-v8a & armeabi-v7a).
  NDK_LLVM="${ANDROID_NDK_ROOT}/toolchains/llvm/prebuilt/linux-x86_64/bin"
  "${NDK_LLVM}/aarch64-linux-android28-clang" /opt/graphics-probe/android_gles_probe.c -o "${GFX_TMP}/android_gles_arm64" -lEGL -lGLESv3
  "${NDK_LLVM}/armv7a-linux-androideabi28-clang" /opt/graphics-probe/android_gles_probe.c -o "${GFX_TMP}/android_gles_armv7" -lEGL -lGLESv3
  ANDROID_GLES_STATUS="pass"
  echo "[OK] Verified Android NDK GLES3/EGL probes (arm64-v8a, armeabi-v7a)."

  # Verify Windows x64 cross-toolchain (clang-cl, xwin sysroot, Qt win64_msvc2022_64, Rust MSVC target).
  (
    source /opt/windows-cross/windows-cross-env.sh
    for tool in clang-cl lld-link llvm-lib llvm-rc llvm-cvtres llvm-readobj llvm-objdump xwin; do
      command -v "$tool" >/dev/null 2>&1 || {
        echo "::error::Missing Windows cross tool: $tool"
        exit 1
      }
    done
    test -f "${QT_TARGET_ROOT}/lib/cmake/Qt6/Qt6Config.cmake"
    test -f "${QT_TARGET_ROOT}/lib/cmake/Qt6Widgets/Qt6WidgetsConfig.cmake"
    test -f "${QT_TARGET_ROOT}/lib/cmake/Qt6Bluetooth/Qt6BluetoothConfig.cmake"
    test -f "${QT_TARGET_ROOT}/lib/cmake/Qt6TextToSpeech/Qt6TextToSpeechConfig.cmake"
    test -f "${QT_TARGET_ROOT}/lib/cmake/Qt6Multimedia/Qt6MultimediaConfig.cmake"
    test -f "${QT_TARGET_ROOT}/lib/cmake/Qt6ShaderTools/Qt6ShaderToolsConfig.cmake"
    test -f "${QT_TARGET_ROOT}/lib/cmake/Qt6GuiPrivate/Qt6GuiPrivateConfig.cmake"
    test -f "${KINETIQO_WINDOWS_SYSROOT}/sdk/include/um/d3d11.h"
    test -f "${KINETIQO_WINDOWS_SYSROOT}/sdk/include/um/d3d12.h"
    test -f "${KINETIQO_WINDOWS_SYSROOT}/sdk/include/shared/dxgi.h"
    test -f "${KINETIQO_WINDOWS_SYSROOT}/sdk/lib/um/x86_64/d3d11.lib"
    test -f "${KINETIQO_WINDOWS_SYSROOT}/sdk/lib/um/x86_64/d3d12.lib"
    test -f "${KINETIQO_WINDOWS_SYSROOT}/sdk/lib/um/x86_64/dxgi.lib"
    cmake -S /opt/graphics-probe/d3d -B "${GFX_TMP}/d3d-build" -G Ninja \
      -DCMAKE_TOOLCHAIN_FILE=/opt/windows-cross/windows-x64-clang-cl.cmake \
      -DCMAKE_BUILD_TYPE=Release
    cmake --build "${GFX_TMP}/d3d-build" --parallel 2
    test -f "${GFX_TMP}/d3d-build/d3d11-probe.exe"
    test -f "${GFX_TMP}/d3d-build/d3d12-probe.exe"
    echo "[OK] Verified Windows xwin D3D11/D3D12 cross-link probes."
    test -f "${QT_TARGET_ROOT}/plugins/platforms/qwindows.dll"
    test -f "${QT_TARGET_ROOT}/plugins/sqldrivers/qsqlite.dll"
    compgen -G "${QT_TARGET_ROOT}/plugins/texttospeech/*sapi*.dll" >/dev/null || \
      compgen -G "${QT_TARGET_ROOT}/plugins/texttospeech/*winrt*.dll" >/dev/null || {
        echo "::error::Missing production SAPI/WinRT speech plugin in ${QT_TARGET_ROOT}/plugins/texttospeech"
        exit 1
      }
    rustup target list --installed | grep -Fx "x86_64-pc-windows-msvc" >/dev/null || {
      echo "::error::Missing Rust target x86_64-pc-windows-msvc"
      exit 1
    }
    python3 -c "from PIL import Image" || {
      echo "::error::Missing Python PIL (python3-pil) required for Windows icon generation"
      exit 1
    }

    PROBE_BUILD="/tmp/kinetiqo-win-probe-build"
    rm -rf "${PROBE_BUILD}"
    cmake -S /opt/windows-cross/probe -B "${PROBE_BUILD}" -G Ninja \
      -DCMAKE_TOOLCHAIN_FILE=/opt/windows-cross/windows-x64-clang-cl.cmake \
      -DCMAKE_BUILD_TYPE=Release
    cmake --build "${PROBE_BUILD}" --parallel 2
    for exe in raw-probe.exe qt-probe.exe; do
      test -f "${PROBE_BUILD}/${exe}"
      python3 - "${PROBE_BUILD}/${exe}" <<'PY'
import struct, sys
with open(sys.argv[1], "rb") as f:
    data = f.read(4096)
assert data[:2] == b"MZ", "Missing MZ header"
pe_offset = struct.unpack_from("<I", data, 0x3C)[0]
assert data[pe_offset:pe_offset + 4] == b"PE\x00\x00", "Missing PE signature"
machine = struct.unpack_from("<H", data, pe_offset + 4)[0]
subsystem = struct.unpack_from("<H", data, pe_offset + 24 + 68)[0]
assert machine == 0x8664, f"Expected AMD64 PE, got 0x{machine:x}"
assert subsystem == 2, f"Expected WINDOWS_GUI subsystem (2), got {subsystem}"
PY
    done

    RUST_PROBE="/tmp/kinetiqo-rust-probe"
    rm -rf "${RUST_PROBE}"
    mkdir -p "${RUST_PROBE}/src"
    printf '[package]\nname = "kinetiqo-win-rust-probe"\nversion = "0.1.0"\nedition = "2021"\n' > "${RUST_PROBE}/Cargo.toml"
    printf 'fn main() { println!("ok"); }\n' > "${RUST_PROBE}/src/main.rs"
    CARGO_HOME="/tmp/kinetiqo-probe-cargo" \
      cargo build --manifest-path "${RUST_PROBE}/Cargo.toml" --target x86_64-pc-windows-msvc --release
    test -f "${RUST_PROBE}/target/x86_64-pc-windows-msvc/release/kinetiqo-win-rust-probe.exe"
    rm -rf "${PROBE_BUILD}" "${RUST_PROBE}" /tmp/kinetiqo-probe-cargo
    echo "[OK] Verified Windows x64 cross-toolchain (clang-cl, xwin, Qt win64_msvc2022_64, Rust MSVC)."
  )
  D3D11_STATUS="pass"
  D3D12_STATUS="pass"
  WIN_QRHI_STATUS="pass"
fi

REPORT_PATH="${GRAPHICS_REPORT_PATH:-/tmp/graphics-capability-report.json}"
python3 - "$REPORT_PATH" "$(uname -m)" "$(qmake6 -query QT_VERSION)" "${VK_RUNTIME_JSON}" "${ANDROID_GLES_STATUS}" "${D3D11_STATUS}" "${D3D12_STATUS}" "${WIN_QRHI_STATUS}" <<'PY'
import json, sys
report = {
    "schema_version": 1,
    "arch": sys.argv[2],
    "qt_version": sys.argv[3],
    "qsb_profiles": ["glsl:300 es,330,440", "hlsl:50", "msl:12", "spirv:100 (default)"],
    "probes": {
        "linux_gl_egl_compile_link": "pass",
        "linux_gles3_compile_link": "pass",
        "linux_vulkan_compile_link": "pass",
        "linux_vulkan_runtime_smoke": json.loads(sys.argv[4]),
        "linux_qrhi_widget_compile_link": "pass",
        "android_ndk_gles3_compile_link": sys.argv[5],
        "windows_d3d11_cross_link": sys.argv[6],
        "windows_d3d12_cross_link": sys.argv[7],
        "windows_qrhi_widget_cross_link": sys.argv[8],
    },
}
with open(sys.argv[1], "w", encoding="utf-8") as fh:
    json.dump(report, fh, indent=2)
print("[GRAPHICS-CAPABILITY]", json.dumps(report))
PY
rm -rf "${GFX_TMP}"

# When run from the repository root, validate the locked ANT+ dependency graph
# and compile/test it using exactly the toolchain embedded in this image.
if [[ -f antplus-bridge/Cargo.toml && -f antplus-bridge/Cargo.lock ]]; then
  export CARGO_TARGET_DIR="${CARGO_TARGET_DIR:-/tmp/kinetiqo-antplus-target}"
  cargo metadata --locked --manifest-path antplus-bridge/Cargo.toml --no-deps --format-version 1 >/dev/null
  cargo test --locked --manifest-path antplus-bridge/Cargo.toml
  cargo build --locked --release --manifest-path antplus-bridge/Cargo.toml
fi
