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
experience is a fullscreen desktop application for **Windows and Linux**, with
experimental **Android phone/tablet** and **Android TV** builds also produced
by CI. Workout definitions, training sessions, telemetry and provider
configuration are stored locally; **Garmin Connect**, **Strava** and
**Intervals.icu** uploads are optional integrations.

Key structured-training capabilities include a 7-workout built-in starter pack
(with an FTP Ramp Test and 20-Minute FTP Test), `.zwo` (`FreeRide`,
`MaxEffort`, `<textevent>` subtitles) and `.fit` workout import, in-ride
intensity bias (`50%–150%`), interval skipping, ERG/manual resistance toggling,
closed-loop PowerMatch (dedicated power meter + smart trainer), auto-FTP
detection, and per-interval compliance splits on Activity Result.

The fullscreen Home screen offers **Workouts** and **Activities** as two large,
translucent image cards with local library counts. Open a card to browse its
library; Back returns Home. Profile, integrations and device/application setup
remain in the shared header alongside live sensor status.

## Screenshots

<table>
  <tr>
    <td align="center">
      <a href="screenshots/01_splash.png"><img src="screenshots/01_splash.png" width="280" alt="Splash screen"></a><br>
      <sub>Splash screen</sub>
    </td>
    <td align="center">
      <a href="screenshots/02_main_screen.png"><img src="screenshots/02_main_screen.png" width="280" alt="Home screen"></a><br>
      <sub>Home screen</sub>
    </td>
    <td align="center">
      <a href="screenshots/03_user_profile.png"><img src="screenshots/03_user_profile.png" width="280" alt="User profile"></a><br>
      <sub>User profile</sub>
    </td>
  </tr>
  <tr>
    <td align="center">
      <a href="screenshots/04_integrations.png"><img src="screenshots/04_integrations.png" width="280" alt="Integrations"></a><br>
      <sub>Integrations</sub>
    </td>
    <td align="center">
      <a href="screenshots/05_device_setup.png"><img src="screenshots/05_device_setup.png" width="280" alt="Device setup"></a><br>
      <sub>Device setup</sub>
    </td>
    <td align="center">
      <a href="screenshots/06_appereance.png"><img src="screenshots/06_appereance.png" width="280" alt="Appearance"></a><br>
      <sub>Appearance</sub>
    </td>
  </tr>
  <tr>
    <td align="center">
      <a href="screenshots/07_setup.png"><img src="screenshots/07_setup.png" width="280" alt="Setup"></a><br>
      <sub>Setup</sub>
    </td>
    <td align="center">
      <a href="screenshots/08_list_of_workouts.png"><img src="screenshots/08_list_of_workouts.png" width="280" alt="Workouts library"></a><br>
      <sub>Workouts library</sub>
    </td>
    <td align="center">
      <a href="screenshots/09_activity_screen_not_started.png"><img src="screenshots/09_activity_screen_not_started.png" width="280" alt="Activity screen"></a><br>
      <sub>Activity screen</sub>
    </td>
  </tr>
  <tr>
    <td align="center">
      <a href="screenshots/10_activity_results.png"><img src="screenshots/10_activity_results.png" width="280" alt="Activity results"></a><br>
      <sub>Activity results</sub>
    </td>
    <td></td>
    <td></td>
  </tr>
</table>

## Installation

