#include "intervalanalysis.h"
#include <QtGlobal>
#include <algorithm>
#include <cmath>

namespace {
// Ported from Kinetiqo (src/kinetiqo/analytics/power.py :: calculate_mmp_curve):
// True continuous elapsed-time two-pointer sliding window using sample timestamps.
double maxRollingMeanPower(const QList<ActivitySample> &samples, int targetDurationSec)
{
    if (targetDurationSec <= 0 || samples.isEmpty()) {
        return 0.0;
    }

    double bestAvg = 0.0;
    int left = 0;
    double windowSum = 0.0;

    for (int right = 0; right < samples.size(); ++right) {
        const auto &add = samples.at(right);
        windowSum += add.hasPower ? qMax(0.0, add.powerWatts) : 0.0;

        while (left <= right && (samples.at(right).elapsedSec - samples.at(left).elapsedSec + 1) > targetDurationSec) {
            const auto &rem = samples.at(left);
            windowSum -= rem.hasPower ? qMax(0.0, rem.powerWatts) : 0.0;
            ++left;
        }

        const int elapsed = samples.at(right).elapsedSec - samples.at(left).elapsedSec + 1;
        if (elapsed == targetDurationSec) {
            const double avg = windowSum / static_cast<double>(targetDurationSec);
            if (avg > bestAvg) {
                bestAvg = avg;
            }
        }
    }
    return bestAvg;
}

IntervalSplit::Rating ratingForPercent(int percent, bool scored)
{
    if (!scored) return IntervalSplit::Rating::Free;
    if (percent >= 85) return IntervalSplit::Rating::Gold;
    if (percent >= 65) return IntervalSplit::Rating::Silver;
    return IntervalSplit::Rating::Bronze;
}
} // namespace

namespace FtpDetection {

FtpDetectionResult analyze(const Workout &workout,
                           const QList<ActivitySample> &samples,
                           int currentFtpWatts)
{
    FtpDetectionResult result;
    result.isRampTest =
        workout.name.contains(QStringLiteral("ramp"), Qt::CaseInsensitive) ||
        workout.sourcePath.contains(QStringLiteral("ramp"), Qt::CaseInsensitive);

    const double best1MinMean = maxRollingMeanPower(samples, 60);
    if (best1MinMean > 0.0) {
        result.best1MinWatts = qRound(best1MinMean);
        result.rampEstimatedFtp = qRound(best1MinMean * 0.75);
    }

    const double best20MinMean = maxRollingMeanPower(samples, 1200);
    if (best20MinMean > 0.0) {
        result.best20MinWatts = qRound(best20MinMean);
        result.ftp20EstimatedFtp = qRound(best20MinMean * 0.95);
    }

    if (result.isRampTest) {
        result.detectedFtp = std::max(result.rampEstimatedFtp, result.ftp20EstimatedFtp);
    } else {
        result.detectedFtp = result.ftp20EstimatedFtp;
    }

    result.hasNewFtp = result.detectedFtp > qMax(0, currentFtpWatts);
    return result;
}

} // namespace FtpDetection

