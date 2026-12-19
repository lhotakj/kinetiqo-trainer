# Linux Docker image for Windows x64 builds

## 1. Status, purpose, and decision

**Status: M1–M5 verified in Docker (`linux/amd64`) and M6 exported test/package validation passed on Windows; clean-VM portability and physical BLE/ANT+/SAPI hardware checks remain pending.** Research baseline: December 18, 2026. Implemented on branch `win-build` (`docker/Dockerfile.windows-cross`, `docker/windows-builder.lock.json`, `cmake/toolchains/windows-x64-clang-cl.cmake`, `scripts/windows-cross-env.sh`, `scripts/build-windows-cross.sh`, `scripts/package-windows-cross.py`, `scripts/verify-windows-package.py`, `scripts/test-windows-cross.ps1`, `build.sh`, `docker/buildx-bake.hcl`, `.github/workflows/build-windows-cross.yml`, `tests/test_windows_cross_build.py`). Verified in WSL2 Docker (`kinetiqo/trainer-windows-cross-builder:ubuntu24.04-qt6.12.1-xwin-v1.0.0`, `9.54GB` uncompressed): `verify-windows-builder` M1–M3 probes passed, `windows-x64-cross` built `kinetiqo-trainer.exe` + `antplus-bridge.exe` + 13 C++ tests + Rust tests and packaged/verified the deterministic ZIP, and `scripts/test-windows-cross.ps1` passed on Windows (`antplus-bridge.bin --self-test`, all 13 C++ tests, and all 13 Rust tests).

Build a **separate Linux/amd64 Docker image producing Windows x64 binaries**.
Start with LLVM Clang in MSVC-compatible mode, a Microsoft CRT/Windows SDK sysroot
provisioned through xwin, the existing Qt Windows MSVC binaries, matching Linux Qt
host tools, and the repository-pinned Rust MSVC target through cargo-xwin.

This avoids installing Visual Studio on the build host. It does **not** eliminate
Microsoft SDK/CRT files or their licensing obligations. It is not a Windows
container and must not require switching Docker Desktop to Windows containers.

Keep the existing native Windows build and release job unchanged until the new
path passes the gates below. A successful compile is not sufficient evidence for
release promotion, Bluetooth support, driver compatibility, or speech output.

This document is an implementation handoff, including decisions for integration,
paths, command semantics, tests, and rollout. Unproven technical details are
explicitly called out with resolution procedures. Do not silently convert those
details into claims of support or work around them by disabling features.

### Related documents

- [Current build instructions](../docs/BUILDING.md).
- [Existing Docker builder documentation](../docker/README.md).
- [Minimal native Windows bootstrap proposal](win-build-minimal-setup.md).

The native bootstrap and this cross-builder are alternative proposals. Neither
should be described as already implemented, and neither invalidates the other.

## 2. Scope and success definition

### Required first supported configuration

| Dimension | Decision |
| --- | --- |
| Container userspace and execution architecture | Ubuntu 24.04, Linux amd64 |
| Output | Windows x64 desktop GUI, Rust ANT+ sidecar, portable runtime directory and ZIP |
| C++ ABI | MSVC-compatible, using Linux-hosted clang-cl and lld-link |
| CMake generator | Ninja, never a Visual Studio generator |
| Qt target | Existing Qt MSVC 2022 x64 binary distribution, initially 6.12.1 |
| Qt host tools | Linux amd64 tools from the exact same Qt patch version |
| Rust target | x86_64-pc-windows-msvc |
| Rust version | Derive from rust-toolchain.toml; baseline 1.100.1 |
| Initial production configuration | Release |
| Image relationship | Independent Windows-target image, not FROM the full Android builder |
| Release authority during development | Existing native Windows pipeline |

Required application features must not be reduced: Widgets, SQL/SQLite, XML,
networking/TLS as used by the app, Bluetooth LE, production speech, current
multimedia dependencies, Windows crypto/time APIs, and ANT+ USB behavior.

### Out of scope for the first implementation

- Windows ARM64/ARM64EC or 32-bit outputs; ARM Linux builder images.
- Guaranteeing QEMU-emulated Linux/amd64 builds on ARM hosts.
- Installing Docker Desktop, WSL2, USB drivers, or Windows services for the user.
- Executing hardware integration tests inside the Linux container.
- Replacing all existing build scripts or restructuring the Android image.
- A static Qt build, a Qt source-build migration, or a switch to MinGW by default.
- Code signing credentials in the image; automatic public SDK redistribution.
- Bit-for-bit reproducible binaries before that property has been demonstrated.

Debug builds can be added after Release works, but the initial driver must reject
unsupported configurations explicitly. Do not pretend Release runtime checks
cover Debug DLL names, CRT availability, or non-redistributable debug components.

### Definition of done

An immutable, verified image can build the real application and bridge from a
clean checkout, package all distributable dependencies, and produce Windows test
artifacts. A separate Windows job executes those tests and validates the package
without developer toolchain paths. Manual Windows hardware checks confirm BLE,
ANT+, audio/speech, and behavior parity before release promotion.

## 3. Evidence gathered and corrections to avoid

### 3.1 Cmdiqo's actual implementation

The unauthenticated GitHub API request for `lhotak/cmdiqo` returned 404 during the
study, and GitHub CLI was not authenticated. The research therefore inspected
the available local checkout at `H:\WORKING\cmdiqo`, not a verified current remote
default branch. The last commit touching its installer Dockerfile was reported
as `64149eb`, dated 2026-10-10. Local files may contain subsequent working changes.

Relevant Cmdiqo paths, which are external references rather than prerequisites
for this repository:

- `installer.c/Dockerfile`: Ubuntu 22.04 base; `base`, `linux`, `windows`, and
  combined `all` stages; MinGW-w64 GCC/G++, binutils/windres, Wine, and prebuilt
  vcpkg target packages.
- `agent.c/CMakePresets.json`: `windows-x64-mingw` sets the Windows target system,
  MinGW compilers, windres, and a Wine emulator.
- `build.sh`: invokes those presets, uses separate installed dependency roots,
  and isolates temporary Wine prefixes.
- `installer.c/vcpkg.json`: uses wxWidgets, not Qt. The agent is not the same kind
  of Qt GUI as Kinetiqo.

Reuse the architectural ideas: separate targets, immutable prebuilt dependencies,
isolated caches, and optional Windows-tool execution through Wine. Do not copy
the entire image, assume its compiler is suitable for current Qt packages, or add
vcpkg solely because Cmdiqo uses it. Kinetiqo does not currently have a vcpkg
manifest requiring that dependency manager.

### 3.2 Current Kinetiqo contracts

