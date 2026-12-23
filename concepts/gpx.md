# GPX Route Riding — Product Concept & Implementation Plan

**Repository:** `lhotakj/kinetiqo-trainer`  
**Target branch:** `gpx` (created from `main`)  
**Document:** `concepts/gpx.md`  
**Status:** Architecture and implementation proposal; no runtime feature code is included in this commit.  
**Assessment baseline:** Repository `main` inspected on 22 December 2026.

---

## 1. Executive decision

Yes. GPX-based route riding is achievable in Kinetiqo without replacing the existing workout engine or inventing a second trainer-control stack. The current codebase already has several of the hard foundations:

- A Qt/C++20 application with a local SQLite repository.
- A workout execution engine with timed and distance-based progression.
- A live telemetry stream and 1 Hz activity recording.
- A fullscreen ride HUD with an interval list on the left and a chart on the right.
- Bluetooth FTMS trainer control and ANT+ FE-C ERG/resistance control.
- An FTMS Indoor Bike Simulation command encoder already present in `src/ftmscontrol.h`, although it is not wired into the live route-control path.
- A modular sensor manager that currently exposes ERG target power and manual resistance, not a route-grade/slope command.

The recommended feature is a first-class **Route Ride** mode. A user imports a GPX track, inspects and configures it, then rides the route as a distance-driven virtual course. Kinetiqo continuously calculates the route's current grade, simulates climbing and descending resistance, displays a colored elevation profile, identifies upcoming climbs and automatically advances the rider through terrain segments.

Crucially, route riding should be a sibling of structured workouts, not a special kind of workout interval. A route is geographic/elevation data, not a sequence of power targets. It must not be forced into `WorkoutInterval` or converted into artificial intervals merely to reuse the current engine.

### Proposed product promise

> Ride any route you have recorded or planned. Kinetiqo turns its elevation profile into a responsive indoor ride, tells you what terrain is ahead, and lets you choose whether the ride is a faithful simulation, a structured workout on real terrain, or an adaptive challenge.

This starts with a ROUVY-like route profile and trainer simulation, but can evolve into a distinctive route intelligence and training product.

---

## 2. Current codebase assessment

This is a targeted source review of the relevant current `main` files, not a full repository audit or a runtime test.

### 2.1 Existing building blocks

| Existing component | What it provides | GPX implication |
|---|---|---|
| `src/workout.h` | `Workout`, `WorkoutInterval`, `ActivitySample`, `RecordedActivity` | Keep these workout/activity models; add dedicated route models. |
| `src/workoutengine.h/.cpp` | Timer-driven state machine; timed and distance interval progress; snapshots | Useful design reference, but route progress should be distance-based and separate from interval index. |
| `src/sensormanager.h/.cpp` | BLE/ANT+ discovery, telemetry, trainer target-power and resistance commands | Extend with explicit slope simulation and capability/status reporting. |
| `src/ftmscontrol.h` | Encodes FTMS Request Control, target power, resistance and Indoor Bike Simulation (opcode `0x11`) | Reuse the existing encoder; add tests and route it through SensorManager. |
| `antplus-bridge/src/main.rs` | ANT+ FE-C target-power Data Page 49; JSON command loop | Add FE-C simulation/resistance support only after checking library/page semantics and trainer interoperability. |
| `ActivitySessionWidget` in `src/mainwindow.cpp` | Live HUD, left interval list, right chart, metric cards and ride controls | Reuse the screen composition concept; make its main visualization polymorphic: workout plan or route profile. |
| `MainWindow::startWorkoutById` | Loads a workout into `WorkoutEngine`, initializes recorder/session and opens the ride page | Add a separate `startRouteRide(routeId, options)` flow. |
| `WorkoutRepository` | SQLite schema initialization, settings, workout/activity persistence | Add route tables and repository methods with additive migrations. |
| `README.md` | Roadmap already mentions GPX route import and simulation | Replace roadmap-only status with user-facing support once implemented. |

### 2.2 Important implementation findings

**The route simulation command already has a protocol encoder.** `FtmsControl::setIndoorBikeSimulationCommand(double gradePercent)` creates FTMS opcode `0x11`, using grade in 0.01% units and clamping its encoded range. That is a useful starting point, but it does not prove that every trainer supports simulation control or that the current `SensorManager` sends this opcode. The current sensor manager's public control surface is `setTrainerTargetPower(int)` and `setTrainerResistanceLevel(int)`; its BLE write path currently chooses FTMS target-power or target-resistance commands. The route feature must extend that control surface deliberately.

**ANT+ FE-C currently sends target power.** The Rust bridge builds Data Page 49 for target power and accepts a `setTargetPower` JSON command. Its current command loop does not expose a slope simulation command. Do not silently pretend that ANT+ slope simulation works because FTMS has an encoder. Either implement the applicable FE-C simulation/resistance page correctly and validate it on hardware, or provide a documented fallback (resistance mode / power-based terrain simulation) for ANT+.

**The live ride screen is already well structured for the requested design.** Its central body is split into a left card headed “Intervals” and a right card containing the current target, countdown, progress bar and chart. In Route Ride mode, the left panel should become “Route segments” / “Upcoming terrain”; the right panel should show the larger route profile, current rider marker and grade. Avoid putting a second competing elevation graph into the screen.

**The workout engine should not become a universal route engine by adding special-case flags.** Route progress, route segment detection, grade smoothing, virtual speed and route distance have distinct semantics. Keep those in a dedicated `RouteRideEngine` and share only generic session/telemetry components where justified.

### 2.3 Architecture constraints to preserve

- Keep Kinetiqo local-first: imported route files and route metadata remain on-device.
- Retain the canonical activity model and FIT export path. A route ride should result in an activity just like a workout ride.
- Do not let the UI write BLE/ANT+ packets. Trainer control stays behind `SensorManager`.
- Do not make external map/tile/video services mandatory for a GPX profile ride.
- Keep Android phone, Android TV, Windows and Linux builds on the same core route model.
- Treat GPX as untrusted input. Bound file size, XML complexity, point count and numeric ranges.
- A missing or unreliable trainer-control capability must produce an explicit user-visible fallback, not an apparently active but ineffective simulation.

