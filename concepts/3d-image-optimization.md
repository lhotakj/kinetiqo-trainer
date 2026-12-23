# 3D builder image and compilation optimization review

**Date:** 2026-12-23  
**Repository:** `lhotakj/kinetiqo-trainer`  
**Branch:** `3d`  
**Scope:** Review of completed Windows x64 build run `51295278716`, the unified builder image, CMake dependency compilation, and the cross-build cache wiring.

## Executive summary

The completed Windows x64 build succeeded. The most useful opportunities are not to bake application source objects into the image; they are to:

1. **Precompile the pinned zlib and libtiff dependencies in target-specific builder images.** CMake currently downloads and builds both from source through FetchContent on every clean Windows cross-build and on other target toolchains.
2. **Repair the Windows Rust cache wiring.** The workflow restored a 204-byte cache, while the build log then downloaded and compiled the Rust dependency graph twice. The cross-build container uses the image's `CARGO_HOME=/tmp/cargo`, but the workflow mounts its persistent Cargo cache at `/cache/cargo`; the build script never exports `CARGO_HOME=/cache/cargo`.
3. **Add a persistent Windows cross-build C++ compiler cache.** The image includes ccache, but the Windows cross-build does not configure `CMAKE_CXX_COMPILER_LAUNCHER=ccache` and does not mount a ccache directory.
4. **Avoid compiling the same terrain implementation twice.** The current CMake graph lists terrain implementation sources in both `test-terrain-3d` and `kinetiqo-trainer`; a shared terrain-core library can be compiled once and linked into both.
5. **Consider splitting the 3.6 GB unified image by build family.** The Windows-only build currently restores and loads the image containing Android SDK/NDK and all Android Qt kits, even though Windows x64 does not use them.

These are recommendations, not claimed performance gains. Apply them incrementally and measure before/after on the same runner and commit shape.

## 1. Evidence from the completed build

### Build result

