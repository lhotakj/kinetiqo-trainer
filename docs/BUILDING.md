# Kinetiqo Trainer Build Guide

This guide is the source of truth for local builds, the shared Linux builder image,
CI workflows, Windows packaging, versioning, releases, artifacts, and troubleshooting.
The current application version baseline is maintained separately in `version.txt`.

## Build architecture

Kinetiqo Trainer uses **one versioned, multi-architecture Linux builder image**:

`ghcr.io/lhotakj/kinetiqo-trainer-builder:ubuntu24.04-qt6-v3-candidate-appimage`

The image is built once from `docker/Dockerfile`, verified for both
`linux/amd64` and `linux/arm64`, then published as one multi-platform
OCI image index to GitHub Container Registry (GHCR). Docker selects the
matching image architecture when pulled/run on x64 or ARM64.

The application CI and local `build.sh` consume this same multi-architecture
image. V3 contains Ubuntu 24.04, GCC/G++, CMake 3.28, Ninja, official Qt 6.12.1
kits for both Linux architectures (including Qt Connectivity/Bluetooth), Rust 1.100.1/Cargo, the AppImage packaging
tools, and the complete native dependency inventory in
`docker/apt-packages.txt`. Linux workflows no longer install Rust or download
linuxdeploy tools on each run.

The previous `ubuntu24.04-qt6` and `ubuntu24.04-qt6-v2` tags remain available and unchanged for rollback. Builder v3 is tested on `builder-3` and published as the candidate tag `ubuntu24.04-qt6-v3-candidate-appimage`; the stable `ubuntu24.04-qt6-v3` tag is reserved for promotion after integration. Rebuild and
republish the image only when `docker/Dockerfile`, its package inventory,
Rust toolchain input, or packaging-tool checksums change.

### Platform build strategy

| Application target | Build environment | Notes |
|---|---|---|
| Linux x64 | Shared image, `linux/amd64` | Native container build |
| Linux ARM64 | Same shared image, `linux/arm64` | Native on the `ubuntu-24.04-arm` CI runner; QEMU is only needed for local x64 hosts |
| Windows x64 GUI | Windows Server + MSVC 2022 + Qt 6.12.1 | Native Windows CI job; not cross-compiled by the Linux image |
| Android phone/tablet | Ubuntu 24.04 + Qt 6.12.1 Android ARMv7, ARM64, x86_64 and x86 + Android SDK 36 / NDK 27.2.12479018 / JDK 21 | Four ABI-specific APKs; self-signed development key |
| Android TV | Same Android toolchain, TV-specific manifest | Separate Leanback launcher APK; self-signed development key |

The Linux image installs Qt 6.12.1 from the official Qt binary archives using aqtinstall pinned to commit `4c759852b1108cc801d8e24979136b895b5155d4`. It selects the native `linux_gcc_64` or `linux_gcc_arm64` kit so both Linux architectures compile against the same Qt release. The image keeps Qt separate from Ubuntu's older distro Qt packages. CMake 3.25 or newer is required by Qt 6.12. The apt inventory explicitly includes Qt's XCB/X11, font, and Bluetooth runtime dependencies. The application uses SQLite only. The Linux AppImage packaging step keeps the complete QtSql metadata available through CMake configuration, then removes unused MySQL/ODBC/PostgreSQL plugin binaries immediately before linuxdeploy so the bundle does not require external database clients. It does not contain
the Windows MSVC toolchain or a Windows Qt kit. Windows is deliberately built
on a native Windows runner to produce a supported MSVC Qt application.

## Quick start: local Linux build

Prerequisites:
- Docker Engine or Docker Desktop with Linux containers enabled
- Python 3 (used by `development/update_version.py`)
- Git and Bash (Linux, macOS, WSL2, or Git Bash)
- Network access to GHCR to pull the published builder image
- Network access from the build container to crates.io and the pinned ANT+ git
  dependency when the bridge dependencies are not already cached

A Rust toolchain on the host is **not required** by `build.sh`. Rust 1.100.1
and Cargo are already installed in the v3 candidate image. The script runs the bridge
tests and release build with Cargo `--locked`; its registry cache is persisted
under `.cache/cargo/` and the bridge's `target/` outputs are written into the
mounted repository. Ccache is enabled as the CMake C++ compiler launcher and
its cache is persisted in `.cache/ccache/`.

Make the script executable on Unix-like systems:

```bash
chmod +x build.sh
```

Build Linux x64 (default):

```bash
./build.sh
```

Build Linux ARM64:

```bash
./build.sh --platform linux-arm64
```

The executable is written to:
- x64: `build/kinetiqo-trainer`
- ARM64: `build-arm64/kinetiqo-trainer`

The build directories and Rust `antplus-bridge/target/` outputs are on the host
and persist between runs. CMake/Ninja incremental builds therefore work
normally. The container runs with the host UID/GID on Linux to avoid root-owned
build outputs. `build.sh` builds the executable and bridge; it does not create
an AppImage. AppImage creation is part of the Linux CI packaging jobs.

### RR recording regression test

After building the test targets, run `ctest --test-dir build -R '^rr-recording

## Build script options

```text
./build.sh [options]

-p, --platform <target>  linux-x64 (default) or linux-arm64
    --image <ref>        Override the shared builder image
    --rebuild-image      Build a local single-architecture image from docker/Dockerfile
    --no-pull            Require the image to already exist locally
-b, --build-dir <path>   Override build output directory
-c, --config <name>      CMake configuration (default: Release)
    --jobs <n>           Parallel compile jobs (default: 2)
    --version <version>  Explicit version override (Cmdiqo-compatible)
    --clean              Remove selected build directory before configuring
-h, --help               Show usage
```

Examples:

```bash
# Clean Linux x64 build
./build.sh --clean --platform linux-x64

# Build a local x64 image from docker/Dockerfile, then compile x64
./build.sh --rebuild-image

