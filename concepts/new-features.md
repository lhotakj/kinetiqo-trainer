# Kinetiqo Trainer — Structured Training Feature Roadmap & Implementation Specs

This document tracks structured training features for Kinetiqo Trainer compared to **Zwift**, **ROUVY**, and **MyWhoosh**.

> **Status:** Priorities 1–5 below are **implemented** (see `docs/WORKOUT_CONTROL.md` and `docs/USAGE.md` for user-facing behavior). The **Secondary Backlog Ideas** section remains proposed future work.

All UI additions must follow `.agents/skills/kinetiqo-ui-sizing/SKILL.md` (Inter font, `FullscreenAmbientPage` 3-zone layout, `tvnavigation.cpp` focus ring `#65d8ff`, `StrongFocus`, spatial D-pad navigation, no `:focus` CSS borders) and `.agents/skills/documentation-maintenance/SKILL.md`.

---

## Codebase Baseline (Verified Entry Points)

- **Data models:** `src/workout.h` (`WorkoutInterval`, `Workout`, `ActivitySample`, `ActivityLap`, `RecordedActivity`)
- **Workout engine:** `src/workoutengine.h`, `src/workoutengine.cpp` (`WorkoutEngine`, `WorkoutSnapshot`, `WorkoutTelemetry`, `skipForward()`, `skipToEnd()`)
- **Importers & persistence:** `src/zwoimporter.cpp`, `src/fitimporter.cpp`, `src/fitexporter.cpp`, `src/workoutrepository.h`, `src/workoutrepository.cpp`
- **Trainer & sensors:** `src/sensormanager.h`, `src/sensormanager.cpp`, `src/ftmscontrol.h`, `src/antplusprotocol.h`, `src/antplusprotocol.cpp`
- **UI & navigation:** `src/mainwindow.cpp` (Activity HUD, Workout Detail, Home/Libraries, Activity Result), `src/tvnavigation.cpp`, `resources.qrc`
- **Coaching & audio:** `src/voicecoach.cpp`, `src/speechservice.cpp`, `src/workoutcoaching.h`

---

## Priority 1: In-Ride Controls — Intensity Bias (`±%`), Skip Interval, and ERG On/Off + Resistance Fallback

### Goal
Give riders immediate mid-workout control without stopping or editing the plan: scale target intensity (`50%–150%`), skip the current interval, and toggle ERG mode off/on (falling back to fixed resistance/grade for sprints or cadence-drop recovery).

### 1.1 Engine & Data Model Changes (`src/workoutengine.h`, `src/workoutengine.cpp`)
Add runtime state to `WorkoutEngine`:
- `int m_intensityBiasPercent = 100;` (clamped `[50, 150]`, step `5%` or `1%` fine step)
- `bool m_ergEnabled = true;`
- `int m_manualResistancePercent = 30;` (clamped `[0, 100]`, step `5%` when ERG is off)
- Extend `WorkoutSnapshot`:
  - `int intensityBiasPercent = 100;`
  - `bool ergEnabled = true;`
  - `int manualResistancePercent = 30;`
  - `bool intervalIsFreeRide = false;` (see Priority 4)

Add public slots/methods on `WorkoutEngine`:
- `void setIntensityBiasPercent(int percent);` — clamps `[50, 150]`, recomputes `targetPowerWatts` immediately (`qRound(baseTargetWatts * m_intensityBiasPercent / 100.0)`), and calls `publish()`.
- `void adjustIntensityBias(int deltaPercent);`
- `void setErgEnabled(bool enabled);` — toggles ERG mode and calls `publish()`.
- `void adjustManualResistance(int deltaPercent);`
- `bool skipCurrentInterval();` — if `m_state == Running || m_state == Paused` and `m_intervalIndex + 1 < m_workout.intervals.size()`, advances `m_elapsedBeforeStart` / `m_intervalIndex` cleanly to the start of `m_intervalIndex + 1`, resets `m_intervalElapsedMs = 0`, `m_intervalDistanceMeters = 0.0`, and calls `publish()`. If on the last interval, delegates to `skipToEnd()`.

