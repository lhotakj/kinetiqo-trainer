#include "routerideengine.h"

#include "routeanalyzer.h"

#include <QDateTime>
#include <algorithm>
#include <cmath>

RouteRideEngine::RouteRideEngine(QObject *parent) : QObject(parent)
{
    m_timer.setInterval(250);
    connect(&m_timer, &QTimer::timeout, this, &RouteRideEngine::tick);
}

void RouteRideEngine::loadRoute(const GpxRoute &route, double gradeScalePercent,
                               double maximumUphillPercent, double maximumDownhillPercent)
{
    m_timer.stop();
    m_route = route;
    m_positionMeters = 0.0;
    m_gradeScalePercent = qBound(0.0, gradeScalePercent, 200.0);
    m_maximumUphillPercent = qBound(0.0, maximumUphillPercent, 25.0);
    m_maximumDownhillPercent = qBound(-20.0, maximumDownhillPercent, 0.0);
    m_elapsedBeforeStart = 0;
    m_lastTickMs = 0;
    m_state = RouteRideSnapshot::State::Idle;
    publish();
}

void RouteRideEngine::start()
{
    if (!m_route.isValid() || m_state == RouteRideSnapshot::State::Running) return;
    if (m_state == RouteRideSnapshot::State::Finished) {
        m_positionMeters = 0.0;
        m_elapsedBeforeStart = 0;
    }
    m_clock.start();
    m_lastTickMs = 0;
    m_state = RouteRideSnapshot::State::Running;
    m_timer.start();
    publish();
}

void RouteRideEngine::pause()
{
    if (m_state != RouteRideSnapshot::State::Running) return;
    m_elapsedBeforeStart += static_cast<int>(m_clock.elapsed() / 1000);
    m_timer.stop();
    m_state = RouteRideSnapshot::State::Paused;
    publish();
}

void RouteRideEngine::resume()
{
    if (m_state != RouteRideSnapshot::State::Paused) return;
    m_clock.restart();
    m_lastTickMs = 0;
    m_state = RouteRideSnapshot::State::Running;
    m_timer.start();
    publish();
}

void RouteRideEngine::stop()
{
    m_timer.stop();
    m_state = RouteRideSnapshot::State::Idle;
    m_positionMeters = 0.0;
    m_elapsedBeforeStart = 0;
    m_lastTickMs = 0;
    publish();
}

void RouteRideEngine::setTelemetry(const WorkoutTelemetry &telemetry)
{
    m_telemetry = telemetry;
    // A speed value is only usable when the current sensor publication still
    // reports it as available. Do not advance on a retained/stale speed value
    // after a trainer disconnect or role change.
    m_lastTelemetryAtMs = telemetry.speedAvailable && std::isfinite(telemetry.speedKmh) &&
                          telemetry.speedKmh >= 0.0 && telemetry.speedKmh <= 100.0
        ? QDateTime::currentMSecsSinceEpoch() : 0;
    publish();
}

double RouteRideEngine::distanceDeltaMeters(double speedKmh, qint64 elapsedMilliseconds)
{
    if (!std::isfinite(speedKmh) || speedKmh <= 0.0 || elapsedMilliseconds <= 0) return 0.0;
    const double safeSpeed = qBound(0.0, speedKmh, 100.0);
    return safeSpeed / 3.6 * (static_cast<double>(elapsedMilliseconds) / 1000.0);
}

RouteRideSnapshot RouteRideEngine::snapshot() const
{
    RouteRideSnapshot result;
    result.state = m_state;
    result.elapsedSeconds = m_elapsedBeforeStart +
        (m_state == RouteRideSnapshot::State::Running ? static_cast<int>(m_clock.elapsed() / 1000) : 0);
    result.routePositionMeters = m_positionMeters;
    result.remainingDistanceMeters = std::max(0.0, m_route.distanceMeters - m_positionMeters);
    result.progress = m_route.distanceMeters > 0.0
        ? qBound(0.0, m_positionMeters / m_route.distanceMeters, 1.0) : 0.0;
    result.speedAvailable = m_telemetry.speedAvailable &&
        (QDateTime::currentMSecsSinceEpoch() - m_lastTelemetryAtMs) <= 5000;
    result.speedKmh = result.speedAvailable ? m_telemetry.speedKmh : 0.0;
    result.routePosition = RouteAnalyzer::positionAtDistance(m_route, m_positionMeters);
    result.currentElevationMeters = result.routePosition.elevationMeters;
    result.currentGradePercent = result.routePosition.gradePercent;
    result.simulatedGradePercent = qBound(m_maximumDownhillPercent,
        result.currentGradePercent * m_gradeScalePercent / 100.0,
        m_maximumUphillPercent);
    result.currentSegmentIndex = result.routePosition.segmentIndex;
    result.nextSegmentIndex = -1;
    result.distanceToNextSegmentMeters = 0.0;

    for (int i = 0; i < m_route.segments.size(); ++i) {
        const RouteSegment &segment = m_route.segments.at(i);
        if (segment.startDistanceMeters > m_positionMeters + 5.0) {
            result.nextSegmentIndex = i;
            result.distanceToNextSegmentMeters = segment.startDistanceMeters - m_positionMeters;
            break;
        }
    }
    return result;
}

void RouteRideEngine::tick()
{
    if (m_state != RouteRideSnapshot::State::Running) return;
    const qint64 nowMs = m_clock.elapsed();
    const qint64 deltaMs = m_lastTickMs == 0 ? 0 : std::max<qint64>(0, nowMs - m_lastTickMs);
    m_lastTickMs = nowMs;

    const bool telemetryFresh = m_telemetry.speedAvailable &&
        (QDateTime::currentMSecsSinceEpoch() - m_lastTelemetryAtMs) <= 5000;
    if (telemetryFresh && m_telemetry.speedKmh > 0.1) {
        m_positionMeters += distanceDeltaMeters(m_telemetry.speedKmh, deltaMs);
        m_positionMeters = std::min(m_positionMeters, m_route.distanceMeters);
    }
    if (m_positionMeters >= m_route.distanceMeters && m_route.distanceMeters > 0.0) {
        m_timer.stop();
        m_state = RouteRideSnapshot::State::Finished;
        publish();
        emit finished();
        return;
    }
    publish();
}

void RouteRideEngine::publish() { emit updated(snapshot()); }
