# CMake toolchain file for cross-compiling Windows x64 (MSVC ABI) from Linux
# using clang-cl, lld-link, llvm-lib, llvm-rc, and an xwin-provisioned sysroot.

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)

if(DEFINED ENV{KINETIQO_LLVM_BIN_DIR} AND NOT "$ENV{KINETIQO_LLVM_BIN_DIR}" STREQUAL "")
    set(_kinetiqo_llvm_bin "$ENV{KINETIQO_LLVM_BIN_DIR}")
else()
    set(_kinetiqo_llvm_bin "/opt/llvm/bin")
endif()

if(DEFINED ENV{KINETIQO_WINDOWS_SYSROOT} AND NOT "$ENV{KINETIQO_WINDOWS_SYSROOT}" STREQUAL "")
    set(_kinetiqo_sysroot "$ENV{KINETIQO_WINDOWS_SYSROOT}")
else()
    set(_kinetiqo_sysroot "/opt/windows-sysroot")
endif()

if(DEFINED ENV{QT_TARGET_ROOT} AND NOT "$ENV{QT_TARGET_ROOT}" STREQUAL "")
    set(_kinetiqo_qt_target "$ENV{QT_TARGET_ROOT}")
else()
    set(_kinetiqo_qt_target "/opt/qt-target")
endif()

if(DEFINED ENV{QT_HOST_PATH} AND NOT "$ENV{QT_HOST_PATH}" STREQUAL "")
    set(_kinetiqo_qt_host "$ENV{QT_HOST_PATH}")
else()
    set(_kinetiqo_qt_host "/opt/qt-host")
endif()

set(CMAKE_C_COMPILER "${_kinetiqo_llvm_bin}/clang-cl")
set(CMAKE_CXX_COMPILER "${_kinetiqo_llvm_bin}/clang-cl")
set(CMAKE_LINKER "${_kinetiqo_llvm_bin}/lld-link")
set(CMAKE_AR "${_kinetiqo_llvm_bin}/llvm-lib")
set(CMAKE_RC_COMPILER "${_kinetiqo_llvm_bin}/llvm-rc")
set(CMAKE_MT "${_kinetiqo_llvm_bin}/llvm-mt")

set(CMAKE_C_COMPILER_TARGET "x86_64-pc-windows-msvc")
set(CMAKE_CXX_COMPILER_TARGET "x86_64-pc-windows-msvc")

# Use release DLL CRT (/MD) to match the prebuilt Qt win64_msvc2022_64 kit.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL" CACHE STRING "MSVC runtime library")

# Target-only sysroot include and library paths for clang-cl / lld-link / llvm-rc.
set(_kinetiqo_inc_crt "${_kinetiqo_sysroot}/crt/include")
set(_kinetiqo_inc_ucrt "${_kinetiqo_sysroot}/sdk/include/ucrt")
set(_kinetiqo_inc_um "${_kinetiqo_sysroot}/sdk/include/um")
set(_kinetiqo_inc_shared "${_kinetiqo_sysroot}/sdk/include/shared")

set(_kinetiqo_lib_crt "${_kinetiqo_sysroot}/crt/lib/x86_64")
set(_kinetiqo_lib_ucrt "${_kinetiqo_sysroot}/sdk/lib/ucrt/x86_64")
set(_kinetiqo_lib_um "${_kinetiqo_sysroot}/sdk/lib/um/x86_64")

set(_kinetiqo_clang_cl_flags
    "--target=x86_64-pc-windows-msvc /imsvc \"${_kinetiqo_inc_crt}\" /imsvc \"${_kinetiqo_inc_ucrt}\" /imsvc \"${_kinetiqo_inc_um}\" /imsvc \"${_kinetiqo_inc_shared}\" -Wno-unused-command-line-argument"
)
set(CMAKE_C_FLAGS_INIT "${_kinetiqo_clang_cl_flags}")
set(CMAKE_CXX_FLAGS_INIT "${_kinetiqo_clang_cl_flags}")

set(_kinetiqo_link_flags
    "/libpath:\"${_kinetiqo_lib_crt}\" /libpath:\"${_kinetiqo_lib_ucrt}\" /libpath:\"${_kinetiqo_lib_um}\""
)
set(CMAKE_EXE_LINKER_FLAGS_INIT "${_kinetiqo_link_flags}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${_kinetiqo_link_flags}")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${_kinetiqo_link_flags}")

set(CMAKE_RC_FLAGS_INIT
    "-I\"${_kinetiqo_inc_crt}\" -I\"${_kinetiqo_inc_ucrt}\" -I\"${_kinetiqo_inc_um}\" -I\"${_kinetiqo_inc_shared}\""
)

# Qt 6 host/target separation: host tools (moc, rcc, uic) come from Linux /opt/qt-host;
# target packages come strictly from Windows /opt/qt-target.
set(QT_HOST_PATH "${_kinetiqo_qt_host}" CACHE PATH "Linux host Qt path")
set(QT_FORCE_FIND_TOOLS TRUE CACHE BOOL "Force Qt to use host tools from QT_HOST_PATH")
set(CMAKE_PREFIX_PATH "${_kinetiqo_qt_target}" CACHE PATH "Windows target Qt prefix")

set(CMAKE_FIND_ROOT_PATH "${_kinetiqo_qt_target};${_kinetiqo_sysroot}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
