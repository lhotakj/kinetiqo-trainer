# Kinetiqo Trainer — Android and Google TV Port

> **Document type:** Concept / architecture proposal / future implementation plan  
> **Status:** Proposed — not an implementation commitment  
> **Repository baseline reviewed:** desktop implementation on `feature/garmin-connect-upload` at commit `a870bf2a657b2b49a002b92c8f60266d0d5a147e` (2026-12-07)  
> **Primary objective:** Extend Kinetiqo Trainer from its current Windows and Linux desktop products to Android phones/tablets and Google TV / Android TV devices, while preserving a shared workout domain and a consistent product identity.

---

## Current desktop baseline — reassessed 2026-12-07

This addendum updates the original port concept to the actual desktop
implementation in the current branch. Where later sections of the original
proposal still say that trainer control, activity recording/export, or Garmin
upload do not exist, this addendum supersedes those statements.

| Capability | Current desktop baseline | Android port implication |
|---|---|---|
| Workout model/execution | C++20 workout model and timed engine, FTP-relative intervals, pause/resume/stop | Preserve domain behavior; isolate wall-clock/timer and UI dependencies |
| Workout import | ZWO and supported FIT workout import | Reuse parsers after removing desktop file-dialog assumptions |
| Activity recording | Timestamped telemetry, activity summaries, laps and local SQLite persistence | Preserve local-first recording and deterministic session recovery |
| FIT export | Shared FIT activity encoder and file export | Reuse the encoder for local share/export and provider uploads |
| BLE telemetry | Qt Bluetooth discovery/GATT for FTMS Indoor Bike Data, CSC, Cycling Power and Heart Rate | Reimplement transport/lifecycle with Android BLE APIs or validate Qt Android Bluetooth support on target devices |
| BLE trainer control | FTMS Fitness Machine Control Point: Request Control, Set Target Power, Stop | Port as a distinct control capability; validate Android GATT write/indication semantics and reconnect safety |
| ANT+ telemetry/control | Rust USB bridge; supported HR, bicycle power and FE-C; FE-C acknowledged Data Page 49 target power | Desktop sidecar is not directly portable; use Android ANT+ Plugins / ANT Radio Service through a Kotlin/Java platform adapter, then normalize events into the shared C++ sensor interface |
| Coaching | Power ±10%, cadence target/range, visual cues and optional rate-limited sound | Keep coaching logic shared; adapt audio, accessibility and display presentation |
| Garmin Connect | Shared C++ unofficial SSO/MFA and private-endpoint FIT upload; optional auto/manual upload | Private endpoints remain unsupported contracts; perform legal/security/device validation before claiming Android support |
| Strava | UI-integrated official API v3 OAuth2 and FIT upload; own app credentials and activity:write scope | OAuth browser return must use Android App Links/custom URI handling and secure token storage |
| Provider state | Separate Garmin/Strava preferences, encrypted credential bundles and per-activity status | Keep provider state independent; the shared AES-GCM key is application-embedded, not Android Keystore-backed |
| Desktop presentation | Qt Widgets `MainWindow` and desktop-specific dialogs/tables | Do not reuse the Widgets UI as a phone or TV layout |

**Important correction to the original proposal:** the desktop product now has
smart-trainer target-power control over Bluetooth FTMS and ANT+ FE-C, local
activity recording/FIT export, and end-to-end Garmin/Strava integration UI.
These capabilities still need platform-specific implementation and real-device
acceptance on Android; desktop success does not prove Android compatibility.

### Updated product and architecture recommendation

Keep one repository and one shared C++ domain, but do not treat Android phone
and Android TV as one responsive screen. The target products should be:

1. **Android phone/tablet:** touch-first app for library management, sensor
   setup, workout execution, activity history and provider configuration.
   Tablet landscape is the primary riding display; phone portrait is optimized
   for setup and library tasks, with a focused landscape workout HUD.
2. **Android TV / Google TV:** separate TV launcher experience with a remote-
   first, ten-foot interface. It is primarily a workout display and session
   controller, not a full clone of the desktop management UI.
3. **Optional phone-as-sensor-hub mode:** phone owns BLE connections and
   relays normalized telemetry/control status to a TV on the local network.
   This is a fallback for TVs without reliable BLE or adequate simultaneous
   GATT connections, not a mandatory dependency.

The preferred UI direction remains Qt Quick/QML for new mobile and TV
presentation targets. Keep the existing Qt Widgets desktop app intact. Extract
or refactor the shared workout model, interval calculations, coaching rules,
FIT/ZWO parsing, activity data structures and repository contracts into a
platform-neutral core before migrating UI code.

### ANT+ support on Android — research update (2026-12-09)

This section supersedes the earlier statement that external ANT+ USB support is
only an unverified possibility. Garmin's Android ANT SDK explicitly supports
ANT hardware built into Android devices and external ANT USB sticks on devices
with USB Host / USB OTG support. This makes both phone and TV support technically
possible, but neither should be assumed for every model.

#### Supported connection routes

| Route | Requirements | Kinetiqo recommendation |
|---|---|---|
| Built-in ANT radio | ANT-capable phone/tablet hardware, vendor firmware/HAL, ANT Radio Service; ANT+ Plugins Service for profile APIs | Detect at runtime and offer as an optional transport. Do not infer support from the manufacturer or model family. |
| External ANT USB | Android USB Host mode, compatible ANT USB stick, suitable USB-C OTG adapter/hub, ANT USB Service and ANT Radio Service; ANT+ Plugins Service for ANT+ profile APIs | Implement as the preferred fallback for phones/tablets without built-in ANT. |
| TV with USB ANT | Android TV hardware exposing USB Host, adequate USB power, compatible dongle and compatible ANT services | Feasible in principle; validate each TV model. A powered USB hub may be required. |
| Phone sensor hub for TV | Phone owns ANT+/BLE sensors and relays normalized telemetry over authenticated local Wi-Fi | Keep as the reliable fallback when the TV lacks USB Host, power, ANT services or dependable BLE. |

The official ANT USB Service documentation specifies USB Host support and an
OTG adapter for external sticks. It also explicitly excludes older ANT USB1
sticks from compatibility with the current service. Some Android devices may
suspend USB when the screen turns off, so long-running workouts must be tested
with the display off and with the app's foreground-service lifecycle. Android
USB Host availability is ultimately hardware-dependent, not guaranteed by the
Android version alone.

For a phone, the practical setup is a USB-C OTG adapter or hub plus a supported
ANT USB receiver. Prefer a powered hub with USB-C power pass-through for long
training sessions if the phone otherwise has to power the receiver and remain
charged. For a TV, verify that its USB port is a real USB Host port, that the
Android image permits the ANT services, and that it supplies stable power;
USB sockets intended only for media playback or service may not be sufficient.

#### Android software integration

Use Garmin's Android ANT+ SDK / Plugins API first. Its high-level API manages
profile discovery, pairing, data decoding and device state, and the published
Android profile library includes Fitness Equipment Controls. This is the most
promising route for retaining the existing heart-rate, bicycle-power and FE-C
capabilities. Use the lower-level Android ANT SDK / AntLib only where a required
profile or control operation is not exposed by the profile API.

The application should:
- Detect ANT Radio Service, ANT+ Plugins Service and (for USB) ANT USB Service
  at runtime; show a clear install/help action when a required service is absent.
- Detect built-in ANT and attached USB adapters as separate capabilities.
- Handle USB attach/detach, Android USB permission prompts, service disconnects,
  radio-off state and reconnect without losing the active workout.
- Keep ANT+ as an optional sensor transport alongside BLE; do not make it a
  mandatory installation requirement.
- Verify HR, power and FE-C data/control against the current desktop behavior,
  including the existing FE-C acknowledged target-power command, on physical
  devices. A successful emulator build is not hardware acceptance.
- Run an active workout in the appropriate Android foreground service and test
  USB continuity through screen-off, standby, app switching and power changes.

The ANT-Android-SDKs repository currently documents Android ANT SDK v.C.B7 and
ANT+ SDK v.P.B7 dated 2023-06-05. The SDK and service route is therefore real
and documented, but its age is a maintenance risk: pin the dependency, build a
small proof of concept early, and test against current Android API levels and
current target devices before committing to it as a supported product feature.

#### ANT+ network key: how to obtain and handle it

ANT+ interoperability is governed by Garmin's ANT+ Adopter Agreement. The
developer (or an authorized representative accepting on behalf of a company)
must accept that agreement before using ANT+ in a product or accessing the
restricted ANT+ profiles and design materials. An individual may accept for
personal use; accepting for an entity requires the entity's full legal name,
the signer's full name and title, and authority to bind that entity.

After acceptance, use Garmin's ANT+ Downloads / Network Keys documentation.
The ANT+ network key is the standardized key for devices that implement the
ANT+ Device Profiles; it is not an app-specific API token. Do not confuse it
with the ANT-FS key, Garmin Developer key or public ANT network key. The ANT+
key and ANT+ RF frequency are restricted to compliant ANT+ devices and profile
implementations.

**Do not copy the key into this public repository, documentation, source files,
workflow logs or a public issue.** Prefer the Android ANT+ Plugins service API,
which owns the profile-level ANT+ communication path, instead of implementing
the ANT+ network setup manually. If a low-level implementation genuinely needs
the raw key, inject it only from a protected local configuration or a GitHub
Actions secret at build time, and review the applicable agreement before
distributing the resulting APK. A CI secret protects the source repository; it
does not make a value embedded in a distributed APK secret.

Garmin's current downloads page states that the ANT+ membership program and
product certification program, including associated engineering support,
ended on 2025-06-30. The current site still exposes the adopter agreement and
ANT+ technical downloads, but the Android SDK itself has not had a documented
release since June 2023. Do not plan on new certification or direct engineering
support being available; retain interoperability testing as our responsibility.

### Research references