namespace IntervalAnalysis {

WorkoutComplianceResult analyze(const Workout &workout,
                                const QList<ActivitySample> &samples,
                                int ftpWatts)
{
    WorkoutComplianceResult result;
    const int safeFtp = qMax(1, ftpWatts);

    QList<QList<const ActivitySample *>> byInterval(workout.intervals.size());
    for (const auto &s : samples) {
        if (s.intervalIndex >= 0 && s.intervalIndex < workout.intervals.size()) {
            byInterval[s.intervalIndex].append(&s);
        }
    }

    double weightedComplianceSum = 0.0;
    int weightedDurationSum = 0;

    for (int i = 0; i < workout.intervals.size(); ++i) {
        const auto &iv = workout.intervals.at(i);
        const auto &ivSamples = byInterval.at(i);

        IntervalSplit split;
        split.intervalIndex = i;
        split.name = iv.name.isEmpty() ? QString("Interval %1").arg(i + 1) : iv.name;
        split.plannedDurationSec = iv.durationSeconds;
        split.actualDurationSec = ivSamples.size();
        split.targetCadenceRpm = iv.cadenceTargetRpm;

        double targetSum = 0.0;
        int targetCount = 0;
        double powerSum = 0.0;
        int powerCount = 0;
        qint64 cadenceSum = 0;
        int cadenceCount = 0;
        qint64 hrSum = 0;
        int hrCount = 0;
        int hrMax = 0;
        int onTargetCount = 0;
        int scoredSampleCount = 0;

        QList<double> rawPowers;
        rawPowers.reserve(ivSamples.size());

        for (const ActivitySample *s : ivSamples) {
            if (s->targetPowerWatts > 0.0) {
                targetSum += s->targetPowerWatts;
                ++targetCount;
            }
            if (s->hasPower) {
                const double p = qMax(0.0, s->powerWatts);
                powerSum += p;
                ++powerCount;
                rawPowers.append(p);
            } else {
                rawPowers.append(0.0);
            }
            if (s->hasCadence && s->cadenceRpm > 0) {
                cadenceSum += s->cadenceRpm;
                ++cadenceCount;
            }
            if (s->hasHeartRate && s->heartRateBpm > 0) {
                hrSum += s->heartRateBpm;
                ++hrCount;
                hrMax = qMax(hrMax, s->heartRateBpm);
            }
            if (!iv.isFreeRide && s->targetPowerWatts > 0.0) {
                ++scoredSampleCount;
                if (s->hasPower) {
                    const double tol = qMax(10.0, s->targetPowerWatts * 0.08);
                    if (std::abs(s->powerWatts - s->targetPowerWatts) <= tol) {
                        ++onTargetCount;
                    }
                }
            }
        }

        if (targetCount > 0) {
            split.targetWattsAvg = targetSum / static_cast<double>(targetCount);
        } else if (!iv.isFreeRide) {
            split.targetWattsAvg = (iv.startPowerFraction + iv.endPowerFraction) * 0.5 * safeFtp;
        }

        split.actualWattsAvg = powerCount > 0 ? (powerSum / static_cast<double>(powerCount)) : 0.0;
        split.actualCadenceAvg = cadenceCount > 0 ? qRound(static_cast<double>(cadenceSum) / cadenceCount) : 0;
        split.actualHrAvg = hrCount > 0 ? qRound(static_cast<double>(hrSum) / hrCount) : 0;
        split.actualHrMax = hrMax;

        if (rawPowers.size() >= 30) {
            double win = 0.0;
            for (int k = 0; k < 30; ++k) win += rawPowers.at(k);
            double sum4 = std::pow(win / 30.0, 4.0);
            int cnt = 1;
            for (int k = 30; k < rawPowers.size(); ++k) {
                win += rawPowers.at(k) - rawPowers.at(k - 30);
                sum4 += std::pow(win / 30.0, 4.0);
                ++cnt;
            }
            split.normalizedPowerWatts = std::pow(sum4 / static_cast<double>(cnt), 0.25);
        } else {
            split.normalizedPowerWatts = split.actualWattsAvg;
        }

        if (!iv.isFreeRide && scoredSampleCount > 0) {
            split.scored = true;
            split.compliancePercent = qBound(0, qRound(100.0 * static_cast<double>(onTargetCount) / scoredSampleCount), 100);
            split.rating = ratingForPercent(split.compliancePercent, true);

            const int weight = qMax(1, split.actualDurationSec);
            weightedComplianceSum += static_cast<double>(split.compliancePercent) * weight;
            weightedDurationSum += weight;
        } else {
            split.scored = false;
            split.compliancePercent = 0;
            split.rating = IntervalSplit::Rating::Free;
        }

        result.splits.append(split);
    }

    if (weightedDurationSum > 0) {
        result.hasScoredIntervals = true;
        result.overallCompliancePercent = qBound(0, qRound(weightedComplianceSum / weightedDurationSum), 100);
        result.overallRating = ratingForPercent(result.overallCompliancePercent, true);
    }

    return result;
}

} // namespace IntervalAnalysis
