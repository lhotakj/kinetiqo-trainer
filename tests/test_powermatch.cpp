#include "../src/powermatch.h"
#include <QCoreApplication>
#include <QDebug>
#include <cmath>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    auto check = [](bool ok, const char *msg) {
        if (!ok) qFatal("PowerMatch test failed: %s", msg);
    };

    PowerMatchController pm;

    // 1. Simulated +15 W drivetrain loss: trainer delivers (cmd - 15 W) at the crank.
    // Controller should converge within +/-3 W of 200 W over 10-15 ticks.
    int cmd = 200;
    double measured = 185.0;
    for (int tick = 0; tick < 15; ++tick) {
        cmd = pm.update(200, measured, 90);
        measured = static_cast<double>(cmd) - 15.0;
    }
    check(std::abs(measured - 200.0) <= 3.0, "converges within +/-3 W with 15 W drivetrain loss");
    check(pm.offsetWatts() >= 12 && pm.offsetWatts() <= 18, "offset near +15 W");

    // 2. Step-change freeze window: >10 W target step freezes offset updates for 5 ticks.
    const int offsetBeforeStep = pm.offsetWatts();
    for (int tick = 0; tick < 5; ++tick) {
        pm.update(250, 200.0, 90);
        check(pm.offsetWatts() == offsetBeforeStep, "offset frozen during 5s step-change window");
    }
    pm.update(250, 200.0, 90);
    check(pm.offsetWatts() > offsetBeforeStep, "offset resumes updating after 5s freeze");

    // 3. Zero-cadence / low-cadence freeze.
    const int offsetBeforeCoast = pm.offsetWatts();
    pm.update(250, 100.0, 20);
    check(pm.offsetWatts() == offsetBeforeCoast, "offset frozen when cadence < 30 rpm");
    pm.update(250, 0.0, 90);
    check(pm.offsetWatts() == offsetBeforeCoast, "offset frozen when power <= 0 W");

    // 4. +/-80 W clamping.
    pm.reset();
    check(pm.offsetWatts() == 0, "reset clears offset");
    for (int tick = 0; tick < 30; ++tick) {
        pm.update(300, 100.0, 90);
    }
    check(pm.offsetWatts() == 80, "offset clamped at +80 W");

    pm.reset();
    for (int tick = 0; tick < 30; ++tick) {
        pm.update(100, 300.0, 90);
    }
    check(pm.offsetWatts() == -80, "offset clamped at -80 W");

    qInfo() << "PowerMatch controller tests passed";
    return 0;
}
