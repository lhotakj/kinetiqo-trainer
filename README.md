<p align="center">
  <img src="https://raw.githubusercontent.com/lhotakj/kinetiqo/main/src/kinetiqo/web/static/img/kinetiqo_logo.png" width="88" alt="Kinetiqo logo">
</p>

<h1 align="center">Kinetiqo Trainer</h1>

<p align="center">
  A focused companion for structured indoor cycling workouts.
</p>

<p align="center">
  <a href="https://github.com/lhotakj/kinetiqo-trainer/releases/latest">Latest release</a>
  ·
  <a href="https://github.com/lhotakj/kinetiqo-trainer/releases">All releases</a>
  ·
  <a href="docs/USAGE.md">User guide</a>
  ·
  <a href="docs/BUILDING.md">Build guide</a>
  ·
  <a href="concepts/android-port.md">Android / Android TV concept</a>
</p>

Kinetiqo Trainer is a native C++20 / Qt 6 desktop application for importing,
organizing and running structured indoor-cycling workouts. Workout definitions,
training sessions and provider configuration are stored locally; Garmin Connect
and Strava uploads are opt-in integrations.

## Downloads

Every published GitHub Release contains the supported desktop packages:

| Platform | Download format |
|---|---|
| Linux x64 | Self-contained AppImage |
| Linux ARM64 | Self-contained AppImage |
| Windows x64 | ZIP with the application, ANT+ bridge and curated Qt runtime |

Go to [Latest release](https://github.com/lhotakj/kinetiqo-trainer/releases/latest),
download the asset for your platform, and verify it against the included
`SHA256SUMS` file. Keep the complete extracted Windows folder together; its
DLLs and plugin folders are part of the portable runtime. Linux users should mark
the AppImage executable before launching it:

```bash
chmod +x kinetiqo-trainer-linux-x64-*.AppImage
./kinetiqo-trainer-linux-x64-*.AppImage
```

For systems without FUSE support, try `APPIMAGE_EXTRACT_AND_RUN=1`.

## What it does

- **Workout library** — local SQLite library, workout profile and FTP setting.
- **Workout import** — import structured workouts from ZWO and supported FIT workout files.
- **Workout execution and recording** — timed intervals, pause/resume, telemetry samples, activity summaries and laps.
- **Power and cadence coaching** — FTP-derived targets, ±10% power cues, cadence-range cues and optional rate-limited audio.
- **Smart-trainer ERG control** — Bluetooth FTMS Fitness Machine Control Point and ANT+ FE-C target-power control when the trainer supports and accepts commands.
- **Bluetooth sensors** — discover and connect compatible FTMS, CSC, Cycling Power and Heart Rate services.
- **ANT+ sensors** — USB ANT+ bridge for supported heart-rate, bicycle-power and FE-C fitness-equipment profiles.
- **FIT export** — encode and save recorded activities as FIT files.
- **Garmin Connect integration** — unofficial Garmin SSO/MFA-based authentication and FIT upload, with manual/re-upload and optional automatic upload.
- **Strava integration** — official Strava API v3 OAuth2 authorization and FIT upload, with manual/re-upload and optional automatic upload.
- **Provider status** — separate Garmin and Strava indicators in the Activities list, including pending, syncing, uploaded, failed and disabled states.

Garmin's upload transport uses undocumented Garmin Connect endpoints and is
not Garmin-approved. Strava uploads require the user's own Strava API
application credentials and `activity:write` authorization. See the integration
documentation before enabling either provider.

## Getting started

1. Download the package for your operating system from [Latest release](https://github.com/lhotakj/kinetiqo-trainer/releases/latest).
2. Launch Kinetiqo Trainer and set your FTP.
3. Import a `.zwo` or supported FIT workout.
4. Scan for Bluetooth sensors or a USB ANT+ receiver and connect the devices you use.
5. Open a workout and start your session.
6. If desired, configure Garmin Connect or Strava from **Integrations**.

See the [User guide](docs/USAGE.md) for setup, workouts, activity history and
provider configuration. [Workout control and coaching](docs/WORKOUT_CONTROL.md)
describes ERG commands and coaching thresholds. [Garmin integration notes](docs/GARMIN_UNOFFICIAL_UPLOAD.md)
explain the unofficial endpoint and its limitations. The [Strava API guide](docs/STRAVA_API.md)
documents OAuth, upload processing and rate-limit behavior.

## Connectivity and compatibility

Bluetooth support currently includes FTMS Indoor Bike Data, FTMS trainer control,
Cycling Speed and Cadence, Cycling Power and Heart Rate services. Exact values
depend on the characteristics exposed by the device.

ANT+ requires a compatible USB receiver and a licensed ANT+ network key supplied
by the user. The bridge supports heart-rate, bicycle-power and FE-C fitness
equipment; FE-C trainers can receive acknowledged Data Page 49 target-power
commands. Standalone ANT+ speed/cadence profiles are not currently supported.
Trainer control is only considered available when the selected trainer/control
channel accepts the relevant command.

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

Linux builds use the shared multi-architecture Qt builder image. Windows x64 is
built natively with MSVC 2022 and Qt 6. See the [Build guide](docs/BUILDING.md)
for prerequisites, CI, packaging and releases.

## Project structure

- `src/` — Qt desktop UI, workout domain, sensors, recording and integrations
- `antplus-bridge/` — Rust USB ANT+ sidecar
- `packaging/` and `resources.qrc` — desktop packaging and application assets
- `docker/` and `build.sh` / `build.ps1` — build tooling
- `.github/workflows/` — platform builds, releases and documentation validation
- `platforms.yaml` — per-branch CI platform selection
- `.agents/skills/` — coding-agent workflows and repository conventions
- `docs/` — user, build and implementation documentation
- `concepts/` — future architecture proposals, including Android and Android TV


## Android builds

Android phone/tablet and Android TV build, ADB installation, Windows emulator testing and Google Play deployment instructions are documented in [docs/ANDROID.md](docs/ANDROID.md). The Android CI workflow produces separate development-signed ARM64 APK artifacts.