- Run: [51295278716](https://github.com/lhotakj/kinetiqo-trainer/actions/runs/51295278716)
- Commit built: `0b9dc083f870ab96c496cea718bd3eeb2d1e2df5`
- Overall conclusion: **success**
- Windows x64 GUI job: **success**
- Shell validation, version resolution, and platform selection: **success**
- Linux x64, Linux ARM64, Android phone, and Android TV jobs: **skipped** by the temporary Windows-only `platforms.yaml` profile.
- Windows mode: C++ test targets and Windows Rust test binaries were compiled. The workflow invoked the Windows cross-build with its default `--windows-tests compile` mode; this is test compilation, not evidence that the Windows test executables ran under Wine or on native Windows.

A second run for the same source commit, push run `51295268824`, also completed successfully on Windows x64. The later push run `51296760173` was cancelled; it is not a failed compilation and is not being waited on or rerun.

### Build duration and image transfer

The successful Windows job restored a cached builder image archive of **3,620,780,349 bytes (~3.37 GiB)**. The log shows approximately:

- 09:19:07–09:20:09 UTC: restore the compressed image archive.
- 09:20:19–09:22:35 UTC: `docker load` of the restored image.
- 09:22:35 UTC onward: execute the Windows cross-build.
- The CMake/Ninja phase reports 288 build steps. The test target links at approximately 09:25:22 and the application links at approximately 09:27:34.

The image archive restore and image load together consume several minutes before useful C++ application compilation starts. The full image includes Android SDK/NDK, four Android Qt ABI kits, Android OpenSSL, Windows cross-toolchain, Linux Qt, Rust and AppImage tooling. Most of those payloads are not needed by a Windows-only build.

### Expensive dependency compilation

The Windows cross-build uses CMake FetchContent for:

- zlib **1.3.1**
- libtiff **4.7.0**

The successful job compiled the libtiff sources during the CMake build and linked `_deps/kinetiqo_libtiff-build/libtiff/tiff.lib`. This is third-party code with fixed versions and fixed build options; it is a strong candidate for a prebuilt target-specific dependency package in the builder image.

The CMake build also compiles terrain source files for `test-terrain-3d` and compiles many of the same files again for `kinetiqo-trainer`. This is a project CMake graph issue rather than a builder-image responsibility.

### Rust compilation and cache miss

The Windows job's Cargo cache restore reported a hit, but the restored archive was only **204 bytes**. The build then downloaded crates and compiled the Rust graph for the release bridge, followed by a second compilation for the test profile.

The workflow mounts the host cache directory at `/cache/cargo`. The builder image, however, sets `CARGO_HOME=/tmp/cargo`. In `scripts/build-windows-cross.sh`, Cargo is invoked without overriding that environment variable. Therefore Cargo does not use the mounted `/cache/cargo` directory. The cross-build target directory is also isolated at `/build/cargo-target`, so compiled target artifacts are not persisted by the current Actions cache.

This is a concrete cache-wiring issue, not a reason to bake the application's Rust dependency graph into the image.

## 2. What should be precompiled into the builder image

### Priority 1 — zlib and libtiff static libraries

**Recommendation: prebuild these in the builder image, separately for every supported target ABI/toolchain.**

The current CMake configuration pins both projects and disables unused libtiff features (tools, tests, contrib, docs, JPEG, JBIG, LERC, LZMA, ZSTD, WebP, OpenGL and C++ bindings). Preserve those exact feature settings and static-linking semantics.

Suggested image layout:

| Target | Build environment | Image artifact |
|---|---|---|
| Windows x64 | clang-cl + xwin MSVC-compatible sysroot | static zlib + libtiff for x86_64-pc-windows-msvc ABI |
| Linux x64 | Ubuntu GCC toolchain | static zlib + libtiff for x86_64 Linux |
| Linux ARM64 | native ARM64 GCC toolchain | static zlib + libtiff for aarch64 Linux |
| Android ARMv7 | pinned Android NDK API level | static zlib + libtiff for armeabi-v7a |
| Android ARM64 | pinned Android NDK API level | static zlib + libtiff for arm64-v8a |
| Android x86 | pinned Android NDK API level | static zlib + libtiff for x86 |
| Android x86_64 | pinned Android NDK API level | static zlib + libtiff for x86_64 |

Install headers, static libraries, and CMake package metadata beneath an explicit versioned prefix such as `/opt/kinetiqo-deps/<target-triplet>`. The application CMake should consume these through imported targets or a dedicated `KINETIQO_PREBUILT_DEPS_ROOT` option.

**Important safeguards**

- Never reuse a binary built for another target architecture, ABI, CRT, compiler, or sysroot.
- Include dependency versions, compiler identity, target triple, relevant feature flags and build options in the dependency package identity.
- Keep a source-build fallback for local development and for validating dependency upgrades.
- Add a CI verification step that checks the selected library architecture and links a tiny TIFF/zlib probe before the application build.
- Do not silently use host system TIFF/zlib in cross-builds.

This removes repeated third-party compilation from the application build while keeping dependency upgrades explicit and reproducible.

### Priority 2 — Qt and platform toolchains

**Already correctly located in the image; do not rebuild them in the application workflow.**

The unified image already contains the pinned Qt 6.12.1 kits, LLVM/clang-cl/lld-link and xwin sysroot for Windows, Android SDK/NDK and Android Qt ABI kits, Rust toolchain, and Linux AppImage tooling. The Android OpenSSL static libraries are also already built into the image for all four configured ABIs.

Keep these version-pinned in the image. Only rebuild them when their lock/version inputs change.

### Do not bake project-specific Rust binaries into the image

The ANT+ bridge depends on the repository's Cargo lockfile and a pinned Git revision of `antplus-rs`. Its binary and test executables are project outputs and must remain part of the per-commit build. Bake the Rust compiler and stable system toolchain into the image, but cache Cargo registry/git downloads and target artifacts outside it.

## 3. Fix the Rust cache before considering image precompilation

The current cache mount is not actually used by Cargo in the Windows cross-build.

Recommended change:

1. Export `CARGO_HOME=/cache/cargo` in `scripts/build-windows-cross.sh` (or explicitly pass it into the container).
2. Keep the existing persistent mount of `.cache/cargo-windows-x64` to `/cache/cargo`.
3. Add a dedicated persistent mount for `CARGO_TARGET_DIR`, for example `.cache/cargo-target-windows-x64` to `/cache/cargo-target`, and export it instead of placing it under the ephemeral `/build` directory.
4. Cache keys should include OS/runner architecture, Rust toolchain version, target triple, Cargo.lock hash, and relevant build flags. Use restore keys only for compatible target/toolchain combinations.
5. Keep the release and test profiles separate; Cargo legitimately needs distinct artifacts for these profiles. The cache should let subsequent builds reuse each profile's compiled dependencies.
6. Verify a cold run followed by a warm run. The warm log should not redownload crates or rebuild unchanged dependencies. Confirm that a changed Rust source file still recompiles and that the Rust tests are still compiled.

Avoid caching the final application executable as a substitute for compiling the current commit.

## 4. Add ccache to the Windows cross-build

The image installs ccache, but the Windows workflow currently mounts no persistent Windows C++ cache and the Windows CMake configure step does not set a compiler launcher.

Recommended experiment:

- Mount a dedicated `.cache/ccache-windows-x64` path to the container.
- Set `CCACHE_DIR` to that mount and configure CMake with `-DCMAKE_CXX_COMPILER_LAUNCHER=ccache`.
- Confirm the installed ccache version supports the exact clang-cl invocation generated by the Windows toolchain. If not, upgrade and pin ccache in the builder image before enabling it.
- Use compiler identity, target, sysroot, flags and dependency headers in cache identity. Do not share cache entries across incompatible toolchains.
- Record `ccache -s` before and after the build to demonstrate hits and misses.

This is a cache, not precompilation: changed translation units still compile, while unchanged ones can be reused.

## 5. Remove duplicate project compilation in CMake

The build log shows terrain sources being compiled into `test-terrain-3d` and then compiled again into `kinetiqo-trainer`.

**Recommendation:** extract reusable terrain implementation sources into a dedicated static library, for example `kinetiqo-terrain-core`. Link both the application and `test-terrain-3d` against that library. Keep test-only fixtures and test entry points in the test executable.

This should reduce duplicate compile work and ensure tests exercise the exact same compiled terrain implementation that is linked into the app. Preserve the current Qt and TIFF/ZLIB link requirements and verify symbol visibility, automoc handling and platform link order.

This is a source/CMake refactor, not something to precompile into the image.

## 6. Reduce the image transfer cost for single-platform builds

The current Windows-only job loads a multi-purpose image archive of about 3.37 GiB, including Android tooling it does not use. Image load itself takes over two minutes in the observed log.

Consider publishing three image flavors while sharing common base layers:

- **desktop-linux:** Linux x64 and Linux ARM64 Qt desktop kits, C++ toolchain, Rust and AppImage tools.
- **windows-cross:** Linux/amd64 host tools, Windows clang-cl/lld-link + xwin sysroot, Windows Qt kit, Rust Windows target, and prebuilt Windows zlib/libtiff.
- **android:** Android SDK/NDK, host Qt tools, all required Android Qt ABI kits, Android OpenSSL and Gradle seed cache.

The workflow should select only the image required by the requested target. A ready-for-review full matrix can pull the three images in parallel. Keep a single source Dockerfile or shared stages where practical so common package versions do not drift.

Before implementing the split, compare:
- total compressed bytes restored for a Windows-only run;
- `docker load` duration;
- cold image pull duration;
- image build time and registry storage;
- full-matrix startup cost.

Do not split images if it increases total maintenance and full-matrix cost more than it saves in the common Windows-only loop.

## 7. Additional low-risk build improvements

- **Keep CMake configure separate from dependency build.** The current FetchContent source downloads and compiles are visible in the CMake build graph; moving the pinned binary dependencies into the image will shorten this stage.
- **Use Ninja job parallelism based on runner capacity.** The current Windows build uses `--jobs 2`. Benchmark 4 and 6 only after measuring memory pressure; do not assume higher parallelism is faster.
- **Evaluate C++ precompiled headers** for stable Qt and standard-library includes after the shared terrain-core refactor. PCH is a build-system artifact, not a static library to ship in the image, and should be measured on all supported compilers.
- **Keep application translation units in CI.** Do not ship precompiled app object files in the image: they are tied to the exact source revision, compiler flags, generated Qt MOC/RCC output and build configuration.
- **Keep build/test evidence explicit.** For Windows cross-builds, distinguish compilation of test binaries from execution of those tests. Use Wine or native Windows execution when the environment supports it.

## 8. Suggested implementation order

| Order | Change | Expected benefit | Risk |
|---:|---|---|---|
| 1 | Correct Cargo cache home and persist target directory | Avoid repeated Rust downloads and dependency compilation | Low |
| 2 | Enable and measure Windows ccache | Reuse unchanged C++ translation units | Low–medium |
| 3 | Prebuild zlib/libtiff per target in builder image | Remove repeated third-party compilation | Medium |
| 4 | Extract shared terrain-core library | Remove duplicate terrain source compilation | Medium |
| 5 | Split builder image by build family | Reduce image restore/load time for targeted builds | Medium–high |
| 6 | Evaluate PCH and job parallelism | Additional compile-time reduction | Low–medium |

For each step, compare a cold and warm run, retain the current fallback path until the new path is validated, and update the builder image version/lock data whenever its contents change.

## 9. Phase 1 COG transfer remains a separate implementation requirement

These build optimizations do not complete Phase 1 terrain acquisition.

The current Copernicus downloader still performs a bounded complete-object GET and retries from the beginning. A true COG range reader must request and validate partial object ranges, validate `206 Partial Content` and `Content-Range`, bind all ranges to one stable object identity (ETag or Last-Modified), safely handle servers that ignore ranges, and preserve a bounded full-object fallback. Interrupted transfer resume and partial-object cache reuse also remain outstanding.

Do not simply add a `Range` header to the existing full-buffer downloader and call it a COG reader: the TIFF/COG reader must use the byte offsets from the TIFF directory to fetch the required metadata and image blocks. The current libtiff adapter expects a complete in-memory `QByteArray`; an efficient remote implementation needs a range-aware TIFF I/O abstraction or a deliberate staged-download design with the correct integrity semantics.

The COG model is based on byte-range access to TIFF metadata and image blocks; see the [OGC Cloud Optimized GeoTIFF standard](https://docs.ogc.org/is/21-026/21-026.html) and the [COG specification](https://github.com/cogeotiff/cog-spec/blob/master/spec.md).

Until this transfer work is implemented and tested, keep the Phase 1 limitation documented and do not mark routes `3D Ready`.
