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
by its advertised BLE services. Kinetiqo Trainer is currently a telemetry
consumer; smart-trainer resistance control is not implemented.

If a device is not discovered, check that it is awake, not exclusively
connected to another application, and within Bluetooth range. On Linux, also
check that the desktop session and Bluetooth service permit BLE discovery.

## 5. Connect ANT+ sensors

ANT+ uses a compatible USB receiver; it does not use the computer's Bluetooth radio.

1. Obtain the ANT+ network key through the [ANT+ Adopter programme](https://www.thisisant.com/my-ant/join-adopter). Kinetiqo Trainer does not include or redistribute the licensed key.
2. Select **Network key** in the ANT+ card and enter the 16-character hexadecimal key. It is stored in the current user's local application settings.
3. Plug in a supported USB ANT+ receiver.
4. Select **Scan ANT+**, then choose a discovered sensor and select **Connect**.

The first integration supports ANT+ heart-rate monitors, bicycle power meters and FE-C fitness equipment (including compatible smart trainers) for telemetry. Power, cadence and heart-rate values are forwarded to the same live workout readouts used by BLE.

The bridge currently targets the common Dynastream USB Stick 2 identifier (VID `0x0FCF`, PID `0x1008`). Linux may require a USB permission rule; Windows may require a WinUSB-compatible driver for the receiver. The bridge and scan workflow can be built and tested without a receiver, but discovery and live telemetry need physical ANT+ hardware and a valid network key.

The network key is stored locally in the application's user settings and is passed to the bridge through its process environment rather than a command-line argument. Do not share the settings file or key.

## 6. Run a workout

1. Open a workout from the library.
2. Review the interval plan and power profile.
3. Select **Start workout**.
4. Use **Pause** and **Resume** as needed.
5. Select **Stop** to end the session and return to the ready state.

The execution screen shows the interval countdown, target power, current power,
cadence and heart rate when those measurements are available. Power targets
are calculated from the FTP configured in the library.

## 7. Local data

Workout definitions and the FTP setting are stored in a local SQLite database
under the application data directory for the current operating-system user.
They are not automatically synchronized to Kinetiqo, Strava, Garmin or a cloud
service.

Back up the application data directory if you want to preserve your workout
library when migrating to another computer.

## Current limitations

- ANT+ standalone speed/cadence profiles are not yet parsed; the initial integration supports heart rate, bicycle power and FE-C fitness equipment.
- Smart-trainer resistance control is not implemented.
- Workout recording/export and Garmin upload are not implemented.
- Compatibility depends on the BLE services and characteristics exposed by
  the connected hardware.
