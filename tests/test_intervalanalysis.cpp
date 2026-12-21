#include "../src/intervalanalysis.h"
#include "../src/workoutrepository.h"
#include <QCoreApplication>
#include <QDebug>
#include <QStandardPaths>
#include <QTemporaryDir>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("KinetiqoTest"));
    app.setApplicationName(QStringLiteral("IntervalAnalysisTest"));

    auto check = [](bool ok, const char *msg) {
        if (!ok) qFatal("IntervalAnalysis test failed: %s", msg);
    };

    // 1. Priority 2: Rolling 60s (0.75x) Ramp Test FTP detection.
    {
        Workout ramp;
        ramp.name = QStringLiteral("FTP Ramp Test");
        QList<ActivitySample> samples;
        for (int i = 0; i < 120; ++i) {
            ActivitySample s;
            s.elapsedSec = i;
            s.intervalIndex = 0;
            s.hasPower = true;
            s.powerWatts = (i < 60) ? 200.0 : 320.0; // best 60s = 320 W -> 0.75 * 320 = 240 W
            samples.append(s);
        }
        const auto res = FtpDetection::analyze(ramp, samples, 220);
        check(res.isRampTest, "ramp test detected");
        check(res.best1MinWatts == 320, "best 1-min power is 320 W");
        check(res.rampEstimatedFtp == 240, "ramp FTP is 240 W");
        check(res.detectedFtp == 240 && res.hasNewFtp, "new FTP 240 W > 220 W");

        const auto noGain = FtpDetection::analyze(ramp, samples, 250);
        check(!noGain.hasNewFtp, "no new FTP when current FTP >= detected");
    }

    // 2. Priority 2: Rolling 1200s (0.95x) 20-min FTP detection on regular ride.
    {
        Workout ride;
        ride.name = QStringLiteral("20-Minute FTP Test");
        QList<ActivitySample> samples;
        for (int i = 0; i < 1500; ++i) {
            ActivitySample s;
            s.elapsedSec = i;
            s.intervalIndex = 0;
            s.hasPower = true;
            s.powerWatts = (i >= 100 && i < 1300) ? 300.0 : 150.0; // best 1200s = 300 W -> 285 W
            samples.append(s);
        }
        const auto res = FtpDetection::analyze(ride, samples, 260);
        check(!res.isRampTest, "20-min test is not a ramp test");
        check(res.best20MinWatts == 300, "best 20-min power is 300 W");
        check(res.ftp20EstimatedFtp == 285, "20-min FTP is 285 W");
        check(res.detectedFtp == 285 && res.hasNewFtp, "new FTP 285 W > 260 W");
    }

    // 3. Priority 3: IntervalAnalysis compliance & ratings.
    {
        Workout w;
        w.name = QStringLiteral("Structured Compliance");
        w.intervals = {
            {QStringLiteral("OnTarget"), 10, 1.0, 1.0, 90},     // 200 W
            {QStringLiteral("HalfTarget"), 10, 1.0, 1.0, 90},   // 200 W
            {QStringLiteral("FreeRide"), 10, 0.0, 0.0, 0},
            {QStringLiteral("MissingPower"), 10, 1.0, 1.0, 90}, // 200 W
        };
        w.intervals[2].isFreeRide = true;

        QList<ActivitySample> samples;
        // Interval 0: 100% on target (200 W)
        for (int i = 0; i < 10; ++i) {
            ActivitySample s;
            s.intervalIndex = 0;
            s.targetPowerWatts = 200.0;
            s.hasPower = true;
            s.powerWatts = 202.0;
            s.hasCadence = true;
            s.cadenceRpm = 90;
            s.hasHeartRate = true;
            s.heartRateBpm = 150;
            samples.append(s);
        }
        // Interval 1: 50% on target (5 at 200 W, 5 at 140 W)
        for (int i = 0; i < 10; ++i) {
            ActivitySample s;
            s.intervalIndex = 1;
            s.targetPowerWatts = 200.0;
            s.hasPower = true;
            s.powerWatts = (i < 5) ? 200.0 : 140.0;
            samples.append(s);
        }
        // Interval 2: FreeRide (0 W target)
        for (int i = 0; i < 10; ++i) {
            ActivitySample s;
            s.intervalIndex = 2;
            s.targetPowerWatts = 0.0;
            s.hasPower = true;
            s.powerWatts = 280.0;
            samples.append(s);
        }
        // Interval 3: Missing power telemetry
        for (int i = 0; i < 10; ++i) {
            ActivitySample s;
            s.intervalIndex = 3;
            s.targetPowerWatts = 200.0;
            s.hasPower = false;
            samples.append(s);
        }

        const auto comp = IntervalAnalysis::analyze(w, samples, 200);
        check(comp.splits.size() == 4, "4 interval splits");
        check(comp.splits[0].scored && comp.splits[0].compliancePercent == 100 && comp.splits[0].rating == IntervalSplit::Rating::Gold, "interval 0 100% Gold");
        check(comp.splits[1].scored && comp.splits[1].compliancePercent == 50 && comp.splits[1].rating == IntervalSplit::Rating::Bronze, "interval 1 50% Bronze");
        check(!comp.splits[2].scored && comp.splits[2].rating == IntervalSplit::Rating::Free, "interval 2 FreeRide");
        check(comp.splits[3].scored && comp.splits[3].compliancePercent == 0, "interval 3 missing power -> 0%");
        check(comp.hasScoredIntervals && comp.overallCompliancePercent == 50, "overall compliance is (100+50+0)/3 = 50%");
    }

    // 4. Priority 2: WorkoutRepository starter seeding (runs once, respects library/starter_seeded).
    {
        QTemporaryDir tempDir;
        check(tempDir.isValid(), "temp dir valid");
        qputenv("XDG_DATA_HOME", tempDir.path().toUtf8());
        QStandardPaths::setTestModeEnabled(true);

        {
            WorkoutRepository repo;
            check(repo.isOpen(), "repo open");
            const auto list1 = repo.workouts();
            check(list1.size() == 7, "7 starter workouts seeded on first init");
            check(repo.settingValue(QStringLiteral("library/starter_seeded")) == QStringLiteral("1"), "starter_seeded flag set");
            // Delete one workout and ensure re-opening does NOT re-seed it.
            check(repo.deleteWorkout(list1.first().id), "delete first starter workout");
        }
        {
            WorkoutRepository repo2;
            check(repo2.isOpen(), "repo2 open");
            check(repo2.workouts().size() == 6, "deleted starter workout stays deleted on re-open");
            const int restored = repo2.restoreStarterWorkouts();
            check(restored == 1, "restoreStarterWorkouts re-adds the 1 missing workout");
            check(repo2.workouts().size() == 7, "7 workouts after restore");
        }
    }

    qInfo() << "Interval analysis, FTP detection, and starter seeding tests passed";
    return 0;
}