---

## 3. Product experience

### 3.1 Route library

Add a distinct **Routes** library alongside Workouts and Activities. Each route card/list row should include:

- Route name and optional user description.
- Total distance.
- Total ascent and descent.
- Start and end elevation.
- Minimum and maximum elevation.
- Maximum sustained gradient and steepest short gradient (clearly labelled by window).
- Number of detected climbs.
- Estimated ride duration using a selected average speed or rider model.
- A compact colored elevation-profile thumbnail.
- Imported date and original filename.
- Optional route tags, e.g. “Alps”, “Local”, “Event preparation”, “Recovery”.

Actions: Preview, Ride, Rename, Duplicate, Export GPX, Delete. A re-import of the same GPX should offer to replace, keep both or cancel; never silently overwrite.

### 3.2 GPX import wizard

Import should support `.gpx` initially. Present a full-screen/desktop-friendly flow:

1. **Select file** — file picker, plus drag-and-drop on desktop.
2. **Parse and validate** — show progress for large tracks; reject malformed or unreasonable content with an actionable error.
3. **Choose track** — GPX may contain multiple tracks, segments or routes. Let the user choose the intended track/segment rather than concatenating discontinuous segments blindly.
4. **Preview** — colored elevation profile, distance, ascent/descent, elevation range and detected climbs.
5. **Options** — route name, profile correction, smoothing, direction, trainer simulation mode and start behavior.
6. **Save route** — store a normalized route in the local database.

A GPX file can contain coordinates but no elevation. In that case:
- Do not invent elevation.
- Offer an optional external elevation enrichment in a later feature (explicit consent and network dependency).
- For this release, reject a profile-only simulation with a helpful message or allow a “distance-only free ride” route without grade simulation.

### 3.3 Ride setup

Before starting, show a route briefing:

- Route profile and route color legend.
- Distance, ascent/descent and climb count.
- Estimated duration.
- Start-at-beginning or resume (resume only if there is a saved session state).
- Direction (forward or reverse, if route is reversible).
- Simulation preset.
- Slope scaling (e.g. 50–150%, default 100%).
- Maximum simulated gradient and descent.
- Road surface / rolling resistance preset (later, optional).
- “Use terrain as the resistance source” vs “structured workout controls power”.

Make the distinction between **slope simulation** and **power-controlled workout** explicit. They are different rider experiences.

---

## 4. Elevation profile and terrain colors

### 4.1 Requested visual language

Use the screenshot supplied with the request as the visual reference: a low-profile, horizontally stretched elevation trace with a current-position marker on the left-to-right axis and a translucent terrain band. Use these categories:

| Color | Suggested classification | UI meaning |
|---|---:|---|
| Green | Grade < 1.0% and > -1.0% | Flat / rolling-neutral |
| Green → amber | 1.0% to < 3.0% | Gentle climb |
| Amber / orange | 3.0% to < 6.0% | Moderate climb |
| Dark orange | 6.0% to < 9.0% | Hard climb |
| Red | ≥ 9.0% | Very steep climb |

Descents should not be misrepresented as flat. Use a distinct cool-blue/cyan treatment for negative grades, or a separate downward arrow / descent label while retaining a severity scale. The exact palette and thresholds should be configurable, but a stable default legend should be visible in route preview and ride HUD.

The requested green-to-orange-to-red sequence is an intuitive climb-intensity scale. It should represent the *terrain gradient*, not the rider's current power, heart rate or training zone.

### 4.2 Classification must be based on smoothed grade, not raw GPS samples

Raw point-to-point elevation differences are noisy. Do not color every raw GPX point based on its immediate delta. The pipeline should be:

1. Parse raw track points.
2. Compute cumulative horizontal distance using geodesic distance (Haversine is sufficient for the first implementation).
3. Normalize missing, duplicate and invalid points.
4. Smooth elevation with a configurable distance-domain filter.
5. Estimate grade over a meaningful horizontal window.
6. Detect sustained climbs and descents with hysteresis.
7. Render the colored profile segments.

Recommended grade window:
- Default 50 m for route profile coloration.
- Optional 25 m (more detailed, noisier) and 100 m (smoother, better for low-quality GPX).
- At the start/end, use an asymmetric window with a minimum valid baseline.
- Ignore grade calculation when horizontal distance is too short or elevation validity is insufficient.

For point (i), with points (a) and (b) separated by a route-distance window:

`gradePercent = 100 * (elevation[b] - elevation[a]) / (distance[b] - distance[a])`

Distance must be measured along the track, in metres. Clamp or mark implausible spikes as suspect rather than allowing a one-point elevation glitch to create a red wall.

### 4.3 Smoothing and outlier handling

Recommended defaults:
- Deduplicate consecutive points closer than 2–3 m unless they contain a useful elevation change.
- Reject invalid coordinates and non-finite elevations.
- Flag impossible elevation jumps (configurable; initial heuristic: > 15 m over < 10 m horizontal distance) for robust filtering. Do not blindly discard legitimate cliffs or vertical data without an option.
- Apply a median filter over a distance window (e.g. 15–25 m), then a light moving average / low-pass filter (e.g. 30–50 m).
- Keep raw elevation alongside filtered elevation so the user can choose “Original” vs “Smoothed”.
- Show a warning for poor elevation quality / sparse samples.
- Do not over-smooth a real steep climb or short kicker.

Store the processing parameters and processing version. If the algorithm changes, the route can be reprocessed from raw points.

### 4.4 Climb detection: identify starts, crests and ends

The requested left-side segmented list should not be a list of arbitrary equal-length blocks. It should represent meaningful terrain events.

Use a state machine with hysteresis:

- **Flat/rolling:** grade remains between approximately -1% and +1%.
- **Climb candidate:** smoothed grade exceeds +1.5% for a minimum distance (e.g. 80–150 m), with enough elevation gain to rule out noise.
- **Confirmed climb:** segment begins at the first persistent threshold crossing, then may be merged across short shallow dips.
- **Climb crest:** grade returns below a lower threshold (e.g. +0.5%) for a minimum distance or the grade trend changes to descent.
- **Descent candidate:** grade below -1.5% for a minimum distance.
- **Flat segment:** the gap between meaningful climbs/descents, with minimum segment length to avoid a UI full of tiny fragments.