| Existing file | Verified behavior relevant to the change |
| --- | --- |
| [docker/Dockerfile](../docker/Dockerfile) | Ubuntu 24.04; Qt 6.12.1 Linux kits; Rust 1.100.1; amd64 also embeds Android SDK/NDK and four Android Qt kits |
| [docker/buildx-bake.hcl](../docker/buildx-bake.hcl) | Existing builder target publishes Linux amd64/arm64; its literal default tag differs from the current Dockerfile version labeling |
| [build.sh](../build.sh) | Linux/Android routing, default linux-x64, builder image pull/build/push, dry-run, version resolution, test/package options; no Windows cross-target |
| [build.ps1](../build.ps1) | Native MSVC environment discovery, Qt MSVC kit, cargo bridge, Ninja/VS generators, CTest, windeployqt, speech filtering, portable ZIP |
| [CMakeLists.txt](../CMakeLists.txt) | CMake 3.25 minimum, C++20, Qt 6.12 minimum; Widgets/Sql/Xml/Bluetooth/Network/TextToSpeech; bcrypt/winmm on Windows; RC language and Windows version/icon resources |
| [CMakeLists.txt](../CMakeLists.txt) bridge section | Expects a prebuilt native-path bridge and stages both an EXE and Windows antplus-bridge.bin |
| [rust-toolchain.toml](../rust-toolchain.toml) | Repository Rust pin, to remain authoritative |
| [antplus-bridge/Cargo.toml](../antplus-bridge/Cargo.toml) | rusb, Git-pinned antplus-rs, Tokio, serde_json |
| [antplus-bridge/Cargo.lock](../antplus-bridge/Cargo.lock) | Locked native libusb1-sys dependency, baseline 0.7.0 |
| [platforms.yaml](../platforms.yaml) | Product-platform booleans; win64 already exists |
| [build-app.yml](../.github/workflows/build-app.yml) | Native windows-2022 job builds/tests/packages through build.ps1 and owns the Windows release artifact |
| [build-and-publish.yml](../.github/workflows/build-and-publish.yml) | Builds/verifies/publishes the existing multi-architecture Linux/Android builder |

The current CMake link list does not directly list Qt Multimedia, but both Windows
bootstrap and deployment require it. Preserve qtmultimedia in the first iteration;
inspect the speech/backend dependency graph before proposing its removal.

### 3.3 Upstream observations

- Qt 6.12 documents Windows x64 MSVC and MinGW configurations. This does not
  certify this exact Linux-hosted clang-cl/prebuilt-Qt combination.
- Qt's host-path mechanism exists for running host moc/rcc and related tools
  while linking target Qt. Host and target versions should match.
- Qt 6.12 Bluetooth enables its Windows Runtime backend through a compile test
  involving WRL, Windows Bluetooth headers, and runtimeobject. A module DLL can
  exist while a platform has only a dummy backend.
- Qt 6.12 Speech includes SAPI for Windows and has explicit MinGW link settings.
  Its WinRT speech plugin is excluded for MinGW. Speech is not inherently
  MSVC-only, even though the proposed primary route preserves the MSVC kit.
- xwin provisions Microsoft CRT/SDK headers and libraries for a non-Windows
  compiler; cargo-xwin supports the Rust MSVC target with LLVM tools.
- bcrypt, winmm, kernel32, and Win32 FFI do not inherently require the Microsoft
  compiler executable. Correct target import libraries and ABI are required.
- Wine can potentially run windeployqt or selected tests. It cannot establish
  genuine Windows BLE/USB/speech behavior and may not support every required tool.

Do not repeat these incorrect assumptions: Ninja substitutes for a compiler;
Windows system libraries have no cross-linkable equivalents; rusb requires MSVC;
all speech backends require MSVC; an EXE cannot be packaged from Linux; or mock
speech exclusion should be disabled for cross-compilation.

## 4. Architecture and trust boundaries

Keep three independently verifiable products:

1. **Builder image:** Linux tools, read-only toolchain/sysroot, Linux Qt host tools,
   Windows Qt target kit/plugins, pinned Rust/cargo-xwin, dependency acquisition
   tools, and image probe scripts. No application source or secrets are required
   in the distributed image.
2. **Build outputs:** Windows GUI/bridge/test binaries, runtime package, reports,
   and archives produced from a mounted checkout in isolated writable storage.
3. **Windows validation:** separate test execution and manual hardware checks.
   It consumes exported cross-build artifacts; it must not rebuild them natively
   and then mistake that result for validation of the cross-build.

The MSVC sysroot, target Qt, host Qt, and Rust C/C++ dependencies must be aligned.
Use the **same sysroot identity for CMake and cargo-xwin**. Do not allow cargo-xwin
to fetch a different unrecorded SDK during application builds.

The Rust sidecar communicates out-of-process. It is not linked into the Qt C++
binary, so matching their C++ ABIs is not intrinsically required. Choosing MSVC
for both simplifies this plan; it is not an argument that a future MinGW GUI
could never use an MSVC-built sidecar.

## 5. Licensing gate: mandatory before publishing

Technical acquisition and legal permission are different questions. xwin's open
source license does not grant redistribution rights for Microsoft's payloads.
Qt binary/plugin and third-party runtime redistribution also has conditions.

### Required implementation behavior

1. Inventory licenses for Qt host tools, target Qt, plugins, Microsoft headers,
   import/static libraries, redistributable runtime DLLs, LLVM, Rust, Wine, and
   bundled third-party multimedia/network libraries.
2. Record artifact provenance, Microsoft SDK/CRT versions, license URLs/text
   identifiers, acquisition method, and permitted distribution scope in the lock
   metadata and generated image inventory.
3. Require explicit license-consent configuration for acquisition steps that
   require it. Never silently add acceptance flags on behalf of an uninformed
   user; explain CI's consent prerequisites.
4. **Default image build/load is local; default push is denied for a fully
   provisioned sysroot image until distribution is approved.** A private registry
   is not automatically exempt from license conditions either.
5. Publication approval must identify the destination and policy. A script flag
   or environment variable records an operator decision; it is not legal proof.
6. Never put Microsoft debug CRT binaries in public runtime packages. Do not copy
   headers, SDK import libraries, or the whole sysroot into the app ZIP.

### If image redistribution is not approved

Retain the same toolchain design, but offer a redistributable tools-only image
that provisions licensed dependencies into a user-owned volume on first run,
after explicit acceptance. The volume is outside the public image and CI cache
exports. Revalidate whether target Qt may be embedded independently.

This fallback is not the same as a fully self-contained offline image. Label it
accurately. If neither image nor volume provisioning is permitted, retain the
native Windows path; do not bypass license requirements.

## 6. Proposed repository files and ownership

All paths in this section not already linked above are **proposed new paths**.
Create only after the relevant gate passes. Keep names consistent across scripts,
tests, help, image metadata, and CI; do not introduce a second spelling per layer.

