# Kinetiqo Trainer — User Guide

Kinetiqo Trainer is a native desktop application for importing and running
structured indoor cycling workouts. Your workout library and FTP setting are
stored locally.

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

## 2. Set your FTP

Use the FTP control in the top-right corner of the workout library. Enter your
Functional Threshold Power in watts. Kinetiqo Trainer uses this value to
calculate the power targets shown for each workout interval.

You can change FTP later; the setting is saved locally.

## 3. Import a workout

1. Select **Import ZWO**.
2. Choose a Zwift `.zwo` workout file.
3. The workout appears in your local library after a successful import.
4. Double-click a workout or select it and choose **Open selected workout**.

The importer currently supports the basic ZWO workout structure and converts
supported steps into executable intervals. Complex or unsupported ZWO
extensions may not be represented exactly.

## 4. Connect Bluetooth sensors

1. Turn on your smart trainer or Bluetooth sensors.
2. Choose **Scan Bluetooth**.
3. Select the device from the discovered-device list.
4. Choose **Connect**.
5. Check the sensor status and live values on the workout screen.

Current BLE data support:

- FTMS Indoor Bike Data: trainer power, cadence and heart rate when exposed by
  the device.
- Cycling Speed and Cadence (CSC): cadence calculated from crank events.
- Heart Rate Service (HRS): 8-bit and 16-bit heart-rate measurements.

A device may connect successfully but provide only the measurements supported
by its advertised BLE services. Compatible Bluetooth FTMS smart trainers can also receive workout target power through
the FTMS Fitness Machine Control Point (ERG mode). The trainer must expose the
writable Control Point and grant control. ANT+ FE-C fitness equipment receives
target power through acknowledged Data Page 49. Other ANT+ sensors remain
telemetry-only. If a trainer does not support or accept control, the app keeps
showing telemetry without claiming ERG is active.

If a device is not discovered, check that it is awake, not exclusively
connected to another application, and within Bluetooth range. On Linux, also
check that the desktop session and Bluetooth service permit BLE discovery.

On Windows, **do not pair BLE fitness sensors (heart-rate straps, Garmin watches
in Broadcast Heart Rate mode, power meters, or trainers) in Windows Settings**.
Windows-paired BLE devices can remain cached in discovery even while asleep or
connected to another device, and Windows OS bonding often causes connection
timeouts on standard GATT heart-rate/cycling sensors. If a sensor was previously
paired in Windows Settings and fails to connect, remove it from **Windows
Settings → Bluetooth & devices** and connect directly inside Kinetiqo Trainer.

## 5. Connect ANT+ sensors

ANT+ uses a compatible USB receiver; it does not use the computer's Bluetooth radio.

1. Obtain the ANT+ network key through the [ANT+ Adopter programme](https://www.thisisant.com/my-ant/join-adopter). Kinetiqo Trainer does not include or redistribute the licensed key.
2. Select **Network key** in the ANT+ card and enter the 16-character hexadecimal key. It is stored in the current user's local application settings.
3. Plug in a supported USB ANT+ receiver.
4. Select **Scan ANT+**, then choose a discovered sensor and select **Connect**.

The first integration supports ANT+ heart-rate monitors, bicycle power meters and FE-C fitness equipment (including compatible smart trainers) for telemetry. Power, cadence and heart-rate values are forwarded to the same live workout readouts used by BLE.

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
4. Use **Pause** and **Resume** as needed.
5. Select **Stop** to end the session and return to the ready state.

The execution screen shows the interval countdown, target power, current power,
cadence and heart rate when those measurements are available. When a workout
step contains a cadence target, the app displays the target range and gives
live coaching: a red upward cue means spin faster; a red downward cue means
reduce cadence. A single cadence target is treated as a ±5 RPM coaching band. Power targets
are calculated from the FTP configured in the library. During a running interval,
power is considered on target within ±10% of the planned watts. Below 90% the
power readout turns red with an upward “ride harder” cue; above 110% it turns
red with a downward “ease off” cue. Optional audio coaching can be enabled or
disabled with the **Audio coach** checkbox on the workout screen. Alerts are
rate-limited and require a sustained deviation to avoid repeated beeps. When a compatible
Bluetooth FTMS trainer grants control, the app sends each interval target
power automatically; pause/stop sends the FTMS Stop command. The app does not attempt to control trainers that expose telemetry only.

## 7. Local data

Workout definitions and the FTP setting are stored in a local SQLite database
under the application data directory for the current operating-system user.
They are not automatically synchronized to Kinetiqo, Strava, Garmin or a cloud
service.

Back up the application data directory if you want to preserve your workout
library when migrating to another computer.

## 8. Logging and diagnostics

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

## Current limitations

- ANT+ standalone speed/cadence profiles are not yet parsed; the initial integration supports heart rate, bicycle power and FE-C fitness equipment.
- Smart-trainer control requires Bluetooth FTMS Control Point support or an ANT+ FE-C fitness-equipment connection. Other sensor profiles are telemetry-only.
- Workout recording/export and Garmin upload are not implemented.
- Compatibility depends on the BLE services and characteristics exposed by
  the connected hardware.
