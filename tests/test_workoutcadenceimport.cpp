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

    // Priority 4: FreeRide, MaxEffort, and textevent parsing + JSON round-trip.
    QTemporaryFile file2;
    if (!file2.open()) qFatal("cannot create second temporary ZWO fixture");
    const QByteArray xml2 = R"(<workout_file><name>FreeRide and TextEvent</name>
      <SteadyState Duration="60" Power="0.6">
        <textevent timeoffset="10" message="Spin fast!" duration="5"/>
      </SteadyState>
      <FreeRide Duration="120" Cadence="95">
        <textevent timeoffset="0" message="Open road"/>
      </FreeRide>
      <MaxEffort Duration="30"/>
    </workout_file>)";
    file2.write(xml2); file2.flush();
    Workout w2; QString err2;
    if (!ZwoImporter::readFile(file2.fileName(), &w2, &err2))
        qFatal("ZWO FreeRide import failed: %s", qPrintable(err2));
    if (w2.intervals.size() != 3) qFatal("expected 3 intervals in FreeRide fixture");
    if (w2.intervals[0].textEvents.size() != 1 ||
        w2.intervals[0].textEvents[0].offsetSeconds != 10 ||
        w2.intervals[0].textEvents[0].durationSeconds != 5 ||
        w2.intervals[0].textEvents[0].message != QStringLiteral("Spin fast!"))
        qFatal("textevent on SteadyState not parsed");
    if (!w2.intervals[1].isFreeRide || w2.intervals[1].cadenceTargetRpm != 95 ||
        w2.intervals[1].textEvents.size() != 1 ||
        w2.intervals[1].textEvents[0].message != QStringLiteral("Open road"))
        qFatal("FreeRide block not parsed");
    if (!w2.intervals[2].isFreeRide || w2.intervals[2].name != QStringLiteral("Max Effort"))
        qFatal("MaxEffort block not parsed");

    const auto restoredText = WorkoutInterval::fromJson(w2.intervals[1].toJson());
    if (!restoredText.isFreeRide || restoredText.textEvents.size() != 1 ||
        restoredText.textEvents[0].message != QStringLiteral("Open road"))
        qFatal("FreeRide/textevent JSON round-trip failed");

    qInfo() << "Workout cadence, FreeRide, and textevent import tests passed";
    return 0;
}
