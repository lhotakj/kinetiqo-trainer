#pragma once

#include "workoutengine.h"
#include <QHash>
#include <QStringList>
#include <functional>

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
    void poll(qint64 nowMs);
    bool busy() const;

private:
    enum class Kind { None, Correction, Milestone, Segment, Warning, Countdown };
    struct Message {
        Kind kind = Kind::None;
        QString text;
        qint64 expires = 0;
        int interval = -1;
    };
    QString phrase(const QString &key, int seconds = 0, int watts = 0,
                   const QString &duration = {}, int hours = 0) const;
    void enqueue(const Message &message, qint64 nowMs, bool interrupt = false);
    void discardIntervalMessages();
    static QString durationText(int seconds);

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
    bool m_running = false;
    bool m_started = false;
    bool m_enabled = false;
    bool m_warning = false;
    bool m_nearEnd = false;
    bool m_finishAnnounced = false;
};