Use entry/exit thresholds (hysteresis) so a 1.2–1.6% noisy rolling road does not produce dozens of micro-segments. Merge climbs separated by short dips (e.g. < 100–200 m) when the route context suggests one continuous climb.

For each climb, calculate:
- Start/end distance.
- Length.
- Net ascent.
- Average and maximum smoothed gradient.
- Optional VAM-like vertical speed only during the ride.
- Category / color.
- A climb difficulty score (later).

Do not promise an official climb category (HC / Cat 1 / etc.) in v1. A route's climb difficulty is not determined by average grade alone. A later difficulty score can incorporate length, gradient distribution and ascent, and must be labelled as Kinetiqo's estimate.

### 4.5 Segment list and live progress

Left panel during route ride:

- **NEXT:** “Climb · 2.4 km · 6.2% avg” with severity color.
- **CURRENT:** “Rolling climb · 1.1 km remaining”.
- Following segments as compact rows, with distance-to-start and estimated arrival.
- Completed segments muted, current segment highlighted, next segment emphasized.
- A vertical route-progress rail or small marker.
- At most 5–7 upcoming items visible; scroll for more, with TV D-pad support.

The route progress indicator should be position-based, not timer-based. Show:
- Completed distance.
- Remaining distance.
- Percent complete.
- Current route elevation.
- Cumulative ascent completed / remaining.
- Distance to next terrain event.

The profile should display:
- Entire route overview, or a configurable rolling window (e.g. next 10 km).
- A distinct rider marker at current distance.
- A highlighted current terrain segment.
- Upcoming terrain colors.
- Current grade as a large value.
- Optional cursor/hover readout on desktop preview: distance, elevation, grade.

For the requested compact visual, a wide low-height chart is appropriate. Provide a larger preview for route setup and a concise ride-HUD profile. TV readability must be tested at 1080p and across overscan-safe margins.

---

## 5. Route data model

Introduce dedicated route value objects. Suggested design (names are illustrative, to be aligned with repository conventions):

```cpp
struct GpxTrackPoint {
    double latitude = 0.0;
    double longitude = 0.0;
    double rawElevationMeters = 0.0;
    double filteredElevationMeters = 0.0;
    double distanceMeters = 0.0;
    double gradePercent = 0.0;
    qint64 timestampSec = 0;
    bool hasElevation = false;
};

enum class TerrainKind { Flat, GentleClimb, Climb, HardClimb, SteepClimb, Descent };

struct RouteSegment {
    int index = 0;
    TerrainKind kind = TerrainKind::Flat;
    double startDistanceMeters = 0.0;
    double endDistanceMeters = 0.0;
    double startElevationMeters = 0.0;
    double endElevationMeters = 0.0;
    double ascentMeters = 0.0;
    double descentMeters = 0.0;
    double averageGradePercent = 0.0;
    double maxGradePercent = 0.0;
};

struct GpxRoute {
    qint64 id = 0;
    QString name;
    QString sourcePath;
    QString sourceHash;
    QList<GpxTrackPoint> points;
    QList<RouteSegment> segments;
    double distanceMeters = 0.0;
    double ascentMeters = 0.0;
    double descentMeters = 0.0;
    double minElevationMeters = 0.0;
    double maxElevationMeters = 0.0;
    int processingVersion = 1;
};
```

Persist raw source or a normalized immutable source copy so processing can be repeated after algorithm changes. Avoid storing a very large GPX XML string in a single settings key.

### 5.1 Suggested SQLite schema

Prefer two normalized tables initially, with indexes; add a route-session table later:

```sql
CREATE TABLE IF NOT EXISTS routes (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  name TEXT NOT NULL,
  description TEXT NOT NULL DEFAULT '',
  source_filename TEXT NOT NULL DEFAULT '',
  source_sha256 TEXT NOT NULL DEFAULT '',
  original_gpx BLOB,
  distance_meters REAL NOT NULL DEFAULT 0,
  ascent_meters REAL NOT NULL DEFAULT 0,
  descent_meters REAL NOT NULL DEFAULT 0,
  min_elevation_m REAL,
  max_elevation_m REAL,
  point_count INTEGER NOT NULL DEFAULT 0,
  processing_version INTEGER NOT NULL DEFAULT 1,
  imported_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);

CREATE TABLE IF NOT EXISTS route_points (
  route_id INTEGER NOT NULL,
  point_index INTEGER NOT NULL,
  latitude REAL NOT NULL,
  longitude REAL NOT NULL,
  raw_elevation_m REAL,
  filtered_elevation_m REAL,
  distance_m REAL NOT NULL,
  grade_pct REAL,
  timestamp_sec INTEGER,
  PRIMARY KEY(route_id, point_index),
  FOREIGN KEY(route_id) REFERENCES routes(id) ON DELETE CASCADE
);

CREATE TABLE IF NOT EXISTS route_segments (
  route_id INTEGER NOT NULL,
  segment_index INTEGER NOT NULL,
  terrain_kind TEXT NOT NULL,
  start_distance_m REAL NOT NULL,
  end_distance_m REAL NOT NULL,
  start_elevation_m REAL,
  end_elevation_m REAL,
  ascent_m REAL NOT NULL DEFAULT 0,
  descent_m REAL NOT NULL DEFAULT 0,
  average_grade_pct REAL NOT NULL DEFAULT 0,
  max_grade_pct REAL NOT NULL DEFAULT 0,
  PRIMARY KEY(route_id, segment_index),
  FOREIGN KEY(route_id) REFERENCES routes(id) ON DELETE CASCADE
);
```

For v1, a compressed normalized-point blob can be considered for performance, but maintain a schema version and test migration. A row-per-point table is simpler to query, index, debug and evolve. Benchmark representative long routes before deciding to compress.

Use SQL transactions for route + points + segments persistence. On any failure, roll back the entire import. Preserve original GPX bytes, or a canonical normalized source file, to support future reprocessing and GPX export. The source hash detects duplicates but must not be treated as a security validation.

