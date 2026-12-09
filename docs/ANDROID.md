# Android build, test and deployment guide

This guide covers the experimental Android phone/tablet and Android TV packages
for Kinetiqo Trainer. The two variants share the current C++/Qt Widgets code
but have separate Android package IDs and launcher declarations.

> **Current maturity:** Android packaging and compile automation are being
> introduced. This is not yet a mobile-optimized or Android TV-certified
> product. The desktop Widgets UI has not been redesigned for touch or remote
> control. Use these builds to validate startup, compatibility and the Android
> toolchain, not as a feature-complete mobile release.

## 1. Deliverables and current limitations

The Android workflow produces two independent GitHub Actions artifacts:

| Artifact | APK filename | Package ID | Intended device |
|---|---|---|---|
| kinetiqo-trainer-android-phone | kinetiqo-trainer-phone-arm64-<version>.apk | org.kinetiqo.trainer | ARM64 Android phone/tablet |
| kinetiqo-trainer-android-tv | kinetiqo-trainer-tv-armv7-<version>.apk, kinetiqo-trainer-tv-arm64-<version>.apk, kinetiqo-trainer-tv-x86_64-<version>.apk, kinetiqo-trainer-tv-x86-<version>.apk | org.kinetiqo.trainer.tv | 32-bit ARMv7 (`armeabi-v7a`: Chromecast, Google TV Streamer, Mi Box, Onn, most TVs), 64-bit ARM64 (`arm64-v8a`: NVIDIA Shield TV), `x86_64` & `x86` (emulators / AndroidTV-x86) |

These package IDs are provisional until the publisher confirms the final
application identity. A published Android package ID cannot be casually
renamed. Phone and TV have separate IDs so both variants can be installed on
one device at the same time and can later have separate Play listings.

The CI artifacts are **APK-only, development-signed** (ARM64 for phone/tablet, and ARMv7 `armeabi-v7a`, ARM64 `arm64-v8a`, `x86_64`, and `x86` for Android TV). Their APK manifest embeds the resolved application version as `versionName` and the GitHub Actions run number as `versionCode`; the version is also included in each APK filename. CI verifies both values with `aapt dump badging` before uploading the artifact. They are
not production builds and are not ready for Play Store submission. The
workflow generates a fresh self-signed RSA-3072 development keystore for each
workflow run, signs the APK, verifies the signature and package identity, and
then discards the private key. No private signing key is committed or retained
as a GitHub secret.

Because the CI development key changes on every run, Android treats a later
artifact as signed by a different publisher. To install a newer CI artifact,
uninstall the previous development package first; this removes its app data.
For iterative local development, create and reuse your own local development
keystore instead.

Current functional gaps:
- The Qt Widgets UI is shared unchanged. Touch layout, screen sizing,
  orientation behavior and Android back-navigation still need a dedicated UX
  pass.
- Android TV has a Leanback launcher declaration and landscape orientation,
  but remote/D-pad focus behavior and the 10-foot workout HUD still require
  implementation and physical TV testing.
- The desktop Rust ANT+ USB sidecar is deliberately excluded from Android APKs.
  Native Android ANT+ SDK / Plugins integration is a separate implementation
  task. BLE compatibility must be validated on real devices.
- Android runtime Bluetooth permission prompts and a foreground service for
  long-running workouts are not implemented in this initial compile slice.
  BLE scanning on Android 12+ and workout continuity while backgrounded or
  screen-off must be treated as unaccepted until those lifecycle changes land.
- The existing desktop AES-GCM credential store is not used on Android.
  Android builds fail closed for credential encryption until an Android
  Keystore-backed implementation is added. Do not expect Garmin/Strava
  credentials to persist securely in this first Android build.
- The current CI job compiles and packages the APK and verifies its signature
  and package metadata. It does not claim a hardware sensor test or an
  automated emulator UI test.

## 2. CI build configuration

Workflows: [build-app.yml](../.github/workflows/build-app.yml) (main pipeline, runs on push/PR/tag/dispatch) and [build-android.yml](../.github/workflows/build-android.yml) (manual Android-only dispatch)

