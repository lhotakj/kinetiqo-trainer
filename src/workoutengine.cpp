#include "workoutengine.h"
#include <QDebug>
#include <algorithm>
#include <cmath>

WorkoutEngine::WorkoutEngine(QObject *parent) : QObject(parent)
{
    m_timer.setInterval(250);
    connect(&m_timer, &QTimer::timeout, this, &WorkoutEngine::tick);
}

void WorkoutEngine::loadWorkout(const Workout &workout, int ftpWatts)
{
    m_timer.stop();
    m_workout = workout;
    m_ftpWatts = std::clamp(ftpWatts, 1, 2000);
    m_intensityBiasPercent = 100;
    m_ergEnabled = true;
    m_manualResistancePercent = 30;
    m_elapsedBeforeStart = 0;
    m_intervalIndex = 0;
    m_intervalElapsedMs = 0;
    m_intervalDistanceMeters = 0.0;
    m_lastTickMs = 0;
    m_pendingRrIntervals.clear();
    m_state = WorkoutSnapshot::State::Idle;
    qInfo() << "[ENGINE] Loaded workout" << m_workout.name
            << "durationSec=" << m_workout.durationSeconds
            << "intervals=" << m_workout.intervals.size()
            << "ftp=" << m_ftpWatts;
    publish();
}

void WorkoutEngine::start()
{
    if (m_workout.intervals.isEmpty() || m_state == WorkoutSnapshot::State::Running) return;
    if (m_state == WorkoutSnapshot::State::Finished) {
        m_elapsedBeforeStart = 0;
        m_intervalIndex = 0;
        m_intervalElapsedMs = 0;
        m_intervalDistanceMeters = 0.0;
        m_pendingRrIntervals.clear();
    }
    m_clock.start();
    m_lastTickMs = 0;
    m_state = WorkoutSnapshot::State::Running;
    m_timer.start();
    qInfo() << "[ENGINE] Started workout" << m_workout.name;
    publish();
}

void WorkoutEngine::pause()
{
    if (m_state != WorkoutSnapshot::State::Running) return;
    m_elapsedBeforeStart += static_cast<int>(m_clock.elapsed() / 1000);
    m_timer.stop();
    m_state = WorkoutSnapshot::State::Paused;
    qInfo() << "[ENGINE] Paused workout" << m_workout.name << "elapsedSec=" << m_elapsedBeforeStart;
    publish();
}

void WorkoutEngine::resume()
{
    if (m_state != WorkoutSnapshot::State::Paused) return;
    m_clock.restart();
    m_lastTickMs = 0;
    m_state = WorkoutSnapshot::State::Running;
    m_timer.start();
    qInfo() << "[ENGINE] Resumed workout" << m_workout.name << "elapsedSec=" << m_elapsedBeforeStart;
    publish();
}

void WorkoutEngine::stop()
{
    m_timer.stop();
    m_elapsedBeforeStart = 0;
    m_intervalIndex = 0;
    m_intervalElapsedMs = 0;
    m_intervalDistanceMeters = 0.0;
    m_lastTickMs = 0;
    m_pendingRrIntervals.clear();
    if (m_state != WorkoutSnapshot::State::Idle)
        qInfo() << "[ENGINE] Stopped workout" << m_workout.name;
    m_state = WorkoutSnapshot::State::Idle;
    publish();
}

bool WorkoutEngine::skipToEnd()
{
    if (m_state != WorkoutSnapshot::State::Running && m_state != WorkoutSnapshot::State::Paused)
        return false;
    const int elapsed = snapshot().elapsedSeconds;
    m_elapsedBeforeStart = std::max(elapsed, m_workout.durationSeconds);
    m_intervalIndex = static_cast<int>(m_workout.intervals.size());
    m_intervalElapsedMs = 0;
    m_intervalDistanceMeters = 0.0;
    // Publish one Running snapshot at the end time so recorders fill the
    // skipped seconds, then finish exactly like a natural workout end.
    m_clock.restart();
    m_lastTickMs = 0;
    m_state = WorkoutSnapshot::State::Running;
    publish();
    m_timer.stop();
    m_state = WorkoutSnapshot::State::Finished;
    qInfo() << "[ENGINE] Skipped to end of workout" << m_workout.name << "elapsedSec=" << m_elapsedBeforeStart;
    publish();
    emit finished();
    return true;
}