| Path | Responsibility |
| --- | --- |
| docker/Dockerfile.windows-cross | Independent Ubuntu/LLVM/xwin/Qt/Rust multi-stage image recipe |
| docker/windows-builder.lock.json | Schema, independent image revision, tool/artifact pins, provenance, sysroot selection, distribution policy |
| docker/windows-python-requirements.lock | Resolved bootstrap Python distributions and hashes |
| docker/verify-windows-builder.sh | Image identity, toolchain, resource, Qt host/target, Rust/native dependency probes |
| docker/windows-toolchain-probe/ | Tiny C++20/Qt/resource probe sources; not application sources |
| cmake/toolchains/windows-x64-clang-cl.cmake | CMake target/system/compiler/find-root contract |
| scripts/windows-cross-env.sh | Single environment/sysroot mapping consumed by CMake driver, cargo, probes, packaging |
| scripts/build-windows-cross.sh | In-container application and bridge build driver |
| scripts/package-windows-cross.py | Deterministic staging, runtime closure, plugin selection, ZIP and manifest generation |
| scripts/verify-windows-package.py | PE architecture/import/runtime/plugin checks, artifact metadata verification |
| scripts/test-windows-cross.ps1 | Execute exported tests and package checks on Windows; no compiler required |
| tests/test_windows_cross_build.py | Host-side orchestration, package fixtures, metadata, option and safety tests |
| .github/workflows/build-windows-cross.yml | Initially manual/opt-in image build, Linux cross-build, Windows artifact test jobs |

Modify existing files only as needed:

- `build.sh`: add explicit Windows image/build targets and option validation.
- `docker/buildx-bake.hcl`: add an independent amd64 target, tags and cache scope;
  do not alter the existing default builder group or multiarch output.
- `CMakeLists.txt`: configurable bridge source, optional test export metadata,
  cross-aware test environment handling. Preserve native defaults.
- `.dockerignore` and `.gitattributes`: exclude secrets/artifacts and enforce LF
  for new shell scripts. Do not normalize the whole repository in this change.
- Build documentation, current concept status, and workflow path filters.
- Existing CLI tests if shared options change; do not replace native CLI tests.

Do not add a `win64-cross` entry to `platforms.yaml` in the initial phase. The
current parser rejects unknown keys, and cross-compilation is a build method for
the existing Windows product, not a new product platform. Keep opt-in selection
in the new workflow. Design any later product-matrix extension explicitly.

## 7. Dependency pinning and image identity

### 7.1 Known baseline versus versions still to select

| Item | Baseline/selection rule |
| --- | --- |
| Ubuntu | 24.04, pin amd64 base image digest at implementation time |
| Rust | Read exact channel/profile from rust-toolchain.toml, baseline 1.100.1 minimal |
| Qt target and host | 6.12.1 for both, target win64_msvc2022_64, host linux_gcc_64 |
| Qt target modules | qtconnectivity, qtspeech, qtmultimedia plus base |
| aqtinstall | Existing Git commit beginning 4c759852; obtain the complete current repository pin, not a truncated identifier |
| CMake | At least repository minimum 3.25 and Qt's actual requirement; select and lock one tested release |
| LLVM | Select and lock one stable release providing clang-cl, lld-link, llvm-lib, llvm-rc, llvm-readobj, and llvm-objdump |
| xwin/cargo-xwin | Select mutually compatible fixed versions after the initial sysroot/Rust probe |
| SDK/CRT | Select supported x64 versions compatible with Qt's MSVC 2022 kit; record resolved versions and payload identities |
| Python | Ubuntu's compatible Python 3; record exact installed version; use a venv for aqt/Pillow/PE tooling |
| Ninja/Wine | Lock tested versions/package sources; Wine is isolated to the optional tooling/test stage where possible |

No exact LLVM/xwin/SDK combination was built during research. The implementing
agent must resolve those pins by running the gates, not invent compatibility.
Use the newest stable mutually compatible combination available from reviewed
sources at implementation time, then freeze it before integrating application
builds. If a probe fails, diagnose and test one version change at a time; save
the failure and rationale. No production `latest` dependency resolution.

### 7.2 Lock/receipt schema requirements

Record schema version, image revision (start at `1.0.0`), base digest, package
sources/versions, downloaded URLs and SHA-256 values, source commits, tool output
versions, Qt package/module versions, SDK/CRT manifests, Rust pin/target,
distribution policy, and probe schema version. Generate a resolved receipt in
the image; compare its pinned portion with the checked-in lock.

Use one source of truth per version. Validate that the Rust/Qt requirements in
the repository and lock agree; fail with an instruction to update the lock rather
than downloading different tools at runtime. Do not change the existing
`version_builder.txt` merely to version this independent image.

Suggested image identity:

- Repository: `kinetiqo/trainer-windows-cross-builder` (subject to approved
  registry/destination; do not create or publish it without authorization).
- Tag pattern: `ubuntu24.04-qt6.12.1-xwin-v1.0.0`.
- Application builds consume a digest wherever possible; `latest` is not a
  release input and is not required for the initial image.
- Labels: source revision, lock digest, target/host triple, toolchain family,
  license-policy identifier, and verification schema/result.

Keep registry credentials out of build arguments, image layers, labels, and
reports. BuildKit secret mounts may be used for authorized private downloads.

## 8. Image construction and footprint

### 8.1 Stages

1. **base-tools:** minimal Ubuntu amd64, certificates, Git, curl/archive tools,
   Python/venv, CMake, Ninja, LLVM, and necessary shared libraries.
2. **acquire:** acquire and verify Qt kits, xwin sysroot, pinned Rust/tooling,
   Python wheels, and optional Cargo dependency seeds. Compile temporary tools
   here rather than retaining their source/build directories in the final image.
3. **verify:** run image probes against the exact paths to be exported. A failed
   probe prevents tagging the image as a verified builder.
4. **builder:** copy only required tools/libraries, target plugins, inventories,
   and helper scripts into stable locations. No Android SDK/NDK/JDK/AppImage tools.
5. **builder-wine:** optional derived stage with pinned Wine and minimal display
   support if required. Use only if deployment or selected tests require Wine.

If Wine is necessary for the chosen deployment method, make that verified stage
the documented full builder and report its footprint separately. Do not present
a smaller tools-only stage as capable of packaging when it is not.

Suggested stable paths:

- `/opt/llvm` and `/opt/cmake`: pinned host tool distributions when not distro
  packages; ensure actual locations match wrappers and lock metadata.
- `/opt/windows-sysroot`: xwin-produced CRT/SDK layout, read-only at runtime.
- `/opt/qt-host`: exact-version Linux host Qt or symlink to its versioned root.
- `/opt/qt-target`: exact-version Windows MSVC Qt root.
- `/opt/rustup` and `/opt/cargo-tools`: installed Rust toolchains and cargo-xwin;
  separate these immutable tools from writable Cargo caches.
- `/opt/windows-cross`: environment mapping, probe sources, inventory, receipts.
- `/usr/local/bin/verify-windows-builder`: verified image entry-point helper.

Do not set the image entrypoint to a build command that prevents arbitrary
diagnostic shell commands. Use an ordinary working directory/default shell and
invoke the in-container driver explicitly.

