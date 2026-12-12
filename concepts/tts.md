# Text-to-speech workout coaching

> **Status:** Proposed concept, not implemented. Platform API and repository
> integration points were reviewed on 2026-12-12; packaged builds and physical
> devices have not been validated for TTS.
>
> **Targets:** Windows x64, Linux x64 and ARM64, Android phone/tablet and
> Android TV, including every currently supported Android ABI.

## Objective and current behavior

Speak short workout instructions such as “Get ready for the next segment”
using an installed text-to-speech (TTS) engine instead of distributing
recorded voice files. Voice coaching must be optional, responsive, accessible
with a remote, and never interfere with workout timing, recording or trainer
control. Existing non-speech sounds remain available.

Today there is **no TTS implementation**. `src/mainwindow.cpp` exposes the
**Audio coach** switch in Setup and stores it in the SQLite settings table as
`workout/audio_coaching` (default enabled; migrated from the older QSettings
key). While running, sustained power or cadence deviations trigger a
rate-limited `countdown_go.wav` tone; click, startup and 3-2-1 countdown
sounds have separate existing paths. `WorkoutEngine` publishes snapshots on
a 250 ms timer and on telemetry/state updates. Timed and distance-based
intervals both exist; a distance interval's remaining seconds are an estimate,
not its completion criterion. See
[`workoutengine.cpp`](../src/workoutengine.cpp),
[`workoutcoaching.h`](../src/workoutcoaching.h) and
[`docs/ANDROID.md`](../docs/ANDROID.md).

## Recommended product behavior

1. Keep **Audio coach** as the existing master control for deviation tones.
   Add a separate **Voice coaching** switch, default **off**, to avoid
   surprising existing users or changing their saved audio preference.
   Voice announcements require both switches to be on. Turning Audio coach
   off stops and clears coaching speech immediately; toggling Voice coaching
   does not change clicks, startup audio or workout countdown tones.
2. Initially announce only the next interval for timed intervals: once when
   remaining time crosses 15 seconds, say “Get ready for the next segment.”
   Do not announce a next segment on the final interval. If an interval begins
   with 15 seconds or less remaining, skip the advance cue; do not generate
   retrospective or catch-up speech. Do not promise 15-second warning for a
   distance interval: speed and its estimated time can change abruptly.
3. Keep the existing deviation beep behavior unchanged in the first release;
   spoken power/cadence coaching, distance warnings, segment descriptions and
   spoken workout completion are future additions, not implied current
   behavior. Do not read imported workout names or free text by default.
4. Pause, stop, exit, workout replacement, app backgrounding, and natural
   completion cancel current and pending workout speech. Resume does not
   replay a missed cue. An explicit Setup preview is independent of the
   workout and stops when the page closes or its voice settings change.
5. Speech is advisory: if unavailable, display a persistent Setup status and
   log a useful diagnostic without blocking the workout. Existing visual cues
   and audio tones continue as configured. Do not silently fall back to a
   synthesized success state or repeatedly show modal errors during a ride.

These are recommended defaults for implementation, not a claim that the
current application behaves this way.

## Platform capability and prerequisites