# Build a local ARM64 image from docker/Dockerfile, then compile ARM64
./build.sh --platform linux-arm64 --rebuild-image

# Use a custom parallelism level
./build.sh --jobs 6

# Use a locally available image without contacting GHCR
./build.sh --no-pull
```

To use a different published image tag:

```bash
KINETIQO_BUILDER_IMAGE=ghcr.io/lhotakj/kinetiqo-trainer-builder:ubuntu24.04-qt6-v3-candidate-appimage ./build.sh
```

If GHCR requires authentication for your account/package, authenticate with
a GitHub token that has `read:packages` permission. This is needed for pulling
the published image; it is not needed when using `--rebuild-image` or an image
already present locally:

```bash
echo "$GHCR_READ_TOKEN" | docker login ghcr.io -u YOUR_GITHUB_USERNAME --password-stdin
```

Do not commit the token or put it in shell history.

## Windows x64 GUI build

Windows x64 is built natively using:
- Rust 1.100.1 (MSVC target) for the ANT+ USB bridge
- Windows Server 2022
- Visual Studio 2022 / MSVC x64
- Qt 6.12.1 desktop kit (`win64_msvc2022_64`) with Qt Connectivity
- CMake 3.25+ and Ninja/Visual Studio generator

The GitHub Actions workflow tests and builds `antplus-bridge` with the native Rust toolchain, installs the Qt kit, configures CMake, stages the bridge beside the GUI, compiles the GUI, runs `windeployqt` and uploads
`kinetiqo-trainer-windows-x64.zip`.

The Linux v3 builder image is not used for this target: it is not a Windows
cross-compilation image. A local native Windows build requires the Rust MSVC toolchain, Python with
Pillow, Visual Studio 2022 C++ tools, CMake, and the same Qt 6.12.1
`win64_msvc2022_64` kit with Qt Connectivity. In a Developer PowerShell where
`QT_ROOT_DIR` points to that Qt kit, run:

```powershell
cargo test --locked --manifest-path antplus-bridge/Cargo.toml
cargo build --locked --release --manifest-path antplus-bridge/Cargo.toml
python -m pip install --disable-pip-version-check pillow
python -c "from PIL import Image; Image.open('packaging/kinetiqo-trainer.png').convert('RGBA').save('packaging/kinetiqo-trainer.ico', format='ICO', sizes=[(16, 16), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])"
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="$env:QT_ROOT_DIR"
cmake --build build --config Release --parallel

$package = "package/kinetiqo-trainer"
New-Item -ItemType Directory -Force -Path $package | Out-Null
# Deploy the Qt Widgets runtime without optional translations or the software OpenGL fallback.
& "$env:QT_ROOT_DIR/bin/windeployqt.exe" --release --compiler-runtime --no-translations --no-opengl-sw --no-system-d3d-compiler --dir $package build/Release/kinetiqo-trainer.exe
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed" }

# Remove plugins and modules not used by the current application.
$unusedPlugins = @(
  "generic/qtuiotouchplugin.dll",
  "Qt6Svg.dll",
  "iconengines/qsvgicon.dll",
  "imageformats/qgif.dll",
  "imageformats/qico.dll",
  "imageformats/qjpeg.dll",
  "imageformats/qsvg.dll",
  "sqldrivers/qsqlmimer.dll",
  "sqldrivers/qsqlodbc.dll",
  "sqldrivers/qsqlpsql.dll"
)
foreach ($relativePath in $unusedPlugins) {
  $candidate = Join-Path $package $relativePath
  if (Test-Path -LiteralPath $candidate) { Remove-Item -LiteralPath $candidate -Force }
}
Get-ChildItem -LiteralPath $package -Directory -Recurse |
  Sort-Object FullName -Descending |
  Where-Object { @(Get-ChildItem -LiteralPath $_.FullName -Force).Count -eq 0 } |
  Remove-Item -Force

