# Android build, test and deployment guide

This guide covers the experimental Android phone/tablet and Android TV packages
for Kinetiqo Trainer. The two variants share the current C++/Qt Widgets code
but have separate Android package IDs and launcher declarations.

> **Current maturity:** Android packaging and compile automation are
> available. The shared Qt Widgets UI now has keyboard / D-pad navigation,
> remote Select activation, list-row actions and Android TV Back-key handling.
> This is not yet a mobile-optimized or Android TV-certified product: a
> touch-first layout, Android lifecycle integration and full device validation
> remain outstanding.

## 1. Deliverables and current limitations

The default Android development build produces two independent GitHub Actions artifacts:

| Artifact | APK filename | Package ID | Intended device |
|---|---|---|---|
| kinetiqo-trainer-android-phone | `kinetiqo-trainer-android-phone-{armv7,arm64,x86_64,x86}-<version>.apk` | org.kinetiqo.trainer | ARMv7 and ARM64 Android phone/tablet; x86/x86_64 emulators |
| kinetiqo-trainer-android-tv | `kinetiqo-trainer-android-tv-{armv7,arm64,x86_64,x86}-<version>.apk` | org.kinetiqo.trainer.tv | 32-bit ARMv7 (`armeabi-v7a`), 64-bit ARM64 (`arm64-v8a`), `x86_64` and `x86` |

These package IDs are provisional until the publisher confirms the final
application identity. A published Android package ID cannot be casually
renamed. Phone and TV have separate IDs so both variants can be installed on
one device at the same time and are intended for separate Play listings.

Both variants use the Kinetiqo logo as their launcher icon. The TV package
also declares a branded 320 × 180 launcher banner for Android TV launchers;
its appearance should be checked on the target device.

Voice coaching uses the installed Android TTS service. Both packages declare
visibility of TTS services; a working voice is not guaranteed,
especially on TVs. Install or enable a compatible voice in Android settings,
restart the application, then use Setup's **Preview voice** control. Real-device speech,
audio routing and remote navigation still require acceptance testing.

The default CI artifacts are **development-signed APKs** (ARMv7 `armeabi-v7a`,
ARM64 `arm64-v8a`, `x86_64`, and `x86` for both phone/tablet and Android TV).
Each APK manifest embeds the resolved application version as `versionName` and
the GitHub Actions run number as `versionCode`; the version and ABI are included
in each filename. CI verifies package identity, version, SDK levels, native ABI
and signature before uploading. These APKs are
not production builds and are not ready for Play Store submission. `build.sh`
creates a self-signed RSA-3072 development keystore in the runner workspace,
signs the APK, and verifies its signature and package identity. The key is
discarded with the runner and is not committed or retained as a GitHub secret.

