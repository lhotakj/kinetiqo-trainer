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
                               double maximumUphillPercent, double maximumDownhillPercent,
                               double riderMassKg, double ftpWatts)
{
    m_timer.stop();
    m_route = route;
    m_positionMeters = 0.0;
    m_gradeScalePercent = qBound(0.0, gradeScalePercent, 200.0);
    m_maximumUphillPercent = qBound(0.0, maximumUphillPercent, 25.0);
    m_maximumDownhillPercent = qBound(-20.0, maximumDownhillPercent, 0.0);
    m_riderMassKg = qBound(35.0, riderMassKg, 200.0);
    m_ftpWatts = qBound(80.0, ftpWatts, 600.0);
    m_smoothedPowerWatts = 0.0;
    m_smoothedSpeedKmh = 0.0;
    m_cumulativeAscent.clear();
    m_cumulativeAscent.reserve(m_route.points.size());
    double ascent = 0.0;
    for (int i = 0; i < m_route.points.size(); ++i) {
        if (i > 0 && !m_route.points.at(i).segmentBreak &&
            m_route.points.at(i).hasElevation && m_route.points.at(i - 1).hasElevation) {
            const double delta = m_route.points.at(i).filteredElevationMeters -
                                 m_route.points.at(i - 1).filteredElevationMeters;
            if (delta > 0.25) ascent += delta;
        }
        m_cumulativeAscent.append(ascent);
    }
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
    const bool hasSpeed = telemetry.speedAvailable && std::isfinite(telemetry.speedKmh) &&
                          telemetry.speedKmh >= 0.0 && telemetry.speedKmh <= 100.0;
    const bool hasPower = telemetry.powerAvailable && std::isfinite(telemetry.powerWatts) &&
                          telemetry.powerWatts >= 0.0 && telemetry.powerWatts <= 3000.0;
    if (hasPower && telemetry.powerWatts > 25.0) {
        m_smoothedPowerWatts = m_smoothedPowerWatts <= 1.0
            ? telemetry.powerWatts
            : (0.9 * m_smoothedPowerWatts + 0.1 * telemetry.powerWatts);
    }
    if (hasSpeed && telemetry.speedKmh > 2.0) {
        m_smoothedSpeedKmh = m_smoothedSpeedKmh <= 0.5
            ? telemetry.speedKmh
            : (0.85 * m_smoothedSpeedKmh + 0.15 * telemetry.speedKmh);
    }
    m_lastTelemetryAtMs = (hasSpeed || hasPower) ? QDateTime::currentMSecsSinceEpoch() : 0;
    publish();
}

double RouteRideEngine::distanceDeltaMeters(double speedKmh, qint64 elapsedMilliseconds)
{
    if (!std::isfinite(speedKmh) || speedKmh <= 0.0 || elapsedMilliseconds <= 0) return 0.0;
    const double safeSpeed = qBound(0.0, speedKmh, 100.0);
    return safeSpeed / 3.6 * (static_cast<double>(elapsedMilliseconds) / 1000.0);
}