Copy-Item build/Release/kinetiqo-trainer.exe $package/kinetiqo-trainer.exe -Force
Copy-Item build/antplus-bridge.exe $package/antplus-bridge.bin -Force
& build/antplus-bridge.exe --self-test
if ($LASTEXITCODE -ne 0) { throw "ANT+ bridge self-test failed" }
Compress-Archive -Path "$package/*" -DestinationPath kinetiqo-trainer-windows-x64.zip -Force
```

The package ZIP contains the GUI executable, the ANT+ bridge sidecar, and a
curated Qt runtime. It retains the Qt Core/Gui/Widgets/SQL/Bluetooth/Network
libraries, Windows platform integration, SQLite driver, network-information
and TLS plugins, Windows style plugin, and compiler runtime.

The deployment intentionally omits Qt translation catalogs, the software
OpenGL fallback and its system D3D compiler, unused GIF/ICO/JPEG/SVG image
plugins, the SVG runtime, the touch plugin, and unused Mimer/ODBC/PostgreSQL
SQL drivers. The application uses an embedded PNG logo, SQLite only, and Qt
Widgets; it does not use Qt Quick or OpenGL rendering. The CI job checks the
EXE's file/product version, verifies required runtime files, rejects the
excluded components, and inspects the actual ZIP to ensure it contains exactly
one application `.exe`.

## Shared builder image lifecycle

Source: `docker/Dockerfile`

Build and load one architecture locally:

```bash
docker buildx build --platform linux/amd64 -f docker/Dockerfile -t kinetiqo-trainer-builder:local --load .
```

For ARM64 on an x64 machine, ensure QEMU/binfmt support is installed:

```bash
docker run --privileged --rm tonistiigi/binfmt --install arm64
docker buildx build --platform linux/arm64 -f docker/Dockerfile -t kinetiqo-trainer-builder:arm64 --load .
```

The CI workflow `.github/workflows/build-and-publish.yml` verifies
`linux/amd64` on `ubuntu-latest` and `linux/arm64` on the native
`ubuntu-24.04-arm` runner. Each job loads its single-architecture image and
runs `docker/verify-builder.sh` against the embedded compilers, Qt and locked
ANT+ dependency graph. No QEMU emulation is needed. It publishes the v3 candidate multi-platform image to GHCR only after both native verification jobs pass.
BuildKit GitHub Actions cache avoids rebuilding unchanged layers.

The legacy `ubuntu24.04-qt6` and `ubuntu24.04-qt6-v2` tags are not overwritten. The isolated v3 candidate tag is
`ubuntu24.04-qt6-v3-candidate-appimage`; a future incompatible toolchain change should receive a
new tag rather than silently changing the meaning of an existing one.

## Per-branch platform selection

The root `platforms.yaml` file controls which application targets GitHub
Actions builds for the commit being tested. This lets a feature branch opt out
of slow or irrelevant platform jobs without changing the workflow itself.

```yaml
win64: true
linux: true
arm64: true
android-phone: true
android-tv: true
```

Accepted values are `true`, `1`, or `yes` to enable a target and
`false`, `0`, or `no` to disable it (case-insensitive). A missing key
defaults to `true`, preserving the full build matrix. Invalid keys or values
fail the configuration step rather than silently selecting the wrong targets.

| Key | Current job | Meaning |
|---|---|---|
| `win64` | `windows-x64` | Windows x64 desktop package |
| `linux` | `linux-amd64` | Linux x64 AppImage |
| `arm64` | `linux-arm64` | Linux ARM64 AppImage |
| `android-phone` | `.github/workflows/build-app.yml` | ARMv7, ARM64, x86_64, and x86 phone/tablet development APKs |
| `android-tv` | `.github/workflows/build-app.yml` | ARMv7 (`armeabi-v7a`), ARM64 (`arm64-v8a`), `x86_64`, and `x86` Android TV development APKs |

The main pipeline reads these same keys and produces phone and TV APK artifacts alongside the desktop targets when enabled. Android APKs are development-signed for ADB testing, not Play Store releases.

For a focused working branch, set unused desktop targets to `false`, for
example:

```yaml
win64: false
linux: true
arm64: false
android-phone: false
android-tv: false
```

Because the file is read from the checked-out commit, its values apply to that
branch or pull request. The tagged release workflow uses the same file from
the tagged commit and only requires enabled, implemented desktop targets to
succeed. At least one implemented desktop target must be enabled to publish a
desktop release. The build summary explicitly marks disabled jobs.

## CI application builds and artifacts

Workflows: `.github/workflows/build-app.yml` for desktop and `.github/workflows/build-android.yml` for Android.

It resolves the enabled targets from the root `platforms.yaml` file, then runs the version-resolution and selected platform jobs:
- `linux-amd64`: pulls the v3 candidate shared image, tests/builds the Rust ANT+ bridge
  inside the `linux/amd64` container, then configures, compiles, tests and
  packages the desktop application in that same toolchain.
- `linux-arm64`: uses the same v3 image for native Rust, C++ and AppImage
  packaging on a native `ubuntu-24.04-arm` runner. The workflow waits for the
  v3 image to be available before compiling.
- `windows-x64`: uses `windows-2022`, native MSVC 2022, Rust MSVC and Qt 6.12.1;
  it builds the GUI, deploys a curated Qt runtime with `windeployqt`, prunes unused plugins/modules, stages the ANT+ sidecar,
  checks version metadata and validates the ZIP contents.

Each Linux job uses the Rust/Cargo, Qt 6.12.1 and AppImage tools already embedded in v3.
Cargo runs with `--locked`; its registry and build outputs are cached by
architecture. The job configures and compiles the Qt application, runs the C++
integration/unit suite with CTest, and performs an offscreen startup smoke test
before packaging the self-contained AppImage. No per-run apt installation or
linuxdeploy download is required.
The Windows job runs the Rust bridge tests/build, compiles the Qt application,
runs the same C++ CTest suite, then packages and verifies the Windows runtime.

Successful desktop jobs upload:
- `kinetiqo-trainer-linux-x64` (AppImage)
- `kinetiqo-trainer-linux-arm64` (AppImage)
- `kinetiqo-trainer-windows-x64`

The Linux artifacts are self-contained AppImages with the Qt runtime and required Qt plugins bundled. The AppImage is built with the official Kinetiqo logo and Qt runtime deployment. The Windows artifact is a ZIP containing the GUI executable, ANT+ bridge sidecar, and curated Qt runtime. These per-run CI artifacts are retained for 90 days; public, versioned releases are published separately when a `vMAJOR.MINOR.PATCH` tag is pushed.

The `android-phone` and `android-tv` jobs in `.github/workflows/build-app.yml` also upload `kinetiqo-trainer-android-phone` (ARMv7, ARM64, x86_64, and x86 APKs) and
`kinetiqo-trainer-android-tv` (ARMv7, ARM64, x86_64, and x86 APKs) artifacts, each development-signed (and included in tagged releases). See [docs/ANDROID.md](ANDROID.md) for install, ADB, emulator and
Google Play guidance. Signed phone and TV AABs for manual Play Console upload
can be built by dispatching `.github/workflows/build-android.yml` from a
matching version tag after configuring the protected release environment.

## GitHub Releases

On `main`, a commit whose message contains `/release` opts in to release
creation directly inside `.github/workflows/build-app.yml`. All enabled
platforms build once on that commit with version `MAJOR.MINOR.GITHUB_RUN_NUMBER`,
and when every enabled platform passes, the `release` job creates the matching
`vMAJOR.MINOR.GITHUB_RUN_NUMBER` tag and publishes the GitHub Release.
Ordinary main-branch commits run CI without publishing a release. A manually
pushed `vMAJOR.MINOR.PATCH` tag also triggers the tagged application workflow;
that build uses the tag's version so its asset versions match the release tag.

Example:

```bash
git commit -m "Prepare next desktop release /release"
git push origin main
```

Using `build-app.yml` directly for `/release` commits guarantees that the
published GitHub Release tag (`vMAJOR.MINOR.GITHUB_RUN_NUMBER`) matches the
compiled package versions and avoids skipped branch checks. Publication waits
for every enabled target to pass; a failed or missing enabled platform prevents
tag creation and publication. Disabled targets are omitted from release asset
validation and release notes.

The release job downloads the enabled desktop and Android CI artifacts, verifies
that each selected versioned package exists, generates a `SHA256SUMS` manifest and publishes
one GitHub Release containing the selected packages:

- Linux x64 self-contained AppImage
- Linux ARM64 self-contained AppImage
- Windows x64 ZIP with the GUI executable, ANT+ bridge sidecar and curated Qt runtime
- Android phone and TV development-signed APKs for each enabled flavor and ABI:
  `kinetiqo-trainer-android-<phone|tv>-<armv7|arm64|x86_64|x86>-<version>.apk`
- SHA-256 checksum manifest

GitHub generates the release notes from the changes since the previous tag;
`.github/release.yml` groups them by feature, fix, documentation and
maintenance labels. Release notes and downloads are available from
[GitHub Releases](https://github.com/lhotakj/kinetiqo-trainer/releases).

To verify a downloaded asset on Linux:

```bash
sha256sum -c SHA256SUMS
chmod +x kinetiqo-trainer-linux-x64-<version>.AppImage
```

Do not move an existing version tag to a different commit. Publish a new patch
version instead.

## Troubleshooting

### Docker cannot pull the image
Check GHCR authentication and package visibility. Use `docker login ghcr.io`
with a token carrying `read:packages`, then retry.

### Local ARM64 build fails on an x64 host
Confirm Docker Buildx and QEMU/binfmt support. The local script pulls/runs the
ARM64 variant of the shared image; an x64 host needs emulation for that target.
The application CI instead uses a native ARM64 runner, so QEMU is not involved
in the application compile or smoke test. QEMU is used separately by the
builder-image workflow to verify the ARM64 Dockerfile build on its x64 runner.

### Permission errors in build output
On Linux, `build.sh` runs the container with the current UID/GID. If an old
build directory was created by root, remove it or correct its ownership.

### Qt package/configuration missing
For a quick local check, rebuild only the selected architecture from
`docker/Dockerfile` with `./build.sh --rebuild-image`. This creates/uses a local
single-architecture tag; it does not publish or update the shared GHCR image.
To update the shared image, change the Dockerfile and push to `main` so
`.github/workflows/build-and-publish.yml` verifies both architectures and
publishes the multi-platform tag.

### Windows executable starts but reports missing Qt DLL/plugin
Use the packaged directory generated by `windeployqt`, not the bare
`.exe`. Keep the Qt version and compiler kit consistent with the build. The packaged ZIP must include `kinetiqo-trainer.exe`, `antplus-bridge.bin`,
and the curated Qt DLL/plugin files; do not distribute the bare executable
alone or delete files from the extracted runtime folder.

## Documentation validation gate

Every application-code change is expected to include a documentation review and
an appropriate documentation update. The repository enforces this on pushes
and pull requests through
`.github/workflows/documentation-validation.yml`.

The gate:

- Detects changes to `src/`, `antplus-bridge/`, `tests/`, build scripts,
  CMake, packaging, Docker and workflow configuration.
- Requires at least one related Markdown documentation/concept file to change
  in the same push or pull-request diff when those code paths change.
- Checks relative Markdown links in the README, `docs/` and `concepts/` for
  missing local targets.
- Runs independently from the platform build, so documentation failures are
  visible even when application compilation is not required.

The coding-agent procedure is documented in
`.agents/skills/documentation-maintenance/SKILL.md`. It instructs an agent to
review the affected implementation and tests, update user-facing and
architecture documentation, distinguish implemented behavior from proposals,
and run the validation script before committing.

Run the same check locally:

```bash
python3 scripts/check_documentation.py --base <base-commit> --head HEAD
```

For a documentation-only change, the local-link validation still runs. For a
code change, the same commit or PR must also contain a Markdown update in
`README.md`, `docs/` or `concepts/`; a code-only change intentionally fails
the gate so documentation cannot silently drift.

## Source layout

- `build.sh` — local Linux x64/ARM64 build driver
- `docker/Dockerfile` — single multi-architecture Linux Qt builder image
- `.github/workflows/build-and-publish.yml` — verifies and publishes the image
- `.github/workflows/build-app.yml` — builds and packages enabled desktop targets
- `.github/workflows/build-android.yml` — builds separate phone and TV Android APKs
- `docs/ANDROID.md` — Android build, ADB install, emulator test and Play deployment guide
- `platforms.yaml` — per-branch CI platform selection
- `.github/workflows/documentation-validation.yml` — checks documentation coverage and local links on pushes and pull requests
- `scripts/check_documentation.py` — local/CI documentation validator
- `.agents/skills/documentation-maintenance/SKILL.md` — required coding-agent documentation workflow
- `docs/BUILDING.md` — this guide


## Automatic versioning

`version.txt` is the **single source of truth** for the release baseline.
Keep its value in `MAJOR.MINOR.PATCH` form (currently `0.11.3`). The
patch component in this file is a baseline placeholder; each build resolves
its own patch/build identifier using the same convention as Cmdiqo.

| Build context | Resolved version | Example |
|---|---|---|
| Local build | `MAJOR.MINOR.devel+HEX_TIMESTAMP` | `0.7.devel+6A9C0B2D` |
| GitHub Actions (branch or `/release`) | `MAJOR.MINOR.GITHUB_RUN_NUMBER` | `0.7.127` |
| Application workflow on a version tag | Tag version | `0.7.127` |
| Explicit override | Supplied version | `0.7.1` |

The timestamp is the Unix epoch in uppercase hexadecimal, matching
`development/update_version.py` in Cmdiqo. Branch CI and `/release` use the
workflow run number as the third numeric component. Tagged application builds
instead preserve the tag version. No source file needs a manual
version edit when a build runs.

Resolve the version manually:

```bash
python3 development/update_version.py --print-version
```

CMake receives the resolved version as
`KINETIQO_TRAINER_VERSION`; it is embedded in the application via
`KINETIQO_TRAINER_VERSION` compile definition and is also used in artifact
filenames. If CMake is run directly without the build script or CI, it reads
the baseline from `version.txt`.

To bump the application baseline, edit **only** `version.txt`, for example
from `0.11.2` to `0.11.3`. Do not edit the CMake project version separately.

## Build summary and downloads

At the end of each application workflow, the **Build deliverables summary**
job writes a Markdown table to the GitHub Actions run summary. It reports the
resolved version and commit, status of each platform, and download
links for every artifact successfully uploaded:

- Linux x64 `.AppImage` (Qt runtime and official Kinetiqo logo bundled)
- Linux ARM64 `.AppImage` (Qt runtime and official Kinetiqo logo bundled)
- Windows x64 GUI `.zip` (includes Qt runtime deployment)
- Android phone and TV APKs, with a row for each of the four ABIs; each row
  links to its flavor's ZIP containing all four APKs

Desktop artifacts are retained for 90 days and Android artifacts for 30 days.
The links are repository-access controlled
and open the specific artifact download from that workflow run. If a platform
job fails, the summary still runs and marks that deliverable as unavailable
rather than presenting a broken download link.


### Documentation gate and version-only commits

The documentation coverage check is intended to gate implementation changes. A version-only update to `version.txt` is release metadata and does not require a separate Markdown edit; changes to CMake configuration, build scripts, application source, tests, packaging, or workflows still require a documentation review/update where relevant. On feature-branch pushes, CI compares the complete branch against its merge base with `main`, so documentation may be committed separately from implementation without causing a false failure on an individual push. Pull requests use the same branch-wide comparison; pushes to `main` validate the pushed commit range.
 --output-on-failure`
