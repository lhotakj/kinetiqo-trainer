# Kinetiqo Trainer Build Guide

This guide is the source of truth for local builds, the shared Linux builder image,
CI workflows, Windows packaging, versioning, releases, artifacts, and troubleshooting.
The current application version baseline is maintained separately in `version_app.txt`, and the builder image version is maintained in `version_builder.txt`.

## Build architecture

Kinetiqo Trainer uses **one unified, multi-architecture Docker Hub builder image**:

`kinetiqo/trainer-builder-multiplatform:1.0` (resolved from `version_builder.txt`; `:latest` is also published)

The image is built from [`docker/Dockerfile`](../docker/Dockerfile) for both
`linux/amd64` and `linux/arm64` and published to Docker Hub. Docker selects the
matching image architecture when pulled/run on x64 or ARM64.

The v6.1 image adds pinned static OpenSSL 3.5.10 crypto libraries for all
Android ABIs, alongside the Qt speech/multimedia modules. CI pulls the
versioned tag resolved from `version_builder.txt`, not the mutable `:latest`
tag, so the matching builder must be published before app CI can use it. Shell
scripts use LF line endings enforced via `.gitattributes`, and Docker
normalizes the Android OpenSSL build script before execution to support Windows
and Linux checkouts. Windows kits require the same Qt modules. Builder
verification compiles the ANT+ bridge under `/tmp` so it does not leave
root-owned Cargo outputs in the mounted checkout.

Both CI workflows and local `./build.sh` consume this same image:
- **`linux/amd64` (unified fat image):** Ubuntu 24.04, GCC/G++, CMake, Ninja, `ccache`, official desktop Qt `6.12.1` (`linux_gcc_64` + `qtconnectivity`), Rust `1.100.1`/Cargo, checksum-pinned `linuxdeploy` AppImage tooling, **plus** OpenJDK 21, Android SDK (`platform-tools`, `platforms;android-36`, `build-tools;36.0.0`), Android NDK `30.0.16248370`, all four Qt `6.12.1` Android ABI kits, static OpenSSL 3.5.10 `libcrypto` builds for each ABI, and a pre-seeded Gradle cache (`/opt/gradle-cache`).
- **`linux/arm64`:** Ubuntu 24.04, GCC/G++, CMake, Ninja, `ccache`, official desktop Qt `6.12.1` (`linux_gcc_arm64` + `qtconnectivity`), Rust `1.100.1`/Cargo, and ARM64 `linuxdeploy` AppImage tooling.

See [`docker/README.md`](../docker/README.md) for full image contents, Docker Hub publishing, and rollback instructions.

### Platform build strategy

| Application target | Build environment | Notes |
|---|---|---|
| Linux x64 | Unified image, `linux/amd64` | Native container build + AppImage via `./build.sh linux-x64` |
| Linux ARM64 | Unified image, `linux/arm64` | Native on `ubuntu-24.04-arm` CI runner (QEMU on x64 hosts) via `./build.sh linux-arm64` |
| Windows x64 GUI | Unified image, `linux/amd64` | Cross-compiled (`clang-cl` + `xwin` + Qt `win64_msvc2022_64`) via `./build.sh windows-x64` |
| Android phone/tablet | Unified image, `linux/amd64` | Four ABI-specific APKs (`armv7`, `arm64`, `x86_64`, `x86`) + optional `.aab` via `./build.sh android-phone` |
| Android TV | Unified image, `linux/amd64` | Separate Leanback launcher APKs (`armv7`, `arm64`, `x86_64`, `x86`) + optional `.aab` via `./build.sh android-tv` |