### 8.2 Build context and caches

- Audit `.dockerignore` before the first image build. Exclude `.git`, secrets,
  existing build/target/dist/package directories, private configs, and tool
  caches; explicitly include the lock, probe, and helper files the recipe copies.
- Never copy the whole repository merely to seed one dependency.
- Resolve Git package pins through verified source artifacts or recorded commits.
  Pin transitive Python dependencies; a Git-pinned aqtinstall alone is not a
  complete environment lock.
- Use BuildKit download/compiler caches but do not export licensed payloads to
  public cache backends without permission. `mode=max` can export intermediate
  layers; a final image free of SDK files does not make those exports safe.
- Application source and its build outputs belong in runtime mounts, not the
  published image. Optional Cargo dependency seeds must match Cargo.lock and
  avoid embedding the application checkout or credentials.
- Separate Linux-host libraries/tool dependencies from Windows-target dependencies
  so find_package/pkg-config cannot accidentally satisfy a target from the host.

### 8.3 Measure, then optimize

Record final uncompressed bytes, compressed registry bytes if published, build
time, rebuild time, temporary peak disk usage, and breakdown by Qt host/target,
LLVM, sysroot, Rust, Wine, and caches. No actual measurements were available in
the study, so do not claim a fixed image size or performance improvement.

Safe first optimizations: omit Android, use Release-only target Qt artifacts
where supported, remove acquisition archives in nonexported stages, drop unused
language/tools/docs/examples after proving they are not needed, and avoid
duplicate package caches. Do not strip Qt DLLs/plugins, remove import libraries,
or prune SDK headers blindly. Validate the final image, not just the acquire stage.

## 9. CMake toolchain implementation contract

### 9.1 Target/compiler identity

The toolchain file sets Windows as the target system, AMD64/x86_64 as appropriate,
clang-cl as the C/C++ compiler, lld-link as linker, llvm-lib as archiver, and a
verified resource compiler/wrapper. Use Ninja. Ensure the actual compiler target
is `x86_64-pc-windows-msvc`; CMake's WIN32 is true, UNIX false, and
CMAKE_CROSSCOMPILING true. Validate the inferred pointer size is 8; do not fake it
by pre-setting compiler detection variables.

Use C++20, exception handling and runtime flags compatible with the target Qt
release, initially the release DLL CRT (`/MD`). Express runtime selection through
CMake's MSVC runtime abstraction when applicable and test its generated flags.
Do not globally force a static CRT or inject guessed `_MSC_VER` definitions.

### 9.2 Sysroot mapping

Generate mapping from the resolved xwin layout, including CRT headers/libraries,
Windows SDK shared/ucrt/um headers and x64 library directories. Preserve xwin's
case-correction behavior or use a tested VFS overlay; Linux path casing differs
from Windows. Test a resource that includes Windows headers as well as a C++
translation unit. Linker and RC include paths must be correct independently.

One wrapper/environment script owns those mappings. Do not duplicate handwritten
SDK version paths across Dockerfile, CMake, cargo config, and tests. Put stable
mapping metadata in the image and verify all consumers select it.

CMake try_compile must compile and link a Windows executable. If a dependency
needs try_run, provide only documented, verified results or a narrowly scoped
Wine runner. Do not globally disable executable linking or mark every configure
test successful merely to pass configuration.

### 9.3 Host-versus-target search

- CMake executable and build-time Python are Linux programs.
- Qt target CMake package paths resolve only to `/opt/qt-target`.
- Set `QT_HOST_PATH` to `/opt/qt-host`, use `QT_FORCE_FIND_TOOLS` where required by
  the inspected Qt package configuration, and verify exact host-tool version.
- Set find-root modes so target libraries/includes/packages do not resolve from
  host `/usr/lib`; programs remain host-resolved except explicitly invoked PE
  tooling through Wine.
- Inspect Qt imported executable targets. Native Windows Qt packages may contain
  assumptions about their own Windows moc/rcc/tools paths. Override through
  supported mechanisms first, and prove verbose build commands run Linux tools.
- If package adaptation is unavoidable, make it a small deterministic,
  version-checked transformation with before/after hashes and a regression test.
  Do not silently rewrite all Qt CMake files or patch binary ABI metadata.
- Do not search the Linux host OpenSSL/libusb/pkg-config roots for target inputs.
  The current Windows application uses bcrypt rather than its Linux OpenSSL
  branch; preserve that behavior.

### 9.4 Resources and known integration gate

Generate icon/version resources using existing metadata logic. Use the existing
ICO when valid, or generate it with Linux Python/Pillow in the writable build
area without requiring a source-tree mutation. If CMake currently mandates the
source ICO location, add a cache override preserving that native default.

Probe llvm-rc/llvm-cvtres and lld integration as required by the chosen LLVM
distribution. Check embedded version and icon resources on Windows. Do not assume
that compiling the C++ files proves RC support or GUI subsystem correctness.

The prebuilt Qt MSVC kit with Linux clang-cl is an **unproven gate**. If it cannot
be made to configure/link through documented toolchain mechanisms or small
auditable packaging adaptations, stop application integration and execute the
fallback decision in section 19. Do not switch to a Visual Studio generator on
Linux or claim the existing native ABI guarantees every CMake package works.

## 10. Rust bridge cross-build and CMake staging

1. Install the exact repository-pinned Rust toolchain for the Linux host, minimal
   profile, plus the Windows MSVC standard-library target. Never change the
   developer's global Rust defaults or depend on a host rustup installation.
2. Execute cargo-xwin with explicit target `x86_64-pc-windows-msvc`, Release,
   `--locked`, and the repository bridge manifest.
3. Route cargo-xwin to the already provisioned/pinned sysroot. Inspect the chosen
   version's actual supported options/environment; write a test proving it does
   not acquire a second sysroot or use an unrecorded linker.
4. Direct Cargo target output to isolated cross-build storage. Resolve the EXE
   under the explicit target/profile path, not `target/release` by assumption.
5. Verify native libusb compilation for Windows with LLVM/SDK settings. Inspect
   build-script logs and target imports. If the crate's bundled source path is
   insufficient, provision a pinned target libusb or make a minimal documented
   dependency-feature change; never pass a Linux libusb archive to the linker.
6. Compile bridge tests with the target (`--no-run` semantics) and save a machine
   readable inventory of exact executable paths. Host Rust tests do not substitute
   for Windows-target tests.
7. Leave self-test execution to Wine opt-in and mandatory Windows validation.
   Preserve Windows libusb0 dynamic-loading behavior and driver compatibility.

### CMake bridge source override

Introduce `KINETIQO_ANTPLUS_BRIDGE_EXECUTABLE` as a cache FILEPATH. When unset,
preserve the current native path selection for Windows/Linux. When set, validate
existence and use it for every bridge copy/dependency rule. Cross-build tooling
passes the absolute Windows-target EXE path; never copies it into the source
tree's native `target/release` directory to satisfy the old assumption.