### 5.2 Repository APIs

Add methods to `WorkoutRepository` or extract a dedicated `RouteRepository` if that keeps the already broad repository manageable:

- `QList<GpxRouteSummary> routes(QString *error) const`
- `bool addRoute(const GpxRoute &, qint64 *id, QString *error)`
- `bool routeById(qint64, GpxRoute *, QString *error) const`
- `bool updateRoute(const GpxRoute &, QString *error)`
- `bool deleteRoute(qint64, QString *error)`
- `bool routeExistsByHash(const QString &) const`
- `bool updateRouteProcessing(qint64, const GpxRoute &, QString *error)`

Additive migrations only. Existing database initialization includes table creation and integrity probing; extend it without deleting or recreating a healthy user's database. Add a migration/version table or a persisted schema-version setting so upgrades are explicit and repeatable.

---

## 6. GPX parser and processing pipeline

### 6.1 Parser

Use Qt's `QXmlStreamReader` (already a natural fit for this Qt application; XML is already part of the build). Do not use ad-hoc regular expressions for XML parsing and do not load unbounded XML trees into memory.

Recognize:
- GPX 1.0 and 1.1 namespaces.
- `<trk>`, `<trkseg>`, `<trkpt>`, `<ele>`, `<time>`, `<name>`, `<rte>`, `<rtept>`.
- Multiple tracks and multiple track segments.
- Optional metadata and route names.
- Optional extensions, which can be ignored safely.

Selection rules:
- Prefer selected `trkseg` points; do not connect separate segments across a gap without an explicit user decision.
- Support `rtept` for route-only GPX files.
- If only waypoints are present, clearly explain that they are not a continuous route.
- Treat missing elevation, malformed time and invalid coordinates independently.
- Normalize longitude/latitude ranges and finite values.

Robustness:
- Maximum import file size: configurable, initial default 50 MB.
- Maximum parsed points: initial cap 1,000,000 (test realistic upper bound; lower may be desirable for TV/mobile memory).
- XML depth and text limits.
- Cooperative cancellation.
- Progress updates while parsing and processing.
- Reject NaN / infinity, out-of-range coordinates and zero/negative route distance.
- Avoid integer overflow when converting distances and durations.

### 6.2 Route point normalization

1. Preserve original point order.
2. Validate latitude ([-90,90]) and longitude ([-180,180]).
3. Compute cumulative geodesic distance between consecutive points.
4. Drop exact duplicates and near-duplicates when safe.
5. Preserve segment boundaries.
6. Detect GPS teleport/outlier points; flag them rather than silently drawing a route jump as a normal road.
7. Interpolate sparse elevation only for small gaps and only when both endpoint elevations exist; mark interpolated samples.
8. Keep raw and normalized representations separate.

Distance calculation (Haversine):

`a = sin²(Δφ/2) + cos(φ1) cos(φ2) sin²(Δλ/2)`

`d = 2 R atan2(√a, √(1-a))`, with Earth mean radius approximately 6,371,000 m.

### 6.3 Grade and terrain analysis

Use a distance-indexed window. For each point, find bracketing points approximately 50 m before and after; use the elevation delta divided by along-route distance. At the route ends, use the available one-sided window. If the distance span is too short, keep grade unknown.

Use a median filter before low-pass smoothing. Avoid smoothing across discontinuities between GPX track segments unless the user chooses to join them. Track segmentation is semantically important.

### 6.4 Descent, flat and mixed terrain

Do not classify every non-climb point as flat. Classify descending terrain explicitly. Use signed grade:
- `grade > threshold`: climb severity.
- `grade < -threshold`: descent.
- Otherwise: flat / rolling.

For a route with alternating short gradients, apply minimum segment lengths and hysteresis. An additional “rolling” kind can be useful between flat and sustained climb, but keep the requested color legend simple in v1.

### 6.5 Elevation quality score

A route preview should include a data-confidence hint:
- **Good:** dense elevation samples, few flagged spikes, consistent profile.
- **Fair:** sparse samples or some interpolation/filtering.
- **Poor:** large missing elevation sections, unexplained spikes or mostly flat/zero values.

The score is diagnostic, not a promise of GPS accuracy. It helps users understand why a profile may not match the real road.

---

## 7. Route ride engine

### 7.1 Why a separate engine

`WorkoutEngine` is driven by time or each interval's target distance and exposes interval-based power targets. Route riding is a continuous course with its own progress coordinate, terrain segment and virtual speed. Mixing both concepts would complicate workout semantics, compliance reporting and voice coaching.

Introduce a `RouteRideEngine` with a state model parallel to `WorkoutEngine`:

- Idle
- Running
- Paused
- Finished

Its snapshot should include:
- Elapsed and remaining time estimates.
- Current route distance and remaining distance.
- Progress fraction.
- Current elevation and signed grade.
- Current segment index/kind and segment progress.
- Next segment index and distance-to-start.
- Current simulated grade (after scale and clamps).
- Telemetry freshness and selected speed source.
- Simulation/control mode and status.

It should publish at a moderate UI cadence (e.g. 4 Hz snapshot, terrain command rate limited separately). Do not send trainer commands on every UI redraw.

### 7.2 Progress and speed source

Preferred progress source order:
1. Smart trainer speed (if validated and stable).
2. Wheel speed sensor.
3. Virtual speed calculated from power, rider mass and route grade (only if a deterministic model is implemented and disclosed).
4. Manual distance/time fallback only as a user-selectable free-ride mode.

Do not use GPS speed for an indoor trainer. If speed telemetry is missing or stale, do not advance a route silently at a guessed pace. Pause route progress or explicitly switch to a user-selected estimated-speed mode.

A robust route position should use monotonic distance, not accumulated wall-clock time. Clamp speed spikes and reject stale/negative samples. Handle sensor reconnect without duplicating distance.

### 7.3 Trainer grade control

Each control cycle:
1. Read the current route distance.
2. Interpolate current elevation and grade from neighboring route points.
3. Smooth grade over a small distance/time horizon.
4. Apply route simulation scale.
5. Clamp to user-configured uphill/downhill limits.
6. Send a grade command only when changed enough or after a keepalive interval.
7. Show trainer-control acceptance/rejection and current mode.