The Linux image installs Qt 6.12.1 from the official Qt binary archives using aqtinstall pinned to commit `4c759852b1108cc801d8e24979136b895b5155d4`. It selects the native `linux_gcc_64` or `linux_gcc_arm64` kit so both Linux architectures compile against the same Qt release. The image keeps Qt separate from Ubuntu's older distro Qt packages. CMake 3.25 or newer is required by Qt 6.12. The apt inventory explicitly includes Qt's XCB/X11, font, and Bluetooth runtime dependencies. The application uses SQLite only. The Linux AppImage packaging step keeps the complete QtSql metadata available through CMake configuration, then removes unused MySQL/ODBC/PostgreSQL plugin binaries immediately before linuxdeploy so the bundle does not require external database clients. It does not contain
the Windows MSVC toolchain or a Windows Qt kit. Windows is deliberately built
on a native Windows runner to produce a supported MSVC Qt application.

Linux packages include Qt's speech-dispatcher plugin and its library
dependencies, but users must provide a working Speech Dispatcher service and
synthesizer. Windows deployment includes the available SAPI/WinRT plugins;
voices are supplied by Windows. Android packages use Qt's Android TTS plugin
and an installed system TTS service. Packaging does not itself supply voices.

## Quick start: local unified Docker builds (`build.sh`)

Prerequisites:
- Docker Engine or Docker Desktop with Linux containers enabled (`buildx` for multi-arch `--push`); QEMU/binfmt is needed to run a non-native architecture locally
- Python 3 (used by `development/update_version.py`)
- Git and Bash (Linux, macOS, WSL2, or Git Bash)
- Network access to Docker Hub (`docker.io`) when pulling/pushing `kinetiqo/trainer-builder-multiplatform` (not needed when all required architecture images are already local and `--no-pull` is used)

A Rust toolchain, Qt SDK, or Android SDK on the host is **not required** by `build.sh`—everything is embedded in `kinetiqo/trainer-builder-multiplatform:1.0`. Cargo caches persist under `.cache/cargo/`, Gradle caches under `.cache/gradle/`, Ccache under `.cache/ccache/`, and reusable local Android dev keystores under `.cache/android/`.

Make the script executable on Unix-like systems:

```bash
chmod +x build.sh
```

Common commands:

```bash
# Build & verify the unified builder image locally
./build.sh builder

# Build multi-arch builder (amd64 + arm64) and push to Docker Hub
./build.sh builder --push   # prompts for a token on an interactive terminal

# Build individual targets
./build.sh linux-x64       # -> dist/linux/kinetiqo-trainer-linux-x64-<ver>.AppImage
./build.sh linux-arm64     # -> dist/linux/kinetiqo-trainer-linux-arm64-<ver>.AppImage
./build.sh android-phone   # -> dist/phone/kinetiqo-trainer-android-phone-<abi>-<ver>.apk
./build.sh android-tv      # -> dist/tv/kinetiqo-trainer-android-tv-<abi>-<ver>.apk

# Build all local Linux + Android artifacts into dist/
./build.sh app

# Build & push builder, then compile all Linux + Android artifacts
./build.sh all --push

# Preview the planned work without Docker or filesystem changes
./build.sh all --push --dry-run
```

Generated deliverables are placed under `dist/` (`dist/linux/`, `dist/phone/`, `dist/tv/`, and `dist/play/` when `--aab` is set), while incremental CMake build directories (`build/`, `build-arm64/`, `build-android-*`) persist on the host. Running `./build.sh` with no arguments defaults to `linux-x64` for backward compatibility.

A local `builder` build loads one architecture into Docker (AMD64 by default;
use `./build.sh builder --platform linux-arm64` to load ARM64). `./build.sh all`
uses that local image for its matching target and pulls the other architecture
from Docker Hub when needed. Adding `--no-pull` requires every target's matching
image to already exist locally. `./build.sh all --push` publishes the multi-arch
image first, then builds artifacts using both variants. On x64, Linux ARM64
requires Docker QEMU/binfmt; on ARM64, Android still requires AMD64 emulation.

### RR recording regression test

