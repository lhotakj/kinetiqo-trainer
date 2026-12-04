# Kinetiqo Trainer Build Guide

This document describes the single shared Qt 6 build image, local build scripts,
CI jobs, platform support, artifact layout, and troubleshooting.

## Build architecture

Kinetiqo Trainer uses **one versioned, multi-architecture Linux builder image**:

`ghcr.io/lhotakj/kinetiqo-trainer-builder:ubuntu24.04-qt6`

The image is built once from `docker/Dockerfile`, verified for both
`linux/amd64` and `linux/arm64`, then published as one multi-platform
OCI image index to GitHub Container Registry (GHCR). Docker selects the
matching image architecture when pulled/run on x64 or ARM64.

The application CI and local `build.sh` both consume this same image.
They do not build a separate copy of the builder image for each application
build. Rebuild the image only when the Dockerfile or its toolchain/dependency
inputs change.

### Platform build strategy

| Application target | Build environment | Notes |
|---|---|---|
| Linux x64 | Shared image, `linux/amd64` | Native container build |
| Linux ARM64 | Same shared image, `linux/arm64` | Native on the `ubuntu-24.04-arm` CI runner; QEMU is only needed for local x64 hosts |
| Windows x64 GUI | Windows Server + MSVC 2022 + Qt 6 | Native Windows CI job; not cross-compiled by the Linux image |

The shared image is a Linux Qt development environment. It does not contain
the Windows MSVC toolchain or a Windows Qt kit. Windows is deliberately built
on a native Windows runner to produce a supported MSVC Qt application.

## Quick start: local Linux build

Prerequisites:
- Rust stable toolchain (rustup/cargo) for the ANT+ USB bridge
- Docker Engine or Docker Desktop with Linux containers enabled
- Git and Bash (Linux, macOS, WSL2, or Git Bash)
- Network access to GHCR for the published builder image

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

The build directories are on the host and persist between runs. CMake/Ninja
incremental builds therefore work normally. The container runs with the host
UID/GID on Linux to avoid root-owned build outputs.

## Build script options

```text
./build.sh [options]

-p, --platform <target>  linux-x64 (default) or linux-arm64
    --image <ref>        Override the shared builder image
    --rebuild-image      Rebuild the shared image locally for the selected architecture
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

# Rebuild the shared image locally, then compile x64
./build.sh --rebuild-image

# Rebuild ARM64 image locally, then compile ARM64
./build.sh --platform linux-arm64 --rebuild-image

# Use a custom parallelism level
./build.sh --jobs 6

# Use a locally available image without contacting GHCR
./build.sh --no-pull
```

To use a different published image tag:

```bash
KINETIQO_BUILDER_IMAGE=ghcr.io/lhotakj/kinetiqo-trainer-builder:ubuntu24.04-qt6 ./build.sh
```

If GHCR requires authentication for your account/package, authenticate with
a GitHub token that has `read:packages` permission:

```bash
echo "$GHCR_READ_TOKEN" | docker login ghcr.io -u YOUR_GITHUB_USERNAME --password-stdin
```

Do not commit the token or put it in shell history.

## Windows x64 GUI build

Windows x64 is built natively using:
- Rust stable (MSVC target) for the ANT+ USB bridge
- Windows Server 2022
- Visual Studio 2022 / MSVC x64
- Qt 6.8.3 desktop kit (`win64_msvc2022_64`) with Qt Connectivity
- CMake and Ninja/Visual Studio generator

The GitHub Actions workflow tests and builds `antplus-bridge` with the native Rust toolchain, installs the Qt kit, configures CMake, stages the bridge beside the GUI, compiles the GUI, runs `windeployqt` and uploads
`kinetiqo-trainer-windows-x64.zip`.

