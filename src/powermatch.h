#pragma once

#include <QList>

class PowerMatchController {
public:
    void reset();
    int update(int targetWatts, double powerMeterWatts, int cadenceRpm);
    int offsetWatts() const;

private:
    double m_offsetWatts = 0.0;
    int m_prevTargetWatts = -1;
    int m_freezeTicksRemaining = 0;
    QList<double> m_recentPowerMeterWatts;
};
