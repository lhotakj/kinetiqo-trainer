#include "powermatch.h"
#include <QtGlobal>
#include <algorithm>
#include <cmath>

void PowerMatchController::reset()
{
    m_offsetWatts = 0.0;
    m_prevTargetWatts = -1;
    m_freezeTicksRemaining = 0;
    m_recentPowerMeterWatts.clear();
}

int PowerMatchController::update(int targetWatts, double powerMeterWatts, int cadenceRpm)
{
    const int safeTarget = std::clamp(targetWatts, 0, 2000);

    if (m_prevTargetWatts >= 0 && std::abs(safeTarget - m_prevTargetWatts) > 10) {
        m_freezeTicksRemaining = 5;
    }
    m_prevTargetWatts = safeTarget;

    if (powerMeterWatts > 0.0) {
        m_recentPowerMeterWatts.append(powerMeterWatts);
        while (m_recentPowerMeterWatts.size() > 3) {
            m_recentPowerMeterWatts.removeFirst();
        }
    }

    double smoothedPower = 0.0;
    if (!m_recentPowerMeterWatts.isEmpty()) {
        double sum = 0.0;
        for (double p : m_recentPowerMeterWatts) sum += p;
        smoothedPower = sum / static_cast<double>(m_recentPowerMeterWatts.size());
    }

    if (m_freezeTicksRemaining > 0) {
        --m_freezeTicksRemaining;
    } else if (cadenceRpm >= 30 && powerMeterWatts > 0.0 && smoothedPower > 0.0) {
        const double error = static_cast<double>(safeTarget) - smoothedPower;
        if (std::abs(error) > 3.0) {
            const double step = std::clamp(error * 0.35, -15.0, 15.0);
            m_offsetWatts = std::clamp(m_offsetWatts + step, -80.0, 80.0);
        }
    }

    return std::clamp(static_cast<int>(qRound(static_cast<double>(safeTarget) + m_offsetWatts)), 0, 2000);
}

int PowerMatchController::offsetWatts() const
{
    return qRound(m_offsetWatts);
}