inside the shared Linux builder. The test checks RR retention on pause and finish,
session cleanup, and JSON/FIT serialization. Its immediate-finish fixture sets both
the workout and final interval durations to zero: the engine advances by interval
completion, not the workout's total duration.

The ANT+ bridge also extracts RR intervals from Heart Rate Monitor data page 4
(previous/current heartbeat event timestamps) and page 0 (successive heartbeat
events as a fallback). The 16-bit event clock is handled with modular rollover
arithmetic, and intervals are accepted only in the 250–2500 ms range. The desktop
sensor manager forwards those intervals into the same recording pipeline as BLE
HRS notifications. ANT+ RR availability depends on the chest strap transmitting
the relevant profile data; verify with physical sensor acceptance testing.

## Build script options

```text
./build.sh [options]

-p, --platform <target>  linux-x64 (default) or linux-arm64
    --image <ref>        Override the shared builder image
    --rebuild-image      Build a local single-architecture image from docker/Dockerfile
    --no-pull            Require the image to already exist locally
-b, --build-dir <path>   Override build output directory
-c, --config <name>      CMake configuration (default: Release)
    --jobs <n>           Parallel compile jobs (default: 2)
    --version <version>  Explicit version override (Cmdiqo-compatible)
    --clean              Remove selected build directory before configuring
-h, --help               Show usage
```

