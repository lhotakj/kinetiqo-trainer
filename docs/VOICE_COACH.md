# Voice coach

The voice coach uses the operating system's text-to-speech (TTS) service to
give optional, spoken guidance around a workout. It is advisory: speech does
not change the workout timer, recorded data, displayed targets or trainer
commands. If speech is unavailable, the workout and existing visual and audio
feedback continue.

Coaching phrases are supplied for US/UK English, Czech, Slovak, Polish, German (Germany, Austria and Switzerland), French (France and Switzerland), Italian (Italy and Switzerland), Hungarian, Dutch, Spanish, Portuguese, Romanian, Bulgarian, Greek, Croatian, Serbian, Slovenian, Ukrainian, Russian, Danish, Swedish, Norwegian Bokmål, Finnish, Estonian, Latvian, Lithuanian and Turkish. The app prefers the operating-system language and regional catalog when a matching installed TTS voice is available; English distinguishes US and UK wording. If the regional voice is unavailable, it uses another installed voice for that language. If the system language is unsupported, it falls back to English, then another supported installed voice. An explicit language choice is respected. The app supplies the phrase catalogs and Qt speech backend; the operating system or a separately installed provider supplies the speech service and voices. Speech during a workout depends on
the app being active and on a working engine, voice and audio output. A
successful build does not guarantee audible speech on a particular device.

## Enable and choose a voice

1. Open **Setup** and under **Audio Controls** enable **Audio coach**. It is on by default and is the
   master switch for the existing deviation tones and voice coaching.
2. Enable **Voice coaching**, which is off by default. Both switches must be
   on for workout speech.
3. Leave the language on **System default (preferred)** to use the operating
   system language when a matching supported European-language coaching catalog
   and installed voice are available. Otherwise the app prefers English, then
   another supported installed voice. You can explicitly choose any available
   supported language and voice.
4. Select **Preview voice** to cycle through all localized coaching sample
   phrases in the active language using realistic sample values. While the
   sample plays, the same karaoke-style subtitle appears below **Preview
   voice** and hides 1 second after speech finishes. Preview is a deliberate
   exception to activity-only speech and is disabled while a workout is
   running.
5. After installing or changing system voices, restart the application to
   refresh the available options. Check the status displayed in Setup if
   initialization or selection fails.

Voice names include their locale and reported gender. A male or female voice
can be selected only if the installed engine exposes one; gender may be
unknown, and there is no separate gender filter. The app does not download
voices or change system defaults. When the saved voice is missing or
ambiguous, its preference is preserved and speech is unavailable until a
valid voice or system default is selected. If the default locale is not
English, the app selects an available English locale; an explicitly chosen
locale must be available.

Preferences are stored in the local SQLite settings as `speech/enabled`,
`speech/locale` and `speech/voice`; the master switch uses
`workout/audio_coaching`. A saved voice is identified by its engine, locale,
name, reported gender and age, not by its position in the list. Voice metadata
may change after an OS or engine update.

## Spoken workout events

Phrases are selected randomly from the alternatives for each event, so the
same alternative can be selected more than once in a row. Examples below are
illustrative, not guaranteed messages. Countdown and other time-sensitive
messages can be missed if the engine is unavailable or too slow.

| Event | Coaching behavior |
|---|---|
| Opening countdown | When the activity start overlay shows 3, 2 and 1, each number is requested for immediate speech as it appears and is discarded if it cannot start within 1 second (when the next number appears). |
| Start | Once recording starts, a random “Go!” or “Start!” is requested, followed by the first segment's initial target and duration, for example “Let's start with 2 minutes at 100 watts.” A distance-based first segment announces the target without a duration. |
| New segment | Requests a phrase such as “Stay at 120 watts,” using the target at the start of the segment. Ramping targets can change afterward. |
| Upcoming segment | For a timed segment, the first observed crossing from above 10 seconds to 10 or fewer (spoken late enough to finish a few seconds before the 3-2-1 countdown) requests one advance warning. The next segment's starting target determines the message category below. |
| Final timed segment | The same crossing requests a finishing encouragement instead of a next-segment warning. |
| Timed segment ending | Requests the numbers 3, 2 and 1 at the respective remaining seconds. This includes the final segment. |
| Riding-time milestone | Requests encouragement at each whole hour of elapsed riding time: dedicated alternatives for one and two hours, and alternatives containing the hour count for three hours and beyond. Paused time is excluded. |
| Power correction | With live power and a positive target, at least 10 W below target requests a higher-effort phrase; at least 10 W above requests an easier-effort phrase. Corrections use raw power, not chart-smoothed data, and occur at most once per 30 seconds of riding time across both directions. |

