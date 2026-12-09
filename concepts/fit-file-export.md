# Kinetiqo Trainer — FIT Training Plans & Activity Export

> **Document type:** Reference & concept proposal  
 > **Status:** FIT workout import and FIT activity recording/export are implemented; provider upload reuses the same FIT encoder.  
> **Primary objective:** Document the implemented FIT workout import and FIT activity recording/export pipeline, including reuse of the FIT encoder by Garmin and Strava uploads.

---

## Implementation update — 2026-12-07

The original proposal below is retained as design history. Its sections
describing `WorkoutRecorder`, `FitWriter`, activity persistence and
"Save .FIT As…" as future work are superseded by the implementation status
here.

- **FIT workout import:** `FitImporter::readFile()` parses supported FIT
  Workout files into the shared workout model, including supported duration,
  repeat, power and cadence targets.
- **ZWO import:** `ZwoImporter::readFile()` parses supported ZWO steps and
  cadence targets/ranges.
- **Activity recording:** the workout execution flow captures timestamped
  power, cadence, heart-rate and other available telemetry into
  `RecordedActivity`, including interval/lap and summary metrics.
- **FIT activity encoding:** `FitExporter::encodeActivity()` produces the
  in-memory FIT payload; `FitExporter::writeFile()` saves it to disk.
- **Provider reuse:** Garmin and Strava upload services use the shared FIT
  encoder rather than maintaining separate provider-specific activity
  serializers.
- **Persistence/UI:** completed activities are stored in SQLite and exposed
  through the Activities list and activity result view, with FIT export and
  independent provider upload actions.

Automated tests cover selected FIT import/export and cadence behavior, but an
independent FIT SDK/profile validation and live acceptance on Garmin/Strava
remain valuable additional checks. Do not equate a syntactically valid local
FIT file or a passing mock upload test with provider acceptance.

## 1. Overview

Kinetiqo Trainer imports structured `.fit` and `.zwo` training plans, runs timed intervals in `WorkoutEngine`, and reads live telemetry from Bluetooth Low Energy (FTMS, CSC, HRS) and ANT+ (HR, Power, FE-C) sensors via `SensorManager`.

A **FIT** (*Flexible and Interoperable Data Transfer*) file is a compact, endian-safe binary format defined by Garmin/ANT+. Depending on its `file_id.type`, a `.fit` file represents either a **Workout** (`type = 5`, an executable training plan) or an **Activity** (`type = 4`, a recorded ride log).

### 1.1 FIT Workout (Training Plan) Import — Implemented
`FitImporter` (`src/fitimporter.h`, `src/fitimporter.cpp`) reads `.fit` Workout files uploaded from the main screen:
- Validates the 12/14-byte `.FIT` header and verifies `file_id.type == 5` (`workout`).
- Reads `workout` (`globalMesgNum = 26`) for `wkt_name` and `workout_step` (`globalMesgNum = 27`) ordered by `message_index`.
- Decodes `time` / `repetition_time` durations (milliseconds → seconds), `repeat_until_steps_cmplt` (`duration_type = 6`) repeat blocks, power targets (`0..1000` = `% FTP`, `> 1000` = `watts + 1000` converted using the user's FTP, or zone `1..7`), and cadence targets across primary and secondary target fields.
- Saves the parsed `Workout` into the SQLite library so it appears immediately at the top of the workout list.

---

## 2. How FIT File Generation Works

A valid `.fit` Activity file consists of three sequential sections:

1. **14-byte File Header**
   - Header size (`14`), FIT protocol version (e.g. `0x20`), FIT profile version, 4-byte little-endian `data_size` (payload byte count), ASCII signature `".FIT"`, and a 2-byte header CRC-16.
2. **Interleaved Definition & Data Messages**
   - Every record type is declared once with a **Definition Message** (global message number + field list + base types) and followed by one or more compact **Data Messages**.
   - Key messages for an indoor cycling activity:
     - `file_id` (mesg 0): `type = activity (4)`, `manufacturer`, `product`, `time_created`.
     - `file_creator` (mesg 49): application software version.
     - `event` (mesg 21): `timer` `start`, `stop` (when paused), and `stop_all` (when ended).
     - `record` (mesg 20): 1 Hz time-series samples using FIT epoch timestamps (seconds since `1989-12-31T00:00:00Z`), `power` (watts), `cadence` (rpm), `heart_rate` (bpm), and optional `target_power` / developer fields.
     - `lap` (mesg 19): one lap summary emitted per completed workout interval (start time, elapsed/timer duration, avg/max power, avg/max heart rate, avg/max cadence).
     - `session` (mesg 18): whole-workout summary (`sport = cycling`, `sub_sport = indoor_cycling`, total elapsed/timer time, total work in kJ, avg/max power, Normalized Power, TSS, IF, avg/max HR).
     - `activity` (mesg 34): top-level container linking the session count and local timestamp.
3. **2-byte Trailing CRC-16**
   - FIT uses a nibble-wise CRC-16 (`0xCC01` polynomial table) computed across the header and all message bytes so receiving platforms can verify file integrity.

---

## 3. Original integration proposal (historical; implementation status above supersedes this section)

### 3.1 Session Recorder (`WorkoutRecorder`)
- Attaches to `WorkoutEngine::updated` and `WorkoutEngine::finished`.
- Samples the latest `WorkoutSnapshot` once per second while `WorkoutSnapshot::State::Running`.
- Emits timer `stop` / `start` events when the user pauses/resumes so paused gaps do not skew averages.
- Tracks interval transitions (`intervalIndex`) to produce accurate `lap` boundaries matching the structured `.zwo` plan.

### 3.2 Binary FIT Encoder (`FitWriter`)
- Pure C++20 / Qt `QByteArray` encoder with zero external binary dependencies (keeps Windows ZIP and Linux AppImage packaging self-contained).
- Handles FIT epoch conversion (`unixSeconds - 631065600`), little-endian field serialization, invalid-value sentinels (`0xFF` / `0xFFFF` when a sensor is disconnected), and FIT CRC-16 calculation.

### 3.3 Storage & User Workflow
1. When a workout finishes (or is stopped after a minimum active duration, e.g. 60 s), Kinetiqo Trainer writes `<timestamp>_<workout-name>.fit` to `<AppDataLocation>/activities/`.
2. The execution summary (or library history view) offers **Save .FIT As…** so the rider can export the file anywhere or upload it to Garmin Connect, Strava, or Intervals.icu.
3. Future extensions can add optional FIT `workout` file generation (exporting `.zwo` plans as `.fit` workouts for Garmin Edge/Forerunner devices) using the same `FitWriter` core.


## HRV and respiratory telemetry

BLE Heart Rate Measurement RR intervals and ANT+ Heart Rate Monitor RR intervals are retained on their corresponding activity samples and emitted as FIT `hrv` global message 78 (time array, seconds with scale 1000). For ANT+, data page 4 is preferred; consecutive heartbeat events on page 0 provide a fallback. Event-time rollover and beat-count continuity are validated. This data is included only when a compatible sensor actually transmits RR-capable data; heart-rate BPM alone is insufficient to derive HRV. Respiratory rate is not supplied by the standard BLE Heart Rate Measurement characteristic. Support requires an explicit sensor characteristic/vendor protocol and is intentionally not fabricated or inferred.