Suggested default smoothing: 3–5 seconds or 20–40 m, with a more responsive mode for short climbs. Avoid oscillation from noisy data.

The trainer grade command should respect the device's actual capability:
- FTMS trainer with Indoor Bike Simulation capability: send FTMS `Set Indoor Bike Simulation Parameters` (opcode `0x11`).
- FTMS trainer without simulation support: offer ERG target-power emulation or manual resistance fallback with a clear label.
- ANT+ FE-C: implement and validate the correct grade simulation command/page and capability semantics. Until then, keep it in unsupported/fallback state.
- Trainer disconnected: continue only when the user explicitly selects a no-control / virtual-only ride.

**Important:** FTMS simulation is not identical to setting a percentage resistance level. Its parameters include wind speed, grade, rolling resistance coefficient (Crr) and wind resistance coefficient (Cw). Keep environmental values explicit and configurable in a future physics settings page.

### 7.4 Interaction with existing ERG and PowerMatch

Provide two clear run modes:

**A. Route simulation (default for GPX):**
- Terrain drives trainer resistance through slope simulation.
- ERG target power is disabled.
- PowerMatch must be inactive (do not simultaneously issue power and grade commands).
- User can choose a slope scale, e.g. 0–150%.

**B. Workout on route (future, high-value differentiator):**
- Route remains a visual/voice terrain context.
- Structured workout remains the source of target power.
- Trainer follows ERG/PowerMatch and does not receive slope commands at the same time.
- UI can show “4 min to summit” while the rider completes a threshold interval.

Do not send FTMS grade and ERG/resistance commands concurrently to one trainer. Implement an explicit trainer-control mode owner/state machine in SensorManager (or a small control arbiter) to guarantee only one control strategy is active. Switching modes must send a safe transition command and must not leave the trainer holding an old target.

### 7.5 Simulation scaling and safety

Initial settings:
- Grade scale: 100%.
- Maximum uphill: +15% (configurable, conservative default).
- Maximum downhill: -8% (many trainers do not simulate downhill as free acceleration).
- Wind speed: 0 m/s initially.
- Crr and Cw: use documented defaults matching existing FTMS command encoder unless the user configures them.
- Route grade input is signed. A descent must result in negative grade, not a zero value.

Offer “Realistic”, “Gentle”, and “Hard” presets. Avoid claiming perfect road feel: trainer firmware, gearing, flywheel and protocol support vary substantially.

---

## 8. Activity recording and route results

Route rides should save through the existing activity lifecycle, but route metadata must not be lost.

Add route-specific activity metadata:
- Route ID and route name snapshot.
- Route distance completed.
- Route distance total.
- Route elevation gain/loss completed.
- Start/end route position.
- Simulation mode and grade scale.
- Optional route point/grade series reference.

Do not mutate the existing `workout_id` relationship to mean a route. It currently represents a workout foreign key. Add nullable `route_id` or a dedicated `activity_route_sessions` relation and migrate carefully.

Extend activity samples (or a linked route telemetry table) with:
- Route distance position.
- Route elevation.
- Route grade.
- Simulated grade command.
- Terrain segment index.

Decide whether route profile metadata should be embedded in the FIT activity file using supported FIT fields/developer fields or retained only in Kinetiqo's local activity database. FIT export should remain valid for existing activities when no route is attached.

The results page should include:
- Route profile with actual ride marker.
- Distance completed vs planned.
- Elevation gain vs route expectation.
- Climb-by-climb time and power.
- Grade exposure histogram (time spent flat / gentle / moderate / hard / steep / descent).
- Comparison against previous attempts on the same route.
- Optional route completion badges (personal milestones, not gamified pressure).

---

## 9. UI design and visual direction

### 9.1 Library and preview

Add a Routes card on the home library. Its artwork could show a contour-line mountain silhouette and a luminous elevation profile. It should feel like a peer to Workouts/Activities, not a hidden file-import tool.

The route detail view can use a three-panel hierarchy:
1. **Hero profile:** large colored gradient profile with route summary.
2. **Climb cards:** climb name/number, distance, length, average/max gradient and difficulty.
3. **Route metadata:** name, imported filename, points, data quality and options.

On desktop, support mouse hover with crosshair and tooltip. On TV, use focusable point/segment selection, D-pad left/right and OK to inspect; ensure no hover-only critical information.

### 9.2 Live ride HUD

Rework the existing left “Intervals” panel contextually:
- Workout mode: keep current intervals.
- Route mode: show terrain segments and climb list.

Right visualization:
- Route mode: colored elevation profile, rider marker, current grade, distance to summit / next descent.
- Workout mode: preserve existing workout chart and targets.

Keep existing metric cards and session controls. Add a compact terrain card for current grade and next climb. Do not add too many always-visible metrics; route distance, grade, elevation and ascent are the route-specific essentials.

### 9.3 Accessibility and responsiveness

- Keyboard and Android TV D-pad navigation are mandatory.
- Support 16:9 desktop, small laptops, Android phones and TV overscan-safe layouts.
- Keep colors redundant with labels/patterns/icons; do not rely on color alone.
- Add a high-contrast palette and reduced-motion preference.
- Route profile must remain crisp on 1080p TV and not become a 2-pixel unreadable sparkline.
- Avoid costly effects on Android TV/ARMv7; profile rendering should be lightweight QPainter geometry.

---

## 10. Differentiators to beat the “copy ROUVY” trap

The best opportunity is not just letting a rider upload a GPX and seeing a colored line. ROUVY's video library and Zwift's worlds are difficult to match in breadth. Kinetiqo can offer a more intelligent, open and personalized route experience.

### 10.1 Route + workout fusion (high priority)

Let the user attach a structured workout to any route:
- The route provides terrain context, profile, location and climb progress.
- The workout provides power/cadence targets.
- A workout can be intelligently mapped to route terrain: e.g. threshold intervals align with climbs, recovery intervals with descents/flats.
- Alternatively, keep the exact workout timing while route information appears as context.