Warnings use the FTP loaded for the workout and compare rounded watt values.
The first matching category applies:

1. **Recovery:** the next target is lower than the current target.
2. **Tough:** otherwise, the next target is at least 90% of FTP.
3. **Harder:** otherwise, the next target is at least 10 W above the current
   target.
4. **Steady:** otherwise, the targets are similar.

For example, “Hold on, you can relax in 10 seconds,” “Get ready in 10
seconds for 180 watts,” or “Get ready for a tough segment at 220 watts” may
be spoken. The final segment uses a phrase such as “Just 10 seconds left,
keep it up!” The warning's seconds and watts are captured when it is
requested; if it waits for another message, the spoken seconds can be less
current.

Warnings are skipped if the first crossing is observed below 6 seconds, if
the segment starts at or below 10 seconds, or if the crossing is missed
while paused or otherwise inactive. Distance-based segments do not get end
warnings or end countdowns: their remaining time is an estimate based on
speed, not their completion condition. A short timed segment may still
request its end countdown.

Power corrections need not persist for a minimum duration, but are suppressed
when a timed segment has 22 seconds or less remaining. They are only requested
when speech is ready and no message is pending. No power correction is made
when power telemetry is unavailable or the target is zero. Spoken cadence
corrections are not implemented.

## Subtitles

Every spoken coaching phrase except the 3-2-1 countdown is shown as a subtitle in the
free space at the bottom left of the activity screen, next to the transport buttons.
Setup shows the same subtitle below **Preview voice** during voice preview and hides
it 1 second after speech finishes.
The text is centered, uses at most two lines (shrinking slightly if needed) and is
highlighted as it is pronounced, in the style of the device-scan shimmer. Progress follows
the speech engine's word callbacks when available, otherwise it is estimated from a typical
speaking rate. The subtitle fades out shortly after the phrase ends.

## Priority, timing and cancellation

The application owns the speech scheduler and checks it every 100 ms. It
does not intentionally start two utterances at once. Pending messages are
selected by priority: countdown, end warning, segment/start instruction,
milestone, then power correction. Messages of the same priority are selected
in request order. The existing click, start and countdown sounds use separate
audio paths and can overlap speech; their mixing, volume and routing depend on
the platform.

- Countdown numbers can interrupt speech to favor the current second. An
  interrupted milestone is put back for later if it has not expired; other
  interrupted speech is not replayed.
- A segment-end warning can interrupt an in-progress milestone, which is
  deferred. It waits for other in-progress speech rather than interrupting it.
- Milestones are held when a timed segment has 22 seconds or less remaining.
  They can be spoken after the next segment begins, after its higher-priority
  instruction. A milestone deferred until the end of the final segment is
  canceled when the activity finishes.
- Requests have deadlines: opening countdown numbers expire after 1 second and
  segment-end countdown numbers about 2 seconds after their due time, the start
  word after 2.5 seconds, the first description after 12 seconds, later
  segment instructions after 6 seconds, and milestones after one hour. End
  warnings expire before the closing countdown; corrections have a one-second
  deadline. Messages whose deadlines pass are discarded instead of played
  late.
- On a segment change, pending interval-specific messages are discarded;
  pending milestones remain. Pause, stop, exit, workout replacement,
  completion, switching either coach setting off, or app backgrounding stop
  current speech and clear pending messages. Resume does not replay a missed
  warning. Enabling voice coaching mid-activity does not replay the start or
  previously reached milestones.

The normal Audio coach deviation tone remains separate from spoken power
corrections: it responds to a sustained power or cadence deviation after
three seconds and is rate-limited to one tone every eight seconds. Disabling
voice coaching alone does not disable those tones or the existing countdown
sounds.

## Runtime requirements

