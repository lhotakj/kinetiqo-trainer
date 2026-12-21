# Kinetiqo Trainer — User Guide

Kinetiqo Trainer is a native desktop application for importing and running
structured indoor-cycling workouts. Workouts, recorded activities, FTP and
integration settings are stored locally. Garmin Connect and Strava transfers
are optional and require explicit provider setup and consent.

## 1. Install and launch

Download the package for your operating system from
[GitHub Releases](https://github.com/lhotakj/kinetiqo-trainer/releases/latest).

### Linux x64 and ARM64

1. Download the matching `.AppImage` file.
2. Open a terminal in the download folder.
3. Make the file executable and launch it:

```bash
chmod +x kinetiqo-trainer-linux-*.AppImage
./kinetiqo-trainer-linux-*.AppImage
```

If your distribution does not provide FUSE support, try:

```bash
APPIMAGE_EXTRACT_AND_RUN=1 ./kinetiqo-trainer-linux-*.AppImage
```

The AppImage bundles the Qt application runtime and plugins. It still uses
system graphics drivers and core operating-system libraries.

### Windows x64

1. Download the Windows x64 ZIP.
2. Extract the complete folder.
3. Launch `kinetiqo-trainer.exe` from the extracted folder.

Keep the deployed Qt DLLs and plugin folders alongside the executable. The
ZIP is a curated portable runtime: optional Qt translations, unused image
codecs, SVG/touch support, extra SQL drivers and the software OpenGL fallback
are intentionally omitted. Do not delete or move any of the files that remain.

At launch, a full-screen branded loading page displays the image bundled from
`design/splash_4k.png`. The artwork is stored as a metadata-clean 3840×2160 PNG and is scaled proportionally to cover the
entire active screen (including 4K displays), centered horizontally and pinned
to the top edge; any overflow is cropped rather than distorting the image.
Semi-transparent status text appears centered at two-thirds of the screen
height, sized relative to screen height, and fades in/out while rotating through
database, activity and workout-library preparation messages at one-second
intervals. The page remains visible for at least five seconds and longer only
if startup initialization itself takes longer. The minimum duration uses the
same monotonic timer as the status animation, so initialization time counts
toward the five seconds.

During this time the application opens or recovers the local SQLite database,
initializes its schema and verifies database integrity, prepares the main
interface, loads the workout list, and queries recorded activities and their
Garmin/Strava upload states. Activity data remains in the local database—the
startup activity pass prepares the visible library and its summary/provider
indicators, not a duplicate in-memory copy of every telemetry sample. Sensor
discovery and provider network activity are not prerequisites for completing
the loading page.

Fullscreen navigation and bottom action icons use the same screen-relative size
as the library. Keyboard Tab or remote navigation shows a cyan focus outline;
mouse or touch interaction hides it. In Device setup, active Bluetooth and
ANT+ buttons retain their green state glow independently of keyboard focus.
All ambient pages use the same slow morphing background, with color intensity
increased by 15% without changing the animation speed or the black base.

### Home and library navigation

After loading, **Home** shows two large rounded cards: **Workouts** and
**Activities**. Each uses dark, semi-transparent artwork blended into the ambient
background, a title near the top-right edge and a large count of locally available
items. Artwork is subtle at rest and becomes less transparent on mouse hover;
titles and counts remain fully legible. Counts update when workouts are
imported or deleted and when activities are saved or deleted; zero means the
library is empty, not that the card is disabled.

Select a card to open its library. The former Workouts and Activities header
buttons are no longer shown. User profile, Integrations, Device setup, Setup
and the live sensor strip remain available. **Quit** is shown only on Home,
not in Workouts or Activities. **Back to Home** at the far
right, Esc or Android Back returns from either library to the cards, restoring
focus to the corresponding card. Esc / Back on Home opens the exit confirmation.
Returning Home does not disconnect sensors.

Home initially focuses Workouts. Tab / Shift+Tab or directional navigation moves
between controls; Enter, Space or remote Select / OK opens a focused card.
The workout upload action appears only in Workouts; Help remains available on
Home and in both libraries. Stopping or leaving a workout returns to Home;
natural completion still opens the saved result, then the Activities library.

The Training Help page shows the current application version at the bottom-right,
immediately to the left of **OK**, using the same small, muted `v…` text as the
startup splash.

## 2. Set your FTP

Open **User profile** from the header and edit **FTP**. Enter your
Functional Threshold Power in watts. Kinetiqo Trainer uses this value to
calculate the power targets shown for each workout interval.

You can change FTP later; the setting is saved locally.

## 3. Import a workout

On first launch with an empty workout library, Kinetiqo Trainer seeds seven
built-in starter `.zwo` workouts (including an **FTP Ramp Test**, **20-Minute
FTP Test**, **Active Recovery**, **Zone 2**, **Sweet Spot**, **Threshold**, and
**VO2max**). You can delete any starter workout without it reappearing on
restart, or re-add missing starter workouts from **Setup → Restore starter
workouts**.

1. Open **Workouts** from Home, then select the bottom-right upload icon.
2. Choose a `.fit` training plan or a Zwift `.zwo` workout file.
3. The workout appears in your local library after a successful import.
4. Click a workout row or use its view action to open the workout detail.

The ZWO importer supports `Warmup`, `SteadyState`, `Cooldown`, `Ramp`,
`IntervalsT`, `FreeRide`, and `MaxEffort` blocks, cadence targets/ranges, and
on-screen `<textevent>` coaching prompts.

## 4. Connect Bluetooth sensors

1. Turn on your smart trainer or Bluetooth sensors.
2. Open **Device setup** directly from the library header. Enable Bluetooth and select the sensor role to scan.
3. Select the device from the discovered-device list.
4. Choose **Connect**.
5. Check the sensor status and live values on the workout screen.

Current BLE data support:

- FTMS Indoor Bike Data: trainer power, cadence and heart rate when exposed by
  the device.
- Cycling Speed and Cadence (CSC): cadence calculated from crank events.
- Heart Rate Service (HRS): 8-bit and 16-bit heart-rate measurements, plus optional RR intervals when the sensor provides them. ANT+ Heart Rate Monitor sensors can also provide RR intervals using profile data page 4 or consecutive page 0 events. RR intervals are retained and exported as FIT HRV data; BPM-only straps cannot provide HRV.

Open **Setup** in the library header to configure activity presentation across three equal-width columns (**Data Smoothing Interval** and **Audio Controls**, **Telemetry Options**, and **Training & Sensors**). Use the bottom-right **Help** button in Setup for an in-app overview of all options. Setup typography scales with display height, while selectors and color controls use content-sized widths instead of stretching across their columns. The telemetry editors use compact icon tabs with a continuous baseline and a distinct active underline; the Power, HR and HRV tabs show their respective stream icons. Controls remain top-aligned within the page's responsive margins. The telemetry-chart smoothing interval can be set to 2, 3, 4 or 5 seconds (default 3 seconds). The same trailing moving-average window is applied consistently to every rendered telemetry trace: Watts and HR on live and historical activity charts, and HRV on the live workout chart when RR-interval data is available. The **Show HR** switch controls whether the heart-rate trace is drawn on the activity chart (default off). When enabled, choose its color with the color picker, select **Solid**, **Dotted** (default) or **Dashed** line style, and choose **Thin** (default), **Medium** or **Thick** size. The HR trace controls are disabled while Show HR is off. HR line preferences are saved in the local SQLite profile settings and are applied to live workout charts and activity result charts. A separate **Show Watts** section controls the power trace with its own switch, color, line style and thickness; it defaults to enabled with white, solid, medium styling to preserve the standard Watts trace. The Watts trace can be hidden or styled independently of HR. A third **Show HRV** section uses the same reusable editor and SQLite persistence. HRV defaults to off, green (`#36C878`), solid and thin. During a live ride, the HRV trace is drawn only when the connected BLE or ANT+ heart-rate sensor actually broadcasts valid RR intervals; BPM-only sensors do not produce an HRV line. The HRV trace is intentionally limited to the live workout screen and is not shown on historical activity charts. Smoothing and line styling affect presentation only; recorded samples and FIT exports remain unchanged. Respiratory rate is not part of the standard BLE heart-rate characteristic and is not inferred when unavailable.

Under **Audio Controls** in Setup, **Voice coaching** is off by default and
requires **Audio coach** to be on. Select an installed supported language and
voice, then use **Preview voice** to cycle through localized coaching sample
phrases; preview is unavailable during a running workout. Voices show gender
only when the engine reports it, and some devices have no choice of gender.
Restart the application after installing or changing system voices. An unavailable or
ambiguous saved voice remains saved but is not spoken; select another voice or
the system default. Install a usable TTS service and voice in your
operating system if Setup reports none. Linux requires Speech Dispatcher and
a working speech synthesizer; Android TV devices may not include a usable
TTS service. A provider may use a network service: offline operation and
privacy depend on the provider and installed voice. During coaching, fixed
localized templates and numerical workout information (target watts, remaining
time, interval duration and riding hours) are sent to the speech provider.
Workout names, imported free text, rider names and measured power are not sent.
An explicit voice preview is available outside an activity.

Open **Appearance** in the library header to customize the ambient morphing visual effects. The screen provides comprehensive controls to fully customize the morphing background:

**Color Controls:**
- **Hue** (`0–360°`): Rotate the accent color of the ambient morphing background. Default is `0°` (cyan).
- **Blob 0 Color**: Choose the primary morphing shape color. Click the color swatch to open a color picker. Default is cyan (`#65d8ff`).
- **Blob 1 Color**: Choose the secondary morphing shape color. Click the color swatch to open a color picker. Default is gold (`#f5c451`).

**Opacity Controls:**
- **Master Opacity** (`0–100%`): Control the overall transparency of the morphing effect. Default is `100%`.
- **Dark Base Opacity** (`0–100%`): Adjust the baseline semi-transparent tint derived from the accent color. Default is `94%`.
- **Accent Veil Opacity** (`0–100%`): Fine-tune the very subtle accent veil overlay. Default is `1%`.
- **Blob 0 Opacity** (`0–100%`): Control the primary morphing shape transparency. Default is `39%`.
- **Blob 1 Opacity** (`0–100%`): Control the secondary morphing shape transparency. Default is `85%`.

All appearance settings are saved locally and applied immediately to the ambient background across all screens. Use the bottom-right **Help** button for an in-app guide.

A device may connect successfully but provide only the measurements supported
by its advertised BLE services. Compatible Bluetooth FTMS smart trainers can also receive workout target power through
the FTMS Fitness Machine Control Point (ERG mode). The trainer must expose the
writable Control Point and grant control. ANT+ FE-C fitness equipment receives
target power through acknowledged Data Page 49. Other ANT+ sensors remain
telemetry-only. If a trainer does not support or accept control, the app keeps
showing telemetry without claiming ERG is active.

If a device is not discovered, check that it is awake, not exclusively
connected to another application, and within Bluetooth range. On Linux, also
check that the desktop session and Bluetooth service permit BLE discovery. On
Android and Android TV (Android 12+), allow the **Nearby devices** runtime
permission when prompted during Bluetooth discovery so Kinetiqo Trainer can
query adapter state and scan for BLE sensors.

On Windows, **do not pair BLE fitness sensors (heart-rate straps, Garmin watches
in Broadcast Heart Rate mode, power meters, or trainers) in Windows Settings**.
Windows-paired BLE devices can remain cached in discovery even while asleep or
connected to another device, and Windows OS bonding often causes connection
timeouts on standard GATT heart-rate/cycling sensors. If a sensor was previously
paired in Windows Settings and fails to connect, remove it from **Windows
Settings → Bluetooth & devices** and connect directly inside Kinetiqo Trainer.

## 5. Connect ANT+ sensors

ANT+ uses a compatible USB receiver; it does not use the computer's Bluetooth radio.

1. Open **Device setup** directly from the library header. Obtain the ANT+ network key through the [ANT+ Adopter programme](https://www.thisisant.com/my-ant/join-adopter). Kinetiqo Trainer does not include or redistribute the licensed key.
2. Select **Network key** in the ANT+ card and enter the 16-character hexadecimal key. It is stored in the current user's local application settings.
3. Plug in a supported USB ANT+ receiver.
4. Select **Scan ANT+**, then choose a discovered sensor and select **Connect**.

The bridge supports ANT+ heart-rate monitors, bicycle power meters and FE-C fitness equipment (including compatible smart trainers). Power, cadence and heart-rate values are forwarded to the same live workout readouts used by BLE. Compatible FE-C trainers can also receive target power through acknowledged Data Page 49 commands; this is separate from telemetry and depends on the trainer accepting the control messages.

The bridge currently targets the Dynastream ANT USB Stick 2 (`VID 0x0FCF`, `PID 0x1008`).

- **Linux:** May require a `udev` permission rule granting user read/write access to `0fcf:1008`.
- **Windows (`Access denied` / `Blocked by driver`):** Close other apps that lock the stick (such as Garmin Express in the system tray, Zwift, or TrainerRoad). If it is still blocked, Windows is using the legacy Garmin `libusb0` driver; switch the stick to Microsoft's **WinUSB** driver using [Zadig](https://zadig.akeo.ie/):
  1. Plug in the ANT+ stick and open Zadig.
  2. Open **Options → List All Devices**.
  3. Select **ANT USB Stick 2** (`0FCF:1008`).
  4. Choose **WinUSB** as the target driver and click **Replace Driver**.
  5. Unplug and replug the stick, then refresh **Adapters** in **Device setup**.

  *(Legacy apps that depend on the old `libusb0` driver, such as Garmin Express, will not see the stick while it uses `WinUSB`; you can uninstall/roll back the driver in Device Manager at any time.)*

The network key is stored locally in the application's user settings and is passed to the bridge through its process environment rather than a command-line argument. Do not share the settings file or key.

## 6. Run a workout

1. Open a workout from the library.
2. Review the interval plan and power profile.
3. Select **Start workout**.
4. Use **Pause** and **Resume** as needed, or adjust **Intensity Bias** (`50%–150%`), toggle **ERG / Resistance** (`0%–100%`), or **Skip** intervals from the bottom-left **Ride Controls** bar.
5. Select **Stop** to end the session (recorded telemetry is saved locally) and return to the library.

During `FreeRide` / `MaxEffort` blocks or when ERG is toggled off, the trainer
switches to manual resistance mode and power-deviation alerts are suppressed.
Any `<textevent>` prompts in `.zwo` workouts appear in a translucent banner
above the live chart at their scheduled interval offset.

Under **Setup → Training & Sensors**, you can also enable **PowerMatch** when
both a dedicated power meter and a smart trainer are connected, or click
**Restore starter workouts** to re-add any deleted built-in plans.

When the workout plan reaches its end, the activity is saved and a **FINISH**
banner is shown over the blurred workout screen for 3 seconds (Esc / Back
skips it). The workout then stops and the app opens the **Activity result**
page for the saved ride; closing it returns to the **Activities** list.
A ride is saved only once: pressing **Stop** or Back during the FINISH banner or
the spoken summary does not store a second copy.
The execution screen shows the interval countdown, target power, current power,
cadence and heart rate when those measurements are available. During a workout,
the application records timestamped telemetry and produces a local activity
summary when the session is completed. Speed is taken from trainer telemetry
when available; otherwise it is estimated from power and the rider-weight value
passed to the workout screen. Distance is accumulated from that speed, so
estimated speed/distance can differ from a Garmin device or wheel-speed sensor. When a workout
step contains a cadence target, the app displays the target range and gives
live coaching: a red upward cue means spin faster; a red downward cue means
reduce cadence. A single cadence target is treated as a ±5 RPM coaching band. Power targets
are calculated from the FTP configured in the library. During a running interval,
power is considered on target within ±10% of the planned watts. Below 90% the
power readout turns red with an upward “ride harder” cue; above 110% it turns
red with a downward “ease off” cue. Optional audio coaching can be enabled or
disabled with the **Audio coach** switch in Setup. Alerts are
rate-limited and require a sustained deviation to avoid repeated beeps. When a compatible Bluetooth FTMS trainer grants control, the app sends each
interval target power automatically; pause/stop sends the FTMS Stop command.
ANT+ FE-C target power is sent on the paired fitness-equipment channel. The app
prefers one control transport for a trainer rather than issuing simultaneous
BLE and ANT+ control streams. Trainers without supported/accepted control remain
telemetry-only.

## 7. Activities and FIT files

Completed sessions are stored in the local SQLite database and appear in the
**Activities** list. The **Activity result** page shows:

- Summary cards for Speed, Cadence, Power (with NP, IF, and TSS), Heart Rate,
  and **Compliance** (duration-weighted Gold/Silver/Bronze rating).
- An **Auto-FTP Detection** banner whenever a ride's rolling 20-minute best
  power (`× 0.95`) or a Ramp Test's rolling 1-minute best power (`× 0.75`)
  exceeds your current profile FTP, with one-click **Update FTP** / **Keep**.
- A **Workout Splits** table breaking down each interval's planned vs. actual
  duration, target vs. average power, cadence, average HR, and compliance `%`.
- Recorded telemetry/laps, `.fit` export, and Garmin/Strava upload actions.
supports structured workout files with time- or distance-based steps and
repeat-until-steps-complete blocks. Distance steps advance from live speed
telemetry; the estimated duration shown in library summaries is only a layout
estimate. This is not a general-purpose FIT activity viewer.

The displayed/exported calorie value is an estimate based on accumulated
mechanical work (approximately 1 kcal per kJ). It is not a measured metabolic
calorie value and can differ from Garmin Connect's own calorie estimate.

## 8. Garmin Connect and Strava integrations

Open **Integrations** from the library navigation to configure each provider
independently. Both providers are optional; local workouts and activity
recording continue to work when neither is connected.

### Garmin Connect

The current Garmin implementation is an **unofficial** Garmin Connect
integration. It uses Garmin SSO and may request an MFA code during sign-in.
The application does not persist the account password. After connecting, you
can enable automatic upload after a ride or upload/re-upload an activity
manually from its activity row/result view. Private visibility is requested
where supported by the endpoint. After sign-in, OAuth1 credentials are stored
encrypted in the application's SQLite database and used to renew OAuth2 access
tokens automatically. The client refreshes tokens within 60 seconds of expiry,
shares concurrent refreshes, and retries an explicit HTTP 401 once. A network
timeout is not treated as an authentication failure; an ambiguous upload is
checked against recent Garmin activities rather than uploaded a second time.

Garmin's authentication and upload endpoints are undocumented and may change,
be rate-limited or stop working. This is not a Garmin-approved Partner API.
A successful local/mock test is not a guarantee that Garmin will accept a live
account or activity. Do not send passwords, MFA codes or tokens to anyone.

### Strava

Strava uses the official Strava API v3 OAuth2 authorization flow. Configure
your own Strava application Client ID and Client Secret, then authorize the
required activity:write scope in the browser. The application stores
credentials locally, refreshes access tokens, and can upload FIT activities
manually or automatically. Strava's upload processing is asynchronous; the
application polls for completion and reports provider errors and rate-limit
guidance. Private visibility is requested and verified when enabled.

### Activity provider indicators

The Activities list displays separate Garmin and Strava brand indicators.
Their visual states distinguish disabled, not uploaded, uploading, uploaded and
failed/retry states. A failed upload can be retried from the activity row.
An already-uploaded state is retained independently of whether the provider is
currently connected.

Disconnecting a provider clears its locally stored credentials. It does not
delete activities already uploaded to that provider; manage those on the
provider's own service.

For the detailed Strava OAuth, token lifecycle, processing and rate-limit
behavior, see [Strava API integration](STRAVA_API.md).

## 9. Local data and privacy

Workout definitions, FTP, recorded activities, provider preferences, upload
states and encrypted integration credential bundles are stored in a local
SQLite database under the current operating-system user's application data
directory. Garmin and Strava transfers occur only after the user configures
the provider, accepts its disclosure/consent, and enables auto-upload or
initiates a manual upload.

The credential envelope uses application-level AES-256-GCM encryption. The
current encryption key is embedded in the application binary, so this is a
deterrent to casual SQLite inspection, not equivalent to OS-backed DPAPI,
Keychain or libsecret protection against a local attacker who can inspect the
binary. Do not treat the database as a secure credential vault.

Back up the application data directory if you want to preserve your workout
library and history when migrating to another computer. Keep backups private:
they may contain provider credentials and personal training data.

## 10. Logging and diagnostics

Kinetiqo Trainer writes diagnostic logs to the standard per-platform log location
(rotating automatically when the log exceeds 2 MB):

- **Windows:** `%LOCALAPPDATA%\Kinetiqo\Kinetiqo Trainer\logs\kinetiqo-trainer.log`
- **Linux:** `$XDG_STATE_HOME/kinetiqo-trainer/kinetiqo-trainer.log` (default `~/.local/state/kinetiqo-trainer/kinetiqo-trainer.log`, or `/var/log/kinetiqo-trainer/kinetiqo-trainer.log` if that directory exists and is writable)

Run `kinetiqo-trainer --info` to print the exact database and log file paths for your system.

Control log verbosity from the command line using `--log-level` (alias
`--loglevel`) or the `KINETIQO_LOG_LEVEL` environment variable:

| Level | Included messages |
|---|---|
| `DEBUG` *(current default)* | Detailed BLE/Qt backend and ANT+ diagnostics plus all higher levels |
| `INFO` | Connection lifecycle, discovery milestones, warnings, and errors |
| `WARN` | Disconnections, timeouts, retries, and recoverable warnings/errors |
| `ERROR` | Critical failures only |
| `OFF` | Disables non-fatal log output |

Examples:

```bash
kinetiqo-trainer --help
kinetiqo-trainer --info
kinetiqo-trainer --log-level INFO
kinetiqo-trainer --loglevel=WARN
```

Use `--help` (`-h`), `--version` (`-v`), or `--info` to print command-line
usage, version information, or database and log file locations to the terminal
without starting the GUI.

### Debug console

Press <kbd>`</kbd> (backtick) in the running app to slide down a
semi-transparent debug console over the top 25% of the current screen; press
<kbd>`</kbd> again to hide it. On Windows the physical key left of <kbd>1</kbd>
also toggles it on non-US keyboard layouts, unless a text field outside the
console has focus. While the console is open, keyboard and remote navigation
stays inside it. Type a command and press Enter:

| Command | Result |
|---|---|
| `/devices` | Lists BLE peers and ANT+ sessions (connection phase, detected roles, assigned role, RSSI, FTMS control state, live values) and the current telemetry. |
| `/finish` | During an active (running or paused) recording, hides the console and jumps the ride to the end of the plan, which then follows the normal FINISH → result flow. Skipped seconds are recorded with the current telemetry values. Outside a recording it prints `No activity recording`. |
| `/forward <x>s` / `/forward <x>m` | During an active (running or paused) recording, hides the console and moves the ride forward by `x` seconds or minutes (for example `/forward 90s`, `/forward 5m`), updating the current segment; reaching the planned end behaves like `/finish`. Skipped seconds are recorded with the current telemetry values. Outside a recording it prints `No activity recording`. |
| `/version` | Prints the application version, build date/time and Qt version; the console stays open. |
| `/help` | Lists the commands. |

The console is a diagnostics aid; `/finish` and `/forward` change the saved activity and are
intended only for testing.

## Current limitations

- Standalone ANT+ speed/cadence profiles are not currently supported.
- Smart-trainer control requires a writable/granted Bluetooth FTMS Control
  Point or a paired ANT+ FE-C fitness-equipment channel. Trainer-specific
  behavior still requires physical acceptance testing.
- Garmin Connect uses undocumented private endpoints; live authentication,
  MFA and upload acceptance are not guaranteed and may break without notice.
- Strava requires a developer application owned/configured by the user and
  the correct upload scope.
- Automated mock-server tests do not replace live provider acceptance tests.
- Compatibility depends on the BLE services and characteristics exposed by
  the connected hardware.
