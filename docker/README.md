# Kinetiqo Trainer Unified Builder Image

Kinetiqo Trainer uses **one unified Docker builder image** hosted on Docker Hub:

- **Repository:** `kinetiqo/trainer-builder-qt6`
- **Pinned tag:** `kinetiqo/trainer-builder-qt6:ubuntu24.04-qt6-v<version_builder.txt>` (currently `ubuntu24.04-qt6-v6.1`, and `:latest`)
- **Dockerfile:** [`docker/Dockerfile`](Dockerfile)

Both GitHub Actions (`.github/workflows/build-app.yml`, `.github/workflows/build-android.yml`) and local developer runs (`./build.sh`) consume this same image so every Linux and Android artifact is compiled against identical, pinned toolchains.

The v6.1 builder adds static OpenSSL 3.5.10 `libcrypto` builds for all Android
ABIs, in addition to the Qt speech/multimedia modules and Linux
speech-dispatcher runtime libraries. Build and publish v6.1 before using CI or
pulling the new tag.

## What is inside

| Component | `linux/amd64` (Unified Fat Image) | `linux/arm64` |
|---|---|---|
| Base OS & compilers | Ubuntu 24.04, GCC/G++, CMake, Ninja, `ccache`, Perl, `apt-packages.txt` | Ubuntu 24.04, GCC/G++, CMake, Ninja, `ccache`, Perl, `apt-packages.txt` |
| Desktop Qt 6 | Official Qt `6.12.1` (`linux_gcc_64` + `qtconnectivity`, `qtspeech`, `qtmultimedia`) | Official Qt `6.12.1` (`linux_gcc_arm64` + the same modules) |
| Rust toolchain | Rust `1.100.1` + Cargo (`--locked` ANT+ bridge builds) | Rust `1.100.1` + Cargo (`--locked` ANT+ bridge builds) |
| AppImage tooling | Checksum-pinned `linuxdeploy` + `qt` + `appimage` plugins (`x86_64`) | Checksum-pinned `linuxdeploy` + `qt` + `appimage` plugins (`aarch64`) |
| JDK | OpenJDK 21 (`openjdk-21-jdk-headless`, `keytool`, `jarsigner`) | — |
| Android SDK & NDK | `platform-tools`, `platforms;android-36`, `build-tools;36.0.0`, `ndk;30.0.16248370` | — |
| Qt Android ABI kits | Qt `6.12.1` for `android_arm64_v8a`, `android_armv7`, `android_x86_64`, `android_x86` (+ `qtconnectivity`, `qtspeech`, `qtmultimedia`) | — |
| Android cryptography | OpenSSL 3.5.10 static `libcrypto.a` and headers for ARMv7, ARM64, x86_64 and x86 | — |
| Gradle seed cache | Pre-warmed at `/opt/gradle-cache` during image build | — |

> **Why Android lives in `linux/amd64`:** Google's Android NDK/build-tools and Qt's prebuilt Linux Android host tools target `x86_64`. Embedding them into the `linux/amd64` variant gives one single image reference (`kinetiqo/trainer-builder-qt6:ubuntu24.04-qt6-v6.1`) that compiles Linux x64, Linux ARM64, Android Phone, Android TV, and Play AABs with zero per-run SDK/Qt bootstrap.

## Managing builds & Docker Hub publishing (`build.sh`)

All Docker builder and artifact builds are driven by [`../build.sh`](../build.sh) in the repository root.

### Target reference

| Command | Local behavior (default) | With `--push` |
|---|---|---|
| `./build.sh builder` | Builds the `linux/amd64` image locally (or `linux/arm64` with `--platform linux-arm64`), loads it, and runs `/usr/local/bin/verify-builder` | Logs in to Docker Hub, creates/uses multi-arch `buildx` builder, builds `linux/amd64,linux/arm64`, and pushes `:ubuntu24.04-qt6-v6.1` + `:latest` |
| `./build.sh linux-x64` | Tests/builds ANT+ bridge, builds C++ app, runs CTest + smoke test, packages `dist/linux/kinetiqo-trainer-linux-x64-<version>.AppImage` | N/A (only `builder` pushes to Docker Hub) |
| `./build.sh linux-arm64` | Same pipeline on `linux/arm64`, outputs `dist/linux/kinetiqo-trainer-linux-arm64-<version>.AppImage` | N/A |
| `./build.sh android-phone` | Compiles, signs, and verifies (`apksigner` + `aapt`) all 4 phone APKs in `dist/phone/` | N/A |
| `./build.sh android-tv` | Compiles, signs, and verifies (`apksigner` + `aapt`) all 4 TV APKs in `dist/tv/` | N/A |
| `./build.sh android` | Runs `android-phone` then `android-tv` | N/A |
| `./build.sh app` | Builds all local deliverables (`linux-x64`, `linux-arm64`, `android-phone`, `android-tv`) into `dist/` | N/A |
| `./build.sh all` | Runs `builder` -> `linux-x64` -> `linux-arm64` -> `android-phone` -> `android-tv` | Pushes multi-arch `builder` to Docker Hub, then compiles all local deliverables |

### Common workflows

