#pragma once
#include "workout.h"
#include <QObject>
#include <QElapsedTimer>
#include <QTimer>

struct WorkoutTelemetry {
    double powerWatts = 0.0;
    double speedKmh = 0.0;
    int cadenceRpm = 0;
    int heartRateBpm = 0;
    double respirationRateBrpm = 0.0;
    bool respirationRateAvailable = false;
    bool powerAvailable = false;
    bool speedAvailable = false;
    bool cadenceAvailable = false;
    bool heartRateAvailable = false;
};
Q_DECLARE_METATYPE(WorkoutTelemetry)

struct WorkoutSnapshot {
    enum class State { Idle, Running, Paused, Finished };
    State state = State::Idle;
    int elapsedSeconds = 0;
    int remainingSeconds = 0;
    int intervalIndex = -1;
    int intervalElapsedSeconds = 0;
    int intervalRemainingSeconds = 0;
    double intervalRemainingMeters = 0.0;
    double intervalProgress = 0.0;
    double targetPowerWatts = 0.0;
    double targetPowerFraction = 0.0;
    int intensityBiasPercent = 100;
    bool ergEnabled = true;
    int manualResistancePercent = 30;
    bool intervalIsFreeRide = false;
    QString activeTextEvent;
    WorkoutInterval interval;
    WorkoutTelemetry telemetry;
};

class WorkoutEngine : public QObject {
    Q_OBJECT
public:
    explicit WorkoutEngine(QObject *parent = nullptr);
    void loadWorkout(const Workout &workout, int ftpWatts);
    void start();
    void pause();
    void resume();
    void stop();
    // Debug helper: jump the running/paused workout to its planned end and
    // finish it through the normal finished() path.
    bool skipToEnd();
    // Debug helper: advance the running/paused workout by the given seconds,
    // finishing it if that reaches the planned end.
    bool skipForward(int seconds);
    void setTelemetry(const WorkoutTelemetry &telemetry);
    void addRrIntervals(const QList<double> &intervals);
    QList<double> takeRrIntervals();
    WorkoutSnapshot snapshot() const;

public slots:
    void setIntensityBiasPercent(int percent);
    void adjustIntensityBias(int deltaPercent);
    void setErgEnabled(bool enabled);
    void setManualResistancePercent(int percent);
    void adjustManualResistance(int deltaPercent);
    bool skipCurrentInterval();
signals:
    void updated(const WorkoutSnapshot &snapshot);
    void finished();
private slots:
    void tick();
private:
    void publish();
    Workout m_workout;
    WorkoutTelemetry m_telemetry;
    QList<double> m_pendingRrIntervals;
    QTimer m_timer;
    QElapsedTimer m_clock;
    WorkoutSnapshot::State m_state = WorkoutSnapshot::State::Idle;
    int m_ftpWatts = 200;
    int m_intensityBiasPercent = 100;
    bool m_ergEnabled = true;
    int m_manualResistancePercent = 30;
    int m_elapsedBeforeStart = 0;
    int m_intervalIndex = 0;
    int m_intervalElapsedMs = 0;
    double m_intervalDistanceMeters = 0.0;
    qint64 m_lastTickMs = 0;
};