Examples:

```bash
# Clean Linux x64 build
./build.sh --clean --platform linux-x64

# Build a local x64 image from docker/Dockerfile, then compile x64
./build.sh --rebuild-image

# Build a local ARM64 image from docker/Dockerfile, then compile ARM64
./build.sh --platform linux-arm64 --rebuild-image

# Use a custom parallelism level
./build.sh --jobs 6

# Use a locally available image without contacting GHCR
./build.sh --no-pull
```

To use a different published image tag:

```bash
KINETIQO_BUILDER_IMAGE=ghcr.io/lhotakj/kinetiqo-trainer-builder:ubuntu24.04-qt6-v3-candidate-appimage ./build.sh
```

If GHCR requires authentication for your account/package, authenticate with
a GitHub token that has `read:packages` permission. This is needed for pulling
the published image; it is not needed when using `--rebuild-image` or an image
already present locally:

```bash
echo "$GHCR_READ_TOKEN" | docker login ghcr.io -u YOUR_GITHUB_USERNAME --password-stdin
```

Do not commit the token or put it in shell history.

## Windows x64 GUI build

Windows x64 is built natively using:
- Rust 1.100.1 (MSVC target) for the ANT+ USB bridge
- Windows Server 2022
- Visual Studio 2022 / MSVC x64
- Qt 6.12.1 desktop kit (`win64_msvc2022_64`) with Qt Connectivity
- CMake 3.25+ and Ninja/Visual Studio generator

The GitHub Actions workflow tests and builds `antplus-bridge` with the native Rust toolchain, installs the Qt kit, configures CMake, stages the bridge beside the GUI, compiles the GUI, runs `windeployqt` and uploads
`kinetiqo-trainer-windows-x64.zip`.

The Linux v3 builder image is not used for this target: it is not a Windows
cross-compilation image. A local native Windows build requires the Rust MSVC toolchain, Python with
Pillow, Visual Studio 2022 C++ tools, CMake, and the same Qt 6.12.1
`win64_msvc2022_64` kit with Qt Connectivity. In a Developer PowerShell where
`QT_ROOT_DIR` points to that Qt kit, run:

