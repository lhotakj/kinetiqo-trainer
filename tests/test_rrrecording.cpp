#include "../src/fitexporter.h"
#include "../src/sensormanager.h"
#include <QCoreApplication>
#include <QDebug>
#include <QEventLoop>
#include <QTimer>

class RrRecordingTest {
public:
    static void run()
    {
        auto check = [](bool ok, const char *message) {
            if (!ok) qFatal("RR recording test failed: %s", message);
        };
        SensorManager sensors;
        WorkoutEngine engine;
        QObject::connect(&sensors, &SensorManager::rrIntervalsReceived, &engine, &WorkoutEngine::addRrIntervals);
        QObject::connect(&sensors, &SensorManager::telemetryChanged, &engine, &WorkoutEngine::setTelemetry);

        Workout workout;
        workout.durationSeconds = 10;
        WorkoutInterval interval;
        interval.durationSeconds = 10;
        workout.intervals.append(interval);
        engine.loadWorkout(workout, 200);
        sensors.parseHeartRate(nullptr, QByteArray::fromHex("10640004"));
        check(engine.takeRrIntervals().isEmpty(), "ignore notifications before start");

        engine.start();
        sensors.parseHeartRate(nullptr, QByteArray::fromHex("106400040002"));
        sensors.parseHeartRate(nullptr, QByteArray::fromHex("1864000000030100"));
        sensors.parseHeartRate(nullptr, QByteArray::fromHex("0064"));
        sensors.disconnectAllBluetooth();
        const QList<double> expected{1000.0, 500.0, 750.0};
        ActivitySample sample;
        sample.timestampSec = 1700000000;
        sample.rrIntervalsMs = engine.takeRrIntervals();
        check(sample.rrIntervalsMs == expected, "retain all valid batches in order across disconnect");
        check(engine.takeRrIntervals().isEmpty(), "do not repeat drained batches");

        sensors.parseHeartRate(nullptr, QByteArray::fromHex("10640004"));
        engine.pause();
        check(engine.takeRrIntervals() == QList<double>{1000.0}, "retain pending beats on pause");
        sensors.parseHeartRate(nullptr, QByteArray::fromHex("10640002"));
        check(engine.takeRrIntervals().isEmpty(), "ignore beats while paused");
        engine.resume();
        sensors.parseHeartRate(nullptr, QByteArray::fromHex("10640002"));
        check(engine.takeRrIntervals() == QList<double>{500.0}, "record new beats after resume");

        sensors.parseHeartRate(nullptr, QByteArray::fromHex("10640004"));
        engine.loadWorkout(workout, 200);
        check(engine.takeRrIntervals().isEmpty(), "discard pending beats at a new session");
        engine.start();
        sensors.parseHeartRate(nullptr, QByteArray::fromHex("10640004"));
        engine.stop();
        check(engine.takeRrIntervals().isEmpty(), "discard pending beats after stop");

        workout.durationSeconds = 0;
        workout.intervals[0].durationSeconds = 0;
        engine.loadWorkout(workout, 200);
        engine.start();
        sensors.parseHeartRate(nullptr, QByteArray::fromHex("10640002"));
        // Let the engine's real timer drive the zero-duration interval. Calling
        // the private slot directly is brittle across Qt/platform builds.
        QEventLoop finishLoop;
        QObject::connect(&engine, &WorkoutEngine::finished, &finishLoop, &QEventLoop::quit);
        QTimer::singleShot(1500, &finishLoop, &QEventLoop::quit);
        finishLoop.exec();
        check(engine.snapshot().state == WorkoutSnapshot::State::Finished, "finish workout");
        check(engine.takeRrIntervals() == QList<double>{500.0}, "retain pending beats on finish");
        sensors.parseHeartRate(nullptr, QByteArray::fromHex("10640004"));
        check(engine.takeRrIntervals().isEmpty(), "ignore beats after finish");

        const ActivitySample restored = ActivitySample::fromJson(sample.toJson());
        check(restored.rrIntervalsMs == expected, "preserve sequence in activity JSON");
        RecordedActivity activity;
        activity.startedAtSec = sample.timestampSec;
        activity.endedAtSec = sample.timestampSec;
        activity.samples.append(restored);
        const QByteArray fit = FitExporter::encodeActivity(activity);
        check(fit.contains(QByteArray::fromHex("4800004e0002fd048600068408")), "FIT contains HRV definition");
        check(fit.contains(QByteArray::fromHex("e803f401ee02")), "FIT contains the ordered RR values");
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    RrRecordingTest::run();
    qInfo() << "RR recording tests passed";
    return 0;
}
