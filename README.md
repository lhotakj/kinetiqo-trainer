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
  <a href="docs/VOICE_COACH.md">Voice coach</a>
  ·
  <a href="docs/BUILDING.md">Build guide</a>
  ·
  <a href="docs/ANDROID.md">Android guide</a>
</p>

Kinetiqo Trainer is a native **C++20 / Qt 6** application for importing,
organizing and running structured indoor-cycling workouts. The primary
experience is a fullscreen desktop application for **Windows and Linux**.
Experimental Android phone/tablet and Android TV packages are also built by
CI. Workout definitions, training sessions, telemetry and provider
configuration are stored locally; Garmin Connect and Strava uploads are
optional integrations.

The fullscreen Home screen offers **Workouts** and **Activities** as two large,
translucent image cards with local library counts. Open a card to browse its
library; Back returns Home. Profile, integrations and device/application setup
remain in the shared header alongside live sensor status.

## Downloads

### Desktop releases

The release pipeline can produce these desktop packages; available assets
depend on the targets enabled for that release:

| Platform | Download format | Architecture |
|---|---|---|
| Windows | ZIP with application, ANT+ bridge and curated Qt runtime | x64 |
| Linux | Self-contained AppImage | x64 |
| Linux | Self-contained AppImage | ARM64 |

