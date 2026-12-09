#include "../src/workoutcoaching.h"
#include <QCoreApplication>
#include <QDebug>
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    using WorkoutCoaching::Cue;
    auto check=[](bool ok,const char *msg){if(!ok) qFatal("Workout coaching test failed: %s",msg);};
    check(WorkoutCoaching::evaluatePower(89,100)==Cue::TooLow,"power below -10%");
    check(WorkoutCoaching::evaluatePower(90,100)==Cue::OnTarget,"power at -10% boundary");
    check(WorkoutCoaching::evaluatePower(110,100)==Cue::OnTarget,"power at +10% boundary");
    check(WorkoutCoaching::evaluatePower(111,100)==Cue::TooHigh,"power above +10%");
    check(WorkoutCoaching::evaluatePower(100,0)==Cue::Unavailable,"power without target");
    using WorkoutCoaching::PowerBand;
    check(WorkoutCoaching::evaluatePowerBand(89,100)==PowerBand::Low,"red below -10%");
    check(WorkoutCoaching::evaluatePowerBand(94,100)==PowerBand::SlightlyLow,"amber below -5%");
    check(WorkoutCoaching::evaluatePowerBand(100,100)==PowerBand::OnTarget,"green target band");
    check(WorkoutCoaching::evaluatePowerBand(106,100)==PowerBand::SlightlyHigh,"amber above +5%");
    check(WorkoutCoaching::evaluatePowerBand(111,100)==PowerBand::High,"red above +10%");
    check(WorkoutCoaching::evaluateCadence(79,85,95,90)==Cue::TooLow,"cadence below range");
    check(WorkoutCoaching::evaluateCadence(85,85,95,90)==Cue::OnTarget,"cadence at lower boundary");
    check(WorkoutCoaching::evaluateCadence(96,85,95,90)==Cue::TooHigh,"cadence above range");
    check(WorkoutCoaching::evaluateCadence(84,0,0,90)==Cue::TooLow,"single cadence target tolerance");
    check(WorkoutCoaching::evaluateCadence(0,85,95,90)==Cue::Unavailable,"missing cadence");
    qInfo()<<"Workout coaching tests passed"; return 0;
}
