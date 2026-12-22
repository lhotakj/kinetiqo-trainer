#pragma once

#include "workoutengine.h"
#include <QHash>
#include <QStringList>
#include <functional>

struct GpxRoute;
struct RouteRideSnapshot;

class VoiceCoach {
public:
    using Speak = std::function<bool(const QString &)>;
    using Ready = std::function<bool()>;
    using Stop = std::function<void()>;

    VoiceCoach(Ready ready, Speak speak, Stop stop);
    bool loadPhrases(const QByteArray &yaml, QString *error);
    void reset();
    void cancel();
    void countdown(int number, qint64 nowMs);
    void observe(const WorkoutSnapshot &snapshot, const Workout &workout,
                 int ftp, bool enabled, qint64 nowMs);
    void observeRoute(const RouteRideSnapshot &snapshot, const GpxRoute &route,
                      bool enabled, qint64 nowMs);
    void poll(qint64 nowMs);
    QString previewText();
    bool busy() const;
    bool speakingCountdown() const { return m_speakingCountdown; }

private:
    enum class Kind { None, Correction, Milestone, Segment, Warning, Countdown };
    struct Message {
        Kind kind = Kind::None;
        QString text;
        qint64 expires = 0;
        int interval = -1;
        qint64 startAt = 0;
    };
    QString phrase(const QString &key, int seconds = 0, int watts = 0,
                   const QString &duration = {}, int hours = 0) const;
    void enqueue(const Message &message, qint64 nowMs, bool interrupt = false);
    void discardIntervalMessages();
    QString durationText(int seconds) const;
    QString rideDurationText(int seconds) const;
    QString durationUnit(const QString &unit, int value) const;
    QString fill(const QString &key, const QHash<QString, QString> &values) const;
    QString finishText(int elapsedSeconds) const;

    Ready m_ready;
    Speak m_speak;
    Stop m_stop;
    QHash<QString, QStringList> m_phrases;
    QList<Message> m_pending;
    Message m_current;
    int m_interval = -1;
    int m_previousRemaining = -1;
    int m_lastHour = 0;
    int m_lastCorrectionSeconds = -30;
    int m_previewIndex = 0;
    bool m_running = false;
    bool m_started = false;
    bool m_enabled = false;
    bool m_warning = false;
    bool m_nearEnd = false;
    bool m_finishAnnounced = false;
    bool m_speakingCountdown = false;
    double m_powerSum = 0.0;
    double m_maxPower = 0.0;
    int m_powerCount = 0;
    qint64 m_cadenceSum = 0;
    int m_cadenceCount = 0;
    int m_routeLastSegment = -1;
    int m_routeAnnouncedUpcoming = -1;
    int m_routeAnnouncedSummit = -1;
};