Keep both current Windows staging names as required by existing code, including
the packaged `antplus-bridge.bin`. Inspect actual sidecar discovery in
`src/sensormanager.cpp` before modifying names. Test native Ninja, native
multi-config, Linux, and cross builds; Android remains sidecar-free.

## 11. Runtime paths, mounted source, and cleanup

### 11.1 Container paths

Use fixed container paths to make CMake/Ninja outputs reusable regardless of host
checkout spelling:

- `/workspace`: source checkout; prefer read-only bind mount.
- `/build`: writable target/config-specific CMake and Cargo outputs.
- `/output`: host-visible exported runtime packages, tests, logs, manifests.
- `/cache/cargo`: writable Cargo registry/Git cache, separate from immutable tools.
- `/cache/compiler`: optional ABI/toolchain-keyed compiler cache.
- `/tmp`: per-run staging and optional Wine prefixes.

Map existing configurable build directory handling to `/build`, rather than
embedding a Windows host path in a Linux CMake command. Build scripts must support
spaces and non-ASCII host paths through arrays/proper quoting, not eval or joined
shell strings.

Build version resolution must not require writing to the read-only checkout.
Use the existing update_version print operation and pass the result to CMake.
Store icon generation, generated cargo config, probe files, and package staging
under writable paths. If a third-party tool insists on writing source files,
use an explicit scratch copy for that tool rather than silently making the whole
checkout writable.

### 11.2 Host behavior

- Linux: run as caller UID/GID where practical and keep exports writable by the
  caller; set writable HOME/TMP for tools that need them.
- Windows Docker Desktop: use Linux containers; WSL2 Bash is the documented
  initial host shell. No host MSVC, Qt, Rust, or Python is required when the
  Docker-side version resolver is used. Docker installation itself is out of scope.
- Windows/network checkout: prefer Docker named volumes or WSL-local build/cache
  directories for executables and intermediates. Bind-mounting mapped H: paths
  depends on Docker/WSL visibility and file-sharing configuration; do not promise
  that every mapped drive is accessible from the daemon.
- Git Bash path conversion is a separate tested convenience; do not advertise it
  until volume arguments and MSYS conversion have explicit regression coverage.

### 11.3 Invalidation and deletion

Build identity includes image digest/lock identity, compiler/sysroot/Qt/Rust
versions, source root mapping, target triple, config, generator, and package
schema. Refuse incompatible CMake cache reuse or choose a fresh namespaced build
directory. A native Windows cache can never be reused as a Linux cross cache.

`--clean` deletes only the selected cross-build outputs/staging and corresponding
cross artifact directory. It must not delete native build/package paths, shared
tool images, Cargo downloads, or unrelated Docker volumes. Validate canonical
owned paths before recursion; reject empty/root/workspace-root destinations.
Use per-build locks to prevent concurrent writers to the same build/staging path.

## 12. Public CLI and compatibility decisions

### 12.1 New explicit targets

Add to `build.sh`:

- `windows-builder`: build/load the new Linux/amd64 Windows-target image; support
  `--push` only after license/distribution policy checks.
- `windows-x64-cross`: compile the Windows GUI/bridge/tests and, unless skipped,
  package through that image.

Do not alias native `build.ps1 windows-x64` to a container operation. Do not add
the new targets to `app`/`all` during the experimental stage; existing composite
target meanings remain unchanged.

### 12.2 Image selection

Use a distinct `KINETIQO_WINDOWS_BUILDER_IMAGE` override and independent default
image identity derived from the Windows lock. Explicit `--image` can override a
single image family. Reject ambiguous combinations of Windows and existing
Linux/Android targets with a single `--image`/`--tag` override rather than routing
one image to incompatible targets.

Validate the image's target/toolchain labels before building. Never fall back to
the existing Linux/Android image, a different Windows ABI, or an unverified
`latest` tag if the selected image is unavailable. Reuse pull/auth retry helpers
only after checking their existing fallback semantics against this restriction.

### 12.3 Option behavior

| Option | Windows cross-target contract |
| --- | --- |
| --config | Initially Release only; reject other values with the limitation stated |
| --jobs | Positive integer; bound both CMake/Cargo parallelism appropriately |
| --version | Use existing version parser/semantics, resolve once, pass to all outputs |
| --build-dir | One desktop target only; isolated cross path mounted at /build |
| --clean | Only selected cross outputs, subject to safe-path validation |
| --skip-package | Compile/report only; no runtime directory or distributable ZIP claim |
| --skip-tests | Skip optional execution and test-only compilation as documented; never skip PE/runtime integrity validation of produced packages |
| --windows-tests compile | New target-scoped default: compile/export Windows tests, do not claim execution |
| --windows-tests wine | Compile/export and execute the supported Wine test subset; require verified Wine-capable image |
| --no-pull | No registry pull; fail clearly if compatible local image is absent |
| --no-cache | Image-build cache behavior, not arbitrary deletion of dependency volumes |
| --no-verify | May skip optional expensive post-build probes for local experiments; cannot grant verified/publishable status or bypass metadata/integrity/license gates |
| --dry-run | Validate/print the plan without Docker calls, downloads, writes, version mutation, or secret output |
| --push | windows-builder only, approved destination/policy required; never implied by an application build |
| --platform | Container execution platform remains linux/amd64; reject linux-arm64 for these targets |
| --abi / --aab / --version-code | Android-only; reject incompatible explicit combinations |

Reject explicit `--skip-tests` together with `--windows-tests wine` as contradictory.
Host orchestration/unit tests and package integrity checks are distinct from
executing target tests; report each stage accurately. An unexecuted Windows suite
is recorded as `compiled-not-run`, not passed.

Suggested future command examples belong in the implemented help only after the
targets exist. This concept deliberately does not supply commands pretending the
new targets work today.

## 13. Application build sequence

The in-container driver follows this ordered state machine:

1. Validate arguments, writable owned directories, image/toolchain identity,
   architecture, and repository Rust/Qt requirements. Acquire a build lock.
2. Initialize the single cross environment and isolated caches; record versions.
3. Resolve application version once using the existing Python helper in print
   mode; explicit CI version wins. Never independently timestamp GUI and bridge
   packaging runs. Validate Windows resource metadata accepts the resolved value.
4. Generate/validate the Windows icon in writable storage if needed.
5. Cross-build the actual bridge and optionally its tests; verify output is PE x64.
6. Configure a fresh/compatible CMake cache with the Windows toolchain, target Qt,
   host Qt, Release, GUI version, explicit bridge path, and BUILD_TESTING policy.
7. Build GUI and required C++ test targets; preserve verbose logs on failures.
8. Export an inventory of Windows tests and optional Wine execution results.
9. Unless `--skip-package`, stage runtime dependencies/plugins and GUI/sidecar,
   validate the package, then atomically replace the selected final artifact path.
10. Export reports, checksums, test bundle, and archive as applicable; state which
    checks ran and which require Windows. Always propagate failures.