bool WorkoutEngine::skipForward(int seconds)
{
    if (seconds <= 0 ||
        (m_state != WorkoutSnapshot::State::Running && m_state != WorkoutSnapshot::State::Paused))
        return false;
    m_elapsedBeforeStart = snapshot().elapsedSeconds;
    if (m_state == WorkoutSnapshot::State::Running) {
        m_clock.restart();
        m_lastTickMs = 0;
    }
    const int target = m_elapsedBeforeStart + seconds;
    qint64 remainingMs = static_cast<qint64>(seconds) * 1000;
    while (remainingMs > 0 && m_intervalIndex < m_workout.intervals.size()) {
        const auto &interval = m_workout.intervals.at(m_intervalIndex);
        const qint64 totalMs = static_cast<qint64>(interval.durationSeconds) * 1000;
        const qint64 availableMs = std::max<qint64>(0, totalMs - m_intervalElapsedMs);
        const qint64 consumedMs = std::min(availableMs, remainingMs);
        if (interval.durationMeters > 0.0 && totalMs > 0)
            m_intervalDistanceMeters += interval.durationMeters * static_cast<double>(consumedMs) / static_cast<double>(totalMs);
        m_intervalElapsedMs += static_cast<int>(consumedMs);
        remainingMs -= consumedMs;
        if (consumedMs >= availableMs) {
            ++m_intervalIndex;
            m_intervalElapsedMs = 0;
            m_intervalDistanceMeters = 0.0;
        }
    }
    if (m_intervalIndex >= m_workout.intervals.size())
        return skipToEnd();
    m_elapsedBeforeStart = target;
    qInfo() << "[ENGINE] Skipped forward" << seconds << "s elapsedSec=" << m_elapsedBeforeStart;
    publish();
    return true;
}

void WorkoutEngine::setIntensityBiasPercent(int percent)
{
    const int clamped = std::clamp(percent, 50, 150);
    if (clamped == m_intensityBiasPercent) return;
    m_intensityBiasPercent = clamped;
    qInfo() << "[ENGINE] Intensity bias set to" << m_intensityBiasPercent << "%";
    publish();
}

void WorkoutEngine::adjustIntensityBias(int deltaPercent)
{
    setIntensityBiasPercent(m_intensityBiasPercent + deltaPercent);
}

void WorkoutEngine::setErgEnabled(bool enabled)
{
    if (m_ergEnabled == enabled) return;
    m_ergEnabled = enabled;
    qInfo() << "[ENGINE] ERG mode" << (m_ergEnabled ? "enabled" : "disabled");
    publish();
}

void WorkoutEngine::setManualResistancePercent(int percent)
{
    const int clamped = std::clamp(percent, 0, 100);
    if (clamped == m_manualResistancePercent) return;
    m_manualResistancePercent = clamped;
    qInfo() << "[ENGINE] Manual resistance set to" << m_manualResistancePercent << "%";
    publish();
}

void WorkoutEngine::adjustManualResistance(int deltaPercent)
{
    setManualResistancePercent(m_manualResistancePercent + deltaPercent);
}

bool WorkoutEngine::skipCurrentInterval()
{
    if (m_state != WorkoutSnapshot::State::Running && m_state != WorkoutSnapshot::State::Paused)
        return false;
    if (m_intervalIndex + 1 >= m_workout.intervals.size())
        return skipToEnd();

    int cumulativeSec = 0;
    for (int i = 0; i <= m_intervalIndex && i < m_workout.intervals.size(); ++i)
        cumulativeSec += m_workout.intervals.at(i).durationSeconds;

    m_elapsedBeforeStart = std::max(snapshot().elapsedSeconds, cumulativeSec);
    if (m_state == WorkoutSnapshot::State::Running) {
        m_clock.restart();
        m_lastTickMs = 0;
    }
    ++m_intervalIndex;
    m_intervalElapsedMs = 0;
    m_intervalDistanceMeters = 0.0;
    qInfo() << "[ENGINE] Skipped to interval" << m_intervalIndex << "elapsedSec=" << m_elapsedBeforeStart;
    publish();
    return true;
}

void WorkoutEngine::setTelemetry(const WorkoutTelemetry &telemetry)
{
    m_telemetry = telemetry;
    publish();
}

void WorkoutEngine::addRrIntervals(const QList<double> &intervals)
{
    if (m_state == WorkoutSnapshot::State::Running) m_pendingRrIntervals.append(intervals);
}

QList<double> WorkoutEngine::takeRrIntervals()
{
    QList<double> intervals;
    intervals.swap(m_pendingRrIntervals);
    return intervals;
}