This is a genuine differentiator: **“Ride your own route while executing your training plan.”**

### 10.2 Climb Coach

A climb-specific coach can announce:
- “The climb begins in 400 metres.”
- “This is a 2.1 km climb averaging 6.4%.”
- “The steepest section is ahead; 250 metres at 9%.”
- “You are past the steepest point; gradient is easing.”
- “Summit in approximately 90 seconds at current speed.”

Use deterministic route data and user settings for announcements. The optional AI coach can explain pacing strategy using FTP, power-duration profile and recent training, but it must not invent terrain details. Voice should be rate-limited and respect existing speech priority/interrupt behavior.

### 10.3 Personal route segments and ghost rides

Record a rider's best attempt on a route or an individual climb. On later attempts:
- Show virtual ghost position and time gap.
- Compare current pace against personal best.
- Let users race themselves without multiplayer infrastructure.
- Offer “steady pace” and “negative split” pacing guides.

This is high value, local-first and low operational cost. It also offers a meaningful reason to repeat routes.

### 10.4 Route difficulty and readiness-aware recommendations

Combine route profile with training analytics:
- “This route has 1,250 m of climbing and two sustained climbs.”
- “Recommended endurance rather than threshold session” based on the user's plan context.
- Compare route climb load to recent training.
- Suggest a target power cap for a long climb.

AI should explain a deterministic calculation, not control the trainer directly.

### 10.5 Build your own route from activity history

Use existing Kinetiqo/Garmin/Strava activity data:
- Select an outdoor activity with GPS/elevation.
- Create a route from that activity.
- Remove stops and GPS noise.
- Keep the exact climb profile.
- Re-ride the route indoors.

This creates a powerful loop: **ride outdoors → import/sync activity → turn it into route → train indoors → compare efforts**.

### 10.6 Video without a route-content subscription

A later local-video mode could let a user attach a locally stored video to a GPX route:
- User supplies the video.
- Route distance/time synchronizes playback position.
- No hosted video catalogue or content licensing needed.
- Allow a simple side-by-side video and profile display.

This is a compelling differentiator for users with their own cycling videos, but requires careful media-player and codec/platform validation. Keep it optional and later-stage.

### 10.7 Route intelligence exports and sharing

- Export route profile as PNG/SVG.
- Export route GPX with Kinetiqo metadata optionally omitted.
- Share route summary and climb list as a compact report.
- Later, create a local route library/community without requiring real-time multiplayer.

### 10.8 Route challenges and event preparation

Create a “course rehearsal” mode:
- Set a target event route and date.
- Compare route segments/climbs against the rider's fitness.
- Train key climbs individually.
- Simulate the full route with nutrition/hydration reminders based on user configuration.
- Review pacing after each attempt.

This supports a complete training journey rather than an isolated indoor ride.

---

## 11. Recommended delivery phases

Use small vertical slices, with tests and CI at every phase.

### Phase 0 — engineering foundations (P0)

1. Add route domain types and serialization tests.
2. Add a streaming GPX parser using QXmlStreamReader.
3. Add coordinate and elevation validation.
4. Add Haversine cumulative distance.
5. Add grade smoothing and segment detection.
6. Build a deterministic profile renderer.
7. Add parser and terrain-analysis fixtures.

**Acceptance:** valid GPX variants parse; malformed/oversized files fail safely; missing elevation is handled; route stats and segments are deterministic.

### Phase 1 — route library and preview (P0)

1. Add database migrations and repository CRUD.
2. Add Routes library card and import wizard.
3. Add route summary and profile preview.
4. Add segment/climb detail.
5. Add duplicate handling and delete confirmation.
6. Implement route reprocessing version.

**Acceptance:** imported routes persist after restart, preview consistently, and can be renamed/deleted/exported without affecting existing workouts/activities.

### Phase 2 — live route progress (P0)

1. Implement RouteRideEngine.
2. Add route session start/pause/resume/finish.
3. Add progress from trainer/wheel speed.
4. Add current position/elevation/grade interpolation.
5. Add left terrain segment list and rider profile marker.
6. Record route ride telemetry and results.

**Acceptance:** route progress matches measured distance; pause/resume is accurate; sensor disconnect handling is explicit; route finishes at its total distance.

### Phase 3 — trainer simulation (P0)

1. Add explicit FTMS simulation command API in SensorManager.
2. Discover/report FTMS simulation support based on trainer capabilities; do not infer it just because the characteristic exists.
3. Acquire control with Request Control before simulation writes.
4. Handle FTMS indication responses, error status and throttling.
5. Add route control mode arbitration against ERG/resistance/PowerMatch.
6. Implement ANT+ FE-C terrain simulation only after protocol implementation and device tests; otherwise document fallback.
7. Add configurable grade scale and limits.
8. Add simulation logs and diagnostics.

**Acceptance:** no concurrent ERG/slope commands; simulation is only shown as active after a valid supported control path; unsupported trainers receive a useful fallback.

### Phase 4 — premium ride feel (P1)

1. Climb Coach voice announcements.
2. Terrain-based HUD transitions.
3. Personal best / ghost effort.
4. Route-specific result view and climb splits.
5. Local video synchronization.
6. Route + structured workout fusion.

### Phase 5 — product ecosystem (P2)

1. Routes derived from synced outdoor activities.
2. Route tags, collections and search.
3. Route exchange/export.
4. Optional elevation enrichment provider.
5. Community/group route challenges when a viable server strategy exists.

---

## 12. Testing strategy

### 12.1 GPX parser fixtures

Create fixtures for:
- GPX 1.0 and 1.1.
- Default and prefixed XML namespaces.
- `trk` with multiple `trkseg`.
- `rte` with `rtept`.
- Missing name.
- Missing elevation on some/all points.
- Empty file, malformed XML and truncated document.
- Invalid latitude/longitude.
- NaN/infinity values.
- Duplicate points and zero-distance routes.
- Large point count and file-size limit.
- Out-of-order/invalid timestamps.
- Dateline crossing and high-latitude tracks.

### 12.2 Terrain analytics tests

