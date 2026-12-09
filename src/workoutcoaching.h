#pragma once
#include <QtGlobal>

namespace WorkoutCoaching {
enum class Cue { Unavailable, OnTarget, TooLow, TooHigh };

enum class PowerBand {
    Unavailable,
    Low,          // More than 10% below target (red)
    SlightlyLow,  // 5–10% below target (amber)
    OnTarget,     // Within ±5% (green)
    SlightlyHigh, // 5–10% above target (amber)
    High          // More than 10% above target (red)
};

inline Cue evaluatePower(double actualWatts, double targetWatts)
{
    if (actualWatts < 0.0 || targetWatts <= 0.0) return Cue::Unavailable;
    if (actualWatts * 10.0 < targetWatts * 9.0) return Cue::TooLow;
    if (actualWatts * 10.0 > targetWatts * 11.0) return Cue::TooHigh;
    return Cue::OnTarget;
}

inline PowerBand evaluatePowerBand(double actualWatts, double targetWatts)
{
    if (actualWatts < 0.0 || targetWatts <= 0.0) return PowerBand::Unavailable;
    const double actualPercent = actualWatts * 100.0 / targetWatts;
    if (actualPercent < 90.0) return PowerBand::Low;
    if (actualPercent < 95.0) return PowerBand::SlightlyLow;
    if (actualPercent <= 105.0) return PowerBand::OnTarget;
    if (actualPercent <= 110.0) return PowerBand::SlightlyHigh;
    return PowerBand::High;
}

inline Cue evaluateCadence(int actualRpm, int minRpm, int maxRpm, int targetRpm)
{
    if (actualRpm <= 0) return Cue::Unavailable;
    if (minRpm <= 0 || maxRpm <= 0) {
        if (targetRpm <= 0) return Cue::Unavailable;
        minRpm = qMax(1, targetRpm - 5);
        maxRpm = targetRpm + 5;
    }
    if (minRpm > maxRpm) qSwap(minRpm, maxRpm);
    if (actualRpm < minRpm) return Cue::TooLow;
    if (actualRpm > maxRpm) return Cue::TooHigh;
    return Cue::OnTarget;
}
} // namespace WorkoutCoaching