- [ANT+ Adopter Agreement](https://developer.garmin.com/ant-program/licensing/adopter-agreement/)
- [ANT licensing overview](https://developer.garmin.com/ant-program/licensing/)
- [ANT+ Network Keys](https://developer.garmin.com/ant-program/ant-antplus/network-keys/)
- [ANT downloads and Android API packages](https://developer.garmin.com/ant-program/downloads/)
- [Official ANT Android SDKs](https://github.com/ant-wireless/ANT-Android-SDKs)
- [ANT USB Service requirements and limitations](https://play.google.com/store/apps/details?id=com.dsi.ant.usbservice)
- [Android USB Host overview](https://developer.android.com/develop/connectivity/usb)

### Android phone/tablet connectivity and lifecycle

- Use Android's BLE central APIs (or a validated Qt Android Bluetooth backend)
  with runtime permission handling for the Android version in use. Account
  for Android 12+ Bluetooth scan/connect permissions and older-version
  location permission behavior; request only permissions required by the
  active feature.
- Verify concurrent connections to trainer power/cadence, heart-rate strap
  and separate sensors on physical devices. Android vendor stacks differ;
  do not infer support from emulator tests.
- A running workout must be hosted by an appropriately declared foreground
  service with a persistent notification and the correct foreground-service
  type/permissions for the target SDK. Handle notification permission,
  process death, screen-off, battery optimization and Bluetooth reconnects.
- Use a monotonic clock for workout elapsed time. Persist session checkpoints
  and samples transactionally; never depend on a UI timer continuing while
  the activity is backgrounded.
- Keep the screen awake only during an active riding display, with a user-
  visible setting and correct restoration when the workout ends.
- Android Keystore should protect refresh tokens and other secrets. The current
  embedded-key desktop AES-GCM approach must not be copied as the mobile
  credential-security design.
- Prefer Android document-picker/Storage Access Framework for ZWO/FIT import
  and FIT export/share. Do not request broad filesystem access for ordinary
  import/export.

### Android TV product requirements

- Publish a dedicated Android TV launcher entry and manifest capability
  declarations; do not require touchscreen hardware.
- Design for 10-foot viewing: very large current/target watts, cadence, heart
  rate, interval countdown and workout progress; high contrast and limited
  secondary text.
- Every interactive element must be reachable and visibly focused using
  D-pad/remote only. Define deterministic focus order, Back behavior and
  confirmation for stop/delete/disconnect actions.
- The workout screen should be the primary TV surface. Setup, credentials and
  long text entry should be completed on the phone where possible, with a
  QR-code/pairing handoff if a companion mode is delivered.
- Before committing to direct TV sensor ownership, validate BLE central support,
  radio coexistence, concurrent GATT connections, device vendor firmware and
  standby/resume behavior on representative Google TV hardware. Some TV
  devices may expose no BLE adapter or may have poor BLE antenna placement.
- A TV app must never imply that the TV itself can connect to sensors unless
  that model's BLE hardware and Android build have been verified.

### Phone-to-TV companion transport

If direct TV BLE is unreliable, the phone can own the sensors and workout
session while the TV renders a read-only or limited-control display.

- Pair explicitly (QR code or short-lived one-time code); bind both endpoints
  to the same local network and require user confirmation.
- Use an authenticated local transport (for example TLS WebSocket) with
  short-lived pairing credentials. Do not expose an unauthenticated control
  socket on the LAN.
- Send normalized, timestamped telemetry, interval/target state, workout
  lifecycle events and sensor freshness/connection state. Avoid streaming raw
  BLE packets or personal credentials.
- Define authority clearly: one device owns the workout clock, recording and
  trainer control. The TV is a display/remote unless an explicit ownership
  transfer protocol is implemented.
- Handle Wi-Fi loss, stale samples, phone app termination, TV standby and
  reconnection without duplicate workouts or unintended trainer commands.
- Do not require cloud relay or an internet account for local phone-to-TV
  operation.

### Porting integrations and data migration

- Reuse the FIT encoder and provider service contracts, but keep upload optional
  and independent from local recording. A failed network upload must never
  discard a completed local activity.
- Strava OAuth should use the system browser and an Android App Link/custom
  redirect with state verification. Never embed a personal Client Secret in
  the public application package; define the supported user-supplied app
  credential model and review Strava's current developer requirements.
- The shared C++ application now includes Garmin's unofficial private-endpoint
  SSO/MFA and upload implementation on Android builds as well as desktop. This
  does not establish Garmin approval or live Android compatibility; retain the
  non-affiliation notice and complete legal, policy, security and device
  validation before claiming provider support. Prefer an official Garmin
  partner route if access is granted.
- Migrate local workouts and activity history with a versioned database
  migration or explicit export/import format. The current credential format
  uses application-level AES-GCM on all supported platforms, but it is not
  Android Keystore-backed. Do not copy desktop secret blobs to Android without
  a separately reviewed, user-approved migration flow.

### Updated delivery sequence

1. **Core extraction and characterization:** build platform-neutral C++ targets
   and tests for workout execution, interval math, coaching, ZWO/FIT parsing,
   FIT encoding and activity serialization.
2. **Android tablet proof of concept:** pin Qt/Android SDK/NDK/JDK versions;
   build/install a minimal app; validate BLE telemetry and a foreground workout
   service on physical hardware.
3. **Android workout MVP:** library/import, FTP, BLE sensor roles, recording,
   coaching, local persistence, FIT export and reliable screen-off behavior.
4. **Android trainer control and ANT+:** implement FTMS control with explicit
   granted/rejected states and safety stop behavior; build an ANT+ SDK proof of
   concept for built-in ANT and supported USB Host receivers, including FE-C.
5. **Android phone UX and data portability:** complete responsive portrait/
   landscape layouts, Android document picker, migration and accessibility.
6. **Android TV MVP:** dedicated Leanback/TV launcher, remote-only navigation,
   large workout HUD and physical-device BLE capability validation.
7. **Phone-to-TV companion (optional):** authenticated local telemetry relay
   when direct TV sensor support is missing or unreliable.
8. **Provider integrations:** Strava Android OAuth and Keystore storage;
   Garmin only after a separate approval/security decision.
9. **Store readiness:** Play policy review, privacy disclosures, signing,
   crash/ANR monitoring, device matrix and staged rollout.

## 1. Executive summary

Kinetiqo Trainer is currently a native C++20 / Qt 6 desktop application. It imports structured ZWO workouts, stores a local workout library and FTP setting in SQLite, executes timed intervals, and consumes live power, cadence and heart-rate telemetry from Bluetooth Low Energy (BLE) and ANT+ devices.

Porting the product to Android and Google TV is technically feasible. The existing codebase already contains useful boundaries between workout data, workout execution, persistence, sensor management and the desktop presentation layer. The most valuable assets to preserve are:

- Workout model and interval representation.
- ZWO parsing and workout import rules.
- FTP-relative target power calculations.
- Workout execution state machine and timing model.
- Local workout repository and SQLite schema, subject to migration hardening.
- BLE protocol parsing and telemetry normalization, subject to platform-specific transport changes.

The port should **not** attempt to reuse the current desktop `MainWindow` as the mobile or TV interface. A touch-first Android interface and a ten-foot, remote-controlled TV interface have fundamentally different interaction, navigation, focus, lifecycle and layout requirements.

The recommended product architecture is:

1. **One shared C++ domain layer** for workouts, interval calculations, workout execution, normalized telemetry and persistence contracts.
2. **An Android platform layer** for application lifecycle, permissions, BLE transport, file import, foreground execution, power management and optional USB host access.
3. **Two distinct presentation experiences**:
   - Android phone/tablet: touch-first, responsive, with landscape training mode.
   - Google TV: remote-first, ten-foot UI, large high-contrast metrics and simplified navigation.
4. **A shared sensor abstraction** so that the workout engine does not depend on BLE, ANT+, a particular device, or a particular operating system.
5. **A staged connectivity strategy**: BLE first; external ANT+ USB investigated separately; smart-trainer resistance control explicitly treated as a future capability rather than implied by telemetry support.

The preferred initial implementation is a single repository and a shared Android-capable application foundation, with separate Android and TV product flavors or application targets. The exact packaging approach should be validated against Qt Android support, Google Play distribution requirements and the minimum device matrix before implementation begins.

### Recommended delivery order

- First: Android phone/tablet proof of concept and BLE telemetry.
- Second: Android tablet training experience and robust background/session behavior.
- Third: Google TV experience using the same domain and sensor abstractions.
- Fourth: optional phone-to-TV companion transport and external ANT+ USB research.
- Fifth: Google Play internal testing, staged rollout and operational hardening.

This order reduces risk because the Android tablet is the closest extension of the existing desktop trainer workflow. Google TV should follow once the shared mobile/platform foundations are proven.

---

## 2. Scope and product definition

### 2.1 Android phone and tablet application

The Android application is intended to let a user:

- Maintain a local workout library.
- Import ZWO files from local storage, downloads, cloud providers or Android's document picker.
- Configure FTP and other training preferences.
- Discover, connect, disconnect and remember BLE sensors.
- View live power, cadence and heart rate.
- Select and execute a structured workout.
- Keep the workout session alive while the display is dimmed or the user briefly switches applications, subject to Android lifecycle and foreground-service rules.
- Review basic workout completion information.
- Back up or export user data in a deliberate, user-controlled way.

The phone and tablet experiences should be responsive variants of one Android product, not separate codebases. The tablet is the primary target for actual indoor training. The phone is useful for setup, library management and training where the screen size is sufficient.

**Initial port boundary:** preserve the current desktop workout behavior where it can be safely shared, but reimplement Android-specific lifecycle, permissions, BLE and trainer-control transports. The desktop baseline already supports FTMS and ANT+ FE-C target-power control, local activity recording/FIT export, coaching, and Garmin/Strava uploads. None of those desktop capabilities should be advertised as Android-supported until the corresponding Android implementation and physical-device acceptance tests pass.

### 2.2 Google TV / Android TV application

The TV application is intended to use a television as a large training display. Its primary use case is a user riding an indoor bike while viewing the workout on a TV from a few metres away.

The TV experience should provide:

- A large workout profile and clear current interval.
- Oversized target and actual power.
- Large cadence and heart-rate values.
- Remaining interval and workout time.
- Sensor connection state and clear missing-data indicators.
- A simple workout library and workout selection flow.
- A remote-control-friendly start, pause, resume and stop interaction.
- A visible, deliberate exit/stop confirmation to avoid accidental session termination.
- A setup experience that does not require a keyboard or mouse for normal operation.

The TV application is not simply a scaled-up phone UI. It is a distinct interaction model.

### 2.3 Out of scope for the first port

The following should be treated as separate future work unless product priorities change:

- Smart-trainer resistance control (FTMS control point / ANT+ FE-C control).
- Cloud accounts, cloud synchronization or multi-device workout-library synchronization.
- Strava, Garmin Connect or other activity uploads.
- Full activity recording/export and advanced analytics.
- Social, coaching or multiplayer functionality.
- Subscription and payment infrastructure.
- A complete rewrite of the desktop application.
- Guaranteed ANT+ compatibility with all Android phones, TV boxes or USB receivers.
- Background sensor scanning without an active workout or explicit user intent.

---

## 3. Current repository assessment

The proposal is based on the code currently present on `main` at the commit stated above. The implementation details below are observations of the repository, not assumptions about future work.

### 3.1 Current technology

- C++20.
- Qt 6, with CMake.
- Qt Widgets for the desktop user interface.
- Qt SQL with SQLite for local persistence.
- Qt XML / `QXmlStreamReader` for ZWO import.
- Qt Bluetooth for BLE discovery and GATT connections.
- A separate Rust ANT+ bridge using `antplus-rs`, `rusb`, Tokio and newline-delimited JSON over a child process.
- GitHub Actions for Linux x64, Linux ARM64 and Windows x64 builds.
- Linux AppImage packaging and a Windows ZIP runtime package.

The existing CMake project currently builds one Qt Widgets executable and stages the ANT+ bridge beside it. The bridge is a desktop sidecar and should not be assumed to be directly portable to Android.

### 3.2 Reusable source areas

| Existing area | Current responsibility | Port recommendation |
|---|---|---|
| `src/workout.h` | Workout and interval data model | Preserve; remove UI/platform coupling if any is introduced |
| `src/workoutengine.*` | Workout timing, state, interval selection and target power | Preserve core behavior; make timing injectable/testable |
| `src/zwoimporter.*` | ZWO XML parsing | Preserve parser; separate file access from parsing |
| `src/workoutrepository.*` | SQLite workout and FTP persistence | Preserve schema concepts; introduce migrations and repository interfaces |
| `src/sensormanager.*` | BLE and ANT+ device lifecycle and telemetry aggregation | Refactor behind transport interfaces; retain protocol parsing where practical |
| `src/mainwindow.*` | Desktop UI and user interaction | Desktop-only; do not port as the mobile/TV UI |
| `antplus-bridge/` | Rust USB ANT+ sidecar | Desktop implementation; Android requires a different USB/permission integration |

### 3.3 Current behavior that constrains the port

The current user guide and source establish these product boundaries:

- BLE support includes FTMS Indoor Bike Data, Cycling Speed and Cadence (CSC), Cycling Power and Heart Rate services, including optional RR intervals from HRS notifications; FTMS Fitness Machine Control Point is used for trainer target-power control when granted. The desktop ANT+ bridge also records RR intervals from ANT+ HRM pages 4/0; the Android port needs a separate compatible ANT transport if that capability is required.
- ANT+ supports heart-rate, bicycle-power and FE-C fitness-equipment telemetry/control, subject to the supported USB receiver and user-supplied ANT+ network key. Standalone ANT+ speed/cadence profiles are not currently supported.
- Workout execution records timestamped telemetry and activity summaries locally; FIT activity export is implemented. ZWO and supported FIT workout import are available.
- Power and cadence coaching provide visual cues and optional rate-limited audio.
- Garmin Connect upload is wired end-to-end in the desktop UI but uses unofficial private endpoints. Strava uses official API v3 OAuth2. Both have manual/re-upload and optional auto-upload workflows with separate persisted state.
- The workout library and activity history are local-first. Provider uploads are opt-in; there is no general cloud synchronization of the library.
- The ANT+ implementation is a Rust USB sidecar launched by the desktop application; this process model is not directly portable to Android.

The Android and TV plans must preserve these boundaries unless the relevant feature is separately implemented and tested.

### 3.4 Technical debt and design opportunities to address before or during porting

1. **Workout engine clock dependency:** the current engine owns a Qt timer and elapsed timer. Introduce a clock abstraction or deterministic time source so the engine can be tested independently of a running event loop and can recover correctly after process suspension.
2. **Sensor manager responsibilities:** the current manager handles discovery, connection lifecycle, reconnection, device-role matching, telemetry aggregation and ANT+ process management. Split protocol transports from common device/session orchestration.
3. **File-path assumptions:** ZWO import currently reads a filesystem path. Android document providers often return content URIs rather than stable filesystem paths. Add a stream/byte-oriented parser API.
4. **Persistence lifecycle:** introduce explicit database schema migrations, backup/export semantics, corruption handling and transactional tests before multiple platform variants ship.
5. **Telemetry freshness:** model sample timestamps and stale-data status explicitly. A TV display must distinguish a live value from a value that stopped updating.
6. **Session recovery:** persist enough session state to recover from process death or device restart without silently pretending that a workout continued accurately while the app was not executing.
7. **ANT+ process model:** isolate desktop process launching from the shared sensor domain. Android should not inherit the desktop `QProcess` assumption.
8. **Platform capability detection:** distinguish “not supported”, “supported but disabled”, “permission missing”, “adapter unavailable”, “no devices found” and “device connected but no data received”.

---

## 4. Target architecture

### 4.1 Architectural principles

- **Domain logic is platform-neutral.** Workout calculations must not know whether they are running on Windows, Linux, Android or TV.
- **Presentation is platform-specific.** Phone/tablet and TV must have separate navigation and layout systems.
- **Sensors are normalized.** The workout engine receives normalized telemetry rather than BLE characteristics or ANT+ messages.
- **Capabilities are explicit.** A device/platform combination advertises what it can actually do.
- **No false persistence guarantees.** Session recovery must distinguish elapsed wall-clock time from time during which the app was actively receiving sensor data.
- **Local-first by default.** The current local-data model remains the default; cloud synchronization is not a prerequisite for the port.
- **No mandatory account.** A user should be able to install, import a workout, configure FTP and ride without registering for a Kinetiqo account.
- **Test hardware independently.** The domain layer and most protocol parsing should be testable without a physical trainer or sensor.

### 4.2 Logical component model

```mermaid
flowchart TB
    subgraph UX["Presentation targets"]
      DESK["Desktop UI<br/>Qt Widgets"]
      MOB["Android phone / tablet UI"]
      TV["Google TV UI<br/>remote-first"]
    end

    subgraph DOMAIN["Shared C++ domain"]
      MODEL["Workout and interval models"]
      IMPORT["ZWO parser"]
      ENGINE["Workout engine"]
      TELEMETRY["Normalized telemetry"]
      SESSION["Session state and recovery"]
      REPO["Repository interfaces"]
    end

    subgraph PLATFORM["Platform adapters"]
      ANDROID["Android lifecycle / permissions"]
      BLE["BLE transport"]
      USB["Android USB host adapter<br/>future / optional"]
      DESKTOP["Desktop BLE and ANT+ adapters"]
      STORAGE["SQLite and file access"]
    end

    DESK --> MODEL
    MOB --> MODEL
    TV --> MODEL
    MODEL --> IMPORT
    MODEL --> ENGINE
    ENGINE --> TELEMETRY
    ENGINE --> SESSION
    SESSION --> REPO
    ANDROID --> BLE
    ANDROID --> USB
    DESKTOP --> DESKTOP
    BLE --> TELEMETRY
    USB --> TELEMETRY
    DESKTOP --> TELEMETRY
    STORAGE --> REPO
```

This is a conceptual decomposition, not a prescribed final class diagram. The implementation should avoid circular dependencies and should make the domain library buildable without a UI target.

### 4.3 Suggested source layout

The exact folder structure should be settled after a small refactoring spike. A possible direction is:

```text
src/
  domain/
    model/
      workout.*
      workoutinterval.*
      telemetry.*
      device.*
    workout/
      workoutengine.*
      targetpowercalculator.*
      sessionclock.*
      sessionrecovery.*
    import/
      zwoparser.*
    repository/
      workoutrepository.*
      settingsrepository.*
      migrations/
  application/
    usecases/
      importworkout.*
      startworkout.*
      pauseworkout.*
      connectsensor.*
      configureprofile.*
    services/
      workoutsessionservice.*
      sensororchestrator.*
  platform/
    desktop/
      ble/
      antplus/
      storage/
    android/
      lifecycle/
      permissions/
      ble/
      storage/
      usb/
  ui/
    desktop/
    android/
      qml/
    tv/
      qml/
tests/
  domain/
  import/
  persistence/
  sensors/
  application/
```

Do not create all these directories mechanically before the first proof of concept. Introduce boundaries incrementally as real platform requirements demand them.

### 4.4 Shared domain library

Create a reusable CMake library, provisionally named `kinetiqo-trainer-core`.

Responsibilities:

- Workout and interval models.
- ZWO document parsing independent of a platform file picker.
- Target power calculations from FTP.
- Interval progression and workout state transitions.
- Normalized telemetry data structures.
- Sensor capability and connection-state models.
- Session-state serialization/recovery rules.
- Domain validation and error types.

The core should avoid direct dependencies on `QApplication`, widgets, platform file dialogs, Android Java classes, BLE controllers and process launching. It may continue to use Qt Core and selected Qt value types initially. A later move to a smaller standard-C++ domain is optional, not a prerequisite.

**Important timing decision:** use a monotonic clock while a process is alive. Persist a session checkpoint with wall-clock metadata only to support explicit recovery decisions. Never calculate an apparently continuous workout duration solely from wall-clock difference if the process may have been suspended or killed.

### 4.5 Application services

Application services orchestrate domain objects and platform adapters:

- `WorkoutSessionService`: owns the active session lifecycle and coordinates engine, persistence and telemetry.
- `SensorOrchestrator`: coordinates discovery, connection selection, reconnect policies and normalized device status.
- `WorkoutLibraryService`: imports, lists, deletes and validates workouts.
- `ProfileService`: manages FTP and user preferences.
- `PlatformCapabilityService`: reports supported transports, background behavior, USB availability and relevant permissions.

UI screens should call application services rather than directly manipulating SQL queries, BLE GATT objects or the workout engine.

### 4.6 Presentation technology decision

**Preferred direction: retain Qt and introduce Qt Quick / QML for new Android and TV interfaces, while keeping the existing Qt Widgets desktop application.**

Reasons:

- The product already uses Qt and CMake.
- The C++ domain can be exposed to QML through well-defined models and context objects.
- QML is well suited to responsive touch interfaces, large TV layouts, transitions and remote focus navigation.
- A shared design-token system can preserve Kinetiqo branding across phone, tablet and TV.
- The existing desktop UI can continue to evolve independently.

The main alternative is a native Kotlin/Jetpack Compose UI with JNI bindings to the C++ core. That option may offer more direct access to Android-specific APIs and native TV patterns, but introduces a second UI technology and a larger interop boundary. It should be selected only if a technical spike shows that Qt Quick cannot satisfy required Android/TV integration, packaging, performance or accessibility needs.

Do not rewrite the domain in Kotlin merely to obtain a native UI. Keep the decision focused on presentation and platform integration.

---

## 5. Android product experience

### 5.1 Supported device classes

The Android product should support three practical layouts:

1. **Phone portrait:** library, profile, import, setup and compact workout monitoring.
2. **Tablet portrait:** library and setup with more detail; training mode may remain landscape.
3. **Tablet landscape:** primary indoor training experience with a large workout graph and live metrics.

The active workout screen should support landscape orientation as a user preference. Avoid forcing landscape globally, because library management and import are more natural in portrait.

### 5.2 Navigation model

Proposed top-level destinations:

- **Train:** active workout or workout-ready state.
- **Library:** imported workouts and workout details.
- **Sensors:** BLE discovery, connected devices, remembered roles and diagnostics.
- **Profile:** FTP, units, display preferences and data management.
- **Settings:** protocol toggles, diagnostics, permissions and app information.

For phone layouts, use a bottom navigation or compact navigation rail where appropriate. For tablets, use a navigation rail and wider content panels. Keep the active workout screen free of unnecessary navigation chrome.

### 5.3 Workout screen information hierarchy

The training screen should prioritize information in this order:

1. Current interval name and remaining time.
2. Target power and actual power.
3. Workout profile with current interval highlighted and upcoming intervals visible.
4. Cadence and heart rate.
5. Total workout progress and remaining time.
6. Sensor connection/freshness indicators.
7. Start, pause/resume and stop actions.

Design principles:

- Large numerals and strong contrast.
- Consistent units and explicit missing-data indicators.
- No stale sensor value presented as live.
- Avoid excessive animation that consumes battery or distracts the rider.
- Controls should remain reachable without accidental activation.
- Provide a simple “keep screen awake during workout” setting; default behavior should be conservative and explained.

### 5.4 Import flow

Android import must use the system document picker / Storage Access Framework rather than requiring broad storage access.

Conceptual flow:

1. User chooses Import ZWO.
2. Android document picker opens with an appropriate file-type filter where supported.
3. App receives a content URI.
4. Platform adapter obtains a read stream.
5. ZWO parser consumes bytes or a stream, not a presumed filesystem path.
6. Parsed workout is validated and previewed.
7. User confirms import.
8. Repository stores workout metadata and normalized intervals transactionally.
9. UI reports success or actionable parse/validation errors.

Retain the original source document URI only if the app has a clear use for it and the permission lifetime is understood. The imported workout itself should remain usable if the original provider file is moved or deleted.

### 5.5 Android permissions and capability UX

The app should request permissions only when the user invokes the corresponding feature.

At minimum, design and validate:

- Bluetooth scan/connect permissions on Android versions that require them.
- Legacy location permission behavior on older Android versions where applicable to BLE discovery.
- Foreground-service permissions and service type declarations for an active workout/sensor session.
- Notification permission behavior on Android versions where it applies.
- USB device permission prompts if external USB hardware is introduced.
- File access through the document picker rather than broad storage permissions.

Exact manifest declarations, target SDK and permission flows must be confirmed against the Android SDK and Google Play requirements at implementation time. The concept must not freeze an API level or policy assumption that may become stale.

Permission UX requirements:

- Explain why the permission is needed before requesting it.
- Handle denial, permanent denial and “not now”.
- Provide a route to Android settings when the user has permanently denied a required permission.
- Do not block library or offline workout browsing when Bluetooth permission is absent.
- Distinguish Bluetooth being disabled from Bluetooth permission being denied.

---

## 6. Google TV / Android TV product experience

### 6.1 Product role

Google TV should be treated as a **dedicated training display and potentially a sensor host**, not merely as a phone app rendered on a television.

The TV's large display is valuable for workout visualization and metrics. The TV's hardware, Android version, BLE stack, USB ports and power behavior vary significantly by manufacturer and model. Therefore, the TV app must detect capabilities at runtime and must not assume that every TV supports BLE Central or USB host.

### 6.2 TV navigation and remote interaction

The UI must be fully usable with a standard directional remote:

- D-pad up/down/left/right.
- Select/OK.
- Back.
- Home/system exit behavior.
- Optional media buttons only if a specific, documented mapping is useful.

No screen may require touch, pointer hover, drag-and-drop, a keyboard or a mouse for its primary flow.

Focus rules:

- Every interactive control has a visible focused state.
- Focus order follows the visual hierarchy.
- Dialogs trap focus appropriately and return focus to the invoking control when closed.
- The Back button has predictable behavior.
- Long lists support directional navigation and sensible scroll increments.
- Destructive actions require confirmation.
- The workout screen should avoid focusable controls that steal focus during a ride.

### 6.3 TV screen model

Suggested screens:

1. **Home / Ready:** large Start or Continue action, selected workout, sensor summary.
2. **Workout library:** card or row layout with workout name, duration and a simple intensity/profile preview.
3. **Workout details:** interval summary and Start action.
4. **Sensor setup:** BLE scan, device list, role assignment and connection status.
5. **Active workout:** full-screen training dashboard.
6. **Pause overlay:** Resume, Stop workout and return options.
7. **Completion:** workout finished, elapsed time, summary and next action.
8. **Settings:** FTP, units, display behavior, sensor preferences and diagnostics.

The active workout screen should be optimized for glanceability from across a room. It should avoid small text and dense configuration controls.

### 6.4 TV dashboard composition

Conceptual layout:

- Upper region: workout name, current interval, elapsed/remaining time.
- Main region: target power and actual power as the dominant visual elements.
- Secondary metrics: cadence and heart rate.
- Lower region: interval profile, current position and next interval.
- Persistent status: connected sensor names or roles, stale/missing telemetry, and a subtle connection warning.

The design should be readable at typical TV viewing distances. Use large type, restrained colors, strong contrast and no fine-grained charts that lose meaning at distance.

### 6.5 TV-specific Android requirements

The implementation must validate:

- TV launcher discoverability and appropriate Android TV / Google TV manifest metadata.
- Leanback launcher intent and TV banner assets as required by the target distribution channel.
- D-pad focus behavior on physical devices and emulator.
- No touchscreen dependency in the TV experience.
- Landscape presentation and TV safe-area behavior.
- Remote Back and Home handling.
- BLE capability detection across a representative TV device matrix.
- Whether the TV can keep the app and BLE connection active while the screen is on and the workout is running.
- Whether USB host is available on target hardware; do not assume it.
- Google Play TV catalog eligibility and current quality requirements.

A TV app that requires a phone for every setup action is not a complete TV experience. However, an optional companion workflow can make device pairing and configuration much easier.

### 6.6 Phone-to-TV companion model

Consider a later optional companion mode:

- TV displays a pairing code or QR code.
- Android phone joins the same local network and pairs with the TV.
- Phone can import/select workouts, configure FTP and help select sensors.
- TV remains the primary workout display.
- Telemetry can be sourced from the TV directly or forwarded from the phone, depending on actual platform capabilities.

This must be designed as an optional convenience, not a mandatory cloud dependency.

If telemetry is forwarded over the local network, define an authenticated local session, protocol versioning, reconnect behavior, latency budget, and a clear indication of which device owns the active sensor connection. Do not expose a listening unauthenticated control endpoint on the home network.

### 6.7 TV sensor ownership decision

Three deployment patterns should be evaluated:

**A. TV connects directly to BLE sensors**

Advantages:
- No second device required.
- TV owns discovery and telemetry.
- Simple conceptual architecture.

Risks:
- BLE Central support varies by TV model.
- Pairing and background behavior differ by manufacturer.
- The TV may be far from sensors or shielded by its location.

**B. Phone connects to sensors and forwards telemetry to TV**

Advantages:
- Phone BLE support is generally more predictable.
- Phone can assist with setup and sensor selection.
- TV can focus on display and workout interaction.

Risks:
- Requires two devices during the workout.
- Requires a local communication protocol and reconnect strategy.
- Phone battery and lifecycle become part of the training system.
- The system must prevent duplicate sensor ownership.

**C. TV direct BLE with optional phone fallback**

This is the recommended target architecture. Start with direct BLE where supported, then add phone relay as a fallback after the TV-only experience has been validated.

The app should expose a clear connection topology: “Sensors connected to TV” or “Sensors supplied by phone”. It must never silently switch sources mid-session without a visible state transition.

---

## 7. Sensor and connectivity architecture

### 7.1 Normalize telemetry before it reaches the workout engine

The workout engine should consume a normalized telemetry structure independent of transport.

Proposed conceptual fields:

- Device identity and display name.
- Sensor role(s): heart rate, power, cadence, trainer.
- Transport: BLE, ANT+, phone relay, future transport.
- Current measurements and units.
- Sample timestamp (monotonic/session-relative and wall-clock metadata as appropriate).
- Availability flag per measurement.
- Freshness state: live, delayed, stale, unavailable.
- Connection state: discovered, connecting, connected, reconnecting, disconnected, failed.
- Optional signal quality / RSSI.
- Capability flags (telemetry types, control support, battery if available).

Do not treat one physical device as one role only. A smart trainer may expose power and cadence; an FTMS device may expose multiple metrics. Role assignment should support one device serving multiple roles and deterministic precedence when two devices report the same metric.

### 7.2 BLE implementation

The current Qt Bluetooth implementation is a useful protocol reference. The Android transport must be validated independently on real devices.

Initial profiles:

- FTMS Indoor Bike Data.
- Cycling Power Measurement.
- Cycling Speed and Cadence Measurement.
- Heart Rate Measurement.

Implementation work:

1. Isolate byte parsing from GATT connection code.
2. Add unit tests for characteristic flags, optional fields, payload lengths, wraparound counters and malformed packets.
3. Define device capability records from advertised services and discovered GATT services.
4. Implement Android permission-aware scanning.
5. Implement connection and service discovery with timeouts.
6. Subscribe to notifications/indications as required.
7. Handle GATT errors, disconnects, adapter off/on and permission revocation.
8. Add bounded exponential reconnect with cancellation and user override.
9. Record sample timestamps and detect stale data.
10. Test multiple sensors concurrently and devices exposing overlapping metrics.

The existing reconnect logic is a useful starting point, but Android background and GATT behavior must be treated as platform-specific rather than assumed to match Windows/Linux.

### 7.3 Sensor role selection and conflict resolution

The current application has roles such as heart rate, cadence, power and trainer. The mobile/TV design should make role ownership explicit.

Proposed behavior:

- Remember successful device-to-role associations.
- Permit one device to satisfy several roles.
- Let the user override automatic matching.
- Prefer the explicitly selected source over an automatically discovered duplicate.
- Warn when two active devices provide the same metric.
- Do not silently alternate between power sources.
- Show which device is currently supplying each displayed metric.
- Provide a one-action disconnect and a “forget device” action.

### 7.4 Stale telemetry policy

A value is not live merely because it is non-null.

For each measurement, define a freshness threshold based on its expected update cadence. When the last sample exceeds the threshold:

- Mark the value stale.
- Visually de-emphasize or replace it with a stale indicator.
- Preserve the last value only if it is clearly labeled as stale.
- Do not use stale data as evidence that the sensor remains healthy.
- Do not silently feed stale values into any future closed-loop control logic.

Freshness thresholds should be configurable by protocol/measurement and tested against real sensor rates.

### 7.5 ANT+ strategy

The current Rust ANT+ bridge is a separate desktop executable using `rusb` and a JSON-lines protocol. Android should not attempt to launch this binary as if it were a desktop sidecar.

Recommended staged strategy:

**Phase 1 — research complete:** BLE remains the baseline mobile transport. The official ANT Android SDK confirms built-in ANT and external USB ANT support on Android devices with USB Host/OTG. Android ANT+ Plugins also expose Fitness Equipment Controls. The SDK's latest documented release is June 2023, so maintenance and current-Android compatibility remain proof-of-concept risks.

**Phase 2 — proof of concept:** use the ANT+ Plugins / ANT Radio Service APIs for built-in ANT and supported USB sticks. Validate a phone/tablet with built-in ANT and a separate USB-OTG receiver path. Validate USB attach/detach, permissions, service availability, USB power, screen-off continuity and FE-C control.

**Phase 3 — platform adapter:** implement the Android-facing adapter in Kotlin/Java around the official service SDK and bridge normalized events/commands to the shared C++ sensor abstraction. Keep the existing Rust `rusb` desktop sidecar unchanged; do not assume it can be launched or reused as an Android executable. Use low-level AntLib only if the profile API does not expose a required operation.

**Phase 4 — TV and compatibility matrix:** test selected Android TV / Google TV models for USB Host, stable power, service compatibility and BLE central support. Keep authenticated phone-to-TV sensor relay as the fallback. Publish only verified receiver/device combinations.

Important constraints:

- The current bridge targets a specific ANT USB Stick 2 USB identity and has a licensing/network-key requirement.
- Do not embed, redistribute or hard-code a licensed ANT+ network key.
- Do not assume that a USB VID/PID match proves a receiver is fully usable.
- USB permission must be granted by Android to the application at runtime.
- The Android app must handle USB detach while scanning or connected.
- Google TV support is optional and device-specific.

### 7.6 Existing desktop trainer control and Android port requirements

The desktop baseline already sends target power through Bluetooth FTMS and ANT+ FE-C. The Android port must reproduce this as a dedicated platform control service rather than assuming that the desktop SensorManager or USB sidecar can be reused unchanged.

Port requirements:

- FTMS Fitness Machine Control Point Request Control, Set Target Power, indication handling and Stop semantics.
- ANT+ FE-C Data Page 49 only if Android USB Host, receiver support, licensing and a maintainable native bridge are validated.
- Target-power conversion, rate limiting, one-control-channel arbitration and trainer ownership handling.
- Explicit states for unsupported, permission denied, request rejected, control granted, command failed and disconnected.
- Safe stop/disengagement on pause, stop, session loss and service teardown; never leave stale target power active after losing ownership.
- Protocol tests plus physical trainer acceptance for each supported Android device/OS combination.

The workout engine should publish target changes; a dedicated trainer-control service owns BLE/ANT+ writes, acknowledgement, timeouts and safety rules.

---

## 8. Workout engine, timing and session lifecycle

### 8.1 Preserve the existing workout semantics

The current engine supports loading a workout and FTP, starting, pausing, resuming, stopping, and publishing snapshots containing interval progress, target power and telemetry.

Preserve the user-visible semantics unless tests identify a defect. Before porting, create characterization tests for:

- Empty workout.
- One interval.
- Multiple intervals.
- Ramp interval interpolation.
- Exact interval boundaries.
- Pause/resume.
- Stop and restart.
- Finish event emitted once.
- FTP clamping and target-power calculation.
- Telemetry updates while running and paused.

### 8.2 Deterministic clock

The current engine uses Qt timers and elapsed time. Introduce a clock interface or inject a monotonic time source.

Why:

- Unit tests should advance time without sleeping.
- Android may pause or delay UI callbacks.
- The UI refresh rate must not determine workout timing.
- A long UI frame or TV animation must not change interval duration.
- Session recovery must distinguish process uptime from wall-clock time.

The workout engine should calculate state from a monotonic elapsed duration, not from the number of timer ticks received.

### 8.3 Active workout execution on Android

An active workout may need to continue while the screen is dimmed or another app briefly covers the UI. Android background-execution restrictions mean this must be designed around a correctly declared foreground service where appropriate, with a persistent notification and current platform requirements.

Conceptual lifecycle:

1. User explicitly starts a workout.
2. Application service validates workout and sensor state.
3. Android foreground execution is started in the required order and with the required service type/permissions.
4. Session engine runs independently of the visible screen.
5. UI observes session snapshots.
6. If the activity is recreated, it reattaches to the active session service.
7. If the process is killed, a persisted checkpoint supports an explicit recovery choice.
8. If the user stops the workout, sensor connections and foreground execution are released.

The implementation must verify the latest Android rules for foreground service types, notification permission and start restrictions. Do not rely on an indefinitely running background service without a user-visible active workout.

### 8.4 Screen and power behavior

During an active workout:

- Offer a “keep display awake” preference.
- Avoid forcing maximum brightness.
- Avoid an unconditional wake lock.
- Keep the app's active-session behavior explicit.
- For TV, account for screen saver, ambient mode, HDMI/display sleep and vendor power management.
- Provide a clear recovery state if the display returns after a long interruption.

A wake lock should be justified by a real requirement and held only for the shortest necessary duration.

### 8.5 Session recovery rules

Persist a session checkpoint containing:

- Workout identifier and immutable workout snapshot/version.
- FTP value used for the session.
- Session state.
- Elapsed active duration.
- Current interval and interval progress.
- Last checkpoint timestamp.
- Last known telemetry timestamps, for diagnostics only.
- App/session version.

On relaunch:

- If there was no active session, show the normal home state.
- If a session was active, show a recovery screen.
- Explain that sensor continuity may have been interrupted.
- Offer resume from checkpoint, finish/discard, or inspect details.
- Never silently resume a session and claim continuous telemetry across process death.
- Keep the original workout definition stable for the active session even if the library entry is later edited or deleted.

---

## 9. Persistence, import and data portability

### 9.1 Database direction

Retain SQLite initially. It is already used by the desktop product and is a reasonable local database for mobile and TV.

Before multi-platform rollout:

- Introduce a schema version table.
- Implement ordered database migrations.
- Test migration from every released desktop/mobile schema.
- Enable and verify foreign-key behavior.
- Use transactions for workout plus interval insertion.
- Define recovery for interrupted writes.
- Add database integrity checks and actionable error messages.
- Avoid storing secrets in the workout database.

The current tables for workouts, settings and workout intervals are sufficient for the present desktop feature set, but the mobile/TV design will likely require additional tables for device associations, profile preferences, session checkpoints and migration metadata.

### 9.2 Proposed conceptual entities

- Workout.
- Workout interval.
- User profile / training preferences.
- Remembered sensor.
- Sensor-role association.
- Active workout session.
- Session checkpoint.
- Application setting.
- Database migration record.

Keep device addresses and identifiers local. Avoid collecting unnecessary hardware identifiers or transmitting them to any service.

### 9.3 Import pipeline

Separate the parser from the input mechanism:

- `ZwoParser::parse(QIODevice&)` or a byte-oriented equivalent.
- Desktop adapter opens a local file.
- Android adapter opens a content URI.
- TV may import through a paired phone, USB storage where supported, or a local-network transfer flow.
- All platforms use the same validation and interval conversion rules.

TV should not require typing long file paths or navigating a complicated file manager. The preferred TV import route is selecting a workout already on the TV or transferring it from a phone.

### 9.4 Backup and export

For the initial release, provide explicit local export/import:

- Export workout library and profile settings in a documented versioned format.
- Exclude secrets and USB/Bluetooth transient state unless specifically requested.
- Validate import before replacing existing data.
- Avoid overwriting user data without a confirmation and backup.
- Document how a user can move workouts from desktop to Android.

Cloud synchronization is not needed for the initial port.

---

## 10. Design system and accessibility

### 10.1 Shared brand system

Reuse the Kinetiqo logo and established dark visual identity, but define reusable design tokens:

- Background and surface levels.
- Primary, secondary and warning colors.
- Typography scale.
- Metric number styles.
- Spacing and corner radii.
- Sensor connection/freshness states.
- Focus and selection states.
- Chart/profile colors and interval semantics.

Tokens may be shared conceptually while components differ by form factor.

### 10.2 Phone/tablet visual principles

- Responsive grid.
- Clear touch targets.
- Support system font scaling where possible.
- Portrait library and settings.
- Landscape training dashboard.
- No hover-only actions.
- Accessible labels for icon-only controls.
- Avoid color-only status communication.

### 10.3 TV visual principles

- Ten-foot typography and high contrast.
- Visible D-pad focus.
- Generous spacing and large hit/focus regions.
- Minimal text entry.
- No hover assumptions.
- No tiny charts, dense tables or mobile-style bottom navigation.
- Important state changes announced visually and, where supported, accessibly.
- Focus never disappears behind overlays or off-screen content.

### 10.4 Accessibility and localization

Plan for:

- TalkBack on Android.
- TV screen-reader compatibility where available.
- Content descriptions for metrics and controls.
- Sufficient contrast and non-color state indicators.
- Dynamic text sizing where practical.
- Units and number formatting by locale.
- Initial language strategy based on current product scope; do not introduce a complex translation pipeline unless the project is ready to maintain it.

---

## 11. Build system and repository strategy

### 11.1 Keep one repository

Continue using `lhotakj/kinetiqo-trainer`.

Benefits:

- One source of truth for workout semantics.
- Shared versioning and issue tracking.
- Shared domain tests.
- Shared release notes and documentation.
- Desktop remains buildable while Android and TV are developed.

Do not create a separate Android repository unless the build or release lifecycle becomes demonstrably unmanageable.

### 11.2 CMake targets

Refactor the current single executable into separate targets:

- `kinetiqo-trainer-core`: shared domain/application logic.
- `kinetiqo-trainer-desktop`: existing Qt Widgets desktop executable.
- `kinetiqo-trainer-android`: Android Qt/QML application.
- `kinetiqo-trainer-tv`: TV product target/flavor, sharing Android platform foundation and core.

A single Android package with runtime adaptation may be viable, but separate TV product flavor/package metadata is likely cleaner for launcher intent, banners, store targeting and TV-specific UX. Decide after a packaging spike.

The existing desktop targets must continue to compile and pass tests throughout the refactor.

### 11.3 Android build prerequisites

At implementation time, pin and document a tested matrix of:

- Qt version and required Qt modules.
- Android SDK command-line tools.
- Android platform SDK.
- Android Build Tools.
- NDK version.
- JDK version.
- Gradle and Android Gradle Plugin compatibility.
- CMake version and Ninja.
- ABI targets.
- Minimum supported Android API.
- Target API required for current Google Play submission.

Do not select versions solely because they are the latest. Select a mutually compatible, reproducible matrix supported by the chosen Qt release and current Play requirements.

### 11.4 ABI strategy

Initial Android ABI proposal:

- `arm64-v8a`: required primary target.
- `x86_64`: useful for emulator and automated smoke tests; publish only if packaging and support justify it.
- `armeabi-v7a`: defer unless there is a specific device requirement and the complete dependency chain supports it.

Google TV devices are not all identical. Confirm the CPU ABI and Android version of target devices before finalizing support claims.

### 11.5 Rust bridge

Do not make the existing Rust ANT+ bridge a required dependency of the first Android build.

Keep desktop bridge build/test steps unchanged. If Android ANT+ becomes a priority, build a separate Android-specific transport integration and decide whether Rust remains the best implementation language after validating USB access and library compatibility.

### 11.6 CI workflow design

Extend GitHub Actions incrementally:

1. Existing desktop Linux x64.
2. Existing desktop Linux ARM64.
3. Existing desktop Windows x64.
4. Android core/unit tests.
5. Android arm64 debug build and install/start smoke test.
6. Android release AAB build and artifact upload.
7. TV flavor build and manifest/launcher validation.
8. Emulator smoke tests.
9. Static analysis, dependency/license checks and artifact signing validation.

Keep platform jobs independent where possible. A failure in Android should not prevent a developer from diagnosing a desktop regression, but a release should not be declared complete until every platform included in that release has passed its required checks.

### 11.7 Build artifact naming

Use clear platform names, for example:

- `kinetiqo-trainer-android-arm64-debug.apk`
- `kinetiqo-trainer-android-universal-debug.apk` (only if actually built)
- `kinetiqo-trainer-android-release.aab`
- `kinetiqo-trainer-google-tv-release.aab` (if separate flavor artifact is required)

Artifact names should include version and build metadata in release summaries. Avoid publishing debug builds as production deliverables.

### 11.8 Signing and secrets

- Keep Android upload/signing keys in GitHub Actions secrets or a secure signing service.
- Never commit keystores, passwords, API keys or ANT+ network keys.
- Separate debug and release signing.
- Restrict release signing to protected release workflows.
- Document key backup and recovery; losing the Play signing identity can block updates.
- Prefer Play App Signing where appropriate and verify current enrollment requirements.
- Do not print secret values in CI logs.

---

## 12. Google Play distribution strategy

### 12.1 Distribution tracks

Use a staged release process:

1. Local developer install.
2. CI-generated debug artifact.
3. Internal testing track.
4. Closed testing with a small hardware cohort.
5. Open testing if useful.
6. Production staged rollout.
7. Gradual expansion after crash, ANR and compatibility signals are acceptable.

### 12.2 Separate Android and TV listings

Evaluate whether phone/tablet and TV should be:

- One package with device-feature filtering and form-factor adaptation, or
- Separate application IDs/flavors with distinct store listings.

The decision should consider:

- Google Play device catalog and TV distribution behavior.
- Different screenshots, descriptions and feature declarations.
- Different minimum hardware capabilities.
- Independent release cadence.
- User confusion if TV and phone variants appear as separate products.
- Whether the TV app is useful without the phone app.

The concept favors distinct product experiences and likely separate flavors. It does not mandate separate package IDs until a Play distribution spike proves the best option.

### 12.3 Store readiness

Before submission, prepare:

- App name and short/full descriptions.
- Phone/tablet screenshots.
- TV screenshots and banner assets.
- Privacy policy.
- Data safety declaration based on actual data collection.
- Content rating.
- Support contact and support page.
- App icon and feature graphics.
- Permission explanations.
- Test account instructions only if an account is later introduced.
- Accurate compatibility statements for BLE and USB devices.

Do not claim universal trainer or ANT+ compatibility. Publish a tested compatibility list and explain that BLE service support varies by device.

### 12.4 Privacy posture

The product is local-first. The privacy policy and Play disclosures should accurately state:

- What data remains on device.
- Whether diagnostic/crash data is collected.
- Whether any analytics are used.
- Whether device identifiers are stored locally.
- Whether phone-to-TV communication stays on the local network.
- Whether any cloud service is contacted.
- How users can delete or export local data.

Do not add analytics or telemetry collection by default without a separate product/privacy decision.

---

## 13. Testing and quality strategy

### 13.1 Domain tests

Run on all desktop and Android build targets:

- Workout model validation.
- ZWO parsing and malformed XML.
- Interval calculations and boundaries.
- FTP-relative power target calculations.
- Ramp interpolation.
- Session state transitions.
- Pause/resume and finish semantics.
- Checkpoint serialization and recovery decisions.
- Unit conversions.
- Telemetry freshness.
- Duplicate sensor role conflict rules.

Use deterministic time injection. Avoid tests that sleep for real workout durations.

### 13.2 Persistence tests

- Fresh database initialization.
- Migration from each released schema.
- Interrupted import rollback.
- Duplicate workout behavior.
- Large workout library.
- Corrupt database recovery messaging.
- Backup/export/import round trip.
- App upgrade preserving data.
- Session checkpoint recovery after simulated process death.

### 13.3 BLE protocol tests

Use captured or synthetic byte payloads for:

- FTMS Indoor Bike Data optional fields and flags.
- Cycling Power Measurement flags and optional data.
- CSC crank revolution counters and event-time wraparound.
- Heart Rate Measurement 8-bit and 16-bit formats.
- Truncated/invalid packets.
- Unknown flags and unsupported fields.
- Stale data and reconnect behavior.

Protocol parser tests should not require BLE hardware.

### 13.4 Android integration tests

Test on physical devices, not only emulator:

- Android phone on at least two major OS versions within the support range.
- Android tablet.
- Different Bluetooth chipsets where practical.
- Permission granted, denied and revoked.
- Bluetooth toggled off/on.
- App backgrounded and restored.
- Screen locked/unlocked.
- Notification interaction.
- Process killed during an active workout.
- Sensor out of range and reconnect.
- Multiple simultaneous sensors.
- File import from Downloads and a cloud document provider.
- Upgrade from a previous app version without data loss.

### 13.5 Google TV integration tests

Use at least:

- Android TV / Google TV emulator for navigation and layout.
- One Google TV device or television.
- One additional TV/streaming device if broad compatibility is claimed.

Test:

- D-pad navigation across every screen.
- Back and Home behavior.
- Focus recovery after dialogs.
- Remote-only workout start/pause/stop.
- Large-distance readability.
- TV screen saver and display sleep.
- App process recreation.
- BLE support and sensor reconnect on each target device.
- Phone relay fallback, if implemented.
- Network interruption and re-pairing.

Do not infer TV BLE compatibility from emulator success.

### 13.6 Hardware test matrix

Create and maintain a table with:

- Manufacturer/model.
- Android/TV OS version.
- CPU ABI.
- Bluetooth chipset if known.
- BLE scan result.
- Each supported BLE service.
- Simultaneous sensor count.
- Reconnect result.
- Screen-off result.
- USB host capability.
- ANT+ receiver model and outcome, if applicable.
- Known limitations.

The first compatibility list should be intentionally small and truthful.

### 13.7 Performance and reliability targets

Define measurable targets during the proof of concept, then freeze them before beta:

- Time from app launch to usable library.
- BLE scan start-to-first-device latency.
- Time to first telemetry sample after connection.
- Maximum telemetry staleness during a stable ride.
- Reconnect time after brief signal loss.
- UI frame stability on the active workout screen.
- CPU and battery consumption over a representative workout.
- Memory usage over a long session.
- Recovery behavior after screen lock and process restart.

Do not invent numeric guarantees before collecting baseline measurements on actual hardware.

---

## 14. Phased implementation roadmap

The phases below are a proposed sequence. They are intentionally deliverable-based so that work can pause between milestones without leaving an untestable half-port.

### Phase 0 — Product decisions and technical discovery

**Goal:** remove the largest architecture and distribution unknowns before committing to the full implementation.

Tasks:

1. Confirm supported Android phone/tablet range.
2. Identify one target Android tablet and one target Google TV device.
3. Confirm whether TV should connect to sensors directly, use a phone relay, or support both.
4. Confirm whether ANT+ is required for the first mobile release.
5. Confirm whether phone and TV need separate Play listings.
6. Select Qt version and Android toolchain candidate.
7. Build a minimal Qt Quick Android sample with the intended Qt/SDK/NDK matrix.
8. Build a minimal TV sample and verify remote focus and launcher discovery.
9. Verify Qt Bluetooth discovery and GATT on at least one physical Android device.
10. Write an architecture decision record for UI technology, packaging and sensor ownership.

**Exit criteria:**

- Android sample installs and launches on the target tablet.
- TV sample installs and launches on the target TV device or a representative certified device.
- BLE capability is demonstrated on Android hardware.
- Build toolchain is reproducible in CI.
- Remaining platform unknowns are documented with owners and decisions.

### Phase 1 — Domain extraction and characterization tests

**Goal:** make the existing product logic reusable without breaking desktop.

Tasks:

1. Add characterization tests for current workout behavior.
2. Extract workout model, interval logic and target-power calculations into a core target.
3. Separate ZWO parsing from filesystem access.
4. Introduce deterministic clock injection.
5. Define normalized telemetry and device capability models.
6. Define application service interfaces.
7. Add database schema versioning and migrations.
8. Keep the desktop UI using the refactored core.
9. Run all existing desktop builds and tests.
10. Compare behavior before/after refactor using representative ZWO fixtures.

**Exit criteria:**

- Desktop builds still pass on Linux x64, Linux ARM64 and Windows x64.
- Core tests run without a GUI.
- ZWO parser accepts streams/bytes and desktop file import remains functional.
- No regression in interval progression or FTP calculations.
- Database migration tests pass.

### Phase 2 — Android application shell

**Goal:** produce a working installable Android app with library and profile functionality.

Tasks:

1. Add Android CMake target and Qt Android deployment configuration.
2. Add Android application manifest and package metadata.
3. Implement Android application bootstrap and lifecycle integration.
4. Add Qt Quick/QML navigation shell.
5. Implement responsive phone/tablet layout.
6. Add local SQLite initialization and migration execution.
7. Implement workout library list/detail screens.
8. Implement FTP profile screen.
9. Implement ZWO import through Storage Access Framework.
10. Add user-visible error handling and diagnostics.
11. Add app icon, splash/branding and package version metadata.
12. Add debug APK build to GitHub Actions.
13. Add emulator install/start smoke test.

**Exit criteria:**

- Installs and launches on a physical Android device.
- User can import a ZWO workout.
- Imported workout remains after app restart.
- FTP setting persists.
- No desktop source behavior has regressed.
- CI produces a reproducible debug APK.

### Phase 3 — Android BLE and sensor orchestration

**Goal:** connect real sensors and deliver trustworthy telemetry to the workout engine.

Tasks:

1. Refactor BLE parsing into testable protocol modules.
2. Implement Android permission request flows.
3. Implement BLE discovery and device filtering.
4. Implement GATT connection and service discovery.
5. Subscribe to FTMS, Cycling Power, CSC and Heart Rate notifications as applicable.
6. Normalize telemetry and attach sample timestamps.
7. Implement connection-state and freshness state.
8. Implement remembered device-role associations.
9. Implement duplicate metric conflict handling.
10. Implement reconnect with bounded retry and user cancellation.
11. Add sensor setup and diagnostics UI.
12. Add physical-device integration tests.
13. Verify multiple simultaneous sensors.

**Exit criteria:**

- Supported BLE devices can be discovered and connected on the target Android device.
- Power, cadence and heart rate are correctly parsed for supported profiles.
- Missing and stale data are represented correctly.
- Bluetooth off/on and brief sensor loss do not crash the app.
- A user can identify which device supplies each metric.

### Phase 4 — Android workout execution

**Goal:** run a complete workout reliably on a phone/tablet.

Tasks:

1. Build the workout detail and pre-ride readiness flow.
2. Implement active workout dashboard in landscape and responsive compact mode.
3. Bind the UI to application session service snapshots.
4. Implement start, pause, resume, stop and finish flows.
5. Implement foreground execution for active workout where required.
6. Implement notification controls/state where appropriate.
7. Implement keep-screen-awake preference.
8. Implement session checkpoint and recovery prompt.
9. Test screen lock, background/foreground transitions and process death.
10. Measure battery and CPU use.
11. Add completion screen and basic local session summary only to the extent supported by implemented data.

**Exit criteria:**

- User can import, select and complete a structured workout.
- Timing remains correct despite UI frame delays.
- Sensor values update while workout is active.
- Session behavior is explicit after screen lock or process death.
- No claim of continuous recording is made across a process interruption.

### Phase 5 — Android beta and Play readiness

**Goal:** deliver a stable Android beta through Google Play testing.

Tasks:

1. Define release signing and secret management.
2. Produce release AAB.
3. Validate target SDK and Play policy requirements.
4. Prepare privacy policy and data safety disclosures.
5. Prepare screenshots, icon and store text.
6. Set up internal testing.
7. Test upgrades and database migrations from beta builds.
8. Collect opt-in crash/diagnostic signals if approved.
9. Fix stability, lifecycle and compatibility defects.
10. Publish closed testing build.

**Exit criteria:**

- AAB installs through Play internal testing.
- Upgrade path preserves local workouts and FTP.
- Signing and release workflow are documented.
- Store disclosures match actual behavior.
- Known hardware limitations are published.

### Phase 6 — Google TV experience

**Goal:** create a first-class TV training display using the shared core.

Tasks:

1. Confirm target TV hardware and Android TV/Google TV version.
2. Add TV product flavor/target and launcher metadata.
3. Add TV banner and store assets.
4. Implement remote-first navigation and focus management.
5. Implement workout library optimized for TV.
6. Implement workout details and pre-ride readiness.
7. Implement full-screen training dashboard.
8. Implement remote-controlled pause/resume/stop and confirmation flows.
9. Implement TV settings and sensor setup.
10. Validate screen saver, display sleep and app lifecycle.
11. Test D-pad navigation on emulator and physical remote.
12. Validate direct BLE capability on target TV hardware.
13. Add TV CI build and smoke test.

**Exit criteria:**

- TV app is discoverable in the intended TV launcher/store context.
- All core flows work with remote only.
- Dashboard is readable from typical viewing distance.
- Workout timing and session lifecycle are correct.
- BLE support is accurately advertised for tested devices only.

### Phase 7 — Phone-to-TV companion and sensor relay (optional)

**Goal:** improve TV setup and compatibility without making a cloud service mandatory.

Tasks:

1. Define local pairing and trust model.
2. Create versioned local-network protocol.
3. Implement TV pairing code/QR workflow.
4. Implement phone-to-TV workout selection and profile setup.
5. Implement optional telemetry relay.
6. Define sensor ownership and prevent duplicate connections.
7. Handle Wi-Fi changes, network loss and reconnection.
8. Secure the local session and validate messages.
9. Add latency, stale-data and source indicators.
10. Test phone/TV app upgrades and protocol compatibility.

**Exit criteria:**

- Pairing requires no Kinetiqo cloud account.
- Local messages are authenticated and versioned.
- Loss of the phone connection is clearly represented.
- TV does not display stale phone telemetry as live.
- Direct TV BLE continues to work independently when available.

### Phase 8 — ANT+ USB proof of concept and optional implementation

**Goal:** determine whether external ANT+ can be supported safely and reliably on selected Android hardware.

Tasks:

1. Verify built-in ANT availability and ANT Radio Service integration on target phones.
2. Test a supported ANT USB receiver through USB Host/OTG and ANT USB Service.
3. Test receiver enumeration, runtime USB permission and detach/reconnect behavior.
4. Integrate the ANT+ Plugins profile API for HR, bicycle power and Fitness Equipment Controls / FE-C.
5. Use AntLib only for required profile operations not exposed by the profile API; do not assume the desktop `rusb` sidecar is portable.
6. Implement USB attach/detach lifecycle.
7. Integrate with normalized sensor orchestration.
8. Validate network-key handling and licensing requirements.
9. Test receiver power and sustained operation.
10. Publish an explicit receiver/device compatibility list.

**Exit criteria:**

- A documented target device/receiver combination works repeatedly.
- USB detach/reconnect is safe.
- Key handling and licensing are addressed.
- No unsupported receiver is advertised as compatible.
- BLE-only users are unaffected.

### Phase 9 — Production rollout and maintenance

**Goal:** maintain Android, TV and desktop as a coherent product.

Tasks:

1. Establish release branches/tags and platform version policy.
2. Add automated regression suite for core behavior.
3. Add Android/TV crash and ANR monitoring only with an approved privacy model.
4. Maintain device compatibility matrix.
5. Review Play policy changes regularly.
6. Maintain Qt/SDK/NDK updates.
7. Keep desktop release pipeline independent and healthy.
8. Publish release notes with platform-specific changes.
9. Maintain migration and rollback guidance.
10. Port the already implemented desktop trainer-control behavior as a separate Android safety-focused service; verify it independently on physical trainers and supported Android builds.

**Exit criteria:**

- Reproducible releases for all supported targets.
- Documented support and deprecation policy.
- Upgrade/migration tests are part of CI.
- No platform is declared supported solely because it compiles.

---

## 15. Work breakdown structure

The following work packages can later be converted into GitHub issues or milestones.

| ID | Work package | Main deliverables | Dependency |
|---|---|---|---|
| DISC-01 | Android/TV target hardware definition | Device matrix and support policy | None |
| DISC-02 | Qt Android/TV feasibility spike | Reproducible sample builds | DISC-01 |
| ARCH-01 | Core library extraction | CMake core target and tests | DISC-02 |
| ARCH-02 | Application service boundaries | Session/sensor/library services | ARCH-01 |
| DATA-01 | Persistence migrations | Versioned schema and migration tests | ARCH-01 |
| DATA-02 | Stream-based ZWO import | Platform-neutral parser API | ARCH-01 |
| AND-01 | Android application shell | Manifest, bootstrap, QML navigation | DISC-02 |
| AND-02 | Android local library/profile | SQLite and profile UI | DATA-01, AND-01 |
| AND-03 | Android file import | SAF integration | DATA-02, AND-01 |
| BLE-01 | BLE parser extraction | Unit-tested protocol parsing | ARCH-01 |
| BLE-02 | Android BLE adapter | Scan, GATT, notifications | BLE-01, AND-01 |
| BLE-03 | Sensor orchestration | Roles, conflicts, reconnect | ARCH-02, BLE-02 |
| AND-04 | Android workout dashboard | Active workout UI | AND-02, BLE-03 |
| AND-05 | Session lifecycle | Foreground service and recovery | AND-04 |
| TV-01 | TV packaging and navigation | TV flavor, launcher, remote focus | DISC-02, ARCH-01 |
| TV-02 | TV workout experience | Library and full-screen dashboard | TV-01, AND-04 |
| TV-03 | TV BLE integration | Direct BLE on validated hardware | BLE-01, TV-01 |
| REL-01 | Android CI and AAB | Automated build/signing artifact | AND-01 |
| REL-02 | TV CI and distribution | TV artifact and validation | TV-01 |
| REL-03 | Play testing and production | Store assets and rollout | AND-05, TV-02 |
| COMP-01 | Phone-to-TV pairing | Local pairing protocol | TV-02 |
| COMP-02 | Telemetry relay | Secure local telemetry bridge | COMP-01, BLE-03 |
| ANT-01 | Android ANT+ feasibility | Technical report and prototype | DISC-01 |
| ANT-02 | Android ANT+ adapter | USB transport and integration | ANT-01 |

---

## 16. Risks, mitigations and open decisions

| Risk / unknown | Impact | Mitigation / decision |
|---|---|---|
| Qt Android toolchain compatibility | Build and deployment blocker | Prove a minimal Android sample before refactoring broadly |
| Qt Quick vs native Android UI | Long-term maintenance and UX impact | Run a small UI/interop spike; prefer one UI technology per mobile/TV target |
| BLE differences between Android vendors | Sensor reliability | Test physical devices and implement robust capability/error states |
| Android background restrictions | Workout interruption | Use supported foreground execution and explicit session recovery |
| TV BLE support varies | TV may not connect directly to sensors | Capability detection and optional phone relay |
| TV remote focus complexity | Unusable TV experience | Treat remote navigation as a first-class test requirement |
| TV store/device eligibility | Distribution uncertainty | Validate TV catalog requirements early |
| External ANT+ USB compatibility | Hardware-specific failure | Defer; test exact receiver/device combinations |
| Existing engine uses Qt timers | Timing/testability risk | Inject monotonic clock and test deterministically |
| Content URI import | Import failures | Stream-based parser and SAF adapter |
| Database schema divergence | Data loss on upgrades | Versioned migrations and upgrade tests |
| Multiple UI targets | Build/maintenance overhead | Share domain and design tokens, not necessarily every UI component |
| Local phone-TV network | Pairing/security issues | Authenticated local protocol with explicit pairing |
| Release signing loss | Cannot publish updates | Secure key backup and documented recovery |

### Open decisions to resolve in Phase 0

1. What is the minimum Android version and device class to support?
2. Which Android tablet will be the primary reference device?
3. Which Google TV device/television will be the primary reference target?
4. Should the TV app be independently useful with direct BLE, or is phone relay acceptable for the first TV release?
5. Is ANT+ USB a launch requirement or a later optional feature?
6. Should TV and phone/tablet share one Play package or be separate flavors/listings?
7. Is Qt Quick/QML acceptable for new UI, or is native Kotlin UI preferred?
8. Should the active workout remain visible and running with the screen locked on Android?
9. Is any form of workout history/recording required for the first mobile release, given that it is not currently implemented?
10. What is the intended public naming: “Kinetiqo Trainer”, “Kinetiqo Trainer for Android”, and “Kinetiqo Trainer for Google TV”?

---

## 17. Definition of done

The port should be considered complete only when the following conditions are met.

### Android phone/tablet

- [ ] Installs from Google Play on the declared supported device range.
- [ ] Imports supported ZWO workouts through Android document providers.
- [ ] Preserves workout library and FTP across upgrades.
- [ ] Connects to the documented BLE sensor profiles on the compatibility matrix.
- [ ] Shows live, stale and unavailable telemetry distinctly.
- [ ] Runs a complete structured workout with correct interval timing.
- [ ] Handles screen lock, background/foreground transitions and process recovery honestly.
- [ ] Has accessible touch-first navigation and landscape training mode.
- [ ] Has automated core, integration and release checks.

### Google TV

- [ ] Installs and is discoverable on declared supported Google TV/Android TV devices.
- [ ] All core flows are usable with a standard remote.
- [ ] Focus behavior is correct on every screen and dialog.
- [ ] Active workout display is readable at TV viewing distance.
- [ ] Workout timing and pause/resume/stop are reliable.
- [ ] Sensor connectivity is accurately represented for each tested TV.
- [ ] Screen saver, display sleep and process lifecycle behavior are tested.
- [ ] Store assets and compatibility statements are accurate.

### Shared product

- [ ] Workout calculations and parser behavior are shared and regression-tested.
- [ ] Desktop builds remain healthy.
- [ ] Persistence migrations are tested.
- [ ] Release artifacts are reproducible and signed appropriately.
- [ ] Privacy disclosures match actual application behavior.
- [ ] ANT+ and trainer-control capabilities are not advertised beyond implemented/tested support.

---

## 18. Recommended first implementation sprint

When implementation is approved, do not begin with a full UI rewrite. The first sprint should be a narrow feasibility milestone:

1. Create a minimal Android Qt Quick application in a temporary branch.
2. Build it using a pinned Qt/SDK/NDK/JDK matrix.
3. Install and launch it on the chosen Android tablet.
4. Link a minimal target to the existing workout model and engine.
5. Demonstrate one BLE Heart Rate Service connection and one FTMS or Cycling Power connection on real hardware.
6. Verify that a QML screen can display telemetry from the shared C++ layer.
7. Build a minimal TV variant and verify D-pad navigation on an emulator or physical device.
8. Record measured limitations and final architecture decisions.
9. Only then extract and refactor the full core.

This sprint should produce a short technical report and a working proof of concept, not a production feature set.

---

## 19. Final recommendation

Proceed with Android phone/tablet first, using the existing C++ workout logic and a new responsive Qt Quick interface. Keep the desktop application and its Qt Widgets UI intact. Once the shared core and Android sensor/session lifecycle are stable, build the Google TV experience as a separate remote-first presentation target.

Make BLE the initial mobile/TV connectivity baseline. Treat Android ANT+ USB as an optional hardware-specific investigation. Keep trainer resistance control, cloud synchronization and activity upload outside the initial port scope.

The most important architectural investment is not the Android screen itself. It is a clean boundary between **workout domain logic, session orchestration, sensor transports, platform lifecycle and presentation**. That boundary will let Kinetiqo Trainer evolve across desktop, tablet, phone and TV without maintaining four different implementations of the same training logic.

---

## 20. Reference files in the current repository

The following existing files were reviewed when preparing this proposal:

- `CMakeLists.txt` — current Qt/CMake target and ANT+ sidecar staging.
- `src/workoutengine.h` and `src/workoutengine.cpp` — workout state, timer and target-power calculation.
- `src/workoutrepository.h` and `src/workoutrepository.cpp` — SQLite schema and repository operations.
- `src/zwoimporter.h` and `src/zwoimporter.cpp` — current ZWO parsing implementation.
- `src/sensormanager.h` and `src/sensormanager.cpp` — BLE/ANT+ discovery, connections, reconnect and telemetry orchestration.
- `antplus-bridge/Cargo.toml` and `antplus-bridge/src/main.rs` — Rust USB ANT+ bridge.
- `docs/USAGE.md` — current user-visible feature boundaries and limitations.
- `docs/BUILDING.md` — current desktop build and release pipeline.
- `.github/workflows/build-app.yml` — current Linux and Windows build jobs.
- `README.md` — current product scope and platform support.

This document is a forward-looking concept. It does not claim that Android or Google TV support already exists, that the proposed Qt/Android toolchain has been validated, or that any external device is compatible before physical testing.


## Implementation kickoff — Android build pipeline (2026-12-09)

The Android packaging and compile pipeline is implemented; this is a
build/toolchain milestone, not completion of the Android port.

- GitHub Actions builds separate phone/tablet and Android TV APKs for ARMv7,
  ARM64, x86_64 and x86. The artifacts use separate package IDs and Android
  manifests. Qt 6.12.1, Android SDK 36, NDK 27.2.12479018 and JDK 21 are pinned
  in CI; the root platforms.yaml switches independently control the phone and
  TV jobs.
- The default APKs are signed with a temporary RSA-3072 self-signed key
  generated for each workflow run. The private key is not committed or
  retained. This is for ADB testing only; the signature changes on every run,
  so uninstall the previous CI APK before installing a newer one. A stable
  local key can be used for local iteration.
- A protected manual workflow can create a multi-ABI phone AAB and TV AAB for
  manual Play Console upload using the stable upload keystore from the
  android-play-release GitHub environment. It does not publish to Play.
- The Qt desktop Rust ANT+ USB sidecar is excluded from Android builds. Native
  ANT+ SDK / Plugins integration remains future work.
- The shared C++ credential store uses AES-256-GCM on Android, linked against
  ABI-specific static OpenSSL 3.5.10 `libcrypto` builds. Its embedded
  application key is recoverable from the APK and is not Android Keystore
  protection. Treat OS-backed key storage as a possible future hardening step,
  not as a prerequisite for the current encrypted SQLite implementation.
- The current desktop Qt Widgets interface is packaged unchanged. Phone touch
  UX, Android runtime Bluetooth permission requests, foreground workout service,
  D-pad focus/TV HUD, Android BLE lifecycle, and physical-device acceptance
  remain outstanding.

See [docs/ANDROID.md](../docs/ANDROID.md) for the concrete build, ADB install,
Windows emulator, validation checklist and Play Store release procedure. The
separate package IDs are currently provisional: org.kinetiqo.trainer for
phone/tablet and org.kinetiqo.trainer.tv for TV. Confirm them before creating
the corresponding Play listings.
