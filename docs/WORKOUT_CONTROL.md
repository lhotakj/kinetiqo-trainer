# Workout control and live coaching

## Smart-trainer ERG control

When a workout is running, Kinetiqo Trainer sends the current FTP-derived target
power to connected Bluetooth smart trainers that expose the Bluetooth Fitness
Machine Service (FTMS) Fitness Machine Control Point (UUID 0x2AD9). The trainer
must support Control Point writes and indications and must grant the application
control.

The control sequence is:

1. Subscribe to Indoor Bike Data and Control Point indications.
2. Send FTMS Request Control (0x00).
3. Wait for a successful Control Point indication.
4. Send Set Target Power (0x05) with target watts as a signed 16-bit
   little-endian value, or Set Target Resistance Level (0x04) in 0.1% units
   when ERG mode is toggled off or during a `FreeRide` / `MaxEffort` interval.
5. Send the latest ramp/interval target at most once per second to avoid
   flooding the trainer. Stop sends FTMS Stop (0x08 0x01).

A trainer that does not expose a writable Control Point, or rejects the control
request, remains telemetry-only. The app does not force control or silently
pretend ERG is active.

ANT+ FE-C trainers receive acknowledged Data Page 49 (Target Power, 0.25 W
units) in ERG mode, or Data Page 48 (Basic Resistance, 0.5% units) in manual
resistance / `FreeRide` mode. Commands are sent to paired Fitness Equipment
channels, rate-limited to one per second, and zero watts is sent on pause/stop.
ANT+ sensors using other profiles remain telemetry-only.

## In-ride controls and PowerMatch

During an active or paused workout, riders can adjust execution from the
bottom-left **Ride Controls** bar or via keyboard/remote shortcuts:

- **Intensity Bias (`-5%` / `100%` / `+5%`):** Scales target power between
  `50%` and `150%` (shortcuts `-`/`[` and `+`/`=`/`]`). Clicking `100%` resets
  the bias. Resets to `100%` when loading a new workout.
- **ERG / Resistance toggle:** Switches between `ERG ON` and manual resistance
  (`RES 30%`, adjustable `0%–100%` in `5%` steps via `R-` / `R+`).
- **Skip Interval (`Skip >>`):** Advances directly to the next interval
  (shortcut `N` or Media Next), or finishes the workout on the final interval.
- **PowerMatch:** Optional closed-loop controller (`workout/powermatch_enabled`
  in Setup) active when both a dedicated `power` meter and a `trainer` are
  connected. Uses 3-second smoothed power-meter telemetry to trim the trainer's
  ERG target at 1 Hz (within `±80 W`, `±3 W` deadband, 5-second freeze on
  target steps `>10 W`, and freeze when cadence `< 30 rpm` or power `<= 0 W`).

## Cadence targets

Workout intervals store a target cadence and optional minimum/maximum RPM.

- ZWO import reads Cadence and optional CadenceLow / CadenceHigh attributes
  on supported workout steps.
- FIT workout import reads cadence target type and custom low/high targets,
  including secondary targets.
- A single cadence target is stored without synthetic min/max bounds and is
  coached with a default tolerance of ±5 RPM.
- Only an explicit FIT/ZWO lower-and-upper range is used as-is.

When cadence is below the target range, the HUD shows an upward red cue to spin
faster. Above the range, it shows a downward red cue to reduce cadence.

## Power coaching

While a workout interval is running and power telemetry is available:

- Below 90% or above 110% of target watts, the HUD marks power red and shows a directional cue.
- The 90–95% and 105–110% bands are amber; the central 95–105% band is green.
- Coaching uses raw live power telemetry; the chart smoothing interval does not affect the power readout, coaching cues, activity statistics or FIT export.
- No power cue is shown for zero-watt/rest targets or when power telemetry is
  unavailable.

## Audio coaching

The Audio coach switch in Setup enables or disables audio
alerts. It is enabled by default and the preference is saved locally. Alerts
require a deviation to persist for three seconds and are rate-limited to one
sound every eight seconds. This avoids repeated sounds during short telemetry
fluctuations.

Voice coaching is a separate opt-in Setup switch gated by Audio coach. It
speaks the opening countdown, a randomly chosen start word and the first
segment's duration and initial target (or just the target for a distance
segment). Later segment starts announce the new initial target.