WorkoutSnapshot WorkoutEngine::snapshot() const
{
    WorkoutSnapshot s;
    s.state = m_state;
    s.telemetry = m_telemetry;
    s.intensityBiasPercent = m_intensityBiasPercent;
    s.ergEnabled = m_ergEnabled;
    s.manualResistancePercent = m_manualResistancePercent;
    s.elapsedSeconds = m_elapsedBeforeStart +
        (m_state == WorkoutSnapshot::State::Running ? static_cast<int>(m_clock.elapsed() / 1000) : 0);
    s.intervalIndex = m_intervalIndex;
    if (m_intervalIndex >= 0 && m_intervalIndex < m_workout.intervals.size()) {
        const auto &interval = m_workout.intervals.at(m_intervalIndex);
        s.interval = interval;
        s.intervalIsFreeRide = interval.isFreeRide;
        if (interval.durationMeters > 0.0) {
            s.intervalElapsedSeconds = m_intervalElapsedMs / 1000;
            s.intervalRemainingMeters = std::max(0.0, interval.durationMeters - m_intervalDistanceMeters);
            s.intervalProgress = std::clamp(m_intervalDistanceMeters / interval.durationMeters, 0.0, 1.0);
            const double speed = m_telemetry.speedAvailable ? m_telemetry.speedKmh : 0.0;
            s.intervalRemainingSeconds = speed > 0.1
                ? qRound(s.intervalRemainingMeters / (speed / 3.6))
                : std::max(0, interval.durationSeconds - m_intervalElapsedMs / 1000);
        } else {
            s.intervalElapsedSeconds = m_intervalElapsedMs / 1000;
            s.intervalRemainingSeconds = std::max(0, interval.durationSeconds - s.intervalElapsedSeconds);
            s.intervalProgress = interval.durationSeconds > 0
                ? std::clamp(static_cast<double>(s.intervalElapsedSeconds) / interval.durationSeconds, 0.0, 1.0) : 0.0;
        }
        s.targetPowerFraction = interval.startPowerFraction +
            (interval.endPowerFraction - interval.startPowerFraction) * s.intervalProgress;
        const double baseTargetWatts = s.targetPowerFraction * m_ftpWatts;
        s.targetPowerWatts = interval.isFreeRide
            ? 0.0
            : static_cast<double>(qRound(baseTargetWatts * m_intensityBiasPercent / 100.0));
        for (const auto &ev : interval.textEvents) {
            if (s.intervalElapsedSeconds >= ev.offsetSeconds &&
                s.intervalElapsedSeconds < ev.offsetSeconds + ev.durationSeconds) {
                s.activeTextEvent = ev.message;
            }
        }
    }
    s.remainingSeconds = std::max(0, m_workout.durationSeconds - s.elapsedSeconds);
    return s;
}

void WorkoutEngine::tick()
{
    const qint64 nowMs = m_clock.elapsed();
    const qint64 deltaMs = m_lastTickMs == 0 ? 0 : std::max<qint64>(0, nowMs - m_lastTickMs);
    m_lastTickMs = nowMs;
    if (m_intervalIndex >= m_workout.intervals.size()) {
        m_timer.stop();
        m_state = WorkoutSnapshot::State::Finished;
        publish();
        emit finished();
        return;
    }

    auto &interval = m_workout.intervals[m_intervalIndex];
    if (interval.durationMeters > 0.0) {
        if (m_telemetry.speedAvailable && m_telemetry.speedKmh > 0.1)
            m_intervalDistanceMeters += m_telemetry.speedKmh / 3.6 * (static_cast<double>(deltaMs) / 1000.0);
        m_intervalElapsedMs += static_cast<int>(deltaMs);
        if (m_intervalDistanceMeters >= interval.durationMeters) {
            ++m_intervalIndex;
            m_intervalElapsedMs = 0;
            m_intervalDistanceMeters = 0.0;
        }
    } else {
        m_intervalElapsedMs += static_cast<int>(deltaMs);
        if (m_intervalElapsedMs >= interval.durationSeconds * 1000) {
            ++m_intervalIndex;
            m_intervalElapsedMs = 0;
            m_intervalDistanceMeters = 0.0;
        }
    }

    if (m_intervalIndex >= m_workout.intervals.size()) {
        m_timer.stop();
        m_state = WorkoutSnapshot::State::Finished;
        qInfo() << "[ENGINE] Finished workout" << m_workout.name;
        publish();
        emit finished();
        return;
    }
    publish();
}

void WorkoutEngine::publish() { emit updated(snapshot()); }
