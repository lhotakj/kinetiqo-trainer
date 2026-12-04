# Kinetiqo Trainer

Native C++20 / Qt 6 desktop application for indoor cycling workouts.

## Implemented in v0.2

- Qt 6 desktop workout library backed by SQLite
- Import of basic Zwift ZWO workout structure into executable intervals
- Persisted interval timeline with duration and FTP-relative power targets
- Workout execution engine with start, pause, resume, stop, elapsed time and interval/overall countdowns
- Interpolated target power for ramp intervals
- Execution screen showing current interval, target watts, interval timeline, current power, cadence and heart rate
- Telemetry input API for a future ANT+/Bluetooth sensor adapter

**Sensor values are intentionally shown as unavailable until a real device adapter is connected.** The UI does not fabricate live readings. ANT+/Bluetooth pairing, trainer control, workout recording and Garmin upload are not implemented yet.

## Build with Docker

    docker buildx build --platform linux/amd64 -f docker/Dockerfile -t kinetiqo-qt6-builder:local --load .
    docker run --rm -v "$PWD:/workspace" -w /workspace kinetiqo-qt6-builder:local bash -lc 'cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build --parallel'

## Local build

Requires CMake 3.21+, a C++20 compiler, and Qt 6 development packages
(Qt Widgets, Qt SQL with SQLite driver, and Qt XML).

    cmake -S . -B build -G Ninja
    cmake --build build --parallel

## Layout

- src/ — application source and workout engine
- docker/ — multi-architecture Linux builder image
- .github/workflows/ — builder image and application CI