| Platform | Speech requirements and limitations |
|---|---|
| Windows x64 | Qt's `winrt` or `sapi` plugin and an installed matching-language Windows voice. The app prefers WinRT when available; otherwise it selects SAPI. Keep the entire deployed folder, including its `texttospeech` plugin directory and DLLs. |
| Linux x64 and ARM64 | The Qt `speechd` plugin, a running Speech Dispatcher service, a working synthesizer and an installed matching-language voice. Configure audio output for the current desktop session. The AppImage bundles the Qt plugin and its library dependencies, not the host service or voices. |
| Android phone, tablet and TV | Android 9 / API 28 or later, the Qt Android TTS plugin, an enabled Android TTS service and installed matching-language voice data. The build targets API 36. Some TVs have no usable service, voice or convenient voice-installation interface. |

Android packages support `armeabi-v7a`, `arm64-v8a`, `x86_64` and `x86`.
Android 7 is below the minimum supported version. Both Android manifests
declare TTS service visibility for Android 11 and later. The TTS provider is
selected and managed by Android; the app does not provide an Android engine
selector. Windows ARM is not a documented target.

When speech does not work, check the Setup status and restart the application
after changing system voice settings, then
check the system TTS service, matching-language voice installation and selected audio
output. On Linux also check Speech Dispatcher and its synthesizer. On Android
TV, verify the installed service and voice in system settings. A provider may
need a network connection or voice download; offline operation depends on the
chosen provider and voice.

## Privacy

The provider receives generated localized coaching text, which can include
target watts, remaining seconds, first-segment duration and elapsed riding
hours. It does not receive the workout name, imported workout free text,
rider name, credentials or measured power in these phrases. A third-party
TTS service may process or transmit spoken text according to its own
settings; the app cannot guarantee local-only processing. Choose a trusted
provider and an installed offline voice if that is important.

## Build and packaging

The project requires C++20, CMake 3.25 or newer, and Qt 6.12 or newer with
TextToSpeech. The supported build configuration uses Qt 6.12.1 with
`qtconnectivity`, `qtspeech` and `qtmultimedia`; Qt Multimedia is also needed
by the supported deployment kits. The build links `Qt6::TextToSpeech` and
excludes Qt's mock speech plugin from the production application.

**Windows x64:** build natively with MSVC 2022, the Rust MSVC toolchain,
Python/Pillow and the Qt 6.12.1 MSVC x64 kit with the modules above.
`.\build.ps1 --bootstrap` can install missing supported dependencies;
alternatively provide the kit with `--qt-root`. The default build deploys a
portable application folder and verifies a matching production SAPI/WinRT
plugin, Qt speech/multimedia DLLs and absence of the mock plugin. Add `--zip`
for a portable ZIP; this is not an installer. Do not use `--skip-deploy` for a
distributable package.

**Linux and Android:** use the unified
`kinetiqo/trainer-builder-multiplatform:ubuntu24.04-qt6-v1.0` image. Older builder images
lack the required speech modules and Android crypto libraries. Build the v6.1 image locally with
`./build.sh builder`, or publish both architectures with
`./build.sh builder --push` before CI and other machines pull it. A local
builder command loads only one architecture (AMD64 by default; use
`--platform linux-arm64` for ARM64). The Linux ARM64 build needs the ARM64
image, while Android builds use the AMD64 image.
For example:

```bash
./build.sh linux-x64
./build.sh linux-arm64
./build.sh android-phone
./build.sh android-tv
```

The Linux package includes the `speechd` Qt plugin and checks its dependencies.
Android packaging checks for the production Android TTS plugin, rejects the
mock plugin and verifies the TTS visibility query in final artifacts.
Packaging still does not install a system speech service or voice. See the
[build guide](BUILDING.md), [builder guide](../docker/README.md) and
[Android guide](ANDROID.md) for toolchains, signing, AABs and deployment.

## Developer phrase catalog

The locale-specific catalogs under `voice/coaching_*.yaml` are embedded using [`voice/coaching.qrc`](../voice/coaching.qrc). This includes regional variants such as `de_AT`, `de_CH`, `fr_CH` and `it_CH`. Edit the relevant source catalog and rebuild to change phrases; there is no runtime override or Setup editor.
Only a restricted YAML subset is supported: top-level keys, full-line comments
and lists of nonempty double-quoted strings. Quoted strings must use
JSON-compatible escaping. This is not a general-purpose YAML parser.

