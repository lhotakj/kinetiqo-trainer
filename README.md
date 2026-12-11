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
  <a href="docs/ANDROID.md">Android guide</a>
  ·
  <a href="concepts/android-port.md">Android architecture concept</a>
</p>

Kinetiqo Trainer is a native **C++20 / Qt 6** application for importing,
organizing and running structured indoor-cycling workouts. The primary
experience is a fullscreen desktop application for **Windows and Linux**.
Experimental Android phone/tablet and Android TV packages are also built by
CI. Workout definitions, training sessions, telemetry and provider
configuration are stored locally; Garmin Connect and Strava uploads are
optional integrations.

## Downloads

### Desktop releases

Every published GitHub Release contains the supported desktop packages:

| Platform | Download format | Architecture |
|---|---|---|
| Windows | ZIP with application, ANT+ bridge and curated Qt runtime | x64 |
| Linux | Self-contained AppImage | x64 |
| Linux | Self-contained AppImage | ARM64 |

Go to [Latest release](https://github.com/lhotakj/kinetiqo-trainer/releases/latest),
download the asset for your platform, and verify it against the included
`SHA256SUMS` file. Keep the complete extracted Windows folder together; its
DLLs and plugin folders are part of the portable runtime. Linux users should
mark the AppImage executable before launching it:

```bash
chmod +x kinetiqo-trainer-linux-x64-*.AppImage
./kinetiqo-trainer-linux-x64-*.AppImage
```

For systems without FUSE support, try `APPIMAGE_EXTRACT_AND_RUN=1`.

### Android development builds

The Android workflow creates independent **development APKs** for phones/tablets and Android TV, each for `armeabi-v7a`, `arm64-v8a`, `x86_64`, and `x86`:

| Target | Package ID | ABIs & common devices | Minimum Android | Target Android |
|---|---|---|---:|---:|
| Phone and tablet | `org.kinetiqo.trainer` | `armeabi-v7a` (32-bit ARM), `arm64-v8a` (64-bit ARM), `x86_64` & `x86` (emulators) | Android 9 (API 28) | Android 16 (API 36) |
| Android TV / Google TV | `org.kinetiqo.trainer.tv` | `armeabi-v7a` (Chromecast with Google TV, Google TV Streamer, Xiaomi Mi Box / TV Box S, Onn 4K / Pro, most Sony/TCL/Philips TVs); `arm64-v8a` (NVIDIA Shield TV / Pro, 64-bit boxes); `x86_64` & `x86` (emulators, AndroidTV-x86) | Android 9 (API 28) | Android 16 (API 36) |

These are experimental compatibility builds, not production mobile releases.
They share the current Qt Widgets interface; D-pad focus navigation,
Select/OK activation, Back-key handling and accessible list actions are
implemented for Android TV. Touch optimization, Android lifecycle behavior
and hardware validation remain in progress. The desktop ANT+ USB sidecar is
not included in Android packages.

Android APKs are built as part of the main
[Build Kinetiqo Trainer](https://github.com/lhotakj/kinetiqo-trainer/actions/workflows/build-app.yml)
workflow (and can also be triggered standalone via the
[Android build workflow](https://github.com/lhotakj/kinetiqo-trainer/actions/workflows/build-android.yml)).
Select a successful run and download `kinetiqo-trainer-android-phone` or
`kinetiqo-trainer-android-tv`. Artifacts in `build-app.yml` are retained for
30 days. Each contains four APKs named
`kinetiqo-trainer-android-<phone|tv>-<armv7|arm64|x86_64|x86>-<version>.apk`.
Enabled APKs are also attached individually to GitHub Releases. A `/release`
commit on `main` uses the build run number as the version's patch component.

The Android build uses the unified Docker Hub builder image
(`kinetiqo/trainer-builder-qt6:ubuntu24.04-qt6-v4` with OpenJDK 21,
Android SDK platform/build tools 36, NDK 27.2.12479018, Qt 6.12.1 for
`armeabi-v7a`, `arm64-v8a`, `x86_64`, and `x86`, and a pre-seeded Gradle
cache). CI and `./build.sh` package ARMv7 (`armeabi-v7a`), ARM64 (`arm64-v8a`),
`x86_64`, and `x86` APKs for both phone and Android TV, and
verify their package IDs, version metadata and development signatures.
Each workflow run uses a temporary development signing key. Consequently,
installing an APK from a later CI run requires uninstalling the previous
development build first, which also deletes its local app data.

See the [Android build, ADB and testing guide](docs/ANDROID.md) for installation
on phones and TVs, Windows emulator setup, limitations and the Google Play
bundle workflow. Development APKs are not signed for Google Play; signed AABs
for manual Play Console upload can be requested from a protected version tag
after configuring the release environment secrets. They are named
`kinetiqo-trainer-android-<phone|tv>-multi-abi-<version>.aab` and are not
attached to the ordinary GitHub Release. The Android apps are not otherwise
production-ready.

## What it does

- **Workout library** — local SQLite database, workout library, profile and
  FTP setting.
- **Workout import** — structured workouts from ZWO and supported FIT workout
  files, including cadence targets, distance-based steps and expanded FIT
  repeat blocks.
- **Workout execution and recording** — timed and distance-based intervals,
  pause/resume, telemetry samples, activity summaries and laps.
- **Power and cadence coaching** — FTP-derived power targets, live deviation
  cues, cadence-range guidance and optional rate-limited audio feedback.
- **Smart-trainer ERG control** — Bluetooth FTMS Fitness Machine Control Point
  and ANT+ FE-C target-power control when the trainer supports and accepts
  commands.
- **Bluetooth sensors** — discover and connect compatible FTMS, CSC, Cycling
  Power and Heart Rate services.
- **ANT+ sensors** — USB ANT+ bridge for supported heart-rate, bicycle-power
  and FE-C fitness-equipment profiles.
- **Activity telemetry** — record live power, speed, cadence and heart rate.
  BLE and ANT+ heart-rate RR intervals are retained during workouts and
  exported as FIT HRV data when available from the sensor.
- **Telemetry charts** — configurable power, heart-rate and HRV presentation,
  including line visibility, color, style and thickness. Configurable
  moving-average smoothing affects chart display only; recorded samples and
  workout coaching continue to use raw telemetry.
- **FIT export** — encode and save recorded activities as FIT files, including
  supported heart-rate variability data.
- **Garmin Connect integration** — Garmin SSO/MFA-based authentication,
  encrypted local credential storage on supported desktop platforms, FIT
  upload, manual re-upload and optional automatic upload.
- **Strava integration** — official Strava API v3 OAuth2 authorization and FIT
  upload, with manual/re-upload and optional automatic upload.
- **Provider status** — separate Garmin and Strava indicators in the Activities
  list, including pending, syncing, uploaded, failed and disabled states.

Garmin's upload transport uses undocumented Garmin Connect endpoints and is
not Garmin-approved. Strava uploads require the user's own Strava API
application credentials and `activity:write` authorization. Review the
integration documentation before enabling either provider.

## Getting started

1. Download the package for your operating system from
   [Latest release](https://github.com/lhotakj/kinetiqo-trainer/releases/latest).
2. Launch Kinetiqo Trainer and set your FTP.
3. Import a `.zwo` or supported FIT workout.
4. Scan for Bluetooth sensors or a USB ANT+ receiver and connect the devices
   you use.
5. Open a workout and start your session.
6. If desired, configure Garmin Connect or Strava from **Integrations**.

See the [TV and keyboard accessibility guide](accessibility.md) for remote-control navigation, lists, dialogs and editing. See the [User guide](docs/USAGE.md) for setup, workouts, activity history and
provider configuration. [Workout control and coaching](docs/WORKOUT_CONTROL.md)
describes ERG commands, coaching thresholds, telemetry smoothing and RR
interval recording. [Garmin integration notes](docs/GARMIN_UNOFFICIAL_UPLOAD.md)
explain the unofficial endpoint and its limitations. The
[Strava API guide](docs/STRAVA_API.md) documents OAuth, upload processing and
rate-limit behavior.

## Connectivity and compatibility

### Bluetooth

Bluetooth support includes:

- FTMS Indoor Bike Data and FTMS trainer control.
- Cycling Speed and Cadence.
- Cycling Power.
- Heart Rate, including RR intervals when the sensor reports them.

Exact measurements and control capabilities depend on the characteristics
exposed by the device. A trainer that does not expose a writable FTMS Control
Point, or rejects the control request, remains telemetry-only. Trainer control
is only considered available when the selected trainer/control channel accepts
the relevant command.

### ANT+

ANT+ requires a compatible USB receiver and a licensed ANT+ network key
supplied by the user. The desktop bridge supports heart-rate, bicycle-power
and FE-C fitness-equipment profiles. FE-C trainers can receive acknowledged
Data Page 49 target-power commands. Standalone ANT+ speed/cadence profiles are
not currently supported.

### Android compatibility status

Android builds currently target phones/tablets and Android TV / Google TV
devices across `armeabi-v7a`, `arm64-v8a`, `x86_64`, and `x86`, with **Android 9 (API 28) minimum** and
**API 36 target**. The shared Qt Widgets interface now includes D-pad / keyboard focus
navigation, remote-select activation, accessible workout and activity list
actions, and Android TV Back-key handling. See
[TV and keyboard accessibility](accessibility.md) for the control model.
A dedicated touch-first layout is still pending. Android runtime Bluetooth
permission handling, foreground-service workout continuity, Android-native
ANT+ support and Android Keystore-backed credential storage are not yet
complete. BLE, trainer control, background behavior and the expanded TV
controls still require validation on each target device; successful APK
compilation or installation does not imply full feature parity with desktop.

The Android CI packages are for development and compatibility testing only.
See [docs/ANDROID.md](docs/ANDROID.md) for the current implementation status
and validation checklist.

## Build from source

The application uses **C++20 and Qt 6.12 or newer**.

Build all Linux and Android artifacts locally using the unified Docker Hub
builder image (`kinetiqo/trainer-builder-qt6:ubuntu24.04-qt6-v4`):

```bash
chmod +x build.sh
./build.sh linux-x64        # Linux x64 AppImage -> dist/linux/
./build.sh linux-arm64      # Linux ARM64 AppImage -> dist/linux/
./build.sh android-phone    # Android phone APKs -> dist/phone/
./build.sh android-tv       # Android TV APKs -> dist/tv/
./build.sh app              # Build all Linux + Android artifacts into dist/
./build.sh builder --push   # Build multi-arch builder and push to Docker Hub
```

Windows x64 is built natively with MSVC 2022 and Qt 6 using `.\build.ps1`. See
the [Docker builder guide](docker/README.md), [Build guide](docs/BUILDING.md),
and [Android guide](docs/ANDROID.md) for prerequisites, options, and publishing
details.

## Project structure

- `src/` — Qt UI, workout domain, sensors, recording and integrations
- `antplus-bridge/` — Rust USB ANT+ sidecar (desktop)
- `packaging/` and `resources.qrc` — platform packaging and application assets
- `docker/` and `build.sh` / `build.ps1` — build tooling
- `.github/workflows/` — desktop builds, Android APKs, releases and
  documentation validation
- `platforms.yaml` — per-branch CI platform selection
- `.agents/skills/` — coding-agent workflows and repository conventions
- `docs/` — user, build, Android and implementation documentation
- `concepts/` — architecture proposals and future platform work

## License

This project is licensed under the MIT License. See the [LICENSE](LICENSE)
file for details.

List of used libraries
