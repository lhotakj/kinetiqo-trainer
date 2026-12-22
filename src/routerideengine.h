#pragma once

#include "route.h"
#include "workoutengine.h"

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

struct RouteRideSnapshot {
    enum class State { Idle, Running, Paused, Finished };
    State state = State::Idle;
    int elapsedSeconds = 0;
    double routePositionMeters = 0.0;
    double remainingDistanceMeters = 0.0;
    double progress = 0.0;
    double currentElevationMeters = 0.0;
    double currentGradePercent = 0.0;
    double simulatedGradePercent = 0.0;
    double completedAscentMeters = 0.0;
    int estimatedRemainingSeconds = 0;
    double distanceToNextSegmentMeters = 0.0;
    int currentSegmentIndex = -1;
    int nextSegmentIndex = -1;
    double speedKmh = 0.0;
    bool speedAvailable = false;
    RoutePosition routePosition;
};

class RouteRideEngine : public QObject {
    Q_OBJECT
public:
    explicit RouteRideEngine(QObject *parent = nullptr);
    void loadRoute(const GpxRoute &route, double gradeScalePercent = 100.0,
                   double maximumUphillPercent = 15.0, double maximumDownhillPercent = -8.0,
                   double riderMassKg = 82.0, double ftpWatts = 200.0);
    void start();
    void pause();
    void resume();
    void stop();
    void setTelemetry(const WorkoutTelemetry &telemetry);
    RouteRideSnapshot snapshot() const;
    static double distanceDeltaMeters(double speedKmh, qint64 elapsedMilliseconds);
    static double estimateSpeedKmh(double powerWatts, double riderMassKg, double gradePercent);

signals:
    void updated(const RouteRideSnapshot &snapshot);
    void finished();

private slots:
    void tick();

private:
    void publish();
    GpxRoute m_route;
    WorkoutTelemetry m_telemetry;
    QTimer m_timer;
    QElapsedTimer m_clock;
    RouteRideSnapshot::State m_state = RouteRideSnapshot::State::Idle;
    double m_positionMeters = 0.0;
    double m_gradeScalePercent = 100.0;
    double m_maximumUphillPercent = 15.0;
    double m_maximumDownhillPercent = -8.0;
    double m_riderMassKg = 82.0;
    double m_ftpWatts = 200.0;
    double m_smoothedPowerWatts = 0.0;
    double m_smoothedSpeedKmh = 0.0;
    QList<double> m_cumulativeAscent;
    int m_elapsedBeforeStart = 0;
    qint64 m_lastTickMs = 0;
    qint64 m_lastTelemetryAtMs = 0;
};