The manual Android workflow can additionally create separately signed
multi-ABI AABs for the phone and TV listings. This requires the protected
`android-play-release` GitHub environment and a stable upload keystore supplied
through its Actions secrets. The files are named
`kinetiqo-trainer-android-phone-multi-abi-<version>.aab` and
`kinetiqo-trainer-android-tv-multi-abi-<version>.aab`; see
[Google Play deployment](#8-google-play-deployment--production-path).
The build selects Qt's final APK and the Gradle bundle for the requested
configuration rather than intermediate artifacts, and verifies their signatures.

Because the CI development key changes on every run, Android treats a later
artifact as signed by a different publisher. To install a newer CI artifact,
uninstall the previous development package first; this removes its app data.
For iterative local development, create and reuse your own local development
keystore instead.

Current functional gaps:
- The Qt Widgets UI is shared across desktop, phone and TV. A touch-first
  mobile layout and platform-specific screen/orientation polish are still
  outstanding.
- Android TV remote navigation is implemented in the shared UI: directional
  focus, a keyboard-mode-only cyan focus ring, default focus on every page,
  arrows that leave text fields at their edges, native text editing,
  Select/OK activation, row/action navigation, dialog-safe initial focus and
  Back-key routing. See
  [TV and keyboard accessibility](../accessibility.md) for behavior and
  guidance for future controls. The 10-foot workout HUD, vendor key mappings
  and all visible controls still require validation on each physical TV model.
- On Android, Qt high-DPI scaling is disabled and the Fusion style is used, so
  the UI renders at the native surface resolution and scales from the screen
  height like the desktop build. On Android TV the app requests the display
  mode with the most pixels (for example 3840x2160) at the current refresh
  rate; TVs that only expose a 1080p app surface stay at 1080p.
- The manifests use `extract_android_style="minimal"` to avoid the full
  native-style extraction on first launch, a suspected cause of a crash on
  the first run after installation (not yet confirmed with logcat).
- Android plays the bundled startup, click and countdown sounds through the
  platform MediaPlayer using the device's media volume. Playback and remote
  Back behavior still require validation on physical TVs.
- The desktop Rust ANT+ USB sidecar is excluded from Android APKs. Instead,
  Android uses `AntUsbManager` (via Android `UsbManager` host API and JNI) +
  `AndroidAntUsb` to discover, request USB permission for, and communicate with
  supported ANT+ USB dongles (`0x0FCF:0x1008` / `0x1009`) directly over USB bulk
  transfers. Real-device ANT+ USB dongle testing is still required.
- `SensorManager` requests Android `QBluetoothPermission` (`Access`) at runtime
  on Android 12+ before BLE scanning; a foreground service for long-running
  background/screen-off workouts is not yet implemented.
- Garmin credentials use the shared C++ AES-256-GCM implementation on Android.
  The v6.1 builder definition compiles static OpenSSL 3.5.10 `libcrypto`
  libraries for ARMv7, ARM64, x86_64 and x86; the Android CMake configuration
  sets the matching include and static library paths before resolving Qt
  dependencies.
  The v6.1 builder has been built locally. All four phone and TV APK ABIs and
  both multi-ABI AABs compiled, were signed, and passed the local package
  checks. The image is not published, so CI cannot use it yet; physical-device
  and emulator validation have not been performed.
  The key is embedded in the application, so this is application-level
  encryption, not Android Keystore protection. It deters casual database-only
  inspection but does not protect against someone who can inspect the APK or
  execute code as the same user.
- CI compiles and packages the APK and verifies its signature and package
  metadata, comparing package and version values literally. A successful build
  does not claim a hardware sensor test or an automated emulator UI test.

## 2. CI build configuration

Workflows: [build-app.yml](../.github/workflows/build-app.yml) (main pipeline, runs on push/PR/tag/dispatch) and [build-android.yml](../.github/workflows/build-android.yml) (manual Android-only dispatch)

Both workflows read the Android switches from the root platforms.yaml:

~~~yaml
android-phone: true
android-tv: true
~~~

Set either key to false to skip that package on a branch. Missing Android
keys default to enabled. The workflow currently uses:

Both workflows call the same [`../build.sh`](../build.sh) commands and use the
unified Docker Hub builder image
(`kinetiqo/trainer-builder-multiplatform:1.0` on `linux/amd64`):

- Ubuntu 24.04 container with OpenJDK 21 pre-installed.
- Qt 6.12.1 for Android (`arm64-v8a`, `armeabi-v7a`, `x86_64`, and `x86` ABIs) with Qt Connectivity, executable wrappers verified at image-build time, and `QT_ROOT_DIR` / `Qt6_DIR` / `CMAKE_PREFIX_PATH` isolated per ABI.
- Android SDK platform/build tools 36 and NDK 30.0.16248370 pre-installed at `/opt/Android/Sdk`.
- Pre-seeded Gradle cache (`/opt/gradle-cache`) copied to a writable workspace cache (`.cache/gradle`) on first run.
- Minimum Android API 28 and target API 36, configured through CMake Qt Android properties (not `<uses-sdk>` manifest tags, which AGP 9 rejects).
- CMake/Ninja and Qt's `androiddeployqt` packaging pipeline.
- Temporary RSA-3072 self-signed development key generated by `build.sh` in CI; local builds reuse `.cache/android/kinetiqo-android-dev.jks`. New stores use PKCS12 format; existing JKS stores are retained to preserve their signing identity.
- The Android build container uses the `C.UTF-8` locale, and Qt policy QTP0002
  is set to NEW for JSON-escaped Android deployment paths.

The CMake flavors are selected with KINETIQO_ANDROID_FLAVOR=phone|tv.
`KINETIQO_ANDROID_ABI` selects one ABI for a single-ABI APK and defaults to
`arm64-v8a`. For multi-ABI builds, `KINETIQO_ANDROID_ABIS` accepts a
semicolon-separated ABI list; configure `QT_PATH_ANDROID_ABI_<abi>` for each
matching Qt kit. The Play workflow uses that option to put ARMv7, ARM64, x86_64
and x86 native libraries in each AAB.

The Android targets intentionally do not build the desktop Rust ANT+ sidecar.
They also skip the desktop-only CTest targets while configuring the Android
cross-compile. Desktop Linux and Windows test jobs remain unchanged.

## 3. Download the CI APKs

1. Open the [Build Kinetiqo Trainer workflow](https://github.com/lhotakj/kinetiqo-trainer/actions/workflows/build-app.yml) (or [Build Android packages](https://github.com/lhotakj/kinetiqo-trainer/actions/workflows/build-android.yml) for a manual Android-only run).
2. Select the run for the branch/commit you want.
3. Wait for the **Android phone (ARMv7 + ARM64 + x86_64 + x86)** and **Android TV (ARMv7 + ARM64 + x86_64 + x86)** jobs to finish.
4. Download the corresponding artifact:
   - kinetiqo-trainer-android-phone
   - kinetiqo-trainer-android-tv
5. Extract the ZIP artifact. Each contains four ABI-specific APKs; install the APK matching the device ABI.

The two artifacts are independent; either can be downloaded and installed
without the other. The build summary lists each ABI separately but links to
the corresponding phone or TV artifact ZIP. On a successful `/release` build,
all four APKs for each enabled flavor are also individual GitHub Release assets.
The release tag and filenames use `MAJOR.MINOR.GITHUB_RUN_NUMBER`; the build
checks each expected file before publishing. AABs are a separate manual workflow
and are not included in the ordinary GitHub Release.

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
# Choose the ABI matching the device, e.g. arm64-v8a:
adb install -r .\kinetiqo-trainer-android-phone-arm64-0.14.0.apk
adb shell monkey -p org.kinetiqo.trainer 1
~~~

If Android reports INSTALL_FAILED_UPDATE_INCOMPATIBLE, the installed app
was signed with a different key (expected when replacing an APK from a
different CI run). Remove the old development build and install again:

~~~powershell
adb uninstall org.kinetiqo.trainer
adb install .\kinetiqo-trainer-android-phone-arm64-0.14.0.apk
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
adb install -r .\kinetiqo-trainer-android-tv-armv7-0.14.0.apk
adb shell am start -n org.kinetiqo.trainer.tv/org.qtproject.qt.android.bindings.QtActivity
~~~

For the default development TV at `10.0.104.122`, the repository includes a
convenience script that connects over the legacy ADB TCP port `5555`, removes
the previous TV package, detects the TV's supported ABI, and installs the
newest matching APK in `dist/tv/`:

~~~bash
./install-android-tv.sh
~~~

Override the address and port with positional arguments or environment
variables when the TV uses a different network configuration:

~~~bash
./install-android-tv.sh 192.168.1.50 5555
TV_IP=192.168.1.50 TV_PORT=5555 ./install-android-tv.sh
~~~

The script removes the documented package ID `org.kinetiqo.trainer.tv`, with a
package-manager fallback if direct ADB uninstall fails. It queries
`ro.product.cpu.abilist` and maps Android ABIs to the build filename
tags (`armeabi-v7a` → `armv7`, `arm64-v8a` → `arm64`, `x86_64` → `x86_64`,
and `x86` → `x86`). If automatic detection is unavailable, or a different
ABI should be tested explicitly, set `TV_ABI` to `armv7`, `arm64`, `x86_64`,
or `x86`. Build the required artifact with, for example,
`./build.sh android-tv --abi arm64`.

If replacing an APK from a different CI run, uninstall first:

~~~powershell
adb uninstall org.kinetiqo.trainer.tv
adb install .\kinetiqo-trainer-android-tv-armv7-0.14.0.apk
~~~

Use the TV remote to validate the implemented D-pad, Select/OK and Back
behavior, readability at viewing distance and landscape layout. The
[accessibility guide](../accessibility.md) documents how focus moves through
pages, dialogs, tables, device lists and editable controls. A successful install
does not mean every vendor remote mapping, Bluetooth path or background
workout behavior is validated.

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
$env:ANDROID_NDK_ROOT = "$env:ANDROID_HOME\\ndk\\30.0.16248370"
$env:Path = "$env:ANDROID_HOME\platform-tools;$env:ANDROID_HOME\emulator;$env:Path"
$sdkmanager = "$env:ANDROID_HOME\cmdline-tools\latest\bin\sdkmanager.bat"
& $sdkmanager --licenses
& $sdkmanager "platform-tools" "emulator" "platforms;android-36" "build-tools;36.0.0" "system-images;android-36;google_apis;x86_64" "ndk;30.0.16248370"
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

Each CI APK contains one ABI. An x86_64 emulator cannot execute an ARM-only
native package. For emulator testing, install the matching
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
testing; choose an ARMv7 or ARM64 CI APK for physical devices that report those
ABIs.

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
- [ ] With media volume audible, verify startup, button clicks and all workout
      countdown tones; check remote Back on pages and active workout prompts.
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
[Google Play publishing and signing](google-play.md).

The release process is prepared as follows:

1. Confirm the publisher identity, support email and privacy-policy URL. Phone
   and TV remain separate listings with the current provisional package IDs.
2. Register the Google Play developer account and complete identity
   verification.
3. Create separate phone (`org.kinetiqo.trainer`) and TV
   (`org.kinetiqo.trainer.tv`) listings. Confirm both package IDs before
   publishing; a package ID cannot be changed after release.
4. Generate a long-lived RSA upload keystore on a trusted machine. Back it up
   encrypted in at least two separate locations. Do not use the ephemeral CI
   development key.
5. Enroll the app in Play App Signing and let Google manage the app-signing key.
6. Configure a protected GitHub Actions environment named
   `android-play-release`, restrict deployments to version tags, and require
   trusted reviewer approval. Add these environment secrets:
   `ANDROID_UPLOAD_KEYSTORE_BASE64`, `ANDROID_UPLOAD_KEYSTORE_PASSWORD`,
   `ANDROID_UPLOAD_KEY_ALIAS`, and `ANDROID_UPLOAD_KEY_PASSWORD`.
7. Dispatch **Build Android packages (manual)** from a matching `vMAJOR.MINOR.PATCH`
   tag and enable **Build signed phone and TV AABs**. The workflow checks the
   tag's major/minor against `version_app.txt`, uses the full tag as `versionName`
   and the workflow run number as `versionCode`, builds both multi-ABI bundles,
   verifies their signatures and ABI contents, and uploads separate
   `kinetiqo-trainer-play-phone` and `kinetiqo-trainer-play-tv` artifacts.
   The job is protected by the environment approval; it does not upload to
   Google Play. Start a new workflow run for each Play upload so the
   `versionCode` increases; rerunning the same run reuses its code.
8. Upload each AAB to its corresponding Play Console internal testing track.
   Verify the app
   on physical phone and TV devices before closed/open testing or production.
9. Complete the Play Console store listing, Data safety, privacy policy,
   content rating, target API and any account-specific testing requirements.

The temporary self-signed key for CI APKs is deliberately not reused for Play
publishing. It is generated per workflow run and discarded. The AAB workflow
uses the stable upload keystore from the protected environment and removes its
temporary runner copy after packaging.

## 9. Official technical references

- [Qt 6.8 — Android CMake build](https://doc.qt.io/qt-6.8/android-building-projects-from-commandline.html)
- [Qt 6.8 — Android deployment](https://doc.qt.io/qt-6.8/deployment-android.html)
- [Qt 6.8 — Android manifest configuration](https://doc.qt.io/qt-6.8/android-manifest-file-configuration.html)
- [Qt 6.8 — Android publishing / signing](https://doc.qt.io/qt-6.8/android-publishing-to-googleplay.html)
- [Android SDK command-line tools](https://developer.android.com/tools)
- [Android Debug Bridge (ADB)](https://developer.android.com/tools/adb)
- [Android Emulator](https://developer.android.com/studio/run/emulator)
- [Android TV app quality](https://developer.android.com/docs/quality-guidelines/tv-app-quality)