Both workflows read the Android switches from the root platforms.yaml:

~~~yaml
android-phone: true
android-tv: true
~~~

Set either key to false to skip that package on a branch. Missing Android
keys default to enabled. The workflow currently uses:

- Ubuntu 24.04 GitHub-hosted runner.
- Temurin JDK 21.
- Qt 6.12.1 for Android (`arm64-v8a`, `armeabi-v7a`, `x86_64`, and `x86` ABIs), with Qt Connectivity; each ABI build isolates `QT_ROOT_DIR`, `Qt6_DIR`, and `CMAKE_PREFIX_PATH` to its matching kit.
- Before invoking a kit's `qt-cmake` wrapper, the multi-kit jobs restore its
  owner execute permission, including for the standalone phone build.
- Android SDK platform/build tools 36.
- Minimum Android API 28 and target API 36, configured through CMake Qt Android properties (not `<uses-sdk>` manifest tags, which AGP 9 rejects).
- Android NDK 27.2.12479018.
- CMake/Ninja and Qt's androiddeployqt packaging pipeline.
- Temporary RSA-3072 self-signed development key, unique to each run.

The CMake flavors are selected with KINETIQO_ANDROID_FLAVOR=phone|tv.
KINETIQO_ANDROID_ABI defaults to arm64-v8a; it can also be set to armeabi-v7a for
32-bit ARM devices (such as Android TVs reporting `armeabi-v7a,armeabi`), or
x86_64 / x86 for emulator and AndroidTV-x86 builds when the matching Qt kit is
installed.

The Android targets intentionally do not build the desktop Rust ANT+ sidecar.
They also skip the desktop-only CTest targets while configuring the Android
cross-compile. Desktop Linux and Windows test jobs remain unchanged.

## 3. Download the CI APKs

