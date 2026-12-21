# Kinetiqo Trainer — Product Gap Analysis & Strategic Roadmap

**Repository:** [lhotakj/kinetiqo-trainer](https://github.com/lhotakj/kinetiqo-trainer)  
**Assessment baseline:** `main`, repository state reviewed on 20 December 2026 (including the v1.3 release commit)  
**Technology:** C++20, Qt 6, SQLite, Rust ANT+ bridge  
**Purpose:** Product, capability, architecture and roadmap assessment

> **Scope note:** This assessment is based on the repository README, user/workout-control/Android/voice/integration documentation, architecture proposals, repository searches and available implementation descriptions. It is not a complete line-by-line audit of every source file, nor a runtime, performance, security penetration or physical-hardware test. Features marked as gaps should be verified against implementation before being converted into engineering tickets.

---

## 1. Executive summary

Kinetiqo Trainer has developed into a capable technical foundation for an independent indoor-cycling application. It already includes several features that are non-trivial to implement correctly:

- Structured workout execution with FTP-based power targets.
- Bluetooth FTMS and ANT+ FE-C trainer control.
- PowerMatch using a separate power meter.
- FIT and ZWO workout importing.
- Activity recording and FIT export, including RR interval/HRV data where available.
- Garmin Connect and Strava integrations.
- Power and cadence coaching.
- Multilingual voice coaching.
- Windows, Linux, ARM64 and experimental Android build infrastructure.
- Keyboard and Android TV remote navigation.

The key distinction is between a capable workout engine and a complete indoor-cycling product.

**Kinetiqo Trainer is currently closer to a specialized structured-training application than to a complete alternative to Zwift or ROUVY.** This is not necessarily a disadvantage. It creates an opportunity to establish a differentiated product identity instead of attempting to reproduce every competitor feature.

### Strategic recommendation

Position Kinetiqo as:

> **An intelligent indoor-cycling training platform that combines structured workouts, real-world fitness data, adaptive coaching and professional-grade trainer control.**

Build differentiation around five pillars:

1. **Training intelligence** — understand the cyclist's fitness, training load and recovery.
2. **Adaptive workouts** — adjust training to the cyclist's condition and progress.
3. **Excellent workout execution** — reliable trainer control, telemetry, PowerMatch and coaching.
4. **Connected cycling ecosystem** — Garmin, Strava, indoor and outdoor activities in one training context.
5. **Universal accessibility** — desktop, mobile and TV without requiring proprietary hardware or a mandatory subscription.

These areas offer more strategic value than immediately attempting to build a competing virtual world.

## 2. What Kinetiqo already does well

The following assessment is based on the current README, user documentation, workout-control documentation, Android documentation and implementation-related repository files.

### 2.1 Structured workout engine

**Assessment: strong foundation.**

This is arguably the strongest part of the application.

| Capability | Current documented status |
|---|---|
| ZWO import | Implemented |
| FIT workout import | Implemented |
| FTP-based targets | Implemented |
| Interval execution | Implemented |
| Warmup / cooldown | Implemented |
| Ramp intervals | Implemented |
| Cadence targets | Implemented |
| Distance-based intervals | Implemented |
| ERG mode | Implemented |
| Manual resistance | Implemented |
| Intensity adjustment | 50–150% |
| Interval skipping | Implemented |
| Workout countdown | Implemented |
| Compliance analysis | Implemented |
| Activity results | Implemented |
| FTP estimation | Implemented |

PowerMatch is particularly interesting. Rather than simply forwarding a target power to the trainer, Kinetiqo can use a separate power meter to correct the trainer's ERG output through a closed-loop controller. This is a meaningful technical differentiator.

The application also supports continuous elapsed-time rolling power calculations for FTP estimation and interval-level compliance analysis.

**Recommended improvements:**

- More advanced workout creation and editing.
- Workout progression and periodization.
- Better workout recommendations.
- Automatic adaptation of interval targets.
- More comprehensive performance analysis.
- Workout comparison across repeated sessions.

The engine should evolve from an execution engine into a training engine.

### 2.2 Hardware connectivity

**Assessment: strong foundation; interoperability and physical-device validation remain important.**

Current documented support includes:

- Bluetooth FTMS.
- Bluetooth Cycling Power.
- Bluetooth Cycling Speed and Cadence.
- Bluetooth Heart Rate.
- ANT+ FE-C.
- ANT+ power meters.
- ANT+ heart-rate sensors.
- RR interval acquisition.
- Trainer resistance control.

The ANT+ and Bluetooth combination is important because it avoids locking the application to a particular trainer manufacturer.

| Feature | Assessment |
|---|---|
| FTMS ERG | Implemented |
| FTMS resistance | Implemented |
| ANT+ FE-C | Implemented |
| PowerMatch | Implemented |
| Sensor discovery | Implemented |
| Sensor reconnection | Needs broader hardware validation |
| Virtual shifting | Not documented as implemented |
| Trainer simulation mode | Partial / investigate scope |
| Calibration or spindown workflow | Needs investigation |
| Advanced trainer diagnostics | Opportunity |
| Multiple sensor source arbitration | Opportunity |

Prioritize reliability and sensor interoperability over adding more device protocols.

A dedicated hardware diagnostics page would be useful, showing:

- Connected devices.
- Connection quality.
- Last received telemetry.
- Data freshness.
- Current trainer-control capability.
- Supported trainer commands.
- Sensor dropouts.
- ANT+ channel status.

### 2.3 Activity recording and integrations

**Assessment: good foundation.**

Kinetiqo has local activity storage and optional Garmin Connect and Strava uploads. It records more than basic cycling metrics:

- Power.
- Speed.
- Cadence.
- Heart rate.
- RR intervals.
- HRV information where supplied by the sensor.

A particularly important architectural decision is that activities remain locally stored independently of provider uploads. This should remain a fundamental product principle.

The major opportunity is to let integrations contribute to the intelligence of the training system, not merely transfer completed activities.

Examples:

- Outdoor rides should contribute to training load.
- Garmin recovery metrics should influence workout recommendations.
- Outdoor activities should be able to satisfy scheduled training sessions.
- Previous performances should influence workout difficulty.
- FTP progression should be evaluated using all available activities.

Kinetiqo should maintain its own canonical activity and metrics model. Garmin and Strava should be data providers, not owners of the training data.

### 2.4 Voice coaching

**Assessment: interesting differentiator.**

The voice coach already provides:

- Workout countdowns.
- Interval announcements.
- Power corrections.
- Segment warnings.
- Recovery and intensity descriptions.
- Localized speech catalogs.

There is also a priority system for speech messages and interruption handling.

This is a good foundation. Take it further by introducing an actual intelligent coaching layer.

Instead of only saying “Your target is 280 watts,” the application could explain that heart rate is unusually high for the current power, suggest keeping the effort controlled, or describe progress across recent threshold sessions.

This requires training context, not simply more speech templates.

## 3. Competitive gap analysis

The relevant competitors occupy different product categories:

- [Zwift](https://www.zwift.com/why-zwift) — virtual worlds, avatars, events and social riding.
- [ROUVY](https://rouvy.com/) — real-world footage, route-based riding and structured training.
- [MyWhoosh](https://mywhoosh.com/) — virtual indoor cycling and esports-oriented experiences.

The following is a qualitative comparison based on publicly documented product capabilities, not hands-on testing of competitor applications.

| Product area | Kinetiqo | Zwift | ROUVY | MyWhoosh |
|---|---|---|---|---|
| Structured workouts | Strong | Strong | Strong | Strong |
| Workout execution | Strong | Strong | Strong | Strong |
| Trainer control | Strong foundation | Strong | Strong | Strong |
| Virtual worlds | Missing | Excellent | Limited | Excellent |
| Real-world video routes | Missing | Available | Excellent | Available alternatives |
| Training plans | Major gap | Yes | Yes | Yes |
| Adaptive coaching | Opportunity | Product-dependent | Product-dependent | Developing |
| Social/group rides | Missing | Excellent | Yes | Yes |
| Competitive racing | Missing | Excellent | Yes | Excellent |
| Activity analytics | Basic foundation | Yes | Yes | Yes |
| Garmin integration | Yes, with documented limitations | Integration options | Integration options | Integration options |
| Voice coaching | Implemented | Product-dependent | Product-dependent | Product-dependent |
| Local-first operation | Strong | Account/service-dependent | Account/service-dependent | Account/service-dependent |
| Cross-platform ambition | Strong | Broad | Broad | Broad |

### 3.1 Where Kinetiqo can compete

Four promising areas:

**A. Professional-grade structured workouts**  
The combination of PowerMatch, ANT+ FE-C, FIT support and detailed telemetry is a good foundation.

**B. Training intelligence**  
A system that understands indoor and outdoor cycling, Garmin data, fatigue and actual workout compliance could provide a more coherent training experience than an application focused primarily on virtual riding.

**C. Hardware independence**  
Kinetiqo is not fundamentally tied to one trainer manufacturer or one ecosystem.

**D. Cross-platform availability**  
Desktop, Android phones and Android TV provide an opportunity to create a flexible training environment.

### 3.2 Where Kinetiqo is significantly behind

Five major gaps:

1. No comprehensive training plan/calendar engine.
2. No integrated training-load and recovery intelligence.
3. No mature virtual riding experience.
4. No social or competitive ecosystem.
5. No mature mobile product or validated production Android TV experience.

These are not equally important. Prioritize the first two by a considerable margin.

## 4. Detailed gap analysis — what is missing

### 4.1 Training plans and periodization

**Priority: P0 — major product gap.**

Kinetiqo can execute individual structured workouts, but it does not yet provide a complete training-plan lifecycle. There is a significant difference between selecting a workout and following a training program.

A cyclist typically wants to achieve a goal:

- Increase FTP.
- Improve endurance.
- Improve VO2max.
- Prepare for a cycling event.
- Improve climbing performance.
- Improve general fitness.
- Maintain performance while managing weight.

The application should translate these goals into a structured training program.

#### Proposed Training Plans module

| Feature | Description | Priority |
|---|---|---|
| Training plan library | Predefined training programs | P0 |
| Weekly calendar | Schedule individual workouts | P0 |
| Workout scheduling | Assign workouts to specific days | P0 |
| Training phases | Base, Build, Peak, Recovery | P0 |
| FTP-based progression | Adjust targets as FTP changes | P0 |
| Rescheduling | Move missed workouts | P0 |
| Workout substitution | Replace a workout with an equivalent session | P1 |
| Event preparation | Set a target event/date | P1 |
| Plan adherence | Track completed vs planned sessions | P1 |
| Automatic plan adaptation | Adjust future workouts | P1 |

Suggested initial training programs:

- FTP Builder — 8 weeks.
- Base Endurance — 8 weeks.
- VO2max Development — 6 weeks.
- Sweet Spot Builder — 6 weeks.
- Threshold Development — 6 weeks.
- General Fitness — 8 weeks.
- Recovery and Maintenance — 4 weeks.

These should be editable templates, not hardcoded training programs.

#### Implementation plan

1. Introduce a `TrainingPlan` domain model.
2. Add `TrainingPlanWeek` and `ScheduledWorkout` entities.
3. Link scheduled workouts to existing workout definitions.
4. Implement a calendar view.
5. Implement workout completion and adherence tracking.
6. Add rescheduling and substitution.
7. Introduce progression rules for FTP and training phases.
8. Add plan-specific analytics.

Keep calendar and training-plan logic independent from the workout execution engine.

### 4.2 Training load, recovery and performance analytics

**Priority: P0 — major product gap.**

This is where Kinetiqo could become genuinely different.

Available or potentially available data sources include:

- Indoor power data.
- Outdoor cycling activities.
- FTP estimates.
- Heart rate.
- RR intervals and HRV.
- Garmin Connect.
- Workout compliance.
- Activity history.

These data sources need to become one coherent training model.

#### Recommended metrics

| Metric | Purpose | Priority |
|---|---|---|
| TSS | Training stress per activity | P0 |
| CTL | Long-term training load | P0 |
| ATL | Short-term training load | P0 |
| TSB | Training stress balance | P0 |
| IF | Intensity factor | P0 |
| FTP progression | Fitness development | P0 |
| Weekly training volume | Consistency | P0 |
| Power-duration curve | Performance profile | P1 |
| HR vs power efficiency | Aerobic development | P1 |
| HR recovery | Recovery assessment | P1 |
| HRV trend | Recovery context | P1 |
| Estimated VO2max | Fitness estimation | P2 |

HRV should not be treated as a standalone readiness measurement. It needs longitudinal context, individual baselines, measurement quality and supporting information.

#### Recommended analytics dashboard

Organize the dashboard into four sections:

1. **Fitness** — FTP, power-duration curve and performance progression.
2. **Training load** — CTL, ATL, TSB and weekly volume.
3. **Recovery** — HRV trend, resting heart rate and Garmin recovery indicators where available.
4. **Compliance** — planned vs completed training, intensity distribution and workout quality.

#### Implementation plan

1. Implement a normalized activity metrics model.
2. Calculate TSS consistently for indoor and outdoor activities.
3. Implement CTL/ATL/TSB using a documented calculation model.
4. Build a daily training-load time series.
5. Integrate Garmin wellness and recovery data where available and permitted.
6. Build a performance dashboard.
7. Add historical comparisons and trends.

Do not make Garmin the owner of the training data. Kinetiqo should maintain its own canonical activity and metrics model. Garmin and Strava should be providers.

### 4.3 Adaptive AI coaching

**Priority: P0 — strategic differentiator.**

Do not implement merely an AI chatbot that answers questions about cycling. Implement an adaptive training engine that can make controlled changes to the training program.

Potential scenarios:

**Scenario A — poor recovery**

- Scheduled workout: 4 × 10 minutes threshold.
- HRV significantly below the athlete's baseline.
- Resting heart rate elevated.
- Recent training load unusually high.

Kinetiqo could recommend reducing intensity, replacing the workout with endurance or moving it to another day.

**Scenario B — unexpectedly good performance**

- Athlete consistently exceeds power targets.
- Heart rate remains controlled.
- Recent threshold sessions show improvement.

Kinetiqo could recommend a new FTP assessment or adjust future targets.

**Scenario C — outdoor activity replaces indoor training**

- A scheduled endurance session is planned.
- The cyclist completes a sufficiently equivalent outdoor ride.
- Kinetiqo recognizes the session and updates the plan.

**Scenario D — missed workout**

- A scheduled workout was missed.
- The system evaluates the remaining weekly load.
- It reschedules the workout or skips it if completing it would compromise recovery.

#### Proposed AI architecture

Separate this into three components:

| Component | Responsibility |
|---|---|
| Training Analytics Engine | Deterministic calculations |
| Adaptation Engine | Rules and controlled training modifications |
| AI Coach | Interpretation, explanation and recommendations |

The distinction is important. AI should not independently calculate training stress, invent FTP values or directly control trainer resistance. Those responsibilities belong to deterministic application services.

The AI should operate on validated training information and propose structured actions.

#### Autonomy levels

- **Conservative** — recommendations require user confirmation.
- **Broad** — automatic adjustments within defined limits.
- **Full** — automatic training-plan adaptation within safety constraints.

Certain limits should never be configurable away:

- Protected event dates.
- Maximum intensity limits.
- Minimum recovery requirements.
- User-defined training availability.
- Explicitly protected workouts or goals.

#### Implementation plan

1. Define an `AthleteContext` model.
2. Expose training metrics through a stable service interface.
3. Implement a deterministic adaptation rules engine.
4. Introduce structured adaptation proposals.
5. Add configurable autonomy levels.
6. Implement AI explanations and recommendations.
7. Record every adaptation and its rationale.
8. Measure whether adaptations improve adherence and performance.

Avoid depending on a cloud AI service for the core functionality. The adaptation engine should work offline. An optional LLM can provide more sophisticated explanations and conversational interaction.

### 4.4 Workout editor and workout intelligence

**Priority: P1 — important.**

Importing workouts is useful, but a serious training application should also make it easy to create and modify them.

Implement a visual workout designer.

**Essential functionality**

- Drag-and-drop interval blocks.
- Warmup and cooldown.
- Steady-state intervals.
- Ramps.
- Repeated intervals.
- Recovery intervals.
- Free ride.
- Cadence targets.
- Power targets in watts or FTP percentage.
- Duration in time or distance.
- Workout notes and coaching messages.

**Advanced features**

- Automatic TSS calculation.
- Intensity factor calculation.
- Workout difficulty estimation.
- Power-duration visualization.
- Workout comparison.
- Export to ZWO and FIT.

The editor should use the existing workout domain model. Avoid building a second workout representation.

Add workout categories and tagging:

- Endurance.
- Recovery.
- Sweet Spot.
- Threshold.
- VO2max.
- Anaerobic.
- Sprint.
- FTP testing.

This will later make workout recommendation and training-plan generation considerably easier.

### 4.5 Virtual riding and immersive experience

**Priority: P2 — strategic decision.**

Zwift and ROUVY have their strongest advantages here.

- Zwift: virtual worlds, avatars, events and social riding.
- ROUVY: real-world footage and simulated gradients.

Do not start with a full 3D world. That introduces substantial work involving 3D rendering, physics, route modeling, avatar representation, multiplayer networking and server infrastructure.

Instead, consider three stages.

**Stage 1 — better workout visualization**

- More informative workout charts.
- Animated progress indicators.
- Virtual distance and elevation.
- Real-time power visualization.
- Personal best comparisons.

**Stage 2 — route-based training**

- GPX route import.
- Elevation profiles.
- Virtual speed and distance.
- Simulated gradient control.
- Integration with real-world route data.

**Stage 3 — immersive riding**

- Video route playback.
- Synchronization between video position and trainer resistance.
- Virtual scenery.
- Optional 3D visualization.

This allows Kinetiqo to evolve into a route-based training application without immediately competing with Zwift's entire game engine.

### 4.6 Social features and competition

**Priority: P3 — long-term.**

There is currently no social ecosystem.

| Feature | Value |
|---|---|
| Personal records | High |
| Personal best comparison | High |
| Historical ride comparison | High |
| Workout challenges | Medium |
| Friends and profiles | Medium |
| Group workouts | Medium |
| Multiplayer rides | Low initially |
| Global leaderboards | Low initially |

Start with personal competition rather than multiplayer:

- Beat your previous 20-minute power.
- Improve your best 5-minute effort.
- Complete a 30-day endurance challenge.
- Complete a weekly training target.
- Compare the same workout over multiple months.

These features can provide motivation without requiring a multiplayer backend.

### 4.7 Android and Android TV experience

**Priority: P0 — release blocker for claiming production-ready Android support.**

The repository already supports separate Android phone and Android TV packages. The current Android implementation, however, is explicitly documented as experimental.

The repository documentation identifies several outstanding issues:

- No dedicated touch-first mobile UI.
- Incomplete Android lifecycle integration.
- No foreground service for uninterrupted screen-off workouts.
- Physical-device validation still required.
- BLE, ANT+ and trainer control require broader Android validation.
- Android Keystore integration is missing.
- TV launch stability and navigation need real-device acceptance.

The TCL TV experience is a useful real-world test case.

#### Android TV acceptance checklist

1. Reliable cold launch and restart.
2. Reliable D-pad navigation on every screen.
3. Correct focus restoration after dialogs.
4. Readable typography at normal TV viewing distance.
5. Reliable Bluetooth trainer connectivity.
6. Reliable ANT+ USB connectivity where supported.
7. Workout continuity during screen-off/background transitions.
8. Audio and TTS acceptance testing.
9. Recovery from interrupted workouts.

#### Android mobile

The mobile version should not simply be the desktop application squeezed into a phone screen.

Recommended features:

- Touch-first QML interface.
- Simplified workout library.
- Large live workout HUD.
- Landscape workout mode.
- Portrait activity and training analytics.
- Native Android file import.
- Foreground workout service.
- Android Keystore credential storage.

The existing Qt/C++ workout engine can remain reusable. Separate presentation from business logic rather than rewriting the entire application.

**Architectural consideration:** the existing `accessibility.md` and `concepts/android-port.md` already describe much of the required direction. The proposed Android architecture is more ambitious than simply extending the shared Qt Widgets UI.

### 4.8 Reliability, security and data ownership

**Priority: P0 — foundational.**

This is less visible than a new feature, but essential for a training product.

#### A. Credential security

The README documents application-level AES-256-GCM encryption with a key embedded in the application. This is not equivalent to OS-backed secret storage.

Recommended changes:

- Windows: DPAPI.
- Linux: Secret Service/libsecret.
- Android: Android Keystore.
- Separate encryption keys per platform.
- Versioned credential migrations.
- Explicit recovery behavior.

Garmin's unofficial authentication and upload implementation also deserves ongoing maintenance and a clearly documented support boundary.

#### B. Activity integrity

A recorded workout should never disappear because of:

- Application crashes.
- Power failures.
- Android process termination.
- Temporary sensor disconnection.
- Network failure.

Introduce explicit session checkpointing and recovery.

The application must distinguish between time actively recorded and time when the application was suspended.

#### C. Database evolution

Implement:

- Versioned SQLite migrations.
- Transactional activity writes.
- Database integrity checks.
- Backup and restore.
- Export/import of user data.
- Migration testing across application releases.

#### D. Sensor data quality

Introduce a formal telemetry-quality model.

For each data stream:

- Current value.
- Last update timestamp.
- Freshness.
- Source device.
- Validity.
- Dropout detection.

A stale power reading should never be presented as if it were current.

---

## 5. Prioritized implementation roadmap

The priorities reflect product value, dependencies, risk reduction and the opportunity to establish a differentiated product. Effort is relative, assuming one experienced C++/Qt developer with AI-assisted implementation and testing. It is not a delivery commitment.

### P0 — Foundation and core product

**Target: first 2–3 development months.**

| # | Improvement | Effort |
|---:|---|---|
| 1 | Android stability and device validation | L |
| 2 | Training analytics engine | L |
| 3 | Training load (TSS/CTL/ATL/TSB) | M |
| 4 | Training plan and calendar | L |
| 5 | Activity integrity and session recovery | M |
| 6 | Credential security improvements | M |
| 7 | Hardware diagnostics and telemetry quality | M |

**Expected result:** a reliable training application with a coherent training history, calendar and fitness analytics.

### P1 — Product differentiation

**Target: months 3–6.**

| # | Improvement | Effort |
|---:|---|---|
| 8 | Adaptive training engine | L |
| 9 | Workout visual editor | L |
| 10 | Training plan progression | M |
| 11 | Intelligent voice coaching | M |
| 12 | Performance analytics dashboard | M |
| 13 | Personal records and comparisons | M |
| 14 | Workout substitution and rescheduling | M |

**Expected result:** Kinetiqo becomes an intelligent training companion rather than just a workout player.

### P2 — Expanded experience

**Target: months 6–9.**

| # | Improvement | Effort |
|---:|---|---|
| 15 | GPX route support | M |
| 16 | Virtual distance and elevation | M |
| 17 | Route-based trainer simulation | L |
| 18 | Dedicated mobile UI | L |
| 19 | Advanced power-duration analytics | M |
| 20 | Video route playback | L |
| 21 | Advanced training recommendations | M |

**Expected result:** more engaging indoor riding and a mature mobile experience.

### P3 — Ecosystem expansion

**Target: months 9–12+.**

| # | Improvement | Effort |
|---:|---|---|
| 22 | User accounts and optional cloud sync | L |
| 23 | Social profiles | L |
| 24 | Group workouts | XL |
| 25 | Challenges and leaderboards | L |
| 26 | Multiplayer rides | XL |
| 27 | 3D virtual environment | XL |

**Expected result:** Kinetiqo grows beyond an individual training product.

## 6. Recommended architecture evolution

Resist the temptation to implement all these features directly in the existing MainWindow or through tightly coupled UI services. The project has reached a point where domain separation will be increasingly valuable.

### Target architecture

```mermaid
flowchart TB
    subgraph UI["Presentation Layer"]
        DESK["Desktop UI"]
        MOBILE["Mobile UI"]
        TV["Android TV UI"]
    end

    subgraph CORE["Kinetiqo Core"]
        PROFILE["Athlete Profile"]
        WORKOUT["Workout Engine"]
        PLANS["Training Plans"]
        ANALYTICS["Training Analytics"]
        ADAPT["Adaptation Engine"]
        COACH["AI / Voice Coach"]
    end

    subgraph DEVICE["Hardware Layer"]
        BLE["Bluetooth / FTMS"]
        ANT["ANT+ / FE-C"]
        SENSOR["Telemetry Processing"]
    end

    subgraph DATA["Data Layer"]
        DB["SQLite"]
        ACT["Activity Repository"]
        CRED["Secure Credential Store"]
    end

    subgraph PROVIDERS["External Providers"]
        GARMIN["Garmin Connect"]
        STRAVA["Strava"]
        OTHER["Other Providers"]
    end

    UI --> CORE
    WORKOUT --> DEVICE
    BLE --> SENSOR
    ANT --> SENSOR
    SENSOR --> WORKOUT
    CORE --> DATA
    PROVIDERS --> ACT
    ACT --> ANALYTICS
    PROFILE --> ANALYTICS
    ANALYTICS --> PLANS
    ANALYTICS --> ADAPT
    PLANS --> WORKOUT
    ADAPT --> PLANS
    ADAPT --> COACH
    CRED --> PROVIDERS
    DB --> ACT
```

### Architectural principles

**1. Keep the workout engine deterministic.**  
It should not depend on AI, network connectivity or cloud services.

**2. Training analytics should be independently testable.**  
Calculations should be reproducible from the same input data.

**3. The adaptation engine should use structured actions.**

Example action contract (illustrative, not an existing API):

```json
{
  "action": "reschedule_workout",
  "workout_id": "threshold-04",
  "original_date": "2026-12-22",
  "new_date": "2026-12-24",
  "reason": "recovery_adjustment"
}
```

**4. All UI platforms should reuse the same domain services.**  
Desktop, phone and TV should not implement their own training logic.

**5. Local-first remains the default.**  
Cloud functionality should be optional, not a requirement for using the core product.

## 7. Data model additions

Introduce the following entities before implementing training-plan and adaptation features.

| Entity | Important information |
|---|---|
| AthleteProfile | FTP, zones, preferences, availability |
| ActivityMetrics | TSS, IF, NP, duration, distance |
| DailyTrainingLoad | CTL, ATL, TSB |
| WellnessMetrics | HRV, resting HR, recovery indicators |
| TrainingPlan | Goal, start date, duration, status |
| TrainingPlanPhase | Base, Build, Peak, Recovery |
| ScheduledWorkout | Workout, date, status |
| WorkoutExecution | Actual performance and compliance |
| AdaptationRecord | Original plan, modification, rationale |
| PersonalRecord | Metric, value, duration, date |

Introduce explicit provenance for every metric:

- Source: Garmin, Strava, Kinetiqo.
- Calculation method and version.
- Measurement timestamp.
- Data quality.
- Whether the value is measured, imported or estimated.

This becomes important when different providers report different values for the same activity.

## 8. What should deliberately NOT be implemented yet

This is just as important as the feature roadmap.

| Feature | Recommendation | Reason |
|---|---|---|
| Full Zwift-like 3D world | Defer | Enormous development effort |
| Multiplayer infrastructure | Defer | Requires backend and community |
| Global social network | Defer | Not core to training differentiation |
| Custom bike/avatar marketplace | Avoid initially | Limited training value |
| Proprietary cloud account requirement | Avoid | Conflicts with local-first architecture |
| Subscription-based core functionality | Avoid initially | Complicates adoption |
| Fully autonomous AI coach | Defer | Requires validated analytics and safety rules |

The product should first become exceptionally good at helping an individual cyclist train effectively.

## 9. Product positioning

Consider changing the way Kinetiqo is described publicly.

The current description, “A focused companion for structured indoor cycling workouts,” is accurate but undersells the longer-term opportunity.

Suggested positioning:

# Kinetiqo Trainer

## Train smarter. Ride stronger.

An intelligent indoor cycling platform built around your fitness, your equipment and your training goals.

- Structured training.
- Adaptive coaching.
- Professional trainer control.
- Connected fitness analytics.
- Desktop, mobile and TV.

Emphasize three differentiators in marketing:

**1. Your complete cycling picture**  
Indoor and outdoor activities, recovery and performance in one place.

**2. Training that adapts to you**  
Not just predefined workouts, but training decisions based on your actual progress.

**3. Your equipment, your platform**  
No requirement to buy a specific trainer, bike or ecosystem.

## 10. Success criteria — how to know the project is improving

Establish measurable acceptance criteria for each major development stage.

| Area | Suggested success criterion |
|---|---|
| Trainer connectivity | 99% successful connection in repeated supported-device tests |
| Workout execution | No lost or duplicated intervals |
| Recording | No lost completed activity after recoverable process interruption |
| FIT export | Successful validation in Garmin-compatible FIT tooling |
| Training analytics | Reproducible metrics from identical source data |
| Training plans | Complete scheduling, rescheduling and adherence lifecycle |
| Adaptation | Every automatic modification has an auditable reason |
| Voice coaching | No overlapping or inappropriate announcements |
| Android TV | All core functions accessible using remote only |
| Android mobile | Complete touch-first workout lifecycle |
| CI | All supported platform tests green |

These are proposed targets, not claims about existing performance.

Establish a hardware acceptance matrix for at least:

- ThinkRider X2 Max.
- Garmin-compatible ANT+ heart-rate sensors.
- Bluetooth heart-rate straps.
- Separate power meters.
- At least one additional FTMS trainer.
- TCL Android TV.
- Android phone.
- Windows desktop.
- Linux desktop.

The ThinkRider X2 Max is particularly important because it exercises trainer-control and telemetry functionality together.

## 11. Recommended first three development milestones

Rather than opening 27 independent development tasks, organize the next development cycle into three coherent milestones.

### Milestone 1 — Training Intelligence

**Estimated effort: 4–6 weeks.**

**Objective:** Turn Kinetiqo into a training platform.

1. Introduce Training Analytics Engine.
2. Implement TSS, CTL, ATL and TSB.
3. Integrate Garmin wellness metrics where available.
4. Implement training calendar.
5. Introduce training plans.
6. Add planned vs completed workout analytics.

**Deliverable:** A cyclist can see training history, fitness progression, current load and upcoming workouts.

### Milestone 2 — Adaptive Training

**Estimated effort: 4–6 weeks.**

**Objective:** Make training intelligent.

1. Implement AthleteContext.
2. Build deterministic adaptation rules.
3. Implement workout substitution.
4. Implement missed-workout rescheduling.
5. Add recovery-aware adjustments.
6. Introduce three autonomy levels.
7. Integrate explanations into voice coaching.

**Deliverable:** Kinetiqo can maintain and adapt an athlete's training program.

### Milestone 3 — Product Maturity

**Estimated effort: 4–6 weeks.**

**Objective:** Make Kinetiqo ready for broader adoption.

1. Android mobile UI.
2. Android TV acceptance testing.
3. Session recovery and persistence.
4. Credential storage improvements.
5. Visual workout editor.
6. Performance analytics dashboard.
7. Production release readiness.

**Deliverable:** A mature cross-platform application with a compelling core feature set.

The estimates assume overlapping work is managed carefully. Do not begin all three milestones simultaneously.

## 12. Final assessment

The following is a subjective assessment of current product maturity, based on repository documentation and the described implementation. These are not measured engineering scores.

| Area | Current maturity (1–10) |
|---|---:|
| Workout engine | 8 |
| Hardware connectivity | 7 |
| Activity recording | 7 |
| Voice coaching | 7 |
| Cross-platform foundation | 7 |
| Training analytics | 3 |
| Training plans | 2 |
| Adaptive coaching | 2 |
| Virtual riding | 1 |
| Social ecosystem | 1 |

### The biggest opportunity

**Kinetiqo already knows how to execute a workout. It needs to learn how to manage a cyclist's training.**

That is the transition to focus on.

The project has already invested considerable effort into difficult technical foundations: hardware protocols, trainer control, workout execution, FIT handling, integrations and cross-platform packaging.

Avoid destabilizing those components by introducing too many unrelated features. Build the training intelligence layer on top of them.

An ideal Kinetiqo would work like this:

1. It imports indoor and outdoor activities.
2. It understands the athlete's current fitness.
3. It evaluates training load and recovery.
4. It creates a structured training plan.
5. It automatically adapts that plan when circumstances change.
6. It executes workouts with reliable trainer control.
7. It evaluates the results and learns from performance.
8. It explains its decisions through the AI and voice coach.

That is a much more compelling proposition than simply another virtual cycling application.

---

## 13. Reference material reviewed

### Kinetiqo repository

- [README — current capabilities and architecture](https://github.com/lhotakj/kinetiqo-trainer/blob/main/README.md)
- [User Guide](https://github.com/lhotakj/kinetiqo-trainer/blob/main/docs/USAGE.md)
- [Workout Control](https://github.com/lhotakj/kinetiqo-trainer/blob/main/docs/WORKOUT_CONTROL.md)
- [Android implementation and limitations](https://github.com/lhotakj/kinetiqo-trainer/blob/main/docs/ANDROID.md)
- [Google Play release preparation](https://github.com/lhotakj/kinetiqo-trainer/blob/main/docs/google-play.md)
- [TV and keyboard accessibility](https://github.com/lhotakj/kinetiqo-trainer/blob/main/accessibility.md)
- [Voice Coach](https://github.com/lhotakj/kinetiqo-trainer/blob/main/docs/VOICE_COACH.md)
- [Android architecture proposal](https://github.com/lhotakj/kinetiqo-trainer/blob/main/concepts/android-port.md)

### Competitors

- [Zwift](https://www.zwift.com/why-zwift)
- [ROUVY](https://rouvy.com/)
- [MyWhoosh](https://mywhoosh.com/)

---

**Final recommendation:** Make Training Intelligence the next major Kinetiqo release theme. It offers the highest strategic value while building directly on the capabilities already implemented.

## 14. Optional capability — Bring Your Own AI (BYOAI) for training analysis

**Priority: Optional / P2 capability. It must not be a dependency for core Kinetiqo functionality.**

A valuable extension is to let each user connect an AI engine they already use or operate themselves, by configuring an API endpoint and model. Kinetiqo would then become an AI-assisted training analysis client without forcing users into a Kinetiqo-hosted AI subscription, a specific model vendor or a single cloud provider.

This should be an optional capability that users explicitly enable. Users who do not configure an AI provider must retain the full core experience: workout execution, activity recording, deterministic analytics, training plans and rule-based adaptation should continue to work normally.

### 14.1 Product concept

Add an **AI Provider** settings page where the user can configure a connection to an AI service.

A user should be able to connect, for example:

- A self-hosted OpenAI-compatible endpoint.
- A local model server running on the user's own computer or home network.
- A private inference server.
- A hosted AI provider that exposes a supported API.
- An organization-managed AI gateway.

The exact provider should not be hardcoded into the training analytics or coaching domain. The application should use a provider abstraction and protocol adapters.

**Initial compatibility recommendation:** implement the OpenAI-compatible Chat Completions API as the first supported protocol. This provides a practical route to many hosted and self-hosted inference servers. Keep the adapter interface provider-neutral so native protocols can be added later when there is a clear user need. Do not claim that every vendor endpoint is compatible merely because it accepts an API key; endpoint paths, authentication, request formats, streaming and response formats differ.

### 14.2 Configuration experience

The settings page should provide these fields:

| Setting | Description | Required |
|---|---|---|
| Provider name | Friendly name, e.g. Home AI or Work AI | Yes |
| API endpoint URL | Base URL or documented API endpoint | Yes |
| API protocol | OpenAI-compatible initially; extensible | Yes |
| Model identifier | Exact model name accepted by the endpoint | Yes |
| API key / token | Secret used for authentication, if required | Depends on provider |
| Connection timeout | Maximum time to establish a connection | Optional |
| Response timeout | Maximum time to wait for model output | Optional |
| Maximum output tokens | Bound response size and cost | Optional |
| Enable streaming | Stream generated analysis where supported | Optional |
| Active provider | Select which configured profile to use | Yes, when AI is enabled |

The user should be able to save multiple provider profiles and switch between them, for example between a local model for private analysis and a hosted model for more capable reasoning.

**Suggested user workflow:**

1. Open Settings → AI Provider.
2. Enable optional AI features.
3. Enter endpoint URL and model identifier.
4. Add an API key if the endpoint requires one.
5. Press **Test connection**.
6. Kinetiqo validates connectivity and displays the detected model/service response.
7. Save the profile and select it as active.
8. Open Training Analysis and request an AI-assisted interpretation.

The connection test should make a minimal request and clearly distinguish authentication failures, unsupported protocols, invalid model identifiers, network errors, timeouts and malformed responses. Do not silently rewrite a user's endpoint URL or model identifier.

### 14.3 What users should be able to do with AI

The first version should focus on analysis and explanation, not autonomous control.

**A. Ask questions about training history**

Examples:

- “Summarize my cycling training over the last four weeks.”
- “Why has my FTP stopped improving?”
- “Compare my last three threshold workouts.”
- “How has my endurance power changed over the last three months?”
- “What was different about the rides where my heart rate was unusually high?”
- “Am I doing too much high-intensity work compared with endurance training?”
- “Summarize my consistency and completed training-plan sessions this month.”

**B. Explain deterministic metrics**

The AI can explain TSS, CTL, ATL, TSB, IF, FTP trends, power-duration changes and workout compliance in plain language. The application must calculate the canonical values; the model should interpret them, not invent or recalculate them.

**C. Generate coaching insights**

Examples:

- Identify patterns across recent activities.
- Explain possible reasons for a performance plateau, while distinguishing evidence from hypotheses.
- Highlight changes in power-to-heart-rate relationship.
- Summarize training consistency and missed sessions.
- Suggest questions or topics to discuss with a qualified coach.
- Explain the trade-offs between proposed training-plan options.

**D. Assist with training-plan design**

The user may ask for a draft plan based on their goal, availability and recent training history. The model can produce a proposed plan using a strict structured format. Kinetiqo must validate it against its workout library, athlete constraints and training rules before presenting it for approval.

**E. Explain workout results**

After a ride, the user could request a summary that combines planned intervals, actual power, heart rate, cadence, compliance and historical context. The analysis should distinguish sensor gaps and estimates from reliable measurements.

### 14.4 Data flow and architecture

Keep AI integration outside the deterministic training domain. It should consume a curated, versioned snapshot of training context and return an interpretation or a validated proposal.

```mermaid
flowchart TD
    USER[User] --> UI[AI Analysis UI]
    UI --> ORCH[AI Analysis Orchestrator]
    ORCH --> POLICY[Consent, Privacy and Data Selection]
    POLICY --> CONTEXT[Training Context Builder]
    CONTEXT --> ANALYTICS[Deterministic Analytics Services]
    CONTEXT --> HISTORY[Activity and Plan Repositories]
    ANALYTICS --> SNAPSHOT[Versioned Training Context]
    HISTORY --> SNAPSHOT
    SNAPSHOT --> ADAPTER[AI Provider Adapter]
    CONFIG[AI Provider Profile] --> ADAPTER
    SECRETS[OS Secure Credential Store] --> ADAPTER
    ADAPTER --> ENDPOINT[User-configured AI API Endpoint]
    ENDPOINT --> ADAPTER
    ADAPTER --> VALIDATE[Response and Schema Validation]
    VALIDATE --> ORCH
    ORCH --> UI
    ORCH --> AUDIT[Optional Local Analysis History]
```

Recommended components:

| Component | Responsibility |
|---|---|
| AI Provider Settings | Provider profiles, endpoint, model and user preferences |
| AI Provider Adapter | Protocol-specific HTTP request/response handling |
| AI Analysis Orchestrator | Manage requests, cancellation, timeouts and response lifecycle |
| Training Context Builder | Select and summarize relevant user-authorized training data |
| Prompt / Task Templates | Versioned instructions for supported analysis tasks |
| Response Validator | Validate structured output, bounds and allowed action types |
| AI Analysis History | Optional local history of questions and generated summaries |

The Training Analytics Engine remains the authoritative source for calculated metrics. The AI integration must call existing domain services or consume their exported results rather than duplicate metric calculations in prompts.

### 14.5 Provider abstraction

Define a small provider interface, independent of Qt UI and training domain logic. For example:

```cpp
struct AiProviderConfig {
    QString profileId;
    QUrl endpoint;
    QString protocol;       // e.g. "openai-compatible"
    QString model;
    QString secretReference; // reference into secure storage, not the secret itself
};

struct AiRequest {
    QString task;
    QJsonObject context;
    QString systemTemplateVersion;
    int maxOutputTokens;
};

struct AiResponse {
    QString text;
    QJsonObject structuredOutput;
    QString model;
    bool complete;
};

class IAiProvider {
public:
    virtual ~IAiProvider() = default;
    virtual void testConnection() = 0;
    virtual void generate(const AiRequest& request) = 0;
    virtual void cancel() = 0;
};
```

This is illustrative architecture, not a required final API. Adapt it to the project's existing asynchronous service and signal conventions. Network requests must never block the UI or workout-control thread.

For the first implementation, support a well-defined OpenAI-compatible request/response subset. Document the expected endpoint path and capabilities. Add explicit capability flags for streaming, structured JSON output and model metadata rather than assuming every server supports them.

### 14.6 Privacy, security and user control

This is a critical part of BYOAI. A user-configured endpoint does not automatically mean that data stays private. A remote endpoint may retain prompts, use them for service improvement, or be operated by an organization with its own data policies.

The UI must clearly communicate where data is sent and let the user decide what is included.

**Recommended privacy defaults:**

- AI features are disabled until explicitly enabled and configured.
- Before the first analysis, show which categories of data will be transmitted and to which configured endpoint.
- Send only the minimum context required for the selected task.
- Prefer aggregated metrics and summaries over raw second-by-second telemetry.
- Do not send FIT files, RR interval streams, personal identifiers, credentials or unrelated application data by default.
- Allow users to choose the date range and data categories for an analysis.
- Provide a preview of the context payload before sending, at least in an advanced/privacy view.
- Do not transmit activity data in the background without an explicit user-initiated task or separately configured consent.
- Keep local analysis history optional and provide a clear delete-history action.
- Do not send prompts or training data to Kinetiqo-operated servers.

**Credential handling:**

- Store API keys in the operating system's secure credential store: Windows DPAPI/Credential Manager, Linux Secret Service/libsecret and Android Keystore.
- Store only a secret reference in ordinary SQLite settings.
- Never put API keys in source code, logs, crash reports, exported settings or diagnostic bundles.
- Mask secrets in the UI and never return them from provider configuration APIs.
- Support removing or rotating credentials.

**Endpoint security:**

- Require HTTPS for remote endpoints by default.
- Permit plain HTTP only for an explicitly acknowledged local/private-network endpoint, since local inference servers commonly use HTTP.
- Validate TLS certificates; do not offer an insecure certificate-verification bypass as a normal setting.
- Handle redirects carefully and never forward authorization headers to a different host.
- Validate endpoint URLs and restrict unsafe URL schemes.
- Because users can configure arbitrary endpoints, consider local-network access and server-side request forgery-style risks: do not let an untrusted imported workout, prompt or model response change the configured endpoint.
- Never execute returned code, shell commands, SQL or arbitrary tool calls.

**Untrusted content and prompt injection:**

Activity names, notes, imported workout descriptions and provider metadata are user- or third-party-supplied content. Treat them as data, not instructions. Delimit and label them in the context payload. The model must not be allowed to reinterpret imported text as system instructions or gain access to credentials, files or application tools.

### 14.7 AI must not become the source of truth or control the trainer

Keep strict boundaries between interpretation and execution.

The model may:
- Summarize training history.
- Explain calculated metrics.
- Identify patterns and uncertainty.
- Draft a training plan.
- Propose a workout substitution or schedule change.
- Return a structured recommendation for the user to review.

The model must not:
- Calculate canonical TSS, CTL, ATL, TSB or FTP values.
- Directly set trainer resistance or power targets.
- Modify a running workout.
- Write directly to the training database.
- Change athlete profile or safety limits.
- Execute scripts, SQL, shell commands or arbitrary tools.
- Automatically apply a training-plan modification without passing through the deterministic Adaptation Engine and configured user-approval policy.

For future integration with the Adaptation Engine, use a constrained contract such as:

```json
{
  "type": "training_recommendation",
  "recommendation": "replace_workout",
  "workout_id": "threshold-04",
  "alternative_workout_id": "endurance-45",
  "confidence": "moderate",
  "evidence": [
    "Recent training load is above the athlete's configured range",
    "The last two recovery indicators are below the personal baseline"
  ],
  "uncertainties": [
    "No resting heart-rate measurement is available for today"
  ],
  "requires_user_confirmation": true
}
```

This is an illustrative response contract. The application must validate identifiers, allowed recommendation types, dates, numeric limits and athlete constraints. Confidence labels are model-reported and should not be presented as statistically calibrated probabilities unless independently validated.

### 14.8 Cost, latency and availability

The user owns the AI endpoint and is responsible for any provider charges. Kinetiqo should not proxy requests through its own infrastructure or silently incur AI costs.

Provide:
- A clear indication that a request is being sent to the configured endpoint.
- Request cancellation.
- Configurable timeouts.
- Bounded context and output sizes.
- A concise estimate or warning where provider pricing metadata is available, without pretending to know prices when it is not.
- No automatic retries that could unexpectedly duplicate billable requests.
- A clear error state and retry action.
- Optional local response caching, with user control and clear invalidation rules.

If the endpoint is offline, rate-limited or unavailable, Kinetiqo should continue working. Deterministic analytics, workout execution, recording and rule-based adaptation must not depend on AI availability.

### 14.9 Implementation roadmap for optional BYOAI

Do not make BYOAI a blocker for the core training-intelligence milestones. Build the interface after the training context and analytics models are stable.

| Stage | Scope | Priority |
|---|---|---|
| AI-1 | Provider profile settings, secure API-key storage, connection test | Optional |
| AI-2 | OpenAI-compatible adapter, asynchronous requests, cancellation and timeouts | Optional |
| AI-3 | Training Context Builder and user-visible data preview/consent | Optional |
| AI-4 | Training summaries, metric explanations and activity comparisons | Optional |
| AI-5 | Structured training recommendations and response validation | Optional |
| AI-6 | Draft training plans and controlled handoff to Adaptation Engine | Optional |
| AI-7 | Additional provider protocols and richer streaming UX | Later |

**Suggested first release scope:**
1. One configurable OpenAI-compatible endpoint.
2. Model identifier and optional API key.
3. Test connection.
4. Secure secret storage.
5. User-triggered four-week training summary.
6. Compare selected activities.
7. Explain deterministic analytics.
8. Preview of data being sent.
9. Clear indication of the active endpoint/model.
10. No autonomous actions.

This is enough to prove the user experience and provider abstraction without creating a large AI platform project.

### 14.10 Acceptance criteria

- AI is off by default and can be disabled independently of all core features.
- No AI provider account or Kinetiqo cloud account is required.
- A user can configure, test, save, switch and remove provider profiles.
- API keys are never stored in plaintext application settings or logs.
- The first supported protocol has documented compatibility requirements.
- Requests run asynchronously and can be cancelled.
- The user can inspect the categories of data being sent.
- No raw activity telemetry is sent unless explicitly selected.
- AI output cannot directly control a trainer or mutate canonical training data.
- Structured recommendations are validated before they are displayed or passed to the Adaptation Engine.
- Core application functionality remains available when the AI endpoint is unreachable.
- Provider errors are actionable and do not crash or stall a workout.
- Automated tests cover malformed responses, timeouts, authentication failures, cancellation, invalid URLs, oversized output and prompt-injection-like content in activity metadata.

### 14.11 Strategic value

BYOAI gives Kinetiqo a flexible AI strategy:

- Privacy-conscious users can use a local model.
- Advanced users can connect their own inference server.
- Users who prefer hosted models can configure a compatible API.
- Organizations can point the application at an approved internal gateway.
- Kinetiqo avoids owning inference infrastructure, provider billing and model lifecycle management.

It also keeps the product aligned with its local-first philosophy: the user's training data stays in Kinetiqo unless the user deliberately chooses to send a selected context to an AI endpoint.

**Recommendation:** treat BYOAI as an optional extension to Training Intelligence, not as the foundation of the AI Coach. First make the analytics accurate and the training context useful; then let users choose which AI engine interprets it.