```powershell
cargo test --locked --manifest-path antplus-bridge/Cargo.toml
cargo build --locked --release --manifest-path antplus-bridge/Cargo.toml
python -m pip install --disable-pip-version-check pillow
python -c "from PIL import Image; Image.open('packaging/kinetiqo-trainer.png').convert('RGBA').save('packaging/kinetiqo-trainer.ico', format='ICO', sizes=[(16, 16), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])"
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="$env:QT_ROOT_DIR"
cmake --build build --config Release --parallel

$package = "package/kinetiqo-trainer"
New-Item -ItemType Directory -Force -Path $package | Out-Null
# Deploy the Qt Widgets runtime without optional translations or the software OpenGL fallback.
& "$env:QT_ROOT_DIR/bin/windeployqt.exe" --release --compiler-runtime --no-translations --no-opengl-sw --no-system-d3d-compiler --dir $package build/Release/kinetiqo-trainer.exe
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed" }

# Remove plugins and modules not used by the current application.
$unusedPlugins = @(
  "generic/qtuiotouchplugin.dll",
  "Qt6Svg.dll",
  "iconengines/qsvgicon.dll",
  "imageformats/qgif.dll",
  "imageformats/qico.dll",
  "imageformats/qjpeg.dll",
  "imageformats/qsvg.dll",
  "sqldrivers/qsqlmimer.dll",
  "sqldrivers/qsqlodbc.dll",
  "sqldrivers/qsqlpsql.dll"
)
foreach ($relativePath in $unusedPlugins) {
  $candidate = Join-Path $package $relativePath
  if (Test-Path -LiteralPath $candidate) { Remove-Item -LiteralPath $candidate -Force }
}
Get-ChildItem -LiteralPath $package -Directory -Recurse |
  Sort-Object FullName -Descending |
  Where-Object { @(Get-ChildItem -LiteralPath $_.FullName -Force).Count -eq 0 } |
  Remove-Item -Force

Copy-Item build/Release/kinetiqo-trainer.exe $package/kinetiqo-trainer.exe -Force
Copy-Item build/antplus-bridge.exe $package/antplus-bridge.bin -Force
& build/antplus-bridge.exe --self-test
if ($LASTEXITCODE -ne 0) { throw "ANT+ bridge self-test failed" }
Compress-Archive -Path "$package/*" -DestinationPath kinetiqo-trainer-windows-x64.zip -Force
```

The package ZIP contains the GUI executable, the ANT+ bridge sidecar, and a
curated Qt runtime. It retains the Qt Core/Gui/Widgets/SQL/Bluetooth/Network
libraries, Windows platform integration, SQLite driver, network-information
and TLS plugins, Windows style plugin, and compiler runtime.

The deployment intentionally omits Qt translation catalogs, the software
OpenGL fallback and its system D3D compiler, unused GIF/ICO/JPEG/SVG image
plugins, the SVG runtime, the touch plugin, and unused Mimer/ODBC/PostgreSQL
SQL drivers. The application uses an embedded PNG logo, SQLite only, and Qt
Widgets; it does not use Qt Quick or OpenGL rendering. The CI job checks the
EXE's file/product version, verifies required runtime files, rejects the
excluded components, and inspects the actual ZIP to ensure it contains exactly
one application `.exe`.

## Shared builder image lifecycle

Source: `docker/Dockerfile`

Build and load one architecture locally:

```bash
docker buildx build --platform linux/amd64 -f docker/Dockerfile -t kinetiqo-trainer-builder:local --load .
```

For ARM64 on an x64 machine, ensure QEMU/binfmt support is installed:

```bash
docker run --privileged --rm tonistiigi/binfmt --install arm64
docker buildx build --platform linux/arm64 -f docker/Dockerfile -t kinetiqo-trainer-builder:arm64 --load .
```

The CI workflow `.github/workflows/build-and-publish.yml` verifies
`linux/amd64` on `ubuntu-latest` and `linux/arm64` on the native
`ubuntu-24.04-arm` runner. Each job loads its single-architecture image and
runs `docker/verify-builder.sh` against the embedded compilers, Qt and locked
ANT+ dependency graph. No QEMU emulation is needed. It publishes the v3 candidate multi-platform image to GHCR only after both native verification jobs pass.
BuildKit GitHub Actions cache avoids rebuilding unchanged layers.

The legacy `ubuntu24.04-qt6` and `ubuntu24.04-qt6-v2` tags are not overwritten. The isolated v3 candidate tag is
`ubuntu24.04-qt6-v3-candidate-appimage`; a future incompatible toolchain change should receive a
new tag rather than silently changing the meaning of an existing one.

## Per-branch platform selection

The root `platforms.yaml` file controls which application targets GitHub
Actions builds for the commit being tested. This lets a feature branch opt out
of slow or irrelevant platform jobs without changing the workflow itself.

```yaml
win64: true
linux: true
arm64: true
android-phone: true
android-tv: true
```

Accepted values are `true`, `1`, or `yes` to enable a target and
`false`, `0`, or `no` to disable it (case-insensitive). A missing key
defaults to `true`, preserving the full build matrix. Invalid keys or values
fail the configuration step rather than silently selecting the wrong targets.

| Key | Current job | Meaning |
|---|---|---|
| `win64` | `windows-x64` | Windows x64 desktop package |
| `linux` | `linux-amd64` | Linux x64 AppImage |
| `arm64` | `linux-arm64` | Linux ARM64 AppImage |
| `android-phone` | `.github/workflows/build-app.yml` | ARMv7, ARM64, x86_64, and x86 phone/tablet development APKs |
| `android-tv` | `.github/workflows/build-app.yml` | ARMv7 (`armeabi-v7a`), ARM64 (`arm64-v8a`), `x86_64`, and `x86` Android TV development APKs |

The main pipeline reads these same keys and produces phone and TV APK artifacts alongside the desktop targets when enabled. Android APKs are development-signed for ADB testing, not Play Store releases.

For a focused working branch, set unused desktop targets to `false`, for
example:

```yaml
win64: false
linux: true
arm64: false
android-phone: false
android-tv: false
```

