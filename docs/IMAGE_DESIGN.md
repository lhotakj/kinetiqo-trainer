# Builder image design

## Scope

The image is a Linux C++/Qt build environment, not a runtime image. It supports
Linux amd64 and arm64. Windows/MSVC is built on a Windows runner using a native
Qt kit; do not pretend that an Ubuntu container is a Windows compiler.

## Qt modules

- Qt Core and Widgets: `qt6-base-dev`
- Qt Bluetooth / Connectivity: `qt6-connectivity-dev`
- Qt Charts: `libqt6charts6-dev`
- Qt tools, MOC, UIC, RCC: `qt6-tools-dev` and `qt6-tools-dev-tools`
- Qt SQL SQLite driver is supplied by the Qt SQL package set; validate the
  plugin at runtime in the application CI.

## Dependency strategy

Qt is installed from Ubuntu 24.04 packages for the first image iteration.
vcpkg is bootstrapped at a pinned commit for libraries that are not provided
by the base image. Do not install a second copy of Qt through vcpkg in the same
build unless the application deliberately switches to a fully vcpkg-managed
Qt installation.

## Reproducibility follow-up

Before declaring the image production-ready:
1. Pin `ubuntu:24.04` to a multi-arch manifest digest.
2. Pin apt package versions for amd64 and arm64.
3. Record exact Qt patch version from `qmake6 -query QT_VERSION`.
4. Pin GitHub Actions to full commit SHAs.
5. Build and execute a minimal Qt Widgets + Bluetooth + Charts smoke app on
   both architectures.
6. Verify Qt platform plugins and runtime shared-library resolution.
7. Test BLE permissions and runtime behavior on actual Linux hardware.

## Caching

BuildKit cache mounts speed apt installation. GitHub Actions cache stores
intermediate build layers. Application builds should mount ccache and keep
their own vcpkg binary cache separate from the builder image.