### 1.2 Trainer Protocol Changes (`src/ftmscontrol.h`, `src/antplusprotocol.h`, `src/sensormanager.cpp`)
- **FTMS (`src/ftmscontrol.h`):**
  - Add `inline QByteArray setTargetResistanceLevelCommand(int percent)`: opcode `0x04` (Set Target Resistance Level), `qint16` in units of `0.1` (e.g., `30%` -> `300`, or map `0..100%` to trainer's supported resistance range if read from `0x2AD6`, defaulting to `0..1000`).
  - Add `inline QByteArray setIndoorBikeSimulationCommand(double gradePercent)` (optional alternative): opcode `0x11` (Set Indoor Bike Simulation Parameters: wind speed `0`, grade `int16` in `0.01%`, crr `40`, cw `51`).
- **ANT+ FE-C (`src/antplusprotocol.h` / `.cpp`):**
  - Add **Data Page 48 (0x30) Basic Resistance**: byte 7 = `resistancePercent * 2` (0.5% units, `0..200`).
- **SensorManager (`src/sensormanager.h` / `.cpp`):**
  - Add `void setTrainerResistanceLevel(int percent);` alongside `setTrainerTargetPower(int watts)`.
  - In `MainWindow` Activity HUD wiring: when `!snapshot.ergEnabled || snapshot.intervalIsFreeRide`, call `m_sensors.setTrainerResistanceLevel(snapshot.manualResistancePercent)` instead of `setTrainerTargetPower(...)`.

### 1.3 Activity HUD & TV Remote UX (`src/mainwindow.cpp`, `src/tvnavigation.cpp`)
- Keep Play / Pause / Stop grouped at bottom-right per `kinetiqo-ui-sizing`.
- Add a compact, TV-navigable **Ride Controls** bar in the Activity bottom-left / lower-right control group (all `Qt::StrongFocus` with `#65d8ff` focus ring):
  - **Bias `-` / `100%` / `+`** buttons (also bound to `Qt::Key_Minus`/`Qt::Key_BracketLeft` and `Qt::Key_Plus`/`Qt::Key_Equal`/`Qt::Key_BracketRight`).
  - **Skip Interval** button (`:/icons/next.png` or `:/icons/forward.png`, bound to `Qt::Key_N` / media next).
  - **ERG / Resistance** toggle button (`ERG ON` green accent vs `RES 30%` amber accent, with `-`/`+` resistance when ERG is off).
- Reset `intensityBiasPercent = 100` and `ergEnabled = true` when loading a new workout.

### 1.4 Acceptance Tests
- Unit test `WorkoutEngine`: `adjustIntensityBias(+10)` scales `targetPowerWatts` by `1.10`; `skipCurrentInterval()` advances `intervalIndex`, updates `elapsedSeconds`, and finishes when on the final interval.
- Unit test `FtmsControl::setTargetResistanceLevelCommand` and ANT+ Page 48 byte encoding.

---

## Priority 2: Built-in Ramp Test, Auto-FTP Detection & Starter Workout Pack

### Goal
Allow new users to establish their FTP and start structured training immediately without hunting for external `.zwo` or `.fit` files.

### 2.1 Bundled Starter Workout Pack (`resources.qrc`, `voice/`/`workouts/`, `src/workoutrepository.cpp`)
- Add a `workouts/starter/` directory containing 6–8 curated `.zwo` files embedded in `resources.qrc` under `:/workouts/`:
  1. `01_ramp_test.zwo` — **FTP Ramp Test** (5 min warmup @ 50% FTP, then +6% FTP every 1 min starting at 46% FTP until exhaustion, followed by 5 min cooldown).
  2. `02_ftp_20min_test.zwo` — **20-Minute FTP Test** (standard Allen/Coggan protocol).
  3. `03_recovery_spin.zwo` — **Active Recovery (30m)** @ 50–55% FTP.
  4. `04_endurance_z2.zwo` — **Zone 2 Aerobic Base (60m)** @ 65–72% FTP.
  5. `05_sweet_spot_2x15.zwo` — **Sweet Spot 2×15m** @ 88–92% FTP.
  6. `06_threshold_3x10.zwo` — **Threshold 3×10m** @ 98–102% FTP.
  7. `07_vo2max_5x3.zwo` — **VO2max 5×3m** @ 112–118% FTP.
- In `WorkoutRepository::initialize()`:
  - Seed starter workouts **once** when `workouts` table is empty (and store a `settings` flag `library/starter_seeded = 1` so users can delete starter workouts without them reappearing on every launch).
  - Add a **"Restore starter workouts"** button or menu action in Setup / Workouts if needed.

### 2.2 Ramp Test Execution & Auto-FTP Detection (`src/workoutengine.cpp`, `src/mainwindow.cpp`)
- **Ramp Test detection:** Tag ramp test workouts (e.g., `Workout::isRampTest` inferred from name/tag or `RampTest` metadata) or detect best 1-minute / 20-minute power on **every** workout.
- **Ramp Test early-stop UX:** During a Ramp Test, stopping the workout when the rider reaches failure should **save the activity** (not discard it) and compute:
  - `best1MinWatts` = highest rolling 60-second mean raw power from `ActivitySample`s.
  - Estimated Ramp FTP = `qRound(best1MinWatts * 0.75)`.
- **General Auto-FTP Detection (all rides):**
  - Compute `best20MinWatts` (highest rolling 1200-second mean power, if ride duration ≥ 20 min) -> `estimatedFtp20 = qRound(best20MinWatts * 0.95)`.
  - If `detectedFtp > m_repository.ftp()` (and for non-ramp tests, if `estimatedFtp20 > currentFtp`):
    - On the **Activity Result** screen, show a prominent translucent banner/card: `"New FTP detected: XXX W (was YYY W) — Update profile FTP?"` with `Update FTP` (`:/icons/ok.png`) and `Keep` buttons (TV-focusable).

### 2.3 Acceptance Tests
- Unit test rolling 60s (`0.75x`) and rolling 1200s (`0.95x`) FTP estimation on synthetic `QList<ActivitySample>`.
- Unit test `WorkoutRepository` starter seeding (runs once, respects `library/starter_seeded`).

---

## Priority 3: Per-Interval Compliance Score & Interval Splits on Activity Result

### Goal
Show riders exactly how well they executed each structured interval (like Zwift’s interval stars and TrainingPeaks/Intervals.icu lap splits) directly on the Activity Result page.

### 3.1 Compliance Calculation (`src/workout.h` or new `src/intervalanalysis.h/.cpp`)
Create a pure, testable helper `IntervalAnalysis::analyze(const Workout &workout, const QList<ActivitySample> &samples, int ftpWatts)`:
For each interval `i` (`0 .. workout.intervals.size() - 1`):
- Collect all `ActivitySample`s with `sample.intervalIndex == i`.
- Compute:
  - `plannedDurationSec` & `actualDurationSec`
  - `targetWattsAvg` (mean of `sample.targetPowerWatts` or interval midpoint)
  - `actualWattsAvg` (mean of `sample.powerWatts` where `hasPower`)
  - `normalizedPowerWatts` (if `actualDurationSec >= 30`, 30s rolling average^4 mean^(1/4))
  - `actualCadenceAvg` & `targetCadenceRpm`
  - `actualHrAvg` & `actualHrMax`
  - `compliancePercent`: fraction of samples (with `targetPowerWatts > 0`) where `actualPower` is within `±10%` (or `±max(10.0, target * 0.08)` W) of `targetPowerWatts`, scaled `0..100%`.
  - `rating`: `Gold` (≥ 85%), `Silver` (65–84%), `Bronze` (< 65%), or `Free` (target = 0 / FreeRide).
- Compute **overall workout compliance %** (duration-weighted average of scored intervals).

### 3.2 Activity Result UI (`src/mainwindow.cpp`)
- On the Activity Result page:
  - Display an **Overall Compliance** pill/card (e.g., `Compliance: 92%` with gold/silver/bronze accent).
  - Add a **Workout Splits / Intervals** scrollable table or card list (reachable by Tab / D-pad per `kinetiqo-ui-sizing`, with `Qt::NoFocus` on non-interactive cells or row focus) showing:
    - Interval Name | Duration | Target W | Actual AVG W | Cadence | Avg HR | Compliance `%` (color-coded green/amber/red).
- Persist or compute on-the-fly from `RecordedActivity::samples` (since `samples` already store `intervalIndex`, `targetPowerWatts`, `powerWatts`, `cadenceRpm`, `heartRateBpm`, no SQLite schema migration is required).

### 3.3 Acceptance Tests
- Unit test `IntervalAnalysis::analyze` with 100% on-target, 50% on-target, zero-watt rest intervals, and missing power telemetry.

---

## Priority 4: `.zwo` `textevent` On-Screen Subtitles & `FreeRide` / Open-Target Blocks

### Goal
Support full Zwift `.zwo` workout expressiveness: author-written coaching prompts (`<textevent>`) shown on-screen at exact offsets, plus `<FreeRide>` / `<MaxEffort>` blocks where ERG disengages.

### 4.1 Data Model & `.zwo` Importer (`src/workout.h`, `src/zwoimporter.cpp`, `src/fitimporter.cpp`)
- Add `WorkoutTextEvent` struct in `src/workout.h`:
  ```cpp
  struct WorkoutTextEvent {
      int offsetSeconds = 0;   // seconds from start of this interval
      int durationSeconds = 8; // display duration (default 8s)
      QString message;
  };
  ```
- Extend `WorkoutInterval` in `src/workout.h`:
  - `bool isFreeRide = false;`
  - `QList<WorkoutTextEvent> textEvents;`
  - Serialize/deserialize `freeRide` and `textEvents` in `WorkoutInterval::toJson()` / `fromJson()` (backward-compatible defaults for existing DB rows).
- Update `ZwoImporter::readFile()` (`src/zwoimporter.cpp`):
  - Parse `<FreeRide Duration="..." Cadence="..." FlatRoad="..."/>` -> `isFreeRide = true`, `startPowerFraction = 0.0`, `endPowerFraction = 0.0`.
  - Parse `<MaxEffort Duration="..."/>` -> `isFreeRide = true`, `name = "Max Effort"`.
  - Parse child `<textevent timeoffset="..." message="..." duration="..."/>` inside any block (`Warmup`, `SteadyState`, `Cooldown`, `Ramp`, `FreeRide`, `IntervalsT` — note: for `IntervalsT`, map `timeoffset` relative to the on/off segment or overall block).

### 4.2 Engine, Trainer & HUD (`src/workoutengine.cpp`, `src/mainwindow.cpp`)
- **`WorkoutSnapshot`:** expose `bool intervalIsFreeRide` and `QString activeTextEvent` (the `WorkoutTextEvent::message` whose `[offsetSeconds, offsetSeconds + durationSeconds)` covers `intervalElapsedSeconds`).
- **Trainer control:** when `snapshot.intervalIsFreeRide` is true, switch trainer to resistance/simulation mode (using Priority 1's `setTrainerResistanceLevel(manualResistancePercent)`), show `FREE RIDE` instead of `TARGET W`, and suppress power-deviation red/amber coaching alerts.
- **HUD display:** render `activeTextEvent` in a clean, high-contrast translucent banner above the `ActivityChartWidget` (using Inter font, auto-hiding when empty), and optionally pass it to `VoiceCoach` if TTS is enabled and not colliding with countdowns.

### 4.3 Acceptance Tests
- Unit test `ZwoImporter::readFile` on `.zwo` XML with `<FreeRide>`, `<MaxEffort>`, and `<textevent timeoffset="10" message="Spin fast!"/>` + JSON round-trip via `WorkoutInterval::toJson`/`fromJson`.

---

## Priority 5: PowerMatch (Dedicated Power Meter + Smart Trainer ERG Loop)

### Goal
Eliminate drivetrain loss and trainer power-curve drift by using a connected crank/pedal power meter as the source of truth while dynamically trimming the smart trainer’s ERG target.

### 5.1 Setup & Architecture (`src/sensormanager.h`, `src/sensormanager.cpp`, `src/mainwindow.cpp`)
- **Settings:** Add `workout/powermatch_enabled` (`0`/`1`, default `0`) in `WorkoutRepository` and a toggle in **Setup** (or **Device setup**) when both a `power` sensor and a `trainer` sensor are configured.
- **Separate telemetry vs. trainer control:**
  - In `SensorManager`: track `m_latestTrainerPowerWatts` (from FTMS Indoor Bike Data / ANT+ FE-C) separately from `m_latestPowerMeterWatts` (from dedicated `power` role sensor).
  - Keep `WorkoutTelemetry::powerWatts` sourced from the dedicated `power` meter when connected (already prioritized in `SensorManager`).

### 5.2 Closed-Loop Controller (`src/powermatch.h/.cpp` or inside `SensorManager`)
Create a bounded PI/offset controller updated at 1 Hz (matching the trainer command rate):
- Input: `targetWatts` (from `WorkoutEngine`), `powerMeterWatts` (3s smoothed to reject single-pedal spikes), `trainerPowerWatts` (optional sanity check), `cadenceRpm`.
- Deadband: if `|powerMeterWatts - targetWatts| <= 3.0`, do not adjust offset.
- Offset update:
  - `error = targetWatts - powerMeterWatts`
  - `m_offsetWatts = clamp(m_offsetWatts + clamp(error * 0.35, -15.0, +15.0), -80.0, +80.0)`
  - `trainerCommandWatts = clamp(qRound(targetWatts + m_offsetWatts), 0, 2000)`
- Safety guards:
  - Freeze offset updates during the first `5` seconds after an interval target step change (`|targetWatts - prevTargetWatts| > 10`) so trainer ramp latency does not cause overshoot.
  - Freeze offset updates when `cadenceRpm < 30` or `powerMeterWatts <= 0`.
  - Reset `m_offsetWatts = 0` when stopping/loading a workout or disconnecting the power meter.
- **HUD indicator:** Show a subtle `PM (+12W)` or `PowerMatch` indicator on the Activity Power card when active.

### 5.3 Acceptance Tests
- Unit test `PowerMatchController` with simulated +15 W drivetrain loss (converges within ±3 W over 10–15 ticks), step-change freeze window, zero-cadence freeze, and `±80 W` clamping.

---

## Secondary Backlog Ideas (Lower Priority)

These complement the 5 priorities above once the core in-ride and analytical loop is complete:

1. **ERG Cadence-Drop ("Spiral of Death") Auto-Recovery:**
   - Detect `cadenceRpm < 45` for ≥ 4 s while `ergEnabled && targetWatts > 100`. Temporarily drop trainer target to `50%` (or resistance mode), show `"Spin up to resume ERG"`, and ramp smoothly back to `100%` over 5 s once `cadenceRpm >= 60`.
2. **In-App Workout Builder:**
   - Fullscreen editor (`FullscreenAmbientPage`) allowing TV/desktop users to add/reorder `Warmup`, `Steady`, `Ramp`, `Intervals`, and `FreeRide` blocks, preview IF/TSS/Duration live, and save directly to `WorkoutRepository`.
3. **Time-in-Zone & $W'$bal (Anaerobic Battery) Live Telemetry:**
   - Compute 7-zone Coggan time-in-zone distribution in real time and post-ride; optionally compute Skiba $W'$bal if user sets Critical Power / $W'$ in User Profile.
4. **External Training Calendar Sync (Intervals.icu / TrainingPeaks):**
   - Pull "Today’s Planned Workout" (`.zwo`/`.fit`) into a **Today’s Workout** card on Home, matching the existing Garmin Connect / Strava integration pattern in `src/garminsyncservice.*` and `src/stravasyncservice.*`.
