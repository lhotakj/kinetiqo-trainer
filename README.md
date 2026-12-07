<p align="center">
  <img src="https://raw.githubusercontent.com/lhotakj/kinetiqo/main/src/kinetiqo/web/static/img/kinetiqo_logo.png" width="88" alt="Kinetiqo logo">
</p>

<h1 align="center">Kinetiqo Trainer</h1>

<p align="center">
  A focused desktop companion for structured indoor cycling workouts.
</p>

<p align="center">
  <a href="https://github.com/lhotakj/kinetiqo-trainer/releases/latest">Latest release</a>
  ·
  <a href="https://github.com/lhotakj/kinetiqo-trainer/releases">All releases</a>
  ·
  <a href="docs/USAGE.md">User guide</a>
  ·
  <a href="docs/BUILDING.md">Build guide</a>
</p>

Kinetiqo Trainer is a native C++20 / Qt 6 application for importing, organizing
and running structured cycling workouts. It keeps the workout library and
training profile local to your computer.

## Downloads

Every published GitHub Release contains all supported desktop packages:

| Platform | Download format |
|---|---|
| Linux x64 | Self-contained AppImage |
| Linux ARM64 | Self-contained AppImage |
| Windows x64 | ZIP with the application, ANT+ bridge and curated Qt runtime |

Go to **[Latest release](https://github.com/lhotakj/kinetiqo-trainer/releases/latest)**,
download the asset for your platform, and verify it against the included
`SHA256SUMS` file. Keep the complete extracted Windows folder together; its
DLLs and plugin folders are part of the portable runtime. Linux users should mark the AppImage executable before
launching it:

```bash
chmod +x kinetiqo-trainer-linux-x64-*.AppImage
./kinetiqo-trainer-linux-x64-*.AppImage
```

For systems without FUSE support, try launching with
`APPIMAGE_EXTRACT_AND_RUN=1`.

## What it does

- **Workout library** — keep imported sessions in a local SQLite database.
- **ZWO import** — import the basic Zwift workout structure and executable intervals.
- **Workout execution** — start, pause, resume and stop sessions with elapsed and interval countdowns.
- **Power targets** — calculate FTP-relative targets and interpolate ramp intervals.
- **Live workout coaching** — visual ±10% power feedback and cadence target cues, with optional rate-limited audio alerts.
- **Workout profile** — see the interval sequence and power profile while riding.
- **Bluetooth sensors** — discover and connect compatible BLE devices.
- **ANT+ sensors** — scan USB ANT+ receivers for supported power, heart-rate and FE-C devices.
- **Live telemetry** — read trainer power, cadence and heart rate from supported services.
- **Bluetooth FTMS ERG control** — send workout target power to compatible smart trainers exposing the Fitness Machine Control Point.
- **Bluetooth FTMS ERG control** — send workout target power to compatible smart trainers that expose the Fitness Machine Control Point.
- **Personal FTP** — configure the FTP value used to calculate workout targets.

## Getting started

1. Download the package for your operating system from the [latest release](https://github.com/lhotakj/kinetiqo-trainer/releases/latest).
2. Launch Kinetiqo Trainer.
3. Set your FTP from the library screen.
4. Import a `.zwo` workout.
5. Scan for your Bluetooth trainer or sensors and connect the devices that you use.
6. Open a workout and start your session.

See the **[User guide](docs/USAGE.md)** for the full walkthrough, logging options (`--log-level` / `--loglevel`), and compatibility notes. See **[Workout control and coaching](docs/WORKOUT_CONTROL.md)** for FTMS ERG behavior, cadence targets and feedback thresholds.

## Bluetooth compatibility and scope

Sensor compatibility depends on the services exposed by each physical device.
The current implementation supports:

- Bluetooth FTMS Indoor Bike Data for trainer power, cadence and heart rate.
- Bluetooth CSC cadence sensors, using crank-event cadence calculation.
- Bluetooth Heart Rate Service, including 8-bit and 16-bit heart-rate values.

ANT+ support requires a compatible USB receiver and an ANT+ network key from the ANT+ Adopter programme. The key is entered in the app and stored in local user settings; it must never be committed or shared. The initial ANT+ integration reads heart-rate, bicycle-power and FE-C fitness-equipment telemetry. ANT+ FE-C resistance control is not implemented. Bluetooth FTMS ERG control is available only when the trainer exposes a writable Fitness Machine Control Point and grants control; telemetry-only trainers continue to work without ERG.

## Build from source

Linux x64:

```bash
chmod +x build.sh
./build.sh
```

Linux ARM64:

```bash
./build.sh --platform linux-arm64
```

The Linux builds use the shared multi-architecture Qt builder image.
Windows x64 is built natively with MSVC 2022 and Qt 6. See the
**[Build guide](docs/BUILDING.md)** for prerequisites, local Windows steps,
CI details, packaging and release procedures.

## Project structure

- `src/` — desktop application and workout engine
- `packaging/` — desktop entry and the official Kinetiqo brand asset
- `docker/Dockerfile` — shared multi-architecture Linux builder image
- `build.sh` — local Linux build driver
- `.github/workflows/` — builder publishing, platform builds and releases
- `docs/` — user, build and architecture documentation