The required lists are `countdown`, `start`, `first_timed`, `first_distance`,
`recovery`, `harder`, `tough`, `steady`, `final`, `segment`, `low`, `high`,
`hour_one`, `hour_two`, `hour_many`, `finished` (spoken once when the workout finishes), `summary`, `summary_time` and `summary_cadence`. The duration unit templates `duration_minute_one/few/many`, `duration_second_one/few/many`, `duration_hour_one/few/many`, `duration_join` and `duration_plural_rule` are also required. Set `duration_plural_rule` to `slavic` for Czech, Slovak, Polish and Lithuanian; `slavic_east` for Croatian, Serbian, Ukrainian and Russian; `romanian` for Romanian; and `standard` for the other catalogs.
The finish phrase and summary are held until the 3 s FINISH overlay has gone, so the subtitle is visible; the result screen opens after the summary has been spoken. `summary_time` (needs `{duration}`) replaces `summary` when no power data was recorded, for example after `/finish` without sensors.
After the `finished` phrase the coach appends a ride summary: `summary` (needs `{duration}`, `{avg_watts}`, `{max_watts}`; the duration reads like "35 minutes", "1 hour and 5 minutes" or "2 hours") when power data was recorded, and `summary_cadence` (needs `{cadence}`) when cadence data was recorded. The supported coaching placeholders are `{seconds}`, `{watts}`, `{duration}`, `{hours}`, `{avg_watts}`, `{max_watts}` and `{cadence}`. Duration unit templates use `{value}` and singular, few and many forms. Plural forms are selected using each catalog's rule: Slavic forms account for 2–4 and 12–14 endings, East Slavic forms also recognize singular endings such as 21, and Romanian has its own few form. Standard languages use the regular singular-versus-other rule. Each phrase must retain
the placeholders required for its category; see
[`voicecoach.cpp`](../src/voicecoach.cpp) for the exact validation rules.
Invalid or missing lists and unknown placeholders cause the bundled catalog
load to fail and produce a critical TTS diagnostic rather than generating
coaching phrases.

The activity UI forwards countdown and workout snapshots to `VoiceCoach`,
which selects phrase templates and handles priorities and deadlines. With
voice coaching active, the start countdown waits (up to 4 seconds) for the
spoken "1" to finish before the workout starts.
`SpeechService` owns `QTextToSpeech`, selects the platform engine and reports
readiness and errors. Backend initialization and speech completion are
asynchronous; neither blocks workout progression.

Each utterance has a stall watchdog (8 seconds plus 150 ms per character). Some
backends can stop reporting completion; for example, Qt's WinRT engine
suspends its audio sink after an underrun and stays in the speaking state. When
the watchdog fires, `SpeechService` logs a `[TTS] Utterance did not finish`
warning, reports the utterance as finished (clearing the subtitle) and
recreates the speech engine so later coaching continues. With DEBUG logging,
every spoken phrase and engine state change is logged with the `[TTS]` prefix.

## Verification status

Automated tests in [`test_voicecoach.cpp`](../tests/test_voicecoach.cpp)
exercise catalog loading, countdowns, warning categories, milestone
deferral, power thresholds and lifecycle cases using a fake backend.
[`test_speechservice.cpp`](../tests/test_speechservice.cpp) exercises engine
readiness, preferences and failures using Qt's mock engine.
[`test_android_tts.py`](../tests/test_android_tts.py) checks Android manifest
and artifact-selection behavior. After building desktop tests, run:

```bash
ctest --test-dir build -R 'voicecoach|speechservice|android-tts-manifest' --output-on-failure
```

For the expanded coach, Linux x64 was built and its full test suite passed;
an Android TV ARM64 package was built and inspected. Physical playback,
mixing, voice selection, background behavior and remote interaction for the
expanded coach still require device acceptance, including Windows and Android
TV. Other platforms and Android ABIs require fresh validation for the
expanded functionality; earlier TTS build checks do not prove this version
works on every device.


## Regional and European language catalogs

Locale suffixes use BCP 47 language-region identifiers. Regional variants include `de_AT` (Austrian Standard German), `de_CH` (Swiss Standard German spelling), `fr_CH` (Swiss French) and `it_CH` (Swiss Italian). Swiss German is provided in Swiss Standard German orthography rather than dialect transcription, because installed TTS engines generally use standard-language text processing. The app selects the closest bundled regional catalog. Speech output still depends on a compatible system voice being installed. These initial translations should be reviewed by native speakers before production release.
