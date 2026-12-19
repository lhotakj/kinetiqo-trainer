#!/usr/bin/env bash
# Single environment and sysroot mapping for Kinetiqo Windows x64 cross-builds.
# Sourced by CMake toolchain wrappers, Cargo invocations, probes, and packagers.

export KINETIQO_WINDOWS_SYSROOT="${KINETIQO_WINDOWS_SYSROOT:-/opt/windows-sysroot}"
export KINETIQO_LLVM_BIN_DIR="${KINETIQO_LLVM_BIN_DIR:-/opt/llvm/bin}"
export QT_HOST_PATH="${QT_HOST_PATH:-/opt/qt-host}"
export QT_TARGET_ROOT="${QT_TARGET_ROOT:-/opt/qt-target}"
export RUSTUP_HOME="${RUSTUP_HOME:-/opt/rustup}"
export KINETIQO_CARGO_TOOLS_BIN="${KINETIQO_CARGO_TOOLS_BIN:-/opt/cargo-tools/bin}"
export CARGO_HOME="${CARGO_HOME:-/cache/cargo}"

# Ensure LLVM, Cargo tools, and Rustup shims are on PATH without leaking host /usr/lib into target search.
export PATH="${KINETIQO_LLVM_BIN_DIR}:${KINETIQO_CARGO_TOOLS_BIN}:${RUSTUP_HOME}/toolchains/1.100.1-x86_64-unknown-linux-gnu/bin:/usr/local/bin:/usr/bin:/bin"

# Verify expected xwin splat layout.
for _dir in \
  "${KINETIQO_WINDOWS_SYSROOT}/crt/include" \
  "${KINETIQO_WINDOWS_SYSROOT}/crt/lib/x86_64" \
  "${KINETIQO_WINDOWS_SYSROOT}/sdk/include/ucrt" \
  "${KINETIQO_WINDOWS_SYSROOT}/sdk/include/um" \
  "${KINETIQO_WINDOWS_SYSROOT}/sdk/include/shared" \
  "${KINETIQO_WINDOWS_SYSROOT}/sdk/lib/ucrt/x86_64" \
  "${KINETIQO_WINDOWS_SYSROOT}/sdk/lib/um/x86_64"; do
  if [[ ! -d "$_dir" ]]; then
    echo "[ERROR] Missing Windows sysroot directory: $_dir" >&2
    return 1 2>/dev/null || exit 1
  fi
done
unset _dir

export KINETIQO_WINDOWS_INCLUDE_DIRS="${KINETIQO_WINDOWS_SYSROOT}/crt/include;${KINETIQO_WINDOWS_SYSROOT}/sdk/include/ucrt;${KINETIQO_WINDOWS_SYSROOT}/sdk/include/um;${KINETIQO_WINDOWS_SYSROOT}/sdk/include/shared"
export KINETIQO_WINDOWS_LIB_DIRS="${KINETIQO_WINDOWS_SYSROOT}/crt/lib/x86_64;${KINETIQO_WINDOWS_SYSROOT}/sdk/lib/ucrt/x86_64;${KINETIQO_WINDOWS_SYSROOT}/sdk/lib/um/x86_64"

# Standard MSVC-style INCLUDE/LIB variables consumed by clang-cl, lld-link, and llvm-rc.
export INCLUDE="${KINETIQO_WINDOWS_INCLUDE_DIRS}"
export LIB="${KINETIQO_WINDOWS_LIB_DIRS}"

# Host linker/C compiler for Cargo build scripts (proc-macro2, libusb1-sys build.rs).
export CC_x86_64_unknown_linux_gnu="${KINETIQO_LLVM_BIN_DIR}/clang"
export CXX_x86_64_unknown_linux_gnu="${KINETIQO_LLVM_BIN_DIR}/clang++"
export AR_x86_64_unknown_linux_gnu="${KINETIQO_LLVM_BIN_DIR}/llvm-ar"
export CARGO_TARGET_X86_64_UNKNOWN_LINUX_GNU_LINKER="${KINETIQO_LLVM_BIN_DIR}/clang"

# Configure Cargo and cc-rs to use the exact same clang-cl, lld-link, llvm-lib,
# and /opt/windows-sysroot as CMake, so Cargo never downloads a second SDK.
export CC_x86_64_pc_windows_msvc="${KINETIQO_LLVM_BIN_DIR}/clang-cl"
export CXX_x86_64_pc_windows_msvc="${KINETIQO_LLVM_BIN_DIR}/clang-cl"
export AR_x86_64_pc_windows_msvc="${KINETIQO_LLVM_BIN_DIR}/llvm-lib"
export CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_LINKER="${KINETIQO_LLVM_BIN_DIR}/lld-link"
export CFLAGS_x86_64_pc_windows_msvc="--target=x86_64-pc-windows-msvc /imsvc ${KINETIQO_WINDOWS_SYSROOT}/crt/include /imsvc ${KINETIQO_WINDOWS_SYSROOT}/sdk/include/ucrt /imsvc ${KINETIQO_WINDOWS_SYSROOT}/sdk/include/um /imsvc ${KINETIQO_WINDOWS_SYSROOT}/sdk/include/shared -Wno-unused-command-line-argument"
export CXXFLAGS_x86_64_pc_windows_msvc="${CFLAGS_x86_64_pc_windows_msvc}"
export CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_RUSTFLAGS="-L native=${KINETIQO_WINDOWS_SYSROOT}/crt/lib/x86_64 -L native=${KINETIQO_WINDOWS_SYSROOT}/sdk/lib/ucrt/x86_64 -L native=${KINETIQO_WINDOWS_SYSROOT}/sdk/lib/um/x86_64"
