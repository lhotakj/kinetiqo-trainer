# Kinetiqo Trainer

Native C++20 / Qt 6 desktop application for indoor cycling workouts.

## Implemented in v0.2

- Qt 6 desktop workout library backed by SQLite
- Import of basic Zwift ZWO workout structure into executable intervals
- Persisted interval timeline with duration and FTP-relative power targets
- Workout execution engine with start, pause, resume, stop, elapsed time and interval/overall countdowns
- Interpolated target power for ramp intervals
- Execution screen showing current interval, target watts, interval timeline, current power, cadence and heart rate
- Bluetooth Low Energy discovery and connection UI\n- Bluetooth FTMS Indoor Bike Data parsing for trainer power/cadence/heart rate\n- Bluetooth CSC cadence sensor support with crank-event cadence calculation\n- Bluetooth Heart Rate Service support, including 8-bit and 16-bit heart-rate values\n- Live telemetry wired into the workout execution engine

**Bluetooth sensor integration is implemented for standard BLE FTMS, CSC and Heart Rate Service devices.** Actual compatibility depends on which services your devices advertise. ANT+ support, trainer resistance control, workout recording and Garmin upload are not implemented yet.

## Build with Docker

    docker buildx build --platform linux/amd64 -f docker/Dockerfile -t kinetiqo-qt6-builder:local --load .
    docker run --rm -v "$PWD:/workspace" -w /workspace kinetiqo-qt6-builder:local bash -lc 'cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build --parallel'

## Local build

Requires CMake 3.21+, a C++20 compiler, and Qt 6 development packages
(Qt Widgets, Qt SQL with SQLite driver, Qt XML, and Qt Bluetooth).

    cmake -S . -B build -G Ninja
    cmake --build build --parallel

## Layout

- src/ — application source and workout engine
- docker/ — multi-architecture Linux builder image
- .github/workflows/ — builder image and application CI
