# Kinetiqo Trainer

Native C++20 / Qt 6 desktop application for indoor cycling workouts.

This project is under active development. The initial application slice provides
a desktop shell, a local SQLite workout library, FTP settings, and basic Zwift
ZWO workout import. ANT+/Bluetooth sensor integration, workout execution, live
telemetry, and Garmin upload are planned and are not implemented yet.

## Implemented

- Qt 6 Widgets desktop shell
- SQLite database in the platform application-data directory
- Workout library ordered newest-first
- Basic ZWO workout import and duration extraction
- Editable FTP setting (default 200 W)

## Build with Docker

    docker buildx build --platform linux/amd64 -f docker/Dockerfile -t kinetiqo-qt6-builder:local --load .
    docker run --rm -v "$PWD:/workspace" -w /workspace kinetiqo-qt6-builder:local bash -lc 'cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build --parallel'

## Local build

Requires CMake 3.21+, a C++20 compiler, and Qt 6 development packages
(Qt Widgets, Qt SQL with SQLite driver, and Qt XML).

    cmake -S . -B build -G Ninja
    cmake --build build --parallel

## Layout

- src/ — application source
- docker/ — multi-architecture Linux builder image
- .github/workflows/ — builder image and application CI
