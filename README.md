# Kinetiqo Qt 6 Builder

Reusable, reproducible Linux build environment for Kinetiqo C++/Qt applications.

> This repository is the builder-image source. It is intentionally separate from
> `kinetiqo-trainer`. It does not contain application code.

## Targets

- Linux x86_64 builder image
- Linux ARM64 builder image
- Qt 6 Widgets, Bluetooth/Connectivity, Charts, SQL/SQLite, Network and tools
- C++20, CMake, Ninja, GCC, Git and vcpkg bootstrap
- BuildKit layer caching and immutable image tags

Windows builds should run on GitHub-hosted Windows runners with the matching
Qt/MSVC kit. A Linux Docker image is not a substitute for an MSVC environment.

## Quick start

```bash
docker buildx build \
  --platform linux/amd64 \
  -f docker/Dockerfile \
  -t ghcr.io/lhotakj/kinetiqo-qt6-builder:ubuntu24.04-qt6 \
  --load .
```

For ARM64, use `--platform linux/arm64` (native ARM64 runner recommended).
For multi-platform publication, use `--platform linux/amd64,linux/arm64`
and push to GHCR.

## Use from an application

```bash
docker run --rm \
  -v "$PWD:/workspace" -w /workspace \
  ghcr.io/lhotakj/kinetiqo-qt6-builder:ubuntu24.04-qt6 \
  bash -lc 'cmake -S . -B build -G Ninja -DKINETIQO_BUILD_GUI=ON -DKINETIQO_REQUIRE_GUI=ON && cmake --build build --parallel && ctest --test-dir build --output-on-failure'
```

## Versioning

The initial image uses Ubuntu 24.04 distribution Qt 6 packages. This gives
repeatable package resolution within the Ubuntu release, but is not a promise
that the Qt patch version will never change. The image prints the resolved Qt
version during build. Before production publication, pin the base image by
digest and record the package versions in `docker/apt-packages.lock`.

Tags should include the Ubuntu release and resolved Qt version, for example:
`ubuntu24.04-qt6.4.2-gcc13-v1`.

## Security

- Publish only from protected `main` or signed release tags.
- Use GitHub OIDC / `GITHUB_TOKEN` for GHCR publishing.
- Do not put registry credentials in Docker build arguments.
- Enable Dependabot for GitHub Actions and Docker.