Because the file is read from the checked-out commit, its values apply to that
branch or pull request. The tagged release workflow uses the same file from
the tagged commit and only requires enabled, implemented desktop targets to
succeed. At least one implemented desktop target must be enabled to publish a
desktop release. The build summary explicitly marks disabled jobs.

## CI application builds and artifacts

Workflows: `.github/workflows/build-app.yml` for desktop and `.github/workflows/build-android.yml` for Android.

It resolves the enabled targets from the root `platforms.yaml` file, then runs the version-resolution and selected platform jobs:
- `linux-amd64`: pulls the v3 candidate shared image, tests/builds the Rust ANT+ bridge
  inside the `linux/amd64` container, then configures, compiles, tests and
  packages the desktop application in that same toolchain.
- `linux-arm64`: uses the same v3 image for native Rust, C++ and AppImage
  packaging on a native `ubuntu-24.04-arm` runner. The workflow waits for the
  v3 image to be available before compiling.
- `windows-x64`: uses `windows-2022`, native MSVC 2022, Rust MSVC and Qt 6.12.1;
  it builds the GUI, deploys a curated Qt runtime with `windeployqt`, prunes unused plugins/modules, stages the ANT+ sidecar,
  checks version metadata and validates the ZIP contents.

Each Linux job uses the Rust/Cargo, Qt 6.12.1 and AppImage tools already embedded in v3.
Cargo runs with `--locked`; its registry and build outputs are cached by
architecture. The job configures and compiles the Qt application, runs the C++
integration/unit suite with CTest, and performs an offscreen startup smoke test
before packaging the self-contained AppImage. No per-run apt installation or
linuxdeploy download is required.
The Windows job runs the Rust bridge tests/build, compiles the Qt application,
runs the same C++ CTest suite, then packages and verifies the Windows runtime.

Successful desktop jobs upload:
- `kinetiqo-trainer-linux-x64` (AppImage)
- `kinetiqo-trainer-linux-arm64` (AppImage)
- `kinetiqo-trainer-windows-x64`

The Linux artifacts are self-contained AppImages with the Qt runtime and required Qt plugins bundled. The AppImage is built with the official Kinetiqo logo and Qt runtime deployment. The Windows artifact is a ZIP containing the GUI executable, ANT+ bridge sidecar, and curated Qt runtime. These per-run CI artifacts are retained for 90 days; public, versioned releases are published separately when a `vMAJOR.MINOR.PATCH` tag is pushed.

The `android-phone` and `android-tv` jobs in `.github/workflows/build-app.yml` also upload `kinetiqo-trainer-android-phone` (ARMv7, ARM64, x86_64, and x86 APKs) and
`kinetiqo-trainer-android-tv` (ARMv7, ARM64, x86_64, and x86 APKs) artifacts, each development-signed (and included in tagged releases). See [docs/ANDROID.md](ANDROID.md) for install, ADB, emulator and
Google Play guidance. Signed phone and TV AABs for manual Play Console upload
can be built by dispatching `.github/workflows/build-android.yml` from a
matching version tag after configuring the protected release environment.

## GitHub Releases

On `main`, a commit whose message contains `/release` opts in to release
creation directly inside `.github/workflows/build-app.yml`. All enabled
platforms build once on that commit with version `MAJOR.MINOR.GITHUB_RUN_NUMBER`,
and when every enabled platform passes, the `release` job creates the matching
`vMAJOR.MINOR.GITHUB_RUN_NUMBER` tag and publishes the GitHub Release.
Ordinary main-branch commits run CI without publishing a release. A manually
pushed `vMAJOR.MINOR.PATCH` tag also triggers the tagged application workflow;
that build uses the tag's version so its asset versions match the release tag.

Example:

```bash
git commit -m "Prepare next desktop release /release"
git push origin main
```

Using `build-app.yml` directly for `/release` commits guarantees that the
published GitHub Release tag (`vMAJOR.MINOR.GITHUB_RUN_NUMBER`) matches the
compiled package versions and avoids skipped branch checks. Publication waits
for every enabled target to pass; a failed or missing enabled platform prevents
tag creation and publication. Disabled targets are omitted from release asset
validation and release notes.

The release job downloads the enabled desktop and Android CI artifacts, verifies
that each selected versioned package exists, generates a `SHA256SUMS` manifest and publishes
one GitHub Release containing the selected packages:

- Linux x64 self-contained AppImage
- Linux ARM64 self-contained AppImage
- Windows x64 ZIP with the GUI executable, ANT+ bridge sidecar and curated Qt runtime
- Android phone and TV development-signed APKs for each enabled flavor and ABI:
  `kinetiqo-trainer-android-<phone|tv>-<armv7|arm64|x86_64|x86>-<version>.apk`
- SHA-256 checksum manifest