The driver must not run Windows binaries directly as Linux programs or rely on
binfmt registration, privileged containers, daemon socket mounts inside the
builder, or a host Visual Studio installation.

## 14. Packaging design and dependency closure

### 14.1 Choose a deployment strategy with explicit evidence

Preferred first experiment: run the target kit's `windeployqt.exe` under an
isolated Wine prefix against the cross-built application in a temporary stage.
It understands the Qt distribution better than a guessed hand-maintained DLL
list. Validate path translation with winepath/known drive mapping, exact options
for the pinned Qt release, absence of GUI prompts, and output completeness.

The current native script's options are a reference, not a complete specification
for Wine. In particular, compiler-runtime discovery may expect an installed
Windows toolchain. Do not let windeployqt choose unpinned Wine/system runtime
files or claim that sysroot import libraries are redistributable runtime DLLs.

If windeployqt cannot run reliably, use the Python packager with a locked explicit
plugin manifest and recursive PE import resolution. Preserve the same output
validation regardless of how files were staged. A temporary hybrid deployment
method is acceptable if each copied file has provenance and tests.

### 14.2 Runtime closure rules

- GUI executable is `kinetiqo-trainer.exe`; package bridge as the currently
  expected `antplus-bridge.bin`. Track the PE imports of both independently.
- Stage required Qt release DLLs and transitive target DLLs from approved target
  roots only. Reject ELF binaries, x86/ARM binaries, and accidental Debug DLLs.
- Include `platforms/qwindows.dll`, SQLite driver, and production speech plugins.
  Preserve plugin categories/directories expected by Qt. Determine additional
  image/graphics/TLS/multimedia plugins from actual usage and deployment output.
- Include the matching SAPI and/or WinRT speech backend; exclude all mock speech
  plugins. Assert presence and provenance, not only a filename pattern.
- Retain Qt Multimedia dependencies required by the kit's selected speech/audio
  backends; inspect optional FFmpeg and other third-party runtime imports and
  their licenses. Do not assume every DLL is discoverable solely from the EXE.
- Inspect Qt Network's TLS backend/plugin configuration and verify the HTTPS
  capabilities needed by existing integrations. Resolve target OpenSSL DLLs only
  if actually required; never use the Linux OpenSSL package as a Windows runtime.
- Resolve CRT runtime DLLs from approved redistributable payloads or a separately
  documented supported OS/runtime prerequisite. Prefer parity with the current
  portable native package; do not quietly require Visual Studio to be installed.
- Treat API-set DLL names and OS-provided libraries using a reviewed Windows
  baseline allowlist, not a rule declaring every unresolved import a system DLL.
- Resolve imports and delay imports case-insensitively while preserving packaged
  filenames. Detect case-colliding files and duplicate dependency candidates.
- Account for runtime-loaded Qt plugins and the dynamically loaded libusb0 path;
  static PE import recursion alone does not capture those. Do not bundle third
  party USB drivers or DLLs without a proven requirement and distribution rights.

Keep the native package's conservative exclusions only when validated for this
Qt distribution. Do not automatically delete JPEG/ICO/SVG/SQL plugins merely
because a historical native script deleted a similarly named file.

### 14.3 Package metadata and exports

Experimental outputs must not overwrite official native Windows artifacts:

- Runtime directory: `dist/windows-cross/<version>/runtime/`.
- ZIP: `dist/windows-cross/kinetiqo-trainer-windows-x64-cross-<version>.zip`.
- Test bundle: `dist/windows-cross/<version>/tests/`, separate from runtime ZIP.
- Reports: `dist/windows-cross/<version>/reports/` with build, probe, dependency,
  package-validation, and test-execution summaries.

The test bundle includes test EXEs, target Rust test binaries/inventory, CTest
logical test names, expected environment settings, and runtime dependencies needed
by tests. Source/configuration fixtures must be exported if any test needs them.
It must be executable on a Windows machine with no compiler or Qt SDK installed.

Record source revision and dirty state, resolved app version, image digest/lock
identity, compiler/SDK/Qt/Rust versions, target triple, configuration, file hashes,
dependency provenance, optional Wine version/results, and native-test status.
Do not call an unsigned dirty build a verified release.

Use sorted ZIP entries and stable path separators; omit absolute host paths,
source caches, credentials, logs with secrets, and test EXEs from the runtime ZIP.
Normalize timestamps only under a documented reproducibility policy, then test
metadata/version parity. Generate SHA-256 sums after final staging/archive creation.
Stage atomically so a failed run cannot leave an old ZIP labeled as new success.

## 15. Testing layers and exported test contract

### 15.1 Host tests

Unit-test CLI routing, lock validation, path safety, image-family rejection,
dry-run/no-pull behavior, Cargo/CMake argument construction, and packaging with
small PE metadata fixtures. Mock network/Docker/install commands; normal unit
tests must not download SDKs or require privileged Docker access.

Use fixture cases for missing plugin, mock speech plugin, Debug DLL, wrong PE
architecture, dependency cycle, delay import, API-set import, ambiguous basename,
case collision, stale metadata, path traversal, and partial stage cleanup.

### 15.2 Image probes

Verifier must check real execution, not just file presence:

1. Linux architecture and all pinned executable versions/lock identities.
2. clang-cl C++20 compile/link, MSVC CRT selection, x64 Windows PE output.
3. RC compilation/link, Windows headers with case-sensitive paths, icon/version
   resource retention, and GUI subsystem selection.
4. Qt Widgets probe invoking Linux moc and rcc; target imports are Windows Qt.
5. Required target package/plugin discovery including production speech and
   Bluetooth backend provenance; no host library leakage.
6. Rust MSVC build with a tiny C dependency to prove clang-cl/sysroot handoff;
   then the real bridge during the application gate.
7. Chosen deployment route in a fresh temporary prefix/directory.
8. Final-image probe after pruning and copying from acquisition stages.

Record full commands with sensitive values redacted. Keep successful probe
identity in image metadata, but never trust a writable receipt over actual tools.

### 15.3 Cross-compiled tests

Keep BUILD_TESTING enabled unless explicitly skipped. Existing CMake registers
13 named Windows C++ tests: fit-importer, workoutengine-distance,
workout-cadence-import, workout-coaching, voicecoach, speechservice, rr-recording,
antplus-protocol, ftms-control, garmin-secret-store, garmin-integration,
strava-integration, and tv-navigation. Re-enumerate from actual CTest metadata at
implementation time; do not permanently rely on a count.

The Python android-tts-manifest test is a host-interpreter test if registered;
do not try to launch Linux Python from an exported Windows CTest file. Run its
host-side form separately or export a Windows-compatible command deliberately.

Current Windows CTest environment modifications refer to the selected Qt kit's
build-host paths. Those Linux paths cannot be reused verbatim on Windows, nor
are Windows PATH list semantics automatically correct under Linux CTest/Wine.
Keep native behavior unchanged and create an explicit cross-test export/runner
mapping with relative executable paths and logical settings.

