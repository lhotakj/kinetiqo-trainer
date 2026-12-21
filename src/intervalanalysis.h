#pragma once

#include "workout.h"
#include <QList>
#include <QString>

struct FtpDetectionResult {
    int best1MinWatts = 0;
    int rampEstimatedFtp = 0;
    int best20MinWatts = 0;
    int ftp20EstimatedFtp = 0;
    int detectedFtp = 0;
    bool isRampTest = false;
    bool hasNewFtp = false;
};

namespace FtpDetection {
FtpDetectionResult analyze(const Workout &workout,
                           const QList<ActivitySample> &samples,
                           int currentFtpWatts);
} // namespace FtpDetection

struct IntervalSplit {
    enum class Rating { Free, Bronze, Silver, Gold };

    int intervalIndex = 0;
    QString name;
    int plannedDurationSec = 0;
    int actualDurationSec = 0;
    double targetWattsAvg = 0.0;
    double actualWattsAvg = 0.0;
    double normalizedPowerWatts = 0.0;
    int targetCadenceRpm = 0;
    int actualCadenceAvg = 0;
    int actualHrAvg = 0;
    int actualHrMax = 0;
    int compliancePercent = 0;
    bool scored = false;
    Rating rating = Rating::Free;
};

struct WorkoutComplianceResult {
    QList<IntervalSplit> splits;
    int overallCompliancePercent = 0;
    bool hasScoredIntervals = false;
    IntervalSplit::Rating overallRating = IntervalSplit::Rating::Free;
};

namespace IntervalAnalysis {
WorkoutComplianceResult analyze(const Workout &workout,
                                const QList<ActivitySample> &samples,
                                int ftpWatts);
} // namespace IntervalAnalysis