- Flat route remains green and does not create climb rows.
- 2% sustained climb maps to gentle-climb color.
- 4% maps to orange.
- 7% maps to dark orange.
- 11% maps to red.
- Negative grade is descent, not flat.
- Short noisy spikes are suppressed.
- A climb separated by a short dip merges under configured rules.
- Grade at start/end is stable.
- Elevation gain/descent totals are deterministic.
- Sparse points produce lower confidence.

### 12.3 Engine tests

- Progress from speed samples.
- Speed dropout and stale telemetry.
- Pause/resume without distance jump.
- Sensor reconnect.
- Route reversal.
- Finish exactly once.
- Current and next segment lookup at boundaries.
- Grade interpolation and scale/clamp.
- Command rate limit.
- No trainer command while paused/finished.
- Route control and workout ERG cannot own control simultaneously.

### 12.4 Protocol tests and hardware matrix

- FTMS simulation command bytes and signed grade encoding.
- Request Control and indication flow.
- Device rejects simulation opcode.
- BLE disconnect during simulation.
- FTMS trainer with simulation support.
- FTMS trainer with only ERG/resistance support.
- ANT+ FE-C trainer with implemented simulation page.
- ANT+ trainer without simulation capability.
- Each physical trainer should be recorded with manufacturer/model/firmware and observed behavior.

Protocol unit tests cannot substitute for physical trainer validation.

### 12.5 UI and platform acceptance

- Windows x64, Linux x64 and Linux ARM64.
- Android phone and Android TV ARMv7/ARM64.
- Keyboard and remote D-pad only.
- 1080p TV, 4K monitor, smaller laptop window.
- Route with 100,000+ points.
- High contrast / reduced motion.
- No mouse hover required for live critical state.

---

## 13. Performance and implementation notes

- Parsing/analysis should not block the UI thread. Use a worker (`QThread`/QtConcurrent) with progress and cancellation.
- Keep an immutable route-analysis result for rendering and engine lookups.
- Use binary search by distance to interpolate points and find segments in (O(log n)).
- Downsample profile drawing to available horizontal pixels (min/max envelope or LTTB-like sampling), preserving local peaks and steep gradients.
- Do not draw one QPainter primitive for every raw point on each 4 Hz UI tick.
- Cache the static profile path and color bands; update only the rider marker/current-window overlay.
- Avoid creating thousands of widgets for route segments. Use a model/view list or custom painted segment panel.
- For Android TV/ARMv7, benchmark memory with maximum supported route points and keep profile rendering bounded.
- Add structured logging for parser warnings, route analysis, progress source, simulated grade and trainer command result. Avoid logging personally revealing source file paths unless debug logging is enabled.

---

## 14. Decisions to lock before coding

1. **GPX semantics:** route point elevation is authoritative for the profile; missing elevation is not fabricated.
2. **Control preference:** FTMS simulation is preferred where explicitly supported; other protocols require separate verified capability.
3. **Route and workout are separate domain concepts.**
4. **Route progress is distance-driven.**
5. **Climb segmentation uses smoothed grade and hysteresis.**
6. **Descents are a first-class terrain class.**
7. **No simultaneous ERG/PowerMatch and slope control on one trainer.**
8. **Route rides are recorded as activities with explicit route linkage.**
9. **Local-first and offline profile riding are core requirements.**
10. **AI is optional and advisory; deterministic route calculations remain authoritative.**

---

## 15. Suggested initial defaults

| Setting | Default | Rationale |
|---|---:|---|
| Grade analysis window | 50 m | Dampens point noise while retaining meaningful terrain changes |
| Elevation median filter | 20 m | Removes isolated spikes |
| Elevation low-pass | 40 m | Reduces jitter |
| Climb enter threshold | +1.5% | Detect sustained meaningful ascent |
| Climb exit threshold | +0.5% | Hysteresis |
| Climb minimum length | 100 m | Avoids tiny climb fragments |
| Climb merge gap | 150 m | Avoids splitting rolling climbs |
| Descent enter threshold | -1.5% | Signed descent detection |
| Profile green | < +1% | Flat / rolling-neutral |
| Gentle climb | 1–3% | Mild ascent |
| Orange | 3–6% | Moderate ascent |
| Dark orange | 6–9% | Hard ascent |
| Red | ≥ 9% | Very steep |
| FTMS grade command interval | 1 s maximum frequency | Avoids flooding BLE control point |
| Route UI refresh | 4 Hz | Smooth progress without excessive work |
| Slope scale | 100% | Faithful profile |
| Maximum uphill | +15% | Conservative starting cap |
| Maximum downhill | -8% | Conservative descent cap |
| Initial max file | 50 MB | Bounded parser resource use |
| Initial max points | 1,000,000 | Explicit resource ceiling; benchmark and adjust |

All terrain thresholds should eventually live in a route-profile preferences model. Do not let a UI preference change the physical trainer's command bounds without an explicit setting and validation.

---

## 16. Definition of done for the first useful release

The first production-worthy GPX release is complete when a user can:

1. Import a normal GPX route with elevation.
2. See distance, ascent/descent and a colored elevation preview.
3. See automatically detected flat, climb and descent segments.
4. Start a route ride without importing or creating a structured workout.
5. See a rider marker move across the route profile.
6. See the left route segment list update as terrain changes.
7. Feel uphill/downhill changes on a validated supported trainer.
8. Get an honest, useful fallback on unsupported hardware.
9. Pause/resume and finish the route ride reliably.
10. Save the activity and review route-specific results.
11. Use the complete flow with keyboard and Android TV remote.
12. Reopen the app and still see the imported route.

---

## 17. Final recommendation

Build the route import, analysis, profile preview and route-progress HUD first. They deliver visible user value and validate the data model before trainer protocol work begins. In parallel, add the explicit FTMS simulation command path and protocol tests. Treat ANT+ terrain simulation as a separate interoperability task, not as a guaranteed side effect of existing FE-C power support.

The standout direction is **Kinetiqo Route Intelligence**: bring your own GPX, bring your own trainer, combine your route with your training plan, learn each climb, race your own previous attempt and turn outdoor rides into repeatable indoor training sessions. This fits Kinetiqo's local-first and training-intelligence strategy much better than trying to clone a large virtual world.