Timed segments receive a warning at the 10-second crossing, including a
finish message on the last segment, and a 3-2-1 countdown at their end.
Warnings classify the next target as recovery when below the current target,
tough when at least 90% of FTP, harder when at least 10 W higher, and otherwise
steady. Distance-based segment end times are estimates, so they have no
spoken end warning or countdown. Late crossings below six seconds, segments
starting at 10 seconds or less, and missed crossings during pause are skipped.
Short, late or unavailable-engine messages can expire before they are spoken.

At each whole hour of riding, the coach announces a milestone; it defers the
message near a timed segment's end and can interrupt and replay a milestone
for an end warning or countdown. Power readings at least 10 W below or above a
positive target trigger a spoken correction, at most once per 30 seconds,
using raw telemetry. Corrections are suppressed near segment ends and are not
queued when speech is busy. Countdown speech may interrupt lower-priority
speech; other messages wait only while relevant. Pause, stop, exit, workout
replacement and backgrounding cancel current and pending speech. Existing
tones remain independent, and speech never controls the workout or trainer.

Developers can edit the embedded English (US) catalog [`voice/coaching_en_US.yaml`](../voice/coaching_en_US.yaml)
and rebuild. Regional and other language catalogs use the same format: top-level keys and lists of double-quoted strings, with
`{seconds}`, `{watts}`, `{duration}` and `{hours}` placeholders. The app
validates required lists and placeholders; this is a deliberately restricted
YAML subset, not a general-purpose YAML parser. There is no runtime override.
Phrase variants are selected randomly.
See the [voice coach guide](VOICE_COACH.md) for the complete event, priority,
platform and build details.

## Test coverage and hardware acceptance

Automated tests cover FTMS command byte encoding (`0x04` resistance, `0x05`
target power, `0x11` simulation), ANT+ FE-C page 48/49 encoding,
successful/rejected FTMS control responses, `WorkoutEngine` intensity bias,
ERG/resistance toggling, interval skipping, `ZwoImporter` `FreeRide`/`MaxEffort`
and `textevent` parsing, `PowerMatchController` convergence and safety guards,
`IntervalAnalysis` compliance scoring, `FtpDetection` rolling 60s/1200s
estimation, starter workout seeding, and power/cadence coaching boundaries. CI
compiles and runs the test suite on supported build platforms.

A real smart-trainer acceptance test is still required to confirm that the
specific trainer grants FTMS control and responds correctly to target-power
commands. No physical trainer is required for the automated tests.

## Workout end and debug skip

When the engine passes the last interval it emits `finished()`: the activity
is saved, the FINISH banner is shown for 3 seconds, then the engine is stopped
and the Activity result page opens. The recording is marked as saved, so a
Stop or Back request during the FINISH phase does not insert it again. The debug console command `/finish`
calls `WorkoutEngine::skipToEnd()`, which sets the elapsed time to the planned
duration, publishes one running snapshot so the recorder fills the skipped
seconds (with the current telemetry and no interval target), and then finishes
through the same `finished()` path.

## Data smoothing and advanced heart-rate telemetry

The Settings page exposes a 2, 3, 4 or 5 second moving-average interval (default 3 seconds). Smoothing is applied to a chart-only copy of power samples and never mutates recorded activity telemetry. BLE Heart Rate Measurement RR intervals and ANT+ Heart Rate Monitor RR intervals (page 4, with page 0 consecutive-event fallback) received while the workout is running are queued in arrival order, persisted once with the next activity sample, and exported as FIT HRV global message 78. Pending intervals are attached to the latest sample on pause or finish, including when a sensor disconnects. If paused before the first sample, they remain queued until a sample is recorded; a session finished without samples is not saved. Intervals received while paused or outside a session are excluded. A sensor that reports BPM only cannot provide HRV. Respiratory rate is not present in the standard BLE Heart Rate Measurement characteristic; it requires a separately supported sensor characteristic or vendor protocol and is not synthesized.


## FIT workout duration types

FIT workout-step time durations and distance durations are supported. Distance
steps are stored in metres, serialized with the workout, and advance only as
live speed telemetry accumulates the requested distance. The importer expands
FIT repeat-until-steps-complete blocks into the repeated executable steps,
preserving their order, target power and cadence constraints. Library duration
and chart layout use a 25 km/h estimate for distance steps; this estimate does
not control execution. Distance-based execution requires a speed value from
the connected trainer or speed sensor. Without speed telemetry, a distance step
will remain active rather than silently ending early.

Automated FIT importer regression coverage includes the Deek's Quarters
structure (15-minute warm-up, eight repetitions of 400 m effort / 200 m float,
and 12-minute cool-down), plus a workout-engine test proving that measured
speed advances a distance step.