```bash
# 1. Build and verify the unified builder image locally
./build.sh builder

# 2. Build multi-arch builder (amd64 + arm64) and push to Docker Hub
./build.sh builder --push

# 3. Build every local artifact (Linux x64, Linux ARM64, Phone APKs, TV APKs)
./build.sh app

# 4. Build only ARMv7 + ARM64 Android TV APKs (e.g. for physical TV sideloading)
./build.sh android-tv --abi armv7,arm64

# 5. Build signed multi-ABI Google Play App Bundles (.aab -> dist/play/)
./build.sh android --abi none --aab

# 6. Full end-to-end release prep: push builder + build all artifacts locally
./build.sh all --push

# 7. Preview Docker commands without executing them
./build.sh all --push --dry-run
```

### Options & environment variables

| Option | Env variable | Default | Purpose |
|---|---|---|---|
| `--push` | — | `false` | Authenticate and push the builder for `linux/amd64,linux/arm64` to Docker Hub; requires `builder` or `all` |
| `-u, --username USER` | `DOCKER_USERNAME` / `DOCKERHUB_USERNAME` | `kinetiqo` | Docker Hub username |
| `-t, --token TOKEN` | `DOCKER_TOKEN` / `DOCKERHUB_TOKEN` | *(prompted on TTY)* | Docker Hub Personal Access Token or password |
| `--org ORG` | `DOCKER_ORG` | `kinetiqo` | Docker Hub organization/namespace |
| `--tag TAG` | `BUILDER_TAG` | `ubuntu24.04-qt6-v<version_builder.txt>` | Builder image tag |
| `--image REF` | `KINETIQO_BUILDER_IMAGE` | `${DOCKER_ORG}/trainer-builder-qt6:${BUILDER_TAG}` | Override full image reference; when pushing, publishes only this reference and does not also push `latest` |
| `--abi LIST` | — | `all` | Comma-separated Android ABIs (`armv7,arm64,x86_64,x86`), `all`, or `none` |
| `--aab` | — | `false` | Build signed multi-ABI `.aab` Play bundle under `dist/play/` |
| `--version VER` | — | `update_version.py` | Explicit `KINETIQO_TRAINER_VERSION` override |
| `--version-code N` | `KINETIQO_ANDROID_VERSION_CODE` | `GITHUB_RUN_NUMBER` or `1` | Android `versionCode` |
| `--no-pull` / `--no-cache` / `--no-verify` | — | `false` | Require matching local images, disable Docker build cache, or skip `verify-builder` |
| `--skip-tests` / `--skip-package` | — | `false` | Faster local iteration for Linux targets |
| `-p, --platform TARGET` | — | *(default: `linux-x64`)* | Select the default Linux target or local builder architecture; explicit target lists must agree |
| `--rebuild-image` | — | `false` | Legacy alias to build the local builder before the default Linux target |
| `--dry-run` | `DRY_RUN` | `false` | Print planned Docker operations without running Docker or changing build outputs |

For interactive use, run `./build.sh builder --push` and enter the token at the
prompt. For automation, export `DOCKER_USERNAME` and `DOCKER_TOKEN` in the
environment or secret store; avoid placing a token literal in shell history.

`./build.sh all` builds one local builder architecture (AMD64 by default),
then uses that local image for matching targets and pulls the other architecture
from Docker Hub as needed. `--no-pull` prevents that fallback, so an all-target
build with only one locally built architecture will stop when it reaches the
other architecture. `./build.sh all --push` publishes the multi-architecture
image first, then pulls and uses both published variants for the artifact builds.
On x64 hosts, Linux ARM64 builds require Docker QEMU/binfmt support; on ARM64
hosts, Android builds still run the AMD64 image and need AMD64 emulation.

## Signing & caches for local Android builds

- **Reusable local keystore:** When `QT_ANDROID_KEYSTORE_PATH` is not set, `./build.sh` generates a persistent development keystore once under `.cache/android/kinetiqo-android-dev.jks` (with credentials in `.cache/android/keystore.env`). Subsequent local builds reuse that key so `adb install -r` upgrades work without uninstalling first.
- **Pre-seeded Gradle cache:** The builder image pre-warms `/opt/gradle-cache` at image-build time. On first run, `./build.sh` seeds `.cache/gradle/` from `/opt/gradle-cache`, so Gradle stays fast and writable under `--user $(id -u):$(id -g)`.
- **Persistent Cargo & Ccache:** Rust crates and C++ object caches are stored in `.cache/cargo/` and `.cache/ccache/`.

## Verification & rollback

Run the built-in toolchain smoke test directly:

```bash
docker run --rm --platform linux/amd64 -v "$PWD:/workspace" -w /workspace \
  kinetiqo/trainer-builder-qt6:ubuntu24.04-qt6-v6.1 /usr/local/bin/verify-builder
```

To temporarily use a different published builder image, set its full reference:

```bash
KINETIQO_BUILDER_IMAGE="$KNOWN_GOOD_BUILDER_IMAGE" ./build.sh linux-x64
```

## Independent Windows x64 cross-builder (Experimental)

Windows x64 cross-builds use a separate `linux/amd64` image (`kinetiqo/trainer-windows-cross-builder:ubuntu24.04-qt6.12.1-xwin-v1.0.0`, [`docker/Dockerfile.windows-cross`](Dockerfile.windows-cross), [`docker/windows-builder.lock.json`](windows-builder.lock.json)) rather than extending `trainer-builder-qt6` or bumping `version_builder.txt`. Building it locally requires explicit `--accept-microsoft-sdk-license`, and `--push` is blocked by default under the lock's distribution policy.
