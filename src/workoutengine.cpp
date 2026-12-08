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
    m_elapsedBeforeStart = 0;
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
        m_pendingRrIntervals.clear();
    }
    m_clock.start();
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
    m_state = WorkoutSnapshot::State::Running;
    m_timer.start();
    qInfo() << "[ENGINE] Resumed workout" << m_workout.name << "elapsedSec=" << m_elapsedBeforeStart;
    publish();
}
void WorkoutEngine::stop()
{
    m_timer.stop();
    m_elapsedBeforeStart = 0;
    m_pendingRrIntervals.clear();
    if (m_state != WorkoutSnapshot::State::Idle) {
        qInfo() << "[ENGINE] Stopped workout" << m_workout.name;
    }
    m_state = WorkoutSnapshot::State::Idle;
    publish();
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
    s.elapsedSeconds = m_elapsedBeforeStart +
        (m_state == WorkoutSnapshot::State::Running ? static_cast<int>(m_clock.elapsed() / 1000) : 0);
    int offset = 0;
    for (int i = 0; i < m_workout.intervals.size(); ++i) {
        const auto &interval = m_workout.intervals.at(i);
        const int end = offset + interval.durationSeconds;
        if (s.elapsedSeconds < end || i == m_workout.intervals.size() - 1) {
            s.intervalIndex = i;
            s.interval = interval;
            s.intervalElapsedSeconds = std::clamp(s.elapsedSeconds - offset, 0, interval.durationSeconds);
            s.intervalRemainingSeconds = std::max(0, interval.durationSeconds - s.intervalElapsedSeconds);
            const double p = interval.durationSeconds > 0
                ? static_cast<double>(s.intervalElapsedSeconds) / interval.durationSeconds : 0.0;
            s.targetPowerFraction = interval.startPowerFraction +
                (interval.endPowerFraction - interval.startPowerFraction) * p;
            s.targetPowerWatts = s.targetPowerFraction * m_ftpWatts;
            break;
        }
        offset = end;
    }
    s.remainingSeconds = std::max(0, m_workout.durationSeconds - s.elapsedSeconds);
    return s;
}
void WorkoutEngine::tick()
{
    const auto s = snapshot();
    if (s.remainingSeconds <= 0) {
        m_timer.stop();
        m_state = WorkoutSnapshot::State::Finished;
        qInfo() << "[ENGINE] Finished workout" << m_workout.name << "elapsedSec=" << s.elapsedSeconds;
        publish();
        emit finished();
        return;
    }
    publish();
}
void WorkoutEngine::publish() { emit updated(snapshot()); }