double RouteRideEngine::estimateSpeedKmh(double powerWatts, double riderMassKg, double gradePercent)
{
    if (!std::isfinite(powerWatts) || powerWatts <= 1.0) return 0.0;
    const double totalMass = qBound(35.0, riderMassKg, 200.0) + 9.0; // rider + bike
    const double slope = qBound(-0.20, gradePercent / 100.0, 0.25);
    constexpr double g = 9.80665;
    constexpr double crr = 0.004;
    constexpr double rhoCdA = 0.5 * 1.225 * 0.34;
    const double resistanceForce = totalMass * g * (slope + crr);
    // Solve rhoCdA * v^3 + resistanceForce * v - powerWatts = 0 via Newton-Raphson.
    double v = 8.0;
    for (int iter = 0; iter < 16; ++iter) {
        const double f = rhoCdA * v * v * v + resistanceForce * v - powerWatts;
        const double df = 3.0 * rhoCdA * v * v + resistanceForce;
        if (std::abs(df) < 1e-6) break;
        const double next = v - f / df;
        v = qBound(0.5, next, 28.0);
    }
    return qBound(0.0, v * 3.6, 100.0);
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
    result.routePosition = RouteAnalyzer::positionAtDistance(m_route, m_positionMeters);
    result.currentElevationMeters = result.routePosition.elevationMeters;
    result.currentGradePercent = result.routePosition.gradePercent;
    const bool telemetryFresh = m_lastTelemetryAtMs > 0 &&
        (QDateTime::currentMSecsSinceEpoch() - m_lastTelemetryAtMs) <= 5000;
    if (telemetryFresh && m_telemetry.speedAvailable) {
        result.speedAvailable = true;
        result.speedKmh = m_telemetry.speedKmh;
    } else if (telemetryFresh && m_telemetry.powerAvailable && m_telemetry.powerWatts > 1.0) {
        result.speedAvailable = true;
        result.speedKmh = estimateSpeedKmh(m_telemetry.powerWatts, m_riderMassKg, result.currentGradePercent);
    } else {
        result.speedAvailable = false;
        result.speedKmh = 0.0;
    }
    result.simulatedGradePercent = qBound(m_maximumDownhillPercent,
        result.currentGradePercent * m_gradeScalePercent / 100.0,
        m_maximumUphillPercent);
    result.currentSegmentIndex = result.routePosition.segmentIndex;
    result.nextSegmentIndex = -1;
    result.distanceToNextSegmentMeters = 0.0;
    if (result.routePosition.pointIndex >= 0 && result.routePosition.pointIndex < m_cumulativeAscent.size()) {
        result.completedAscentMeters = m_cumulativeAscent.at(result.routePosition.pointIndex);
    }

    const bool useLivePower = m_state == RouteRideSnapshot::State::Running && m_smoothedPowerWatts > 30.0;
    const double referencePower = useLivePower ? m_smoothedPowerWatts : (m_ftpWatts * 0.72);
    double paceScale = 1.0;
    if (!useLivePower && m_state == RouteRideSnapshot::State::Running && m_smoothedSpeedKmh > 2.0) {
        const double expectedHere = std::max(4.0, estimateSpeedKmh(referencePower, m_riderMassKg,
            result.currentGradePercent * (m_gradeScalePercent / 100.0)));
        const double ratio = qBound(0.45, m_smoothedSpeedKmh / expectedHere, 2.2);
        paceScale = 1.0 / ratio;
    }
    double remainingSeconds = 0.0;
    for (const RouteSegment &seg : m_route.segments) {
        if (seg.endDistanceMeters <= m_positionMeters) continue;
        const double segStart = std::max(seg.startDistanceMeters, m_positionMeters);
        const double segRemaining = std::max(0.0, seg.endDistanceMeters - segStart);
        if (segRemaining <= 0.0) continue;
        const double scaledGrade = seg.averageGradePercent * (m_gradeScalePercent / 100.0);
        const double speedMps = std::max(1.2, estimateSpeedKmh(referencePower, m_riderMassKg, scaledGrade) / 3.6);
        remainingSeconds += (segRemaining / speedMps) * paceScale;
    }
    if (remainingSeconds <= 0.0 && result.remainingDistanceMeters > 0.0) {
        const double speedMps = std::max(1.2, estimateSpeedKmh(referencePower, m_riderMassKg, 0.0) / 3.6);
        remainingSeconds = (result.remainingDistanceMeters / speedMps) * paceScale;
    }
    const double remainingAscent = std::max(0.0, m_route.ascentMeters - result.completedAscentMeters);
    const double fatigueFactor = 1.0 + qMin(0.15, (remainingAscent / 1000.0) * 0.03);
    result.estimatedRemainingSeconds = qRound(remainingSeconds * fatigueFactor);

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

    const bool telemetryFresh = m_lastTelemetryAtMs > 0 &&
        (QDateTime::currentMSecsSinceEpoch() - m_lastTelemetryAtMs) <= 5000;
    double activeSpeedKmh = 0.0;
    if (telemetryFresh && m_telemetry.speedAvailable) {
        activeSpeedKmh = m_telemetry.speedKmh;
    } else if (telemetryFresh && m_telemetry.powerAvailable && m_telemetry.powerWatts > 1.0) {
        const RoutePosition pos = RouteAnalyzer::positionAtDistance(m_route, m_positionMeters);
        activeSpeedKmh = estimateSpeedKmh(m_telemetry.powerWatts, m_riderMassKg, pos.gradePercent);
    }
    if (activeSpeedKmh > 0.1) {
        m_positionMeters += distanceDeltaMeters(activeSpeedKmh, deltaMs);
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
