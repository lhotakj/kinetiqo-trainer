#include "../src/workoutengine.h"
#include <QCoreApplication>
#include <QTimer>
#include <QDebug>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    Workout workout;
    workout.name = QStringLiteral("Distance progression");
    WorkoutInterval distance{QStringLiteral("400 m"), 1, 0.8, 0.8, 0};
    distance.durationMeters = 1.0;
    WorkoutInterval timed{QStringLiteral("Cool down"), 10, 0.4, 0.4, 0};
    workout.intervals = {distance, timed};
    workout.durationSeconds = 11;

    WorkoutEngine engine;
    engine.loadWorkout(workout, 250);
    WorkoutTelemetry telemetry;
    telemetry.speedAvailable = true;
    telemetry.speedKmh = 36.0;
    engine.setTelemetry(telemetry);
    engine.start();

    QTimer::singleShot(900, &app, &QCoreApplication::quit);
    app.exec();

    const auto snapshot = engine.snapshot();
    if (snapshot.intervalIndex != 1)
        qFatal("distance interval did not advance from measured speed (index=%d)", snapshot.intervalIndex);
    if (snapshot.interval.name != QStringLiteral("Cool down"))
        qFatal("engine did not enter the following timed interval");

    // In-ride controls: intensity bias, ERG/resistance, and skipCurrentInterval.
    Workout biasWorkout;
    biasWorkout.name = QStringLiteral("Bias and Skip");
    biasWorkout.intervals = {
        {QStringLiteral("Interval 1"), 60, 1.0, 1.0, 0},
        {QStringLiteral("Interval 2"), 60, 0.5, 0.5, 0},
    };
    biasWorkout.durationSeconds = 120;
    engine.loadWorkout(biasWorkout, 200);
    engine.start();
    engine.adjustIntensityBias(10);
    auto s = engine.snapshot();
    if (s.intensityBiasPercent != 110 || qRound(s.targetPowerWatts) != 220)
        qFatal("adjustIntensityBias(+10) expected 110%% / 220W, got %d%% / %fW", s.intensityBiasPercent, s.targetPowerWatts);
    engine.adjustIntensityBias(100);
    if (engine.snapshot().intensityBiasPercent != 150)
        qFatal("intensity bias should clamp at 150%%");
    engine.setErgEnabled(false);
    engine.adjustManualResistance(15);
    s = engine.snapshot();
    if (s.ergEnabled || s.manualResistancePercent != 45)
        qFatal("ERG toggle / manual resistance failed");
    if (!engine.skipCurrentInterval())
        qFatal("skipCurrentInterval failed on first interval");
    s = engine.snapshot();
    if (s.intervalIndex != 1 || s.elapsedSeconds < 60)
        qFatal("skipCurrentInterval did not advance to interval 1 (idx=%d, el=%d)", s.intervalIndex, s.elapsedSeconds);
    bool finishedSignal = false;
    QObject::connect(&engine, &WorkoutEngine::finished, [&] { finishedSignal = true; });
    if (!engine.skipCurrentInterval() || !finishedSignal || engine.snapshot().state != WorkoutSnapshot::State::Finished)
        qFatal("skipCurrentInterval on final interval should finish workout");

    qInfo() << "Distance-based and in-ride controls workout engine tests passed";
    return 0;
}