After building the test targets, run
`ctest --test-dir build -R '^rr-recording' --output-on-failure` inside the
shared Linux builder. The test checks RR retention on pause and finish,
session cleanup, and JSON/FIT serialization. Its immediate-finish fixture sets
both the workout and final interval durations to zero: the engine advances by
interval completion, not the workout's total duration.

The ANT+ bridge extracts RR intervals from Heart Rate Monitor data page 4
(previous/current heartbeat event timestamps) and page 0 (successive heartbeat
events as a fallback). The 16-bit event clock is handled with modular rollover
arithmetic, and intervals are accepted only in the 250–2500 ms range. The desktop
sensor manager forwards those intervals into the same recording pipeline as BLE
HRS notifications. ANT+ RR availability depends on the chest strap transmitting
the relevant profile data; verify with physical sensor acceptance testing.

## Build script options

`build.sh` tracks the active `docker run` container name and traps `INT`, `TERM`, `HUP`, and non-zero `EXIT` to stop/remove any running container if a build is interrupted.

```text
./build.sh [TARGET...] [OPTIONS]

Targets:
  builder          Build local builder (with --push: multi-arch -> Docker Hub)
  linux-x64        Compile, test, and package Linux x64 AppImage
  linux-arm64      Compile, test, and package Linux ARM64 AppImage
  android-phone    Compile, sign, and verify Android phone APKs
  android-tv       Compile, sign, and verify Android TV APKs
  android          Build both android-phone and android-tv
  app              Build all local deliverables (linux + android)
  all              Build builder (push if --push) then app

Options:
  --push                 Authenticate and push multi-arch builder to Docker Hub (builder/all only)
  -u, --username <user>  Docker Hub username (default: $DOCKER_USERNAME or 'kinetiqo')
  -t, --token <token>    Docker Hub token/password (default: $DOCKER_TOKEN)
  --org <org>            Docker Hub org/namespace (default: 'kinetiqo')
  --tag <tag>            Builder image tag (default: '1.0')
  --image <ref>          Override full builder image reference
  --abi <list>           Android ABIs: 'all' (default), 'none' (with --aab), or comma list
  --aab                  Also build signed multi-ABI Play App Bundle (.aab)
  -p, --platform <plat>  Platform override for single-target runs (linux-x64 / linux-arm64)
  --no-pull              Require the builder image locally
  --no-cache             Build Docker image with --no-cache
  --no-verify            Skip verify-builder after local builder build
  -b, --build-dir <path> Override build output directory (single desktop target)
  -c, --config <name>    CMake configuration (default: Release)
  --jobs <n>             Parallel compile jobs (default: 2)
  -v, --version <ver>    Explicit version override (Cmdiqo-compatible)
  --version-code <n>     Android versionCode (default: GITHUB_RUN_NUMBER or 1)
  --clean                Remove target build/dist directories before configuring
  --skip-tests           Skip CTest and startup smoke tests on Linux targets
  --skip-package         Skip AppImage packaging on Linux targets
  --dry-run              Print planned Docker operations; no Docker or file changes
  -h, --help             Show usage
```

Examples:

```bash
# Build & push multi-arch builder to Docker Hub, then build all artifacts locally
./build.sh all --push  # prompts on a TTY; otherwise use DOCKER_USERNAME/DOCKER_TOKEN

# Clean Linux x64 build & AppImage package
./build.sh linux-x64 --clean --jobs 6

# Build only ARMv7 + ARM64 Android TV APKs using local cached image
./build.sh android-tv --abi armv7,arm64 --no-pull

# Preview every Docker command without running it
./build.sh all --push --dry-run
```

To use a different published image tag:

```bash
KINETIQO_BUILDER_IMAGE=kinetiqo/trainer-builder-multiplatform:1.0 ./build.sh app
```

See [`docker/README.md`](../docker/README.md) for Docker Hub credentials and local keystore details.

## Windows x64 GUI build

