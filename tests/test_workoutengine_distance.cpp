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
    qInfo() << "Distance-based workout engine test passed";
    return 0;
}
