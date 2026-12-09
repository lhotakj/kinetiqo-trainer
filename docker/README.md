# Linux builder image

The v2 multi-architecture builder is published as:

`ghcr.io/lhotakj/kinetiqo-trainer-builder:ubuntu24.04-qt6-v2`

The previous `ubuntu24.04-qt6` tag remains unchanged for rollback and older
branches. The v2 image contains Ubuntu 24.04 native build dependencies, Qt 6
development packages, Rust stable/Cargo, and checksum-verified,
architecture-specific linuxdeploy AppImage tooling.

## Package inventory

`apt-packages.txt` is the auditable list of Ubuntu build packages. Keep it
minimal and add a package only when a source/build/package step requires it.
The image intentionally does not bootstrap vcpkg because the application
CMake project does not currently consume it.

The ANT+ bridge dependency graph is locked in
`antplus-bridge/Cargo.lock`; CI and local builds use Cargo's `--locked`
mode so dependency resolution cannot silently drift between runs.

## Build locally

```bash
docker buildx build --platform linux/amd64 -f docker/Dockerfile \
  -t kinetiqo-trainer-builder:ubuntu24.04-qt6-v2 --load .
docker run --rm -v "$PWD:/workspace" -w /workspace kinetiqo-trainer-builder:ubuntu24.04-qt6-v2 /usr/local/bin/verify-builder
```

For ARM64 on an x64 host, install binfmt/QEMU first, then build with
`--platform linux/arm64`. A native ARM64 machine can build without QEMU.

## Rollback

Set `KINETIQO_BUILDER_IMAGE` (local) or `BUILDER_IMAGE` (CI) back to
`ghcr.io/lhotakj/kinetiqo-trainer-builder:ubuntu24.04-qt6`. Do not overwrite
the old tag while validating v2.
