#include "../src/workout.h"
#include "../src/zwoimporter.h"
#include "../src/workoutcoaching.h"
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryFile>
#include <QDebug>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryFile file;
    if (!file.open()) qFatal("cannot create temporary ZWO fixture");
    const QByteArray xml = R"(<workout_file><name>Cadence test</name>
      <SteadyState Duration="300" Power="0.75" Cadence="92"/>
      <IntervalsT Repeat="2" OnDuration="60" OffDuration="120" OnPower="1.0" OffPower="0.5" CadenceLow="85" CadenceHigh="95"/>
    </workout_file>)";
    file.write(xml); file.flush();
    Workout workout; QString error;
    if (!ZwoImporter::readFile(file.fileName(), &workout, &error))
        qFatal("ZWO import failed: %s", qPrintable(error));
    if (workout.intervals.size() != 5) qFatal("unexpected interval count");
    const auto steady = workout.intervals.at(0);
    if (steady.cadenceTargetRpm != 92 || steady.cadenceMinRpm != 0 || steady.cadenceMaxRpm != 0)
        qFatal("target-only cadence should retain target without creating an exact range");
    if (WorkoutCoaching::evaluateCadence(87, steady.cadenceMinRpm, steady.cadenceMaxRpm, steady.cadenceTargetRpm)
            != WorkoutCoaching::Cue::OnTarget
        || WorkoutCoaching::evaluateCadence(86, steady.cadenceMinRpm, steady.cadenceMaxRpm, steady.cadenceTargetRpm)
            != WorkoutCoaching::Cue::TooLow)
        qFatal("target-only cadence should use the +/-5 RPM coaching tolerance");
    const auto interval = workout.intervals.at(1);
    if (interval.cadenceTargetRpm != 90 || interval.cadenceMinRpm != 85 || interval.cadenceMaxRpm != 95)
        qFatal("cadence range not imported");
    const auto restored = WorkoutInterval::fromJson(interval.toJson());
    if (restored.cadenceMinRpm != 85 || restored.cadenceMaxRpm != 95)
        qFatal("cadence range JSON round-trip failed");
    qInfo() << "Workout cadence import tests passed";
    return 0;
}