1. Open the [Build Kinetiqo Trainer workflow](https://github.com/lhotakj/kinetiqo-trainer/actions/workflows/build-app.yml) (or [Build Android packages](https://github.com/lhotakj/kinetiqo-trainer/actions/workflows/build-android.yml) for a manual Android-only run).
2. Select the run for the branch/commit you want.
3. Wait for the **Android phone ARM64** and **Android TV (ARMv7 + ARM64 + x86_64 + x86)** jobs to finish.
4. Download the corresponding artifact:
   - kinetiqo-trainer-android-phone
   - kinetiqo-trainer-android-tv
5. Extract the ZIP artifact. Each contains one APK.

The two artifacts are independent; either can be downloaded and installed
without the other.

## 4. Install on an Android phone or tablet using ADB

### Prepare the phone

1. Enable Developer options: open **Settings → About phone** and tap **Build
   number** repeatedly (usually seven times).
2. Open **Settings → System → Developer options** (menu wording varies by
   manufacturer).
3. Enable **USB debugging**.
4. Connect the phone to Windows/Linux with a data-capable USB cable.
5. Accept the RSA debugging authorization prompt on the phone.
6. Install Android Platform Tools and confirm ADB can see the phone:

~~~powershell
adb devices -l
~~~

The device should appear with status device, not unauthorized.

### Install and launch the phone APK

From the directory containing the extracted APK:

~~~powershell
adb install -r .\kinetiqo-trainer-phone-arm64-dev.apk
adb shell monkey -p org.kinetiqo.trainer 1
~~~

If Android reports INSTALL_FAILED_UPDATE_INCOMPATIBLE, the installed app
was signed with a different key (expected when replacing an APK from a
different CI run). Remove the old development build and install again:

~~~powershell
adb uninstall org.kinetiqo.trainer
adb install .\kinetiqo-trainer-phone-arm64-dev.apk
~~~

Uninstalling deletes the application's local data. Export anything important
before doing so.

### Capture logs and diagnose startup

~~~powershell
adb logcat -c
adb shell monkey -p org.kinetiqo.trainer 1
adb logcat -d | findstr /i "Qt AndroidRuntime Kinetiqo"
~~~

For a live log stream, omit -d. Save a full log when reporting a crash:

~~~powershell
adb logcat -d > kinetiqo-android-log.txt
~~~

## 5. Install on Android TV / Google TV using ADB

### Enable debugging on the TV

1. Open **Settings → System → About** (or **Device Preferences → About**).
2. Select **Build** repeatedly until Developer options are enabled.
3. Return to Developer options and enable **USB debugging** or **Network
   debugging**.
4. If the TV offers wireless debugging with pairing, use the displayed
   pairing address/port and pairing code. Otherwise use the TV's IP address
   and the ADB TCP port exposed by that firmware.
5. On the Windows/Linux computer, run:

~~~powershell
adb pair TV_IP:PAIRING_PORT
# Enter the pairing code shown on the TV.
adb connect TV_IP:CONNECT_PORT
adb devices -l
~~~

On older Android TV builds that expose legacy ADB-over-network, the simpler
sequence may be:

~~~powershell
adb connect TV_IP:5555
adb devices -l
~~~

Replace the example host/ports with the values shown by the TV. Some vendors
disable network ADB or expose only USB debugging; in that case connect the TV
to the computer using a data-capable USB cable and authorize the host.

### Install and launch the TV APK

~~~powershell
# Use -armv7- on 32-bit Android TVs (ro.product.cpu.abilist = armeabi-v7a,armeabi)
# or -arm64- on 64-bit Android TVs.
adb install -r .\kinetiqo-trainer-tv-armv7-dev.apk
adb shell am start -n org.kinetiqo.trainer.tv/org.qtproject.qt.android.bindings.QtActivity
~~~

If replacing an APK from a different CI run, uninstall first:

~~~powershell
adb uninstall org.kinetiqo.trainer.tv
adb install .\kinetiqo-trainer-tv-armv7-dev.apk
~~~

Use the TV remote to inspect focus movement, Back behavior, readability at
viewing distance and landscape layout. The present package is an early
compatibility build: a successful install does not mean the complete interface
is already optimized for remote-only operation.

## 6. Testing on Windows — recommended free emulator

**Recommendation: Google's official Android Emulator**, installed from the
Android SDK command-line tools. It is free, maintained with Android SDK tools,
and avoids third-party emulator launchers, ads and bundled app stores. Android
Studio is optional; the command-line SDK is enough for this workflow.

The emulator is useful for app startup, navigation, layout and log inspection.
It does not reproduce all real-device Bluetooth behavior, USB OTG behavior,
Android TV vendor firmware, USB power management or ANT+ hardware.

### Install the Windows build prerequisites

Open PowerShell and install a JDK, CMake and Ninja. These are command-line
tools only; you do not need to install Android Studio or a third-party
emulator suite.

~~~powershell
winget install --id EclipseAdoptium.Temurin.21.JDK -e
winget install --id Kitware.CMake -e
winget install --id Ninja-build.Ninja -e
~~~

Close and reopen PowerShell, then verify:

~~~powershell
java -version
keytool -help
cmake --version
ninja --version
~~~

Install Qt 6.12.1 using the official
[Qt Online Installer](https://www.qt.io/download-qt-installer-oss). Under the
Qt 6.12.1 component tree select the **Android x86_64** kit and the Qt
Connectivity module. Qt Creator is optional; omit it if you want the smallest
installation. The Android SDK/NDK will be installed separately in the next
step. The expected Qt kit path in this guide is
C:\\Qt\\6.12.1\\android_x86_64.

### Install only the required Android SDK tools

1. Download the official **Command line tools only** package from
   [Android Studio downloads](https://developer.android.com/studio#command-line-tools-only).
2. Extract it under:

   %LOCALAPPDATA%\Android\Sdk\cmdline-tools\latest\

   The final directory should contain bin\sdkmanager.bat and
   bin\avdmanager.bat.
3. Open PowerShell and set the SDK location:

~~~powershell
$env:ANDROID_HOME = "$env:LOCALAPPDATA\Android\Sdk"
$env:ANDROID_SDK_ROOT = $env:ANDROID_HOME
$env:ANDROID_NDK_ROOT = "$env:ANDROID_HOME\\ndk\\27.2.12479018"
$env:Path = "$env:ANDROID_HOME\platform-tools;$env:ANDROID_HOME\emulator;$env:Path"
$sdkmanager = "$env:ANDROID_HOME\cmdline-tools\latest\bin\sdkmanager.bat"
& $sdkmanager --licenses
& $sdkmanager "platform-tools" "emulator" "platforms;android-36" "build-tools;36.0.0" "system-images;android-36;google_apis;x86_64" "ndk;27.2.12479018"
~~~

4. Ensure Windows virtualization support is enabled. The Android Emulator can
   use Windows Hypervisor Platform (WHPX); enable it in **Turn Windows
   features on or off** if the emulator reports that hardware acceleration is
   unavailable. Reboot if Windows requests it.

### Create and start a clean Pixel emulator

~~~powershell
$avdmanager = "$env:ANDROID_HOME\cmdline-tools\latest\bin\avdmanager.bat"
& $avdmanager create avd --name Kinetiqo_Pixel_API_36 --package "system-images;android-36;google_apis;x86_64" --device "pixel_2" --force
& "$env:ANDROID_HOME\emulator\emulator.exe" -avd Kinetiqo_Pixel_API_36 -no-snapshot -gpu host
~~~

Wait for the Android home screen, then in another PowerShell window:

~~~powershell
adb devices -l
~~~

### Build an x86_64 emulator APK locally

The CI artifacts target ARM64 phones/TVs. An x86_64 emulator cannot execute
that ARM64-only native package. For emulator testing, install the matching
Qt Android android_x86_64 kit (Qt 6.12.1) alongside the Android SDK and NDK.
Set QT_ROOT_DIR to that kit's root directory, then build:

~~~powershell
$env:QT_ROOT_DIR = "C:\Qt\6.12.1\android_x86_64"
$env:QT_ANDROID_KEYSTORE_PATH = "$PWD\kinetiqo-local-dev.jks"
$env:QT_ANDROID_KEYSTORE_ALIAS = "kinetiqo-dev"
$env:QT_ANDROID_KEYSTORE_STORE_PASS = "replace-with-a-local-password"
$env:QT_ANDROID_KEYSTORE_KEY_PASS = $env:QT_ANDROID_KEYSTORE_STORE_PASS

keytool -genkeypair -v -keystore $env:QT_ANDROID_KEYSTORE_PATH -alias $env:QT_ANDROID_KEYSTORE_ALIAS -keyalg RSA -keysize 3072 -validity 3650 -storepass $env:QT_ANDROID_KEYSTORE_STORE_PASS -keypass $env:QT_ANDROID_KEYSTORE_KEY_PASS -dname "CN=Kinetiqo Local Development, O=Kinetiqo, C=CZ"

& "$env:QT_ROOT_DIR\bin\qt-cmake.bat" -S . -B build-android-emulator -G Ninja -DCMAKE_BUILD_TYPE=Release -DKINETIQO_ANDROID_FLAVOR=phone -DKINETIQO_ANDROID_ABI=x86_64 -DBUILD_TESTING=OFF -DQT_ANDROID_SIGN_APK=ON
cmake --build build-android-emulator --target apk --parallel 2
~~~

Find the resulting APK under build-android-emulator (usually in the
Qt-generated android-build Gradle output tree), then install and launch:

~~~powershell
$apk = Get-ChildItem build-android-emulator -Recurse -Filter *.apk | Select-Object -First 1
adb install -r $apk.FullName
adb shell monkey -p org.kinetiqo.trainer 1
adb logcat -c
adb logcat | findstr /i "Qt AndroidRuntime Kinetiqo"
~~~

Keep the local keystore and passwords private and reuse the same local key
between builds. The placeholder password above is only an example; replace it
with a unique secret and do not commit it. The x86_64 package is for emulator
testing only; the ARM64 CI artifacts are the intended first physical-device
test packages.

### Android TV emulator option

The official Android Emulator also provides Android TV device profiles. Create
an AVD using an available Android TV system image from sdkmanager --list,
then use the TV flavor with KINETIQO_ANDROID_ABI=x86_64. Not every Android
TV image is available for every API level. If an Android TV image is not
listed, validate the TV APK on physical Google TV / Android TV hardware.

## 7. Physical-device validation checklist

### Phone/tablet

- [ ] APK installs, launches and survives rotation/background/foreground.
- [ ] Main UI is readable at phone and tablet sizes; touch targets are usable.
- [ ] Workout list and local SQLite data persist after process restart.
- [ ] Import a ZWO workout through Android's file picker.
- [ ] Run a short workout and verify interval timing, pause/resume and stop.
- [ ] Test BLE discovery and connections with the actual trainer, HR strap,
      cadence sensor and power meter.
- [ ] Test Bluetooth permission prompts, disconnect/reconnect and screen-off.
- [ ] Verify FIT export to a user-selected location.
- [ ] Verify that unsupported ANT+ and provider credential features fail
      clearly rather than silently pretending to work.

### Android TV

- [ ] App appears in the TV launcher and starts in landscape.
- [ ] Install/update/uninstall works over ADB.
- [ ] All visible controls can be reached with D-pad/remote only.
- [ ] Text and live workout metrics are readable from the intended distance.
- [ ] Back, Home, app switching and screen-off do not corrupt an active workout.
- [ ] Bluetooth and USB host support are checked on the actual TV model.
- [ ] If ANT+ USB is tested later, verify dongle compatibility, USB permissions,
      stable power and screen-off behavior.

## 8. Google Play deployment — production path

Do not upload the current CI APK to Google Play. Google Play production
publishing should use a signed **Android App Bundle (.aab)** and a stable
upload key, with Play App Signing enabled.

The full Google-side account, app-listing, key-generation, signing and first
internal-test procedure is maintained in
[Google Play publishing and signing](../concepts/google-play-publishing.md).

The release process will be:

1. Confirm the final package ID(s), publisher identity, support email and
   privacy-policy URL. The current phone and TV package IDs are provisional.
2. Register the Google Play developer account and complete identity
   verification.
3. Create the phone app listing. Create a separate TV listing only if the
   product decision remains two separate package IDs.
4. Generate a long-lived RSA upload keystore on a trusted machine. Back it up
   encrypted in at least two separate locations. Do not use the ephemeral CI
   development key.
5. Enroll the app in Play App Signing and let Google manage the app-signing key.
6. Add the upload keystore and passwords to protected GitHub Actions secrets
   only after the release signing workflow is implemented and reviewed.
7. Add AAB generation and signature verification to the release workflow.
   Keep the upload certificate and Google Play app-signing certificate
   fingerprints recorded separately.
8. Upload the AAB to the Play Console internal testing track. Verify the app
   on physical phone and TV devices before closed/open testing or production.
9. Complete the Play Console store listing, Data safety, privacy policy,
   content rating, target API and any account-specific testing requirements.

The temporary self-signed key in CI is deliberately not reused for Play
publishing. It is generated per workflow run, is not retained, and must never
be registered as the app's long-term upload key.

## 9. Official technical references

- [Qt 6.8 — Android CMake build](https://doc.qt.io/qt-6.8/android-building-projects-from-commandline.html)
- [Qt 6.8 — Android deployment](https://doc.qt.io/qt-6.8/deployment-android.html)
- [Qt 6.8 — Android manifest configuration](https://doc.qt.io/qt-6.8/android-manifest-file-configuration.html)
- [Qt 6.8 — Android publishing / signing](https://doc.qt.io/qt-6.8/android-publishing-to-googleplay.html)
- [Android SDK command-line tools](https://developer.android.com/tools)
- [Android Debug Bridge (ADB)](https://developer.android.com/tools/adb)
- [Android Emulator](https://developer.android.com/studio/run/emulator)
- [Android TV app quality](https://developer.android.com/docs/quality-guidelines/tv-app-quality)