Prebuilt packages are published on [Latest release](https://github.com/lhotakj/kinetiqo-trainer/releases/latest)
(with `SHA256SUMS` checksums). Android development APKs are also available as
GitHub Actions artifacts on [Build Kinetiqo Trainer](https://github.com/lhotakj/kinetiqo-trainer/actions/workflows/build-app.yml).

| Platform | Package | Architecture / ABI |
|---|---|---|
| Windows | Portable ZIP (`kinetiqo-trainer-windows-x64-<version>.zip`) | x64 |
| Linux | Self-contained AppImage (`kinetiqo-trainer-linux-<arch>-<version>.AppImage`) | x64, ARM64 |
| Android phone / tablet | Development APK (`org.kinetiqo.trainer`) | `arm64-v8a`, `armeabi-v7a`, `x86_64`, `x86` |
| Android TV / Google TV | Development APK (`org.kinetiqo.trainer.tv`) | `armeabi-v7a`, `arm64-v8a`, `x86_64`, `x86` |

### Windows (x64)

1. Download `kinetiqo-trainer-windows-x64-<version>.zip` from [Latest release](https://github.com/lhotakj/kinetiqo-trainer/releases/latest).
2. Optionally verify the checksum against `SHA256SUMS`:

   ```powershell
   Get-FileHash .\kinetiqo-trainer-windows-x64-<version>.zip -Algorithm SHA256
   ```

3. Extract the entire ZIP archive to a folder and run `kinetiqo-trainer.exe`.
   Keep the extracted folder together—its DLLs, `antplus-bridge.exe` sidecar,
   and Qt plugin directories are part of the portable runtime.

### Linux (x64 & ARM64 AppImage)

1. Download `kinetiqo-trainer-linux-x64-<version>.AppImage` or
   `kinetiqo-trainer-linux-arm64-<version>.AppImage` from [Latest release](https://github.com/lhotakj/kinetiqo-trainer/releases/latest).
2. Verify the checksum, mark the AppImage executable, and launch it:

   ```bash
   sha256sum -c SHA256SUMS --ignore-missing
   chmod +x kinetiqo-trainer-linux-x64-<version>.AppImage
   ./kinetiqo-trainer-linux-x64-<version>.AppImage
   ```

   On systems without FUSE support, run with extraction enabled:

   ```bash
   APPIMAGE_EXTRACT_AND_RUN=1 ./kinetiqo-trainer-linux-x64-<version>.AppImage
   ```

### Android phone and tablet (ADB)

1. Download the `kinetiqo-trainer-android-phone` APK for your device ABI
   (`arm64` for most modern phones/tablets, `armv7` for 32-bit ARM, or
   `x86_64`/`x86` for emulators) from [Latest release](https://github.com/lhotakj/kinetiqo-trainer/releases/latest)
   or a [Build Kinetiqo Trainer](https://github.com/lhotakj/kinetiqo-trainer/actions/workflows/build-app.yml) run.
2. Enable **Developer options** and **USB debugging** on your device, connect via
   USB, and accept the debugging prompt.
3. Install Android Platform Tools (`adb`) and install the APK:

   ```bash
   adb devices -l
   adb install -r kinetiqo-trainer-android-phone-arm64-<version>.apk
   adb shell monkey -p org.kinetiqo.trainer 1
   ```

   If `adb install` reports `INSTALL_FAILED_UPDATE_INCOMPATIBLE` (which happens
   when switching between APKs signed by different CI development keys),
   uninstall the previous build first (this clears local app data):

   ```bash
   adb uninstall org.kinetiqo.trainer
   adb install kinetiqo-trainer-android-phone-arm64-<version>.apk
   ```

### Android TV / Google TV (ADB)

1. Download the `kinetiqo-trainer-android-tv` APK matching your TV hardware
   (`armv7` for Chromecast with Google TV, Google TV Streamer, Xiaomi Mi Box,
   Onn 4K, and most Sony/TCL/Philips TVs; `arm64` for NVIDIA Shield TV / Pro
   and 64-bit boxes).
2. Enable **Developer options** and **USB debugging** or **Network / Wireless
   debugging** on the TV.
3. Connect over the network (or USB) and install the APK:

   ```bash
   # Android 11+ wireless debugging (pairing):
   adb pair <TV_IP>:<PAIRING_PORT>
   adb connect <TV_IP>:<CONNECT_PORT>

   # Or legacy ADB-over-network:
   adb connect <TV_IP>:5555

   adb devices -l
   adb install -r kinetiqo-trainer-android-tv-armv7-<version>.apk
   ```

   To replace an APK from a different CI run if `INSTALL_FAILED_UPDATE_INCOMPATIBLE`
   appears, run `adb uninstall org.kinetiqo.trainer.tv` before `adb install`.
   See [docs/ANDROID.md](docs/ANDROID.md) for emulator setup, logcat capture, and
   Play App Bundle (`.aab`) details.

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
(`kinetiqo/trainer-builder-multiplatform:1.0`, resolved from
`version_builder.txt`, with OpenJDK 21, Android SDK platform/build tools 36,
NDK 30.0.16248370, Qt 6.12.1 for `armeabi-v7a`, `arm64-v8a`, `x86_64`, and
`x86`, static OpenSSL 3.5.10, and a pre-seeded Gradle cache). CI and `./build.sh` package ARMv7 (`armeabi-v7a`), ARM64 (`arm64-v8a`),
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

- **Workout library, starter pack & rider profile** — 7-workout built-in
  starter pack (including an FTP Ramp Test and 20-Minute FTP Test), local
  workout storage (rename/delete), rider profile, FTP and heart-rate zones.
- **Workout import** — structured workouts from `.zwo` (`IntervalsT`,
  `FreeRide`, `MaxEffort`, `<textevent>` subtitles) and supported `.fit` workout
  files, including ramps, cadence targets, distance-based steps and repeat
  blocks. FIT activity files are not imported as workouts.
- **Workout planning & live execution** — review the interval plan, power
  profile, duration, intensity factor (IF) and training stress score (TSS);
  recalculate targets for a changed FTP; run timed and distance-based
  intervals with start countdown, pause/resume, in-ride intensity bias
  (`50%–150%`) and interval skipping. Distance steps depend on available speed
  telemetry.
- **Smart-trainer control & PowerMatch** — Bluetooth FTMS Fitness Machine
  Control Point and ANT+ FE-C target-power (ERG) control, ERG/manual
  resistance level toggling, and closed-loop PowerMatch combining a dedicated
  power meter with a smart trainer.
- **Power, cadence & voice coaching** — FTP-derived power targets, live
  deviation cues, cadence-range guidance, rate-limited audio feedback, and
  opt-in system TTS voice coaching for countdowns, segment targets, upcoming
  efforts, hourly milestones and power corrections.
- **Bluetooth & ANT+ sensors** — BLE discovery and connection for FTMS,
  Cycling Speed & Cadence (CSC), Cycling Power and Heart Rate (including RR
  intervals); USB ANT+ support for heart-rate, bicycle-power and FE-C
  trainers via the desktop Rust sidecar or Android USB host mode.
- **Activity telemetry & charts** — record live 1 Hz power, speed, cadence,
  heart rate and RR-interval HRV data (estimated speed/distance when trainer
  speed is unavailable); configurable power, HR and HRV chart presentation
  (visibility, color, style, thickness and display-only moving-average
  smoothing).
- **Post-ride analysis & FIT export** — per-interval compliance splits on
  Activity Result, automatic Est. FTP detection with one-click profile update,
  and local `.fit` activity export (including HRV data).
- **Garmin Connect, Strava & Intervals.icu integrations** — optional FIT
  upload, manual re-upload and automatic upload with independent per-provider
  status (`pending`, `syncing`, `uploaded`, `failed`, `disabled`) in Activities
  and Activity Result:
  - **Garmin Connect** — Garmin SSO/MFA-based authentication and encrypted local
    credential storage.
  - **Strava** — official Strava API v3 OAuth2 authorization (`activity:write`
    with your own Strava API credentials).
  - **Intervals.icu** — Intervals.icu API key authentication, connection test,
    and FIT activity upload.
- **TV, keyboard & diagnostics** — D-pad and keyboard focus navigation,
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

## How FTP is computed

On the Activity Result (Finish) screen, Kinetiqo Trainer computes an estimated Functional Threshold Power (**Est. FTP**) from the recorded power stream using a continuous elapsed-time Mean Maximal Power (MMP) sliding window (ported from [Kinetiqo's](https://github.com/lhotakj/kinetiqo) `calculate_mmp_curve` logic):

1. **Continuous elapsed-time window (`maxRollingMeanPower`):** A two-pointer window advances over the recorded 1 Hz power samples using each sample's `elapsedSec` timestamp (`samples[right].elapsedSec - samples[left].elapsedSec + 1 == targetDurationSec`), ensuring pause or dropped-sample gaps do not inflate rolling averages. Missing or unpowered samples count as `0 W`.
2. **Standard rides (20-minute effort):** Computes the peak 20-minute (`1200 s`) average power and applies the standard `0.95` factor:
   - `FTP = round(best_20min_watts * 0.95)`
   - Rides shorter than 20 minutes display `—` (`Needs 20m effort`).
3. **Ramp tests:** When the workout name or source path contains `ramp` (case-insensitive), Kinetiqo Trainer also computes the peak 1-minute (`60 s`) average power with a `0.75` factor and takes the higher of the two estimates:
   - `FTP = max(round(best_1min_watts * 0.75), round(best_20min_watts * 0.95))`
4. **Profile update prompt:** If the computed `Est. FTP` exceeds your current profile FTP, a banner offers to update your profile FTP in one click.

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

## Roadmap

Upcoming features planned for future releases:

- **Virtual shifting support** — Bring electronic virtual gearing to
  single-speed and Cog-equipped smart trainers (such as Wahoo KICKR with Cog
  & Click). Planned work includes BLE shift-controller pairing, configurable
  virtual gear ratios, an on-screen gear indicator, and smooth resistance
  stepping during FreeRide and slope-based sessions.
- **GPX route import & climb/descent simulation** — Import custom `.gpx` route
  files to ride your own outdoor elevation profiles indoors. Kinetiqo Trainer
  will map route elevation and gradient changes to real-time smart-trainer
  climb and descent resistance (via FTMS Indoor Bike Simulation and ANT+ FE-C),
  paired with an elevation profile preview and live grade telemetry.

## Build from source

The application uses **C++20 and Qt 6.12 or newer**. The supported Qt 6.12.1
kits include Qt Connectivity, TextToSpeech and Multimedia.

Build all Linux, Android, and Windows x64 artifacts locally using the unified
Docker Hub builder image
(`kinetiqo/trainer-builder-multiplatform:1.0`, resolved from
`version_builder.txt`):

```bash
chmod +x build.sh
./build.sh linux-x64        # Linux x64 AppImage -> dist/linux/
./build.sh linux-arm64      # Linux ARM64 AppImage -> dist/linux/
./build.sh android-phone    # Android phone APKs -> dist/phone/
./build.sh android-tv       # Android TV APKs -> dist/tv/
./build.sh windows-x64      # Windows x64 cross-build & ZIP -> dist/windows-x64/
./build.sh app              # Build all Linux, Android, and Windows x64 artifacts into dist/
./build.sh builder --push   # Build multi-arch builder and push to Docker Hub
./build.sh --help           # Full target, option, and environment reference
```

Windows x64 is cross-compiled inside the `linux/amd64` unified builder image
using LLVM `clang-cl`, `xwin`, Rust, and Qt 6.12.1 (`win64_msvc2022_64`). See
the [Docker builder guide](docker/README.md), [Build guide](docs/BUILDING.md),
and [Android guide](docs/ANDROID.md) for prerequisites, options, and publishing
details.

This branch requires the **v1.0 unified builder image** (defined in
`version_builder.txt`), which includes Qt Connectivity, TextToSpeech,
Multimedia, static OpenSSL crypto libraries for Android, and the Windows x64
cross-toolchain. Run `./build.sh builder` to build the local image for one
architecture (and run `verify-builder`), or `./build.sh builder --push` to
publish both `linux/amd64` and `linux/arm64` for CI and other machines. The
matching builder tag must be published before CI workflows can pull it.

## Project structure

- `src/` — Qt UI, workout domain, sensors, recording and integrations
- `antplus-bridge/` — Rust USB ANT+ sidecar (desktop)
- `packaging/` and `resources.qrc` — platform packaging and application assets
- `voice/` — developer-maintained, embedded voice-coaching phrase catalog
- `docker/` and `build.sh` — unified Docker build tooling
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