Do not copy raw Linux-generated CTestTestfile.cmake to Windows and expect it to
work. The exported runner must enumerate tests from machine-readable generated
metadata, validate relative paths inside its bundle, and supply local runtime
PATH/plugin settings. Preserve the offscreen setting for tv-navigation and all
other per-test requirements. Version the test metadata schema.

### 15.4 Optional Wine execution

Wine execution is opt-in. Use a fresh per-run WINEPREFIX in writable temporary
storage; no root initialization, hidden prompts, shared user prefix, or indefinite
hangs. Apply timeouts and terminate Wine processes on cleanup. Provide Xvfb only
if the selected tests require it.

Classify tests individually: portable deterministic logic may run in Wine;
Windows crypto, Qt platform, speech, and device-dependent cases can differ.
Document exclusions with reasons. A failed enabled Wine test fails that mode;
an unsupported test is explicitly skipped, not reported passed.

### 15.5 Mandatory Windows execution and hardware checks

The Windows job downloads the cross-built package/test bundle and verifies its
hashes. It runs C++ tests, exported Rust tests, and bridge self-test with bounded
timeouts; collects stdout/stderr and JUnit/CTest-compatible results. It must not
invoke build.ps1 to rebuild the application.

Sanitize Qt/plugin/SDK-related environment variables and set PATH from an
explicit minimal Windows baseline plus the staged runtime. Hosted Windows runners
contain developer runtimes and are not sufficient for portable-package proof:
use a clean supported Windows VM for independent runtime-prerequisite validation.

Manual release gates on real Windows hardware:

- BLE scan, trainer/sensor connection, telemetry, trainer control, reconnect.
- ANT+ adapter enumeration, supported installed driver combinations, telemetry,
  disconnect/reconnect, and sidecar failure diagnostics.
- Real SAPI/WinRT speech, installed voice selection/fallback, audio output, and
  coexistence with the app's normal workout behavior.
- SQLite persistence and data reuse, XML/workout import, resource/icon/fonts,
  HTTPS integration smoke checks without using real tokens in logs.
- Launch from an extracted ZIP with no Qt/compiler/Rust installation; no extra
  console window; no dependency on a Wine-specific artifact or developer PATH.

Record OS version, adapter/driver identities, selected Qt backends, toolchain
identity, test results, and remaining limitations without personal data/secrets.

## 16. CI build, publication, and release rollout

### Phase A: isolated workflow

Create `build-windows-cross.yml` with manual dispatch initially. Jobs:

1. **preflight:** JSON/lock checks, shell syntax, host unit tests, documentation
   gate, dry-run contract; no SDK download for ordinary source-only tests.
2. **image-build:** Ubuntu amd64 runner builds/loads image under approved licensing
   policy, runs verifier, records inventory, optionally publishes to an approved
   destination. Restricted payload/cache jobs require trusted events/runners.
3. **cross-build:** uses a verified digest, builds/tests-compiles/packages source
   at the same commit, uploads separate experimental artifacts/reports.
4. **windows-validate:** consumes those exact artifacts on Windows and executes
   the exported tests and package smoke checks without compiling them.
5. **summary:** always reports image identity, compile/package status, target
   test execution status, Wine coverage, Windows validation, and manual gate status.

A locally loaded image does not carry across independent CI jobs. Use an approved
registry digest, combine image/application build on the same runner, or export
an image artifact only when its licensing/storage policy permits that transfer.

Do not expose publish credentials to untrusted PR code. Avoid pull_request_target
patterns that execute a fork's build scripts with secrets. Artifact hashes and
provenance checks are required at the Linux-to-Windows boundary.

### Phase B: opt-in PR checks

After the first successful full Windows validation, add path-filtered opt-in or
trusted PR checks for CMake/toolchain/image/package changes. Include new scripts,
lock files, Rust metadata, resources, packaging, and workflow files in filters.
Do not forget the current build-app preflight/path list knows only existing
specific helper scripts.

Keep cache namespaces distinct from native Windows, Linux, and Android caches.
Key compiled caches by image/lock, target, configuration, Cargo.lock, compiler and
SDK identities. Never restore incompatible native target artifacts into a cross
build simply because their source dependency lock matches.

### Phase C: release consideration

Only after clean Windows/hardware gates and repeated successful builds:

- Compare file/version metadata, runtime dependencies, tests, startup behavior,
  features, build time, image cost, and operational maintenance against native.
- Decide explicitly whether cross-build becomes the producer and Windows becomes
  validation-only, or remains a developer/backup path.
- Keep native build.ps1 working and available for debugging/recovery.
- If promoted, preserve the official Windows artifact filename and CI artifact
  identity through one controlled mapping step. Do not upload both native and
  cross ZIPs under matching release globs and accidentally ship duplicates.
- Update existing release needs, artifact download, checksums, summaries, and
  platform selection together. The current native windows-x64 job remains the
  authority until that deliberate change.

## 17. Execution milestones with stop/go criteria

| Milestone | Work and evidence | Gate |
| --- | --- | --- |
| M0: baseline/legal | Inspect current repository, inventory licenses, select tool candidates, establish publication policy | No public licensed-image/cache push without approval |
| M1: raw toolchain | Provision LLVM/xwin, C++20/CRT/resource compile-link, x64 PE inspection | All probes pass; versions frozen in lock |
| M2: Qt compatibility | Matching Linux host tools + Windows Qt, moc/rcc/Widgets/resource probe | No host leakage or reliance on Windows compiler; target ABI/config works |
| M3: native Rust deps | Real bridge cargo-xwin build/test compilation, libusb target linkage | Windows x64 bridge and tests export correctly |
| M4: real application | CMake source overrides, full GUI/test compilation, metadata and staging | Real app links with required Qt modules; no feature removal |
| M5: deployment | Wine windeployqt or deterministic packager, PE closure, plugin/runtime checks | Validated package/test bundle with hashes/provenance |
| M6: Windows validation | Test binaries, bridge self-test, clean VM, hardware checks | Proven operational parity or explicitly retained experimental status |
| M7: integration | CLI, bake, CI, docs, regression coverage, footprint report | Default paths unchanged; opt-in workflow dependable |
| M8: optional promotion | Maintainer decision based on recorded evidence | Explicit release wiring change, never automatic |

Implement M1/M2 as the smallest disposable experiment before spending time on
full CLI/workflow integration. Keep useful probe scripts and failure reports, but
do not publish a half-working image as a verified builder. No dates or effort
estimates are guaranteed; Qt package/toolchain adaptation is the main uncertainty.

## 18. Risk register and deterministic responses