Go to [Latest release](https://github.com/lhotakj/kinetiqo-trainer/releases/latest),
download the available asset for your platform, and verify it against the
included `SHA256SUMS` file. Keep the complete extracted Windows folder together; its
DLLs and plugin folders are part of the portable runtime. Linux users should
mark the AppImage executable before launching it:

```bash
chmod +x kinetiqo-trainer-linux-*.AppImage
./kinetiqo-trainer-linux-*.AppImage
```

Use the downloaded x64 or ARM64 filename if both are in the same folder.
For systems without FUSE support, try
`APPIMAGE_EXTRACT_AND_RUN=1 ./kinetiqo-trainer-linux-<architecture>-<version>.AppImage`.

### Voice coaching requirements

Voice coaching is optional and is off by default. Enable both **Audio coach**
and **Voice coaching** in Setup and select an installed English voice.
The application packages the Qt speech backend, not the operating system's
voices or speech service.

| Platform | Requirements for speech |
|---|---|
| Windows x64 | An installed English Windows voice and an available SAPI or WinRT speech engine. Keep the complete deployed application folder, including its `texttospeech` plugin directory. |
| Linux x64 and ARM64 | A running Speech Dispatcher service, a working synthesizer and an installed English voice. Audio output must be configured for the current desktop session. |
| Android phone and TV | Android 9 (API 28) or later, an enabled system TTS service and an installed English voice. Some TVs do not include a usable TTS service or voice. |

Use **Preview voice** in Setup to check availability. Voice choice and reported
gender depend on the installed engine; speech providers may use the network.
Successful packaging does not guarantee audible playback on a particular
device. Android hardware playback remains to be validated. See the
[voice coach guide](docs/VOICE_COACH.md) for behavior, requirements and
troubleshooting.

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
and hardware validation remain in progress. On Android, ANT+ USB dongles
(`0x0FCF:0x1008` / `0x1009`) use Android `UsbManager` host mode instead of the
desktop Rust sidecar, and Bluetooth LE requests runtime permission before scanning.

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
(`kinetiqo/trainer-builder-qt6:ubuntu24.04-qt6-v6.1` with OpenJDK 21,
Android SDK platform/build tools 36, NDK 30.0.16248370, Qt 6.12.1 for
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

- **Workout library and rider profile** — store workouts locally, rename or
  delete workouts, set FTP, and configure rider details and heart-rate zones.
- **Workout import** — structured workouts from ZWO and supported FIT workout
  files, including ramps, cadence targets, distance-based steps and supported
  repeat blocks. FIT activity files are not imported as workouts.
- **Workout planning** — review the interval plan, power profile, duration,
  intensity factor (IF) and training stress score (TSS), and recalculate
  targets for a changed FTP.
- **Workout execution and recording** — timed and distance-based intervals,
  start countdown, pause/resume, telemetry samples, activity summaries and
  laps. Distance steps depend on available speed telemetry.
- **Power and cadence coaching** — FTP-derived power targets, live deviation
  cues, cadence-range guidance and optional rate-limited audio feedback.
- **Voice coaching** — opt-in system speech for workout countdowns, segment
  targets, upcoming efforts, hourly milestones and power corrections, with
  installed English voice selection in Setup. Availability depends on the
  platform's speech service and installed voices.
- **Smart-trainer ERG control** — Bluetooth FTMS Fitness Machine Control Point
  and ANT+ FE-C target-power control when the trainer supports and accepts
  commands.
- **Bluetooth sensors** — discover and connect compatible FTMS, CSC, Cycling
  Power and Heart Rate services.
- **ANT+ sensors** — USB ANT+ bridge for supported heart-rate, bicycle-power
  and FE-C fitness-equipment profiles.
- **Activity telemetry** — record live power, speed, cadence and heart rate.
  BLE and ANT+ heart-rate RR intervals are retained during workouts and
  exported as FIT HRV data when available from the sensor. Speed and distance
  can be estimated when trainer speed is unavailable.
- **Telemetry charts** — configurable power, heart-rate and HRV presentation,
  including line visibility, color, style and thickness. Configurable
  moving-average smoothing affects chart display only; recorded samples and
  workout coaching continue to use raw telemetry.
- **FIT export** — encode and save recorded activities as FIT files, including
  supported heart-rate variability data; review or delete local activities.
- **Garmin Connect integration** — Garmin SSO/MFA-based authentication,
  encrypted local credential storage, FIT
  upload, manual re-upload and optional automatic upload.
- **Strava integration** — official Strava API v3 OAuth2 authorization and FIT
  upload, with manual/re-upload and optional automatic upload.
- **Provider status** — separate Garmin and Strava indicators in the Activities
  list, including pending, syncing, uploaded, failed and disabled states.
- **TV, keyboard and diagnostics** — D-pad and keyboard focus navigation,
  remote Select/Back support, logs, command-line diagnostics and an in-app
  debug console. Android TV behavior still requires device acceptance.

Garmin's upload transport uses undocumented Garmin Connect endpoints and is
not Garmin-approved. Strava uploads require the user's own Strava API
application credentials and `activity:write` authorization. Review the
integration documentation before enabling either provider.

Workouts, activities and settings are stored locally. Provider credentials use
application-level AES-256-GCM encryption with a key embedded in the
application; this is **not OS-backed secret storage**. Keep the application
data and backups private. Android is configured to use the same C++ encryption
logic with ABI-specific static OpenSSL crypto libraries; that builder and
Android build path still require validation. See [local data and privacy](docs/USAGE.md#9-local-data-and-privacy)
and [Android limitations](docs/ANDROID.md#1-deliverables-and-current-limitations).

## Getting started

1. Download the package for your operating system from
   [Latest release](https://github.com/lhotakj/kinetiqo-trainer/releases/latest).
2. Launch Kinetiqo Trainer, set your FTP and review your rider profile.
3. Import a `.zwo` or supported FIT workout.
4. Scan for Bluetooth sensors or a USB ANT+ receiver and connect the devices
   you use.
5. Open a workout and start your session.
6. Optionally enable voice coaching in **Setup** or configure Garmin Connect
   and Strava from **Integrations**.

Follow the [user guide](docs/USAGE.md) for installation, sensor setup,
workouts, activity history and diagnostics.

## Documentation

| Guide | Contents |
|---|---|
| [User guide](docs/USAGE.md) | Installation, profiles, sensors, activities, privacy and logging |
| [Workout control and coaching](docs/WORKOUT_CONTROL.md) | ERG control, power and cadence cues, telemetry, RR intervals and FIT workout durations |
| [Voice coach](docs/VOICE_COACH.md) | Setup, spoken events, voice requirements, privacy, phrase templates and validation |
| [TV and keyboard accessibility](accessibility.md) | Remote and keyboard navigation, focus, dialogs and text editing |
| [Garmin Connect integration](docs/GARMIN_UNOFFICIAL_UPLOAD.md) | Unofficial authentication, upload, privacy and security limitations |
| [Strava integration](docs/STRAVA_API.md) | OAuth configuration, uploads, processing and rate limits |
| [Android guide](docs/ANDROID.md) | APK installation, ADB, emulators, device limitations and Play bundles |
| [Build guide](docs/BUILDING.md) | Platform toolchains, tests, CI and releases |
| [Docker builder guide](docker/README.md) | Builder image contents, multi-architecture builds, publishing and signing |
| [Packaging design](docs/IMAGE_DESIGN.md) | Builder and application runtime packaging |
| [Third-party notices](THIRD_PARTY_NOTICES.md) | Third-party library and font notices |

The [concepts](concepts/) directory contains design proposals and historical
plans; consult the guides above for current behavior and limitations.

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
permission handling, foreground-service workout continuity and Android-native
ANT+ support are not yet complete. Garmin credentials are encrypted with the
shared application-level AES-256-GCM implementation, not Android Keystore.
BLE, trainer control, background behavior and the expanded TV
controls still require validation on each target device; successful APK
compilation or installation does not imply full feature parity with desktop.

The Android CI packages are for development and compatibility testing only.
See [docs/ANDROID.md](docs/ANDROID.md) for the current implementation status
and validation checklist.

## Build from source

The application uses **C++20 and Qt 6.12 or newer**. The supported Qt 6.12.1
kits include Qt Connectivity, TextToSpeech and Multimedia.

Build all Linux and Android artifacts locally using the unified Docker Hub
builder image (`kinetiqo/trainer-builder-qt6:ubuntu24.04-qt6-v6.1`):

```bash
chmod +x build.sh
./build.sh linux-x64        # Linux x64 AppImage -> dist/linux/
./build.sh linux-arm64      # Linux ARM64 AppImage -> dist/linux/
./build.sh android-phone    # Android phone APKs -> dist/phone/
./build.sh android-tv       # Android TV APKs -> dist/tv/
./build.sh app              # Build all Linux + Android artifacts into dist/
./build.sh builder --push   # Build multi-arch builder and push to Docker Hub
```

Windows x64 is built natively with MSVC 2022, Rust and Qt 6 using
`.\build.ps1`. See
the [Docker builder guide](docker/README.md), [Build guide](docs/BUILDING.md),
and [Android guide](docs/ANDROID.md) for prerequisites, options, and publishing
details.

This branch requires the **v6.1 builder image**, which includes Qt TextToSpeech,
Multimedia and static OpenSSL crypto libraries for Android. Run `./build.sh builder` to
build the local image for one architecture, or `./build.sh builder --push` to
publish both architectures for CI and other machines. The v6.1 image must be
published before workflows can pull it. Windows does not use this Docker image:
`.\build.ps1 --bootstrap` can install a Qt 6.12.1 MSVC x64 kit with the required
modules, or supply an existing kit with `--qt-root`. The default command creates
a deployed application folder, not an installer; `--zip` also creates a
portable ZIP. Do not use `--skip-deploy` when preparing a distributable package.

## Project structure

- `src/` — Qt UI, workout domain, sensors, recording and integrations
- `antplus-bridge/` — Rust USB ANT+ sidecar (desktop)
- `packaging/` and `resources.qrc` — platform packaging and application assets
- `voice/` — developer-maintained, embedded voice-coaching phrase catalog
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

See [third-party notices](THIRD_PARTY_NOTICES.md) for bundled dependency and
font licensing information.
