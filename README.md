# Kinetiqo Trainer

Native C++20 / Qt 6 desktop application for indoor cycling workouts.

## Build

Kinetiqo Trainer uses one shared multi-architecture Qt 6 Linux builder image
for Linux x64 and Linux ARM64, plus a native MSVC/Qt build job for Windows x64.

Quick local Linux build:

```bash
chmod +x build.sh
./build.sh                       # Linux x64
./build.sh --platform linux-arm64
```

The script pulls `ghcr.io/lhotakj/kinetiqo-trainer-builder:ubuntu24.04-qt6`
and builds inside that image. To rebuild the image locally, pass
`--rebuild-image`.

Builds use automatic Cmdiqo-style versioning from `version.txt` and publish a per-run summary with download links for each successful platform artifact. See **[docs/BUILDING.md](docs/BUILDING.md)** for complete instructions,
platform details, Windows build steps, CI artifacts, image lifecycle and
troubleshooting.

## Implemented

- Qt 6 desktop workout library backed by SQLite
- Import of basic Zwift ZWO workout structure into executable intervals
- Persisted interval timeline with duration and FTP-relative power targets
- Workout execution engine with start, pause, resume, stop, elapsed time and interval/overall countdowns
- Interpolated target power for ramp intervals
- MyWhoosh-inspired workout execution layout with interval rail and power profile
- Bluetooth Low Energy discovery and connection UI
- Bluetooth FTMS Indoor Bike Data parsing for trainer power/cadence/heart rate
- Bluetooth CSC cadence sensor support with crank-event cadence calculation
- Bluetooth Heart Rate Service support, including 8-bit and 16-bit heart-rate values
- Live telemetry wired into the workout execution engine

**Bluetooth compatibility depends on the services advertised by each physical
device.** ANT+ support, trainer resistance control, workout recording and
Garmin upload are not implemented yet.

## Build targets

| Target | Build environment |
|---|---|
| Windows x64 GUI | Native Windows 2022 + MSVC 2022 + Qt 6 |
| Linux x64 GUI | Shared Qt 6 builder image |
| Linux ARM64 GUI | Same shared multi-architecture Qt 6 builder image |

## Repository layout

- `src/` — application source and workout engine
- `docker/Dockerfile` — shared multi-architecture builder image
- `build.sh` — local Linux build driver
- `docs/BUILDING.md` — complete build documentation
- `.github/workflows/` — builder image publishing and application CI