Windows x64 is built natively using:
- Rust 1.100.1 (MSVC target) for the ANT+ USB bridge
- Windows Server 2022
- Visual Studio 2022 / MSVC x64
- Qt 6.12.1 desktop kit (`win64_msvc2022_64`) with Qt Connectivity,
  TextToSpeech and Multimedia
- CMake 3.25+ and Ninja/Visual Studio generator

GitHub Actions and local builds use [`build.sh`](../build.sh) (`./build.sh windows-x64`; the legacy native `build.ps1` script was removed).
The script tests and builds `antplus-bridge`, configures and compiles the GUI,
runs CTest, and deploys and verifies the curated Qt runtime. Pass `--zip` to
create a versioned portable ZIP; the script does not create an installer.
Deployment verifies that the package contains a production SAPI or WinRT
speech plugin matching the build configuration and no mock plugin. `--skip-deploy`
does not prepare a distributable runtime.

The Linux builder image is not used for this target: it is not a Windows
cross-compilation image. A local native Windows build requires the Rust MSVC toolchain, Python with
Pillow, Visual Studio 2022 C++ tools, CMake, and the same Qt 6.12.1
`win64_msvc2022_64` kit with Qt Connectivity, TextToSpeech and Multimedia. In a Developer PowerShell where
`QT_ROOT_DIR` points to that Qt kit, run:

```powershell
python -m pip install --disable-pip-version-check pillow
.\build.ps1 windows-x64 --zip --jobs 2
```

Run `.\build.ps1 --help` for the full help. Like `build.sh`, the script accepts
a target followed by GNU-style options; the default target is `windows-x64`
(`windows`, `win64` and `x64` are aliases). Options may precede the target.
Options with values accept `--option value` or `--option=value`; quote the
whole argument when needed in PowerShell. Existing PowerShell-style names such
as `-Bootstrap` and `-QtRoot` remain supported for compatibility.

| Windows option | Meaning |
|---|---|
| `-c`, `--config NAME` | CMake configuration: Release (default), Debug, RelWithDebInfo or MinSizeRel |
| `-b`, `--build-dir PATH` | Build directory; defaults to `build`, or a local directory for a network workspace |
| `--package-dir PATH` | Deployment directory (default: `package/kinetiqo-trainer`) |
| `--qt-root PATH` | Qt MSVC kit; otherwise use `QT_ROOT_DIR` or auto-detection |
| `-g`, `--generator NAME` | `auto` (default), `ninja` or `vs` |
| `--jobs N` | Positive parallel compile job count (default: CPU count) |
| `-v`, `--version VER` | Override the application version |
| `--clean` | Remove build and deployment directories before building |
| `--skip-tests` | Skip CTest and bridge tests |
| `--skip-deploy` | Skip Qt runtime deployment; cannot be combined with `--zip` |
| `--force-deploy` | Force full Qt runtime deployment |
| `--zip` | Create the portable Windows ZIP |
| `--run` | Launch the application after building |
| `--bootstrap` | Install missing Rust, Qt and Pillow dependencies; MSVC and CMake are still required |
| `-h`, `--help` | Show help without building |

Bridge cargo tests and its self-test run when the bridge needs rebuilding;
CTest runs on each build unless `--skip-tests` is specified. The Windows build
is native and does not support Docker, Linux, Android, or `build.sh`'s
`--dry-run` option.

Windows CI also checks the command-line interface without building. To run
those checks locally with Windows PowerShell and Python:

