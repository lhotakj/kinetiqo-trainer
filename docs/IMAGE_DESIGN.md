# Builder and application packaging design

## Scope

Kinetiqo Trainer is a native Qt 6 desktop application. The Linux builder image
is a development environment, not a runtime image. It supports Linux amd64 and
arm64; Windows x64 is compiled natively on a Windows runner with MSVC and the
matching Qt kit.

The desktop UI uses Qt Widgets and a custom-painted workout profile. It does
not currently use Qt Charts.

## Application dependencies

The CMake project links these Qt modules:

- Qt Widgets — desktop interface and workout profile.
- Qt SQL — local SQLite workout library and FTP setting.
- Qt XML — ZWO workout import.
- Qt Bluetooth — BLE discovery and sensor telemetry.
- Qt TextToSpeech and Multimedia — optional system voice coaching.

Qt's MOC/UIC/RCC tools are provided by the Qt development packages. The
SQLite Qt SQL driver and Bluetooth runtime plugins must be present in the
packaged application.

## Shared Linux builder

The same multi-architecture image is used for both Linux targets:

`kinetiqo/trainer-builder-multiplatform:ubuntu24.04-qt6-v1.0`

It is built from `docker/Dockerfile`, verified for amd64 and arm64, then
published as one OCI image index to Docker Hub. Linux application builds pull
the matching platform image. Windows is built separately using native MSVC.

## Runtime packaging

Linux packages are built as architecture-specific AppImages. linuxdeploy and
its Qt and AppImage plugins collect the application, Qt libraries, platform
plugins, SQL drivers, desktop entry and icon. The AppImage uses the official
Kinetiqo logo sourced from:

`lhotakj/kinetiqo/src/kinetiqo/web/static/img/kinetiqo_logo.png`

The original PNG is committed as `packaging/kinetiqo-trainer.png` and embedded
directly into the Qt resource system, so the app icon works in both the Windows
ZIP and Linux AppImages. The same PNG is used for Linux desktop integration.

The Windows package uses `windeployqt` with the following deployment profile:

```powershell
windeployqt --release --compiler-runtime --no-translations --no-opengl-sw --no-system-d3d-compiler --dir <package> <application.exe>
```

The current GUI is a Qt Widgets application. It embeds its PNG logo as a Qt
resource, uses SQLite as its only SQL backend, and does not use Qt Quick, SVG
rendering, external GIF/ICO/JPEG images, touch input, or OpenGL widgets. CI
therefore removes the unused Qt SVG module, SVG/icon and image-format plugins,
extra SQL drivers, touch plugin, translation catalogs, and software OpenGL
fallback. It also omits the software renderer's D3D compiler dependency.

The deployment retains the core Qt libraries, Bluetooth and Network runtime,
Windows platform plugin, SQLite driver, network-information and TLS plugins,
Windows style plugin, compiler runtime, application executable and
`antplus-bridge.bin` sidecar. The CI package check verifies both required and
excluded files in the final ZIP. The final v0.7.0 Windows package measures 13.6 MB compressed, compared with
25.7 MB for v0.6.0 (approximately 47% smaller).

AppImages still rely on system glibc and graphics drivers. They bundle Qt and
application dependencies, not a complete Linux operating system.

## Reproducibility and hardening

Before treating the builder as fully reproducible:

1. Pin the Ubuntu base image to a multi-architecture digest.
2. Pin apt packages to exact versions for both architectures.
3. Record the Qt patch version from `qmake6 -query QT_VERSION`.
4. Pin third-party GitHub Actions to full commit SHAs.
5. Keep checksums for downloaded packaging tools in the CI workflow.
6. Test each AppImage on native x64 and ARM64 machines and on more than one
   supported distribution.
7. Test BLE discovery and reconnect behavior with actual hardware.

## Caching

BuildKit cache mounts reduce apt download and metadata work. GitHub Actions
caches the builder image layers. Application build directories are separate
from the builder image and are not baked into it.