## 18. First-class Routes library and main-menu experience

The GPX capability must be discoverable as a first-class product area, not hidden behind the workout import button. Add a third home card named **Routes**, alongside the existing **Workouts** and **Activities** cards.

### 18.1 Home screen

The main library home screen will contain three equal cards:

| Card | Count | Opens |
|---|---:|---|
| Workouts | Number of saved structured workouts | Existing workout library |
| Activities | Number of recorded activities | Existing activity library |
| Routes | Number of imported GPX routes | New Routes library |

The Routes card must reuse the existing `HomeLibraryCard` component, artwork treatment, count typography, translucent surface, focus styling and Android TV/keyboard focus behavior. It should not introduce a visually unrelated dashboard tile.

- Create dedicated artwork (contour map / elevation line / mountain silhouette), with no text baked into the image.
- Display `0` when the user has not imported a route yet.
- Refresh the count after import, delete, rename, duplicate and database reload.
- Add a contextual empty-state message with an obvious Import GPX action.
- Preserve the current two cards' dimensions and responsiveness; three cards must fit without clipping on 1080p TV and smaller supported windows. At narrower widths, allow a deliberate two-row layout rather than shrinking cards to unusable widths.
- Ensure left-to-right initial focus order is Workouts → Activities → Routes, with arrow-key/D-pad movement and Select/OK activation.

The route count is the number of saved route records, not the number of track segments or climbs.

### 18.2 Routes library

Clicking Routes opens a dedicated route library, analogous to the existing Workouts and Activities libraries. It must not immediately launch a file picker or ride.

The list should show each saved route with:
- Route name.
- A compact profile thumbnail using the same terrain colors described in section 4.
- Distance, total ascent and descent.
- Climb count.
- Elevation range.
- Import date.
- Optional route tags.

Actions should follow the established library action-cell pattern:
- **Preview** — open the route detail/profile view.
- **Ride** — start a ride on the selected route.
- **Rename** — change the route display name without modifying source data.
- **Duplicate** — make an independent route record.
- **Export GPX** — export the stored original/normalized route.
- **Delete** — show the existing confirmation overlay before removal.

Clicking the route name or profile thumbnail should open the route preview. A row must never start riding accidentally.

### 18.3 Route preview and detail screen

The route preview is the central route-selection experience. It should show a large, horizontally stretched elevation profile with:
- Green / green-amber / orange / dark-orange / red uphill bands.
- A clearly distinct descent treatment.
- Distance axis and elevation scale.
- Start, finish, current hover/focus position.
- Detected climbs, descents and rolling/flat portions.
- A grade legend.

Below or beside the profile, show route facts: total distance, ascent/descent, lowest/highest elevation, number of climbs, longest climb and the route's elevation-data quality. A climb list should expose length, average gradient, maximum smoothed gradient and distance from route start.

The preview must support desktop mouse hover/crosshair and keyboard/TV D-pad inspection. On TV, use a focusable segment list and explicit OK action; essential facts must not rely on hover tooltips. The layout must remain readable at 1080p and be safe against TV overscan.

The primary action is **Ride Route**. Secondary actions are **Back**, **Rename**, **Export GPX** and **Delete**. An edit/import action may be exposed from the Routes library footer or header.

### 18.4 Start Route Ride — use the existing ride experience

Pressing **Ride Route** launches the same fullscreen activity/ride experience used by Workouts. This is a product requirement, not merely a link to a separate settings screen.

Reuse the established ride HUD conventions:
- Same fullscreen shell, typography, metric cards, live sensor indicators, start/countdown, pause/resume, stop/finish and keyboard shortcuts.
- Replace the left **Intervals** panel with **Route segments**. Highlight the current terrain segment and show upcoming climbs/descents with distance-to-start.
- Replace the workout chart with the route elevation profile. The rider marker moves continuously with route distance.
- Show current signed gradient, current elevation, distance covered/remaining and distance to the next climb or summit.
- Keep existing power, cadence, heart-rate, speed, energy and distance telemetry cards.
- Reuse the existing voice-coach infrastructure for route-aware announcements, but do not break or suppress ordinary workout announcements outside route mode.

Starting a route must not require creating a fake workout or adding a synthetic workout to the user's Workouts library. A Route Ride is a separate session type. It may reuse generic recording, timer, telemetry and finish/result components, but route progress and trainer simulation belong to the route engine.

### 18.5 Ride modes and trainer-control ownership

The route setup screen must distinguish:

1. **Route simulation** — route grade controls the trainer through supported slope simulation; no ERG/PowerMatch target is sent concurrently.
2. **Free ride / visual-only** — route progress/profile are shown but no trainer resistance is changed.
3. **Workout on route** (later phase) — the workout remains the source of ERG/PowerMatch power targets; route information is contextual only. Do not send slope simulation to the same trainer at the same time.

The UI must report whether the connected trainer supports simulation, only ERG/resistance, or no control. Fallbacks must be explicit, not disguised as working slope simulation.

### 18.6 Navigation, lifecycle and accessibility

- Back from preview returns to the Routes library, not the home screen.
- Back from Routes library returns to home.
- Back from an active ride uses the existing pause/confirm/stop lifecycle.
- Route import, analysis, profile preview and ride must be keyboard and TV-remote navigable.
- On application restart, route count and library list must be restored from local storage.
- Deleting a route must not delete its completed activities; route metadata in past activities should retain a route-name snapshot and remain readable after deletion.
- The application must handle empty library, one route, hundreds of routes and a route with a large number of points.

### 18.7 Delivery order for the user-facing experience

The third card and Routes library should be part of the earliest vertical slice, not postponed until trainer simulation is complete:

1. Add the third Routes home card and persistent count.
2. Add route library empty state, list and GPX import.
3. Add route preview with profile and climb list.
4. Add Ride Route action and reuse the existing ride shell.
5. Add route position/progress and rider marker.
6. Connect verified trainer simulation modes.
7. Add route-aware voice, personal best, route/workout fusion and video enhancements.

The app should remain usable at every intermediate stage: route import and preview are useful even before a given trainer supports slope simulation.