```powershell
python -m unittest discover -s tests -p test_windows_build_cli.py -v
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

Build and verify locally using `build.sh`:

```bash
./build.sh builder
```

Build and push the multi-architecture (`linux/amd64,linux/arm64`) image to Docker Hub:

```bash
./build.sh builder --push
```

The CI workflow `.github/workflows/build-and-publish.yml` verifies
`linux/amd64` on `ubuntu-latest` and `linux/arm64` on `ubuntu-24.04-arm`
using `docker/verify-builder.sh` (checking desktop compilers, Qt, locked ANT+
Rust dependencies, plus Android SDK/NDK, JDK 21, Gradle cache, and all 4 Qt
Android ABI kits on `x86_64`). When `DOCKERHUB_TOKEN` is configured on `main`,
CI publishes `kinetiqo/trainer-builder-multiplatform:1.0` and `:latest`
to Docker Hub.

## Windows x64 GUI build (Unified Multiplatform Docker)

Windows x64 is cross-built on Linux inside the unified `linux/amd64` builder image (`kinetiqo/trainer-builder-multiplatform:1.0`, [`docker/Dockerfile`](../docker/Dockerfile), [`docker/windows-builder.lock.json`](../docker/windows-builder.lock.json)) using LLVM `clang-cl`/`lld-link`/`llvm-rc`, an `xwin`-provisioned Microsoft CRT/Windows SDK sysroot, Qt 6.12.1 (`win64_msvc2022_64` + shared `/opt/Qt/current` host tools), and Rust `x86_64-pc-windows-msvc`.

- **Build & package:**
  - `./build.sh builder` (builds the unified `linux/amd64` image; add `--platform linux-arm64` for ARM64)
  - `./build.sh windows-x64` (outputs to `dist/windows-x64/<version>/` and `dist/windows-x64/kinetiqo-trainer-windows-x64-<version>.zip`)
  - Validate on Windows without MSVC/Qt/Rust installed: `.\scripts\test-windows-cross.ps1 -CrossOutputRoot dist/windows-x64 -Version <version>`
- **Host unit tests:** `python -m unittest tests/test_windows_cross_build.py -v`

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

Workflows: `.github/workflows/build-app.yml` for the main desktop and Android
pipeline, and `.github/workflows/build-android.yml` for manual Android-only
and Play bundle runs.

It resolves enabled targets from `platforms.yaml`, resolves the version once,
and runs selected platform jobs. Linux and Android compilation/package logic
comes from `build.sh`; Windows uses `build.ps1`. Both Linux and Android use the
same pinned Docker Hub builder image:
- `linux-amd64`: pulls the image (`linux/amd64`) and runs `./build.sh linux-x64` (ANT+ bridge tests/build, CMake/Ninja, CTest, smoke tests, and AppImage packaging).
- `linux-arm64`: pulls the same Docker Hub image (`linux/arm64`) on `ubuntu-24.04-arm` and runs `./build.sh linux-arm64`.
- `android-phone` / `android-tv`: pull the same Docker Hub image (`linux/amd64`) and run `./build.sh android-phone` / `./build.sh android-tv`. The script creates an ephemeral development key in the runner workspace, then compiles, signs, and verifies all four ABI APKs (`armv7`, `arm64`, `x86_64`, `x86`) with no per-run JDK/SDK/Qt bootstrap.
- `windows-x64`: uses `windows-2022`, native MSVC 2022, Rust MSVC and Qt 6.12.1;
  it runs `build.ps1 --version <resolved-version> --zip --jobs 2` to build/test the
  GUI, deploy a curated Qt runtime with `windeployqt`, stage the ANT+ sidecar,
  and verify the version metadata and ZIP contents.

Each Linux job uses the Rust/Cargo, Qt 6.12.1 and AppImage tools already embedded in the builder image.
GitHub Actions caches the compressed builder image tarball per runner architecture
and `version_builder.txt` tag (via `actions/cache@v5` and `zstd`), so `linux-amd64`,
`windows-x64`, `android-phone`, and `android-tv` share the cached `X64` image. It also
caches Cargo/bridge outputs (`.cache/cargo` on Linux, `.cache/cargo-windows-x64` on
Windows x64), `ccache` (`.cache/ccache`), and split Android Gradle caches
(`.cache/gradle`). Cargo runs with `--locked`. The Linux jobs configure and
compile the Qt application, run the C++ integration/unit suite with CTest, and
perform an offscreen startup smoke test before packaging the self-contained
AppImage. No per-run apt installation or linuxdeploy download is required.
The Windows job runs `build.ps1`, which owns the Rust bridge tests/build, CMake
compile, CTest run, runtime deployment, package verification, and ZIP creation.
The builder-image workflow continues to use Docker's Buildx action for
multi-architecture publishing and GitHub Actions layer-cache support; the
Dockerfile remains the single source for builder contents.
Documentation-only pull requests run the documentation validation workflow
without scheduling the full application build matrix. Main-branch pushes still
run the app workflow so `/release` commits are handled consistently.

Successful desktop jobs upload:
- `kinetiqo-trainer-linux-x64` (AppImage)
- `kinetiqo-trainer-linux-arm64` (AppImage)
- `kinetiqo-trainer-windows-x64`

The Linux artifacts are self-contained AppImages with the Qt runtime and required Qt plugins bundled. The AppImage is built with the official Kinetiqo logo and Qt runtime deployment. The Windows artifact is a ZIP containing the GUI executable, ANT+ bridge sidecar, and curated Qt runtime. These per-run CI artifacts are retained for 90 days; public, versioned releases are published separately when a `main` commit message contains `/release`.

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
Ordinary main-branch commits run CI without publishing a release. Pushing a
`vMAJOR.MINOR.PATCH` tag still runs the build workflow, but it no longer
publishes a GitHub Release; only the `/release` commit message on `main` does.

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

### Docker cannot pull or push the image
For pulls from Docker Hub, check network access or rate limits; authenticate with `./build.sh builder --push` or `docker login` using a Docker Hub username and access token (`DOCKER_USERNAME` / `DOCKER_TOKEN`).

### Local ARM64 build fails on an x64 host
Confirm Docker Buildx and QEMU/binfmt support. The local script pulls/runs the
ARM64 variant of the shared image; an x64 host needs emulation for that target.
The application CI instead uses a native ARM64 runner, so QEMU is not involved
in the application compile or smoke test. QEMU is used separately by the
builder-image workflow to verify the ARM64 Dockerfile build on its x64 runner.

### Docker resources after a failed build
`build.sh` runs build containers with `--rm`. If a local builder-image build
fails, its exit trap removes `kinetiqo-builder` only when this invocation
created it, which also removes that Buildx instance's container and cache
volume. A pre-existing `kinetiqo-builder` is retained. The trap also removes
new local builder image tags from the failed build or restores their previous
image IDs, while leaving tags that were already present intact. Host bind-mounted
Cargo, Gradle and Ccache directories are preserved. A failed `--push` can leave
an image already uploaded to Docker Hub; remote tags are not deleted
automatically.

### Permission errors in build output
On Linux, `build.sh` runs the container with the current UID/GID. If an old
build directory was created by root, remove it or correct its ownership.

### Qt package/configuration missing
Rebuild the local builder from `docker/Dockerfile` with `./build.sh builder` (which also runs `/usr/local/bin/verify-builder`). To publish an updated multi-architecture image to Docker Hub, run `./build.sh builder --push` or push `docker/` changes to `main`.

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

`version_app.txt` is the **single source of truth** for the release baseline.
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
the baseline from `version_app.txt`.

To bump the application baseline, edit **only** `version_app.txt`, for example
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

The documentation coverage check is intended to gate implementation changes. A version-only update to `version_app.txt` or `version_builder.txt` is release metadata and does not require a separate Markdown edit; changes to CMake configuration, build scripts, application source, tests, packaging, or workflows still require a documentation review/update where relevant. On feature-branch pushes, CI compares the complete branch against its merge base with `main`, so documentation may be committed separately from implementation without causing a false failure on an individual push. Pull requests use the same branch-wide comparison; pushes to `main` validate the pushed commit range.