Use [Qt TextToSpeech](https://doc.qt.io/qt-6/qttexttospeech-index.html) and
`QTextToSpeech` as the shared C++ interface. It wraps plugin-specific engines;
it does not itself supply all operating-system voices. Actual availability is
discovered at runtime, never inferred from the OS or package build.

| Platform | Proposed backend and runtime requirements | Constraints to verify |
|---|---|---|
| Windows x64 | Qt `winrt` or `sapi` plugin and installed Windows voices. WinRT uses Qt Multimedia for audio; SAPI uses Windows speech APIs. | MSVC kit, actual deployed plugin/dependencies, installed locale and voice, audio output, clean Windows machine. WinRT is not available with MinGW. |
| Linux x64 / ARM64 | Prefer Qt `speechd` plugin with a running Speech Dispatcher service, installed `libspeechd` and usable synthesizer/voices. Flite is a possible alternative if its Qt plugin, libraries and voices are actually supplied. | Desktop environments vary; minimal installations may lack all of these. Test each architecture, AppImage library compatibility, service startup and host audio routing. Do not assume Linux has built-in speech. |
| Android phone/tablet | Qt `android` plugin plus an installed, enabled Android TTS service and voice data. Both Android package manifests target API 36. | Engine initialization is asynchronous. Language data may be absent, downloading, network-dependent or disabled. Android's system settings control the service; Qt does not enumerate installed Android backend engines. |
| Android TV / Google TV | Same Android plugin and prerequisites as phone, in the separate TV package. | TVs may lack a usable service, settings interface or downloadable voice; D-pad-only selection, media output and actual device behavior require physical testing. No guarantee that male and female voices exist. |

Qt's Android engine does not advertise pause/resume capability; use stop and
discard instead of resuming partially spoken instructions. See
[Qt engine documentation](https://doc.qt.io/qt-6/qttexttospeech-engines.html).
On Android 11 and later, Android documents that TTS clients should declare the
following package-visibility query in **both** manifests; check the merged
manifest of every APK and AAB to ensure it is present:

```xml
<queries>
    <intent>
        <action android:name="android.intent.action.TTS_SERVICE" />
    </intent>
</queries>
```

See [Android TextToSpeech](https://developer.android.com/reference/android/speech/tts/TextToSpeech).
No new app-level network permission is needed solely to invoke TTS; the
installed provider controls its own downloads and network behavior. An
installed TTS engine is not proof of offline speech.

## Setup screen and voice selection

Add a **Voice coaching** section alongside the existing Audio coach setting
in the shared fullscreen Setup page:

| Control | Proposed behavior |
|---|---|
| Voice coaching | Off by default; enabled only when Audio coach is on. Keep the saved voice preference when disabled. |
| Language | List locales actually reported by the selected engine, plus a system-default option; show the current app text language and compatibility. |
| Voice | List actual voices for the selected locale by name, locale and reported gender where known, plus **System default**. Never invent voices. |
| Gender filter | Optional **All / Male / Female / Unknown** filter based solely on `QVoice::gender()` metadata. Never hide unknown voices by default or infer gender from names or pitch. |
| Preview voice | Speak a fixed localized sample on explicit activation only. Prevent simultaneous previews and show errors. |
| Status / retry | Show initializing, ready, no engine/voice, missing selected voice or playback failure. Provide a focusable retry/refresh action; explain that voices are installed through the OS. |

**Can users pick male or female?** Yes, *when the installed Qt engine exposes
voices and labels their gender*. `QVoice` reports Male, Female or Unknown; many
engines may expose only Unknown or just one voice. Voice names and the preview
remain usable in that case. A requested filter with no matches shows “No
matching voices” and an All option; it must not claim to have selected an
unavailable gender. See [QVoice](https://doc.qt.io/qt-6/qvoice.html).

Use the existing `FullscreenAmbientPage`, Inter typography, proportional
screen sizing, shared focus ring and toggle style. All controls must be
reachable by Tab/Shift+Tab and D-pad, with Select/OK activation, accessible
names/tooltips, visible status, initial content focus and the standard Back
action. A closed combo's arrows navigate focus rather than silently changing
its value; its open list remains navigable. Changes auto-save only on
successful repository writes, following existing Setup error handling.
Voice selection must not start audio merely by receiving focus.

## Voice identity, language and persistence

- Add versioned SQLite settings under a new `speech/` namespace: enabled,
  engine selection (`system` initially), locale (`system` or BCP 47 tag),
  voice preference (`system` or a descriptor), and optional gender filter.
  Keep the existing `workout/audio_coaching` key and migration untouched.
  Changes must use `WorkoutRepository::settingValue` / `setSettingValue` and
  surface write errors; do not overwrite a saved preference after a transient
  engine failure.
- `QVoice` has no documented stable cross-device voice ID. Store a versioned
  descriptor of engine, BCP 47 locale, name, gender and age, not a list index
  or an assumed portable binary identifier. Treat names/metadata as
  non-unique and mutable. Re-enumerate after initialization and match the
  complete descriptor; an ambiguous or missing match is unavailable, not an
  arbitrary selection. Preserve the preference and show a warning plus a
  user-selectable system default or a different installed voice. Do not
  silently switch to a different requested gender.
- `availableVoices()` applies to the **current locale**. Enumerate locales
  and their voices only when the engine is ready; `findVoices()` can change
  locale and disturb active speech, so refresh in Setup while speech is idle.
  Engine changes may change the voice list; refresh and restore the selected
  locale/voice carefully. Do not perform enumeration in the 250 ms workout
  snapshot path.
- Initial utterances are English. Default system voice is usable only if the
  engine can actually use an English locale; otherwise show a missing-language
  status rather than pronounce English using an unrelated voice. Match the
  message language to the voice locale, not simply the device locale.
  Future translations must supply complete translated templates and plural /
  unit rules before offering those languages for workout announcements.
- Voice metadata is descriptive, not a guarantee of how a voice sounds.
  External engine/voice changes can occur while the app is closed; refresh on
  returning to Setup or explicit Retry and after app resume where supported.

## Architecture and scheduling

Introduce an application-owned `SpeechService` / `SpeechCoordinator` and an
injectable backend interface. The production backend owns `QTextToSpeech` in
its Qt event-loop thread; a fake backend controls asynchronous state and
records requests in tests. Construct once, react to `stateChanged` and
`errorOccurred`, and handle initialization being asynchronous. No synchronous
wait, TTS initialization, locale scan or audio preparation in the workout tick.

Translate workout snapshots into **semantic events**, not speech inside paint
or telemetry code. A session-scoped announcer tracks workout generation,
interval index, the previous *running* remaining time and whether that
interval's warning was sent. Only trigger on a crossing from `>15` to `<=15`
while running, with a valid current and next interval. Snapshot publications
from telemetry and repeated updates must not duplicate events. Invalidate
previous observation on pause/resume, late attach, new workout, index jump or
session reset; never infer a missed event on resume. Handle timer jumps,
zero-duration intervals and final completion without speaking stale warnings.
When a segment changes, invalidate any pending warning for the previous one.

Use a bounded app-owned queue (at most one pending workout announcement).
Associate each request with the session/interval generation and a deadline;
drop it when stale or no longer running. Coalesce duplicate events. Never
allow a delayed initialization to speak an expired cue. Prefer `say()` only
when the backend is ready and no higher-priority sound is active; it replaces
in-progress speech, so never call it blindly on every snapshot. `enqueue()`
queues speech but does not itself enforce the workout's expiry policy.
`stop()` clears queued speech. Explicit preview replaces a previous preview
but must not unexpectedly interrupt a live workout announcement; disable the
preview while a workout is running, or present a clear busy state.

Prioritize workout countdown tones over TTS: suppress/cancel speech around the
3-2-1 countdown and during its tones, rather than delaying the timer. Existing
click and startup sounds remain independent. Android MediaPlayer, Windows
PlaySound and Linux sound-player processes have different mixing/stop
semantics; do not reuse global `stopEmbeddedSounds()` to stop TTS or assume
all audio mixes automatically. Verify conflicts, volume and audio routing on
each platform. Speech completion is asynchronous and must never gate the
workout engine or sensor control.

Handle errors via the backend's state and `errorOccurred`/`errorString`:
report a concise actionable Setup status and log engine/reason without rider
telemetry or spoken content. Rate-limit recurring failure messages. Retry on
explicit user request, not in an infinite loop. Destroy/shutdown the backend
with its owner; stop outstanding speech on exit and prevent callbacks after
teardown. On Android foreground/background and audio focus transitions require
device validation; no claim of background workout or foreground-service
support is made by this concept.

## Build, packaging and deployment work

1. Add `TextToSpeech` to `find_package(Qt6 ... COMPONENTS ...)` and link
   `Qt6::TextToSpeech`. Ensure the required Qt 6.12.1 module and actual engine
   plugins are provided for Windows MSVC, both Linux architectures and all
   four Android Qt kits. Verify package/module availability in Qt's archives
   before changing image provisioning; include Qt Multimedia where an engine
   actually requires it. Fail configuration clearly when the required module
   is absent rather than silently producing a speech-less release.
2. Update the unified Docker image, its seed/verification scripts and CI
   Windows Qt installation (`.github/workflows/build-app.yml`), plus the
   `build.ps1` bootstrap and Qt-kit validation. Verify plugin binaries for
   each chosen engine and architecture. Do not assume `qtconnectivity`
   includes Qt TextToSpeech.
3. Inspect the produced Windows package after `windeployqt`, Linux AppImages
   after `linuxdeploy`, and APK/AAB contents after `androiddeployqt`: required
   Qt TTS plugins, transitive runtime libraries, and audio backends must be
   present and loadable. The Windows deploy path is curated; plugin discovery
   and dependency copying must be explicitly tested. For Linux document which
   host speech service/synthesizer must be installed, and check bundled versus
   system library compatibility; do not assume the builder's daemon is
   available on an end-user machine.
4. Add the Android TTS service visibility query to phone and TV manifests and
   verify merged manifests for single-ABI APKs and multi-ABI AABs. No platform
   must hard-code the availability of a voice or online service.
5. Update build, usage, Android and accessibility documentation when
   implemented, including setup/troubleshooting, Linux dependencies, TV voice
   availability, offline limitations and failure behavior. This concept is
   not a substitute for shipping documentation.

## Security, privacy and limitations

An installed third-party TTS service may process spoken text outside the app
or send it to a network service, depending on its own settings. Never claim
that Qt or the OS guarantees local-only processing. Speak fixed coaching
templates only by default; exclude rider names, credentials, imported free
text and telemetry history. Explain that users choose and trust the OS TTS
provider, and that offline voices must be installed and verified separately.
Do not install voices, change OS defaults, request broad package visibility or
download models without an explicit user action.

The app's speech volume follows backend/system audio behavior; per-app volume,
Bluetooth/headphone routing and mixing are not guaranteed to be identical.
Voice characteristics are supplied by the backend, not controlled by the app.
No TTS feature may change power targets, modify workout records, or serve as
the only way to receive essential workout information.

## Validation and release acceptance

**Automated tests**

- With a fake backend, test asynchronous initialization, errors, retry,
  unavailable/no-English voices, duplicate/unknown/ambiguous voices and
  restoring preferences without overwriting them. Verify UI remains responsive
  and records a meaningful failure rather than pretending speech succeeded.
- Test boundary crossings at 16→15, repeated 15-second snapshots and
  telemetry updates, starting at or below 15, timer jumps, short and final
  intervals, zero-length intervals, distance intervals, pause/resume on both
  sides of the threshold, index changes, new session, skip-to-end, stop and
  finish. Each eligible segment speaks at most once; no stale cue is spoken.
- Test both settings combinations, persistence and save failure, preview
  cancellation, bounded queue, deadline expiry, delayed backend readiness,
  countdown priority, lifecycle cancellation and destruction during playback.
  Confirm the existing 3-second/8-second deviation beep rules and other
  non-speech sounds are unaffected.
- Verify Setup accessibility with keyboard and remote navigation: focus order,
  visible cyan ring, combo behavior, switch states, Preview/Retry/Back,
  missing voices, failed status and return to workout.
- Build and inspect Windows x64, Linux x64 and ARM64, Android phone and TV for
  armv7, arm64, x86 and x86_64, plus both multi-ABI AABs; inspect final
  artifacts, merged manifests and plugin dependencies, not only CMake success.
  Exercise no-engine failure in a clean environment and check packaging does not
  ship Qt's mock engine as a production voice.

**Real-device acceptance**

- On clean Windows and both Linux architectures, install a voice, preview it,
  restart the app, switch audio output and complete a timed workout. Verify
  behavior with the service stopped and after removing the selected voice.
- On Android phone and a physical Android TV, test D-pad, installed and
  missing service/voice, asynchronous readiness, media volume, Bluetooth audio,
  app background/foreground, connection loss, disabled network with a known
  offline voice, countdown, pause/resume and workout finish. Verify each
  chosen voice's gender label only if supplied by its backend.
- Validate the actual warning at the 15-second threshold, at-most-once
  delivery and absence of speech on distance/final/short segments. Record
  platform, OS, engine, voice, locale and result without personal data.
  Build success and emulator results alone do not satisfy physical-TV
  acceptance. Linux ARM64 and all Android ABIs require independent build
  coverage; hardware coverage should be reported separately and honestly.

## References

- [Qt TextToSpeech](https://doc.qt.io/qt-6/qttexttospeech-index.html),
  [QTextToSpeech API](https://doc.qt.io/qt-6/qtexttospeech.html),
  [QVoice](https://doc.qt.io/qt-6/qvoice.html) and
  [engine-specific behavior](https://doc.qt.io/qt-6/qttexttospeech-engines.html).
- [Android TextToSpeech API and package visibility](https://developer.android.com/reference/android/speech/tts/TextToSpeech).
- [Current Android packaging guide](../docs/ANDROID.md),
  [build guide](../docs/BUILDING.md) and
  [TV navigation requirements](../accessibility.md).