| Risk | Detection | Required response |
| --- | --- | --- |
| SDK/CRT redistribution not permitted/unclear | License inventory/review | Local/user-volume provisioning or native fallback; no public export |
| Prebuilt Qt assumes native Windows tools | M2 verbose configure/build | Supported host-tool override, bounded tested adaptation, else section 19 |
| Qt backend DLL exists but BLE is dummy | Target package provenance/config and Windows hardware test | Reject feature-complete claim; obtain functional kit or stop |
| Target libusb picks Linux libraries | Native crate logs and PE/static-input inspection | Isolate target roots; fix target dependency configuration |
| cargo-xwin fetches other SDK | Offline/provisioned build and receipt comparison | Explicit shared sysroot configuration; fail on mismatch |
| RC compiler/header case mismatch | Header/resource probe | Correct xwin mapping/wrapper; do not drop app resources |
| windeployqt under Wine fails | Fresh-prefix deployment probe | Deterministic manifest/PE packager, retain validation |
| Missing dynamically loaded plugins/TLS/USB backend | Manifest checks plus Windows tests | Explicit runtime entries with provenance; no blind DLL copy |
| Runtime DLL works only on developer machine | Clean VM launch | Correct redistributable closure or document approved prerequisite |
| Wine success masks Windows failure | Mandatory Windows job/hardware record | Windows result governs support/promotion |
| Image footprint/rebuild cost too high | Measured layer/disk/time report | Prune verified unused payloads, split optional Wine, keep image separate |
| Build/cache contamination | Identity/architecture/ABI tests | Invalidate namespaced outputs, never reuse native cache |
| PR/BuildKit cache leaks restricted files | Event and cache-policy review | Trusted acquisition jobs; private/local permitted caches only |
| Old package survives failed build | Atomic export/provenance test | Remove pending stage, report failure, never relabel stale output |

## 19. Fallbacks and decisions an implementation agent may make

### 19.1 Primary-route failure at M1/M2

First isolate: compiler/sysroot failure, Qt CMake host-tool assumption, linker ABI
problem, resource problem, or missing target package. A minimal probe must
reproduce the failure before changing the application.

Allowed without changing the design: choose a different supported stable LLVM/
xwin combination, fix search paths, use supported Qt host-tool settings, or add
a small version-checked packaging adaptation. Record every change in the lock
and tests. Do not patch Qt internals indefinitely to avoid reporting the gate.

If the existing Qt MSVC binary kit is not reasonably consumable from the Linux
toolchain, document the failing minimal probe and leave the target experimental.
Proceed to a separately evaluated alternative rather than quietly replacing the
ABI or removing BLE/speech.

### 19.2 MinGW alternative, based on Cmdiqo

Use a matching Linux-hosted MinGW compiler and Windows Qt MinGW kit, Linux host
tools, suitable Rust/native USB configuration, and the same packaging/test gates.
Qt 6.12's listed MinGW toolchain is substantially newer than the packages that
Cmdiqo's Ubuntu 22.04 recipe happens to install; do not assume interchangeability.

Do not link MSVC Qt C++ libraries into MinGW C++ objects. The independent Rust
sidecar may retain MSVC or use GNU after its own validation. SAPI is a plausible
speech backend; WinRT speech is not supplied by that MinGW backend selection.
**Bluetooth is the earliest feature gate:** prove a real supported Windows BLE
backend with the chosen headers/toolchain/Qt distribution before full migration.

Building Qt from source is possible as a separate fallback but increases build
time, maintenance, licensing inventory, and backend validation scope. Prefer a
functional matching prebuilt kit if available. Do not imply that official Qt
MinGW availability alone proves every module/backend Kinetiqo needs works.

### 19.3 Native fallback

Continue using build.ps1 and optionally the minimal standalone Build Tools
bootstrap proposal. Failure of this cross-build experiment must not block native
releases or require users to adopt Docker.

## 20. Final implementation checklist

- [ ] Current native behavior and required hardware features re-inspected.
- [ ] Licensed payload acquisition/distribution/cache policy established.
- [ ] Exact tool/sysroot/Qt/Rust identities locked and inventory generated.
- [ ] Separate Linux/amd64 image, independent tag/version/cache namespace.
- [ ] Raw C++/CRT/resource and Qt host/target probes pass in final image.
- [ ] Real bridge/native dependencies cross-build without host-library leakage.
- [ ] CMake bridge/icon overrides preserve native Windows/Linux/Android defaults.
- [ ] Source checkout can stay read-only and all outputs are correctly owned.
- [ ] CLI dry-run, no-pull, image override, cleaning, and failure semantics tested.
- [ ] GUI, bridge, tests, runtime plugins, and dependency closure verified.
- [ ] Windows test export is relocatable and excludes Linux absolute paths.
- [ ] Real Windows consumes the exact cross artifacts without rebuilding them.
- [ ] Clean-VM portability and BLE/ANT+/speech checks recorded honestly.
- [ ] CI publication respects event, credential, license, and cache boundaries.
- [ ] Existing builder, app/all targets, native job, and release assets unchanged
      until an explicit promotion decision.
- [ ] Image size/build-time measurements and unresolved limitations published.
- [ ] BUILDING.md, Docker docs, help, and concept status updated with actual results.
- [ ] Documentation links and complete implementation commit-range coverage pass.

## 21. References and validation limits

Upstream sources consulted during feasibility research:

- [Qt 6 Windows configurations](https://doc.qt.io/qt-6/windows.html).
- [Qt host-path mechanism](https://doc.qt.io/qt-6/cmake-variable-qt-host-path.html).
- [Qt Bluetooth platform/dummy-backend documentation](https://doc.qt.io/qt-6/qtbluetooth-index.html).
- [Qt 6.12 Bluetooth configuration](https://github.com/qt/qtconnectivity/blob/6.12/src/bluetooth/configure.cmake).
- [Qt 6.12 Windows Bluetooth compile probe](https://github.com/qt/qtconnectivity/blob/6.12/config.tests/winrt_bt/main.cpp).
- [Qt 6.12 speech backend selection](https://github.com/qt/qtspeech/blob/6.12/src/plugins/tts/CMakeLists.txt).
- [Qt 6.12 SAPI MinGW support](https://github.com/qt/qtspeech/blob/6.12/src/plugins/tts/sapi/CMakeLists.txt).
- [xwin](https://github.com/Jake-Shadle/xwin).
- [cargo-xwin](https://github.com/rust-cross/cargo-xwin).
- [Cmdiqo repository reference](https://github.com/lhotak/cmdiqo); local checkout
  was used because unauthenticated remote access was unavailable.

These are documentation/branch references, not immutable source pins. Record
commits/digests in the eventual implementation lock. Research did not execute a
cross-build, run Wine, measure an image, or test real Windows hardware. Docker was
not available in the research session. The gates in this document exist to turn
that feasibility assessment into verified implementation evidence.

For this concept-only change, local Markdown validation can inspect the working
tree. The repository documentation checker's implementation-change coverage uses
committed base/head revisions; run it against the complete eventual PR/push range
after committing the code and documentation together. A HEAD-to-HEAD check proves
working-tree link validity, not implementation coverage or cross-build success.