GitHub generates the release notes from the changes since the previous tag;
`.github/release.yml` groups them by feature, fix, documentation and
maintenance labels. Release notes and downloads are available from
[GitHub Releases](https://github.com/lhotakj/kinetiqo-trainer/releases).

To verify a downloaded asset on Linux:

```bash
sha256sum -c SHA256SUMS
chmod +x kinetiqo-trainer-linux-x64-<version>.AppImage
```

Do not move an existing version tag to a different commit. Publish a new patch
version instead.

## Troubleshooting

### Docker cannot pull the image
Check GHCR authentication and package visibility. Use `docker login ghcr.io`
with a token carrying `read:packages`, then retry.

### Local ARM64 build fails on an x64 host
Confirm Docker Buildx and QEMU/binfmt support. The local script pulls/runs the
ARM64 variant of the shared image; an x64 host needs emulation for that target.
The application CI instead uses a native ARM64 runner, so QEMU is not involved
in the application compile or smoke test. QEMU is used separately by the
builder-image workflow to verify the ARM64 Dockerfile build on its x64 runner.

### Permission errors in build output
On Linux, `build.sh` runs the container with the current UID/GID. If an old
build directory was created by root, remove it or correct its ownership.

### Qt package/configuration missing
For a quick local check, rebuild only the selected architecture from
`docker/Dockerfile` with `./build.sh --rebuild-image`. This creates/uses a local
single-architecture tag; it does not publish or update the shared GHCR image.
To update the shared image, change the Dockerfile and push to `main` so
`.github/workflows/build-and-publish.yml` verifies both architectures and
publishes the multi-platform tag.

### Windows executable starts but reports missing Qt DLL/plugin
Use the packaged directory generated by `windeployqt`, not the bare
`.exe`. Keep the Qt version and compiler kit consistent with the build. The packaged ZIP must include `kinetiqo-trainer.exe`, `antplus-bridge.bin`,
and the curated Qt DLL/plugin files; do not distribute the bare executable
alone or delete files from the extracted runtime folder.

## Documentation validation gate

Every application-code change is expected to include a documentation review and
an appropriate documentation update. The repository enforces this on pushes
and pull requests through
`.github/workflows/documentation-validation.yml`.

The gate:

- Detects changes to `src/`, `antplus-bridge/`, `tests/`, build scripts,
  CMake, packaging, Docker and workflow configuration.
- Requires at least one related Markdown documentation/concept file to change
  in the same push or pull-request diff when those code paths change.
- Checks relative Markdown links in the README, `docs/` and `concepts/` for
  missing local targets.
- Runs independently from the platform build, so documentation failures are
  visible even when application compilation is not required.

The coding-agent procedure is documented in
`.agents/skills/documentation-maintenance/SKILL.md`. It instructs an agent to
review the affected implementation and tests, update user-facing and
architecture documentation, distinguish implemented behavior from proposals,
and run the validation script before committing.

Run the same check locally:

```bash
python3 scripts/check_documentation.py --base <base-commit> --head HEAD
```

For a documentation-only change, the local-link validation still runs. For a
code change, the same commit or PR must also contain a Markdown update in
`README.md`, `docs/` or `concepts/`; a code-only change intentionally fails
the gate so documentation cannot silently drift.

## Source layout

- `build.sh` — local Linux x64/ARM64 build driver
- `docker/Dockerfile` — single multi-architecture Linux Qt builder image
- `.github/workflows/build-and-publish.yml` — verifies and publishes the image
- `.github/workflows/build-app.yml` — builds and packages enabled desktop targets
- `.github/workflows/build-android.yml` — builds separate phone and TV Android APKs
- `docs/ANDROID.md` — Android build, ADB install, emulator test and Play deployment guide
- `platforms.yaml` — per-branch CI platform selection
- `.github/workflows/documentation-validation.yml` — checks documentation coverage and local links on pushes and pull requests
- `scripts/check_documentation.py` — local/CI documentation validator
- `.agents/skills/documentation-maintenance/SKILL.md` — required coding-agent documentation workflow
- `docs/BUILDING.md` — this guide


## Automatic versioning

`version.txt` is the **single source of truth** for the release baseline.
Keep its value in `MAJOR.MINOR.PATCH` form (currently `0.11.3`). The
patch component in this file is a baseline placeholder; each build resolves
its own patch/build identifier using the same convention as Cmdiqo.

| Build context | Resolved version | Example |
|---|---|---|
| Local build | `MAJOR.MINOR.devel+HEX_TIMESTAMP` | `0.7.devel+6A9C0B2D` |
| GitHub Actions (branch or `/release`) | `MAJOR.MINOR.GITHUB_RUN_NUMBER` | `0.7.127` |
| Application workflow on a version tag | Tag version | `0.7.127` |
| Explicit override | Supplied version | `0.7.1` |

The timestamp is the Unix epoch in uppercase hexadecimal, matching
`development/update_version.py` in Cmdiqo. Branch CI and `/release` use the
workflow run number as the third numeric component. Tagged application builds
instead preserve the tag version. No source file needs a manual
version edit when a build runs.

Resolve the version manually:

```bash
python3 development/update_version.py --print-version
```

CMake receives the resolved version as
`KINETIQO_TRAINER_VERSION`; it is embedded in the application via
`KINETIQO_TRAINER_VERSION` compile definition and is also used in artifact
filenames. If CMake is run directly without the build script or CI, it reads
the baseline from `version.txt`.

To bump the application baseline, edit **only** `version.txt`, for example
from `0.11.2` to `0.11.3`. Do not edit the CMake project version separately.

## Build summary and downloads

At the end of each application workflow, the **Build deliverables summary**
job writes a Markdown table to the GitHub Actions run summary. It reports the
resolved version and commit, status of each platform, and download
links for every artifact successfully uploaded:

- Linux x64 `.AppImage` (Qt runtime and official Kinetiqo logo bundled)
- Linux ARM64 `.AppImage` (Qt runtime and official Kinetiqo logo bundled)
- Windows x64 GUI `.zip` (includes Qt runtime deployment)
- Android phone and TV APKs, with a row for each of the four ABIs; each row
  links to its flavor's ZIP containing all four APKs

Desktop artifacts are retained for 90 days and Android artifacts for 30 days.
The links are repository-access controlled
and open the specific artifact download from that workflow run. If a platform
job fails, the summary still runs and marks that deliverable as unavailable
rather than presenting a broken download link.


### Documentation gate and version-only commits

The documentation coverage check is intended to gate implementation changes. A version-only update to `version.txt` is release metadata and does not require a separate Markdown edit; changes to CMake configuration, build scripts, application source, tests, packaging, or workflows still require a documentation review/update where relevant. On feature-branch pushes, CI compares the complete branch against its merge base with `main`, so documentation may be committed separately from implementation without causing a false failure on an individual push. Pull requests use the same branch-wide comparison; pushes to `main` validate the pushed commit range.