The Linux builder image is not used for this target: it is not a Windows
cross-compilation image. A local native Windows build can be performed from
a Developer PowerShell after installing the same Qt/MSVC kit:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="$env:QT_ROOT_DIR"
cmake --build build --config Release --parallel
& "$env:QT_ROOT_DIR/bin/windeployqt.exe" --release --compiler-runtime --dir package build/Release/kinetiqo-trainer.exe
```

The deployed folder contains the executable and the Qt runtime/plugin files
needed to launch the GUI. Zip that folder to distribute it.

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

The CI workflow `.github/workflows/build-and-publish.yml`:
1. Verifies the Dockerfile builds for both architectures.
2. Publishes one multi-platform image tag to GHCR after both checks pass.
3. Uses BuildKit GitHub Actions cache to avoid rebuilding unchanged layers.

The published image tag is intentionally stable for the Ubuntu 24.04 / Qt 6
toolchain. The Dockerfile is the source of truth for compiler and package
versions. If a breaking toolchain change is introduced, publish a new versioned
tag rather than silently changing the meaning of an old immutable release tag.

## CI application builds and artifacts

Workflow: `.github/workflows/build-app.yml`

It has three independent jobs:
- `linux-amd64`: pulls the shared image and builds Linux x64.
- `linux-arm64`: pulls the same image and builds Linux ARM64 on a native `ubuntu-24.04-arm` runner.
- `windows-x64`: installs native Qt/MSVC and builds the Windows GUI.

Successful jobs upload:
- `kinetiqo-trainer-linux-x64` (AppImage)
- `kinetiqo-trainer-linux-arm64` (AppImage)
- `kinetiqo-trainer-windows-x64`

The Linux artifacts are self-contained AppImages with the Qt runtime and required Qt plugins bundled. The AppImage is built with the official Kinetiqo logo and Qt runtime deployment. The Windows artifact is a ZIP containing the GUI executable and deployed Qt runtime. These per-run CI artifacts are retained for 90 days; public, versioned releases are published separately when a `vMAJOR.MINOR.PATCH` tag is pushed.

## GitHub Releases

Releases are created only when a commit pushed to `main` explicitly opts in
with `/release` in its commit message. Ordinary commits continue to run the
continuous build without publishing a release.

Example:

```bash
git commit -m "Prepare next desktop release /release"
git push origin main
```

The release-command workflow reads the `MAJOR.MINOR` baseline from
`version.txt`, finds the highest existing matching `vMAJOR.MINOR.PATCH` tag,
creates the next patch tag on that exact commit, and explicitly dispatches the
application workflow against the new tag. It uses GitHub Actions' token for
both operations, so no personal access token is required. The ordinary main
branch build is skipped for `/release` commits to avoid building the same
commit twice.

The tag uses `vMAJOR.MINOR.PATCH`. The tagged build takes the release version
directly from the tag, compiles all three platforms, and only starts the
release job after Linux x64, Linux ARM64 and Windows x64 have all passed.
A failed or missing platform prevents publication.

The release job downloads all three CI artifacts, verifies that each expected
package exists, generates a `SHA256SUMS` manifest and publishes one GitHub
Release containing:

- Linux x64 self-contained AppImage
- Linux ARM64 self-contained AppImage
- Windows x64 ZIP with the Qt runtime
- SHA-256 checksum manifest

GitHub generates the release notes from the changes since the previous tag;
`.github/release.yml` groups them by feature, fix, documentation and
maintenance labels. Release notes and downloads are available from
[GitHub Releases](https://github.com/lhotakj/kinetiqo-trainer/releases).

To verify a downloaded asset on Linux:

```bash
sha256sum -c SHA256SUMS
chmod +x kinetiqo-trainer-linux-x64-0.4.0.AppImage
```

Do not move an existing version tag to a different commit. Publish a new patch
version instead.

## Troubleshooting

### Docker cannot pull the image
Check GHCR authentication and package visibility. Use `docker login ghcr.io`
with a token carrying `read:packages`, then retry.

### Local ARM64 build fails on an x64 host
Confirm QEMU/binfmt support and use Docker Buildx. The hosted application CI
uses a native ARM64 runner, so QEMU is not involved in that CI build.

### Permission errors in build output
On Linux, `build.sh` runs the container with the current UID/GID. If an old
build directory was created by root, remove it or correct its ownership.

### Qt package/configuration missing
Rebuild the shared image after changing `docker/Dockerfile`:
`./build.sh --rebuild-image`. CI publishes the shared tag only after both
architecture image builds pass.

### Windows executable starts but reports missing Qt DLL/plugin
Use the packaged directory generated by `windeployqt`, not the bare
`.exe`. Keep the Qt version and compiler kit consistent with the build.

## Source layout

- `build.sh` — local Linux x64/ARM64 build driver
- `docker/Dockerfile` — single multi-architecture Linux Qt builder image
- `.github/workflows/build-and-publish.yml` — verifies and publishes the image
- `.github/workflows/build-app.yml` — builds and packages all application targets
- `docs/BUILDING.md` — this guide


## Automatic versioning

`version.txt` is the **single source of truth** for the release baseline.
Keep its value in `MAJOR.MINOR.PATCH` form (for example `0.3.0`). The
patch component in this file is a baseline placeholder; each build resolves
its own patch/build identifier using the same convention as Cmdiqo.

| Build context | Resolved version | Example |
|---|---|---|
| Local build | `MAJOR.MINOR.devel+HEX_TIMESTAMP` | `0.3.devel+6A9C0B2D` |
| GitHub Actions | `MAJOR.MINOR.GITHUB_RUN_NUMBER` | `0.3.127` |
| Explicit override | Supplied version | `0.3.5` |

The timestamp is the Unix epoch in uppercase hexadecimal, matching
`development/update_version.py` in Cmdiqo. GitHub Actions uses the workflow
run number as the third numeric component. No source file needs a manual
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
from `0.3.0` to `0.4.0`. Do not edit the CMake project version separately.

## Build summary and downloads

At the end of each application workflow, the **Build deliverables summary**
job writes a Markdown table to the GitHub Actions run summary. It reports the
resolved version and commit, status of each platform, and individual download
links for every artifact successfully uploaded:

- Linux x64 `.AppImage` (Qt runtime and official Kinetiqo logo bundled)
- Linux ARM64 `.AppImage` (Qt runtime and official Kinetiqo logo bundled)
- Windows x64 GUI `.zip` (includes Qt runtime deployment)

Artifacts are retained for 90 days. The links are repository-access controlled
and open the specific artifact download from that workflow run. If a platform
job fails, the summary still runs and marks that deliverable as unavailable
rather than presenting a broken download link.
