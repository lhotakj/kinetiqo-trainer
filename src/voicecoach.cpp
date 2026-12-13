#include "voicecoach.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QtMath>
#include <algorithm>

VoiceCoach::VoiceCoach(Ready ready, Speak speak, Stop stop)
    : m_ready(std::move(ready)), m_speak(std::move(speak)), m_stop(std::move(stop))
{
}

bool VoiceCoach::loadPhrases(const QByteArray &yaml, QString *error)
{
    QHash<QString, QStringList> parsed;
    QString key;
    const auto lines = QString::fromUtf8(yaml).split(QLatin1Char('\n'));
    const QRegularExpression keyPattern(QStringLiteral("^[a-z][a-z0-9_]*:$"));
    for (int i = 0; i < lines.size(); ++i) {
        const QString line = lines.at(i).trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
        if (keyPattern.match(line).hasMatch()) {
            key = line.left(line.size() - 1);
            if (parsed.contains(key)) {
                if (error) *error = QStringLiteral("Duplicate key on line %1").arg(i + 1);
                return false;
            }
            parsed.insert(key, {});
        } else if (line.startsWith(QStringLiteral("- ")) && !key.isEmpty()) {
            QJsonParseError parseError;
            const auto doc = QJsonDocument::fromJson(
                (QStringLiteral("[") + line.mid(2) + QStringLiteral("]")).toUtf8(), &parseError);
            if (parseError.error != QJsonParseError::NoError || doc.array().size() != 1 ||
                !doc.array().first().isString() || doc.array().first().toString().trimmed().isEmpty()) {
                if (error) *error = QStringLiteral("Invalid quoted phrase on line %1").arg(i + 1);
                return false;
            }
            parsed[key].append(doc.array().first().toString());
        } else {
            if (error) *error = QStringLiteral("Invalid YAML on line %1").arg(i + 1);
            return false;
        }
    }
    const QStringList required{QStringLiteral("countdown"), QStringLiteral("start"),
        QStringLiteral("first_timed"), QStringLiteral("first_distance"), QStringLiteral("recovery"),
        QStringLiteral("harder"), QStringLiteral("tough"), QStringLiteral("steady"),
        QStringLiteral("final"), QStringLiteral("segment"), QStringLiteral("low"),
        QStringLiteral("high"), QStringLiteral("hour_one"), QStringLiteral("hour_two"),
        QStringLiteral("hour_many"), QStringLiteral("finished"),
        QStringLiteral("summary"), QStringLiteral("summary_time"), QStringLiteral("summary_cadence"),
        QStringLiteral("duration_minute_one"), QStringLiteral("duration_minute_few"),
        QStringLiteral("duration_minute_many"), QStringLiteral("duration_second_one"),
        QStringLiteral("duration_second_few"), QStringLiteral("duration_second_many"),
        QStringLiteral("duration_hour_one"), QStringLiteral("duration_hour_few"),
        QStringLiteral("duration_hour_many"), QStringLiteral("duration_join"), QStringLiteral("duration_plural_rule")};
    for (const auto &name : required) {
        if (parsed.value(name).isEmpty()) {
            if (error) *error = QStringLiteral("Missing or empty phrase list: %1").arg(name);
            return false;
        }
    }
    const QHash<QString, QStringList> placeholders{
        {QStringLiteral("countdown"), {QStringLiteral("{seconds}")}},
        {QStringLiteral("first_timed"), {QStringLiteral("{duration}"), QStringLiteral("{watts}")}},
        {QStringLiteral("first_distance"), {QStringLiteral("{watts}")}},
        {QStringLiteral("recovery"), {QStringLiteral("{seconds}")}},
        {QStringLiteral("harder"), {QStringLiteral("{watts}")}},
        {QStringLiteral("tough"), {QStringLiteral("{watts}")}},
        {QStringLiteral("steady"), {QStringLiteral("{watts}")}},
        {QStringLiteral("final"), {QStringLiteral("{seconds}")}},
        {QStringLiteral("segment"), {QStringLiteral("{watts}")}},
        {QStringLiteral("low"), {QStringLiteral("{watts}")}},
        {QStringLiteral("high"), {QStringLiteral("{watts}")}},
        {QStringLiteral("hour_many"), {QStringLiteral("{hours}")}},
        {QStringLiteral("summary"), {QStringLiteral("{duration}"), QStringLiteral("{avg_watts}"),
                                     QStringLiteral("{max_watts}")}},
        {QStringLiteral("summary_time"), {QStringLiteral("{duration}")}},
        {QStringLiteral("summary_cadence"), {QStringLiteral("{cadence}")}},
        {QStringLiteral("duration_minute_one"), {QStringLiteral("{value}")}},
        {QStringLiteral("duration_minute_few"), {QStringLiteral("{value}")}},
        {QStringLiteral("duration_minute_many"), {QStringLiteral("{value}")}},
        {QStringLiteral("duration_second_one"), {QStringLiteral("{value}")}},
        {QStringLiteral("duration_second_few"), {QStringLiteral("{value}")}},
        {QStringLiteral("duration_second_many"), {QStringLiteral("{value}")}},
        {QStringLiteral("duration_hour_one"), {QStringLiteral("{value}")}},
        {QStringLiteral("duration_hour_few"), {QStringLiteral("{value}")}},
        {QStringLiteral("duration_hour_many"), {QStringLiteral("{value}")}}
    };
    const QRegularExpression placeholderPattern(QStringLiteral("\\{[^{}]*\\}"));
    const QStringList allowed{QStringLiteral("{seconds}"), QStringLiteral("{watts}"),
                              QStringLiteral("{duration}"), QStringLiteral("{hours}"),
                              QStringLiteral("{avg_watts}"), QStringLiteral("{max_watts}"),
                              QStringLiteral("{cadence}"), QStringLiteral("{value}")};
    for (auto it = parsed.cbegin(); it != parsed.cend(); ++it) {
        for (const auto &text : it.value()) {
            for (const auto &needed : placeholders.value(it.key())) {
                if (!text.contains(needed)) {
                    if (error) *error = QStringLiteral("Phrase in %1 lacks %2").arg(it.key(), needed);
                    return false;
                }
            }
            auto matches = placeholderPattern.globalMatch(text);
            while (matches.hasNext()) {
                const auto placeholder = matches.next().captured();
                if (!allowed.contains(placeholder)) {
                    if (error) *error = QStringLiteral("Unknown placeholder in %1: %2").arg(it.key(), placeholder);
                    return false;
                }
            }
        }
    }
    m_phrases = std::move(parsed);
    return true;
}

QString VoiceCoach::phrase(const QString &key, int seconds, int watts,
                           const QString &duration, int hours) const
{
    const auto choices = m_phrases.value(key);
    if (choices.isEmpty()) return {};
    QString text = choices.at(QRandomGenerator::global()->bounded(static_cast<int>(choices.size())));
    return text.replace(QStringLiteral("{seconds}"), QString::number(seconds))
        .replace(QStringLiteral("{watts}"), QString::number(watts))
        .replace(QStringLiteral("{duration}"), duration)
        .replace(QStringLiteral("{hours}"), durationUnit(QStringLiteral("hour"), hours));
}

QString VoiceCoach::durationUnit(const QString &unit, int value) const
{
    const QString pluralRule = m_phrases.value(QStringLiteral("duration_plural_rule"))
                                   .value(0, QStringLiteral("standard"));
    const int lastTwoDigits = value % 100;
    const int lastDigit = value % 10;
    const bool one = pluralRule == QStringLiteral("slavic_east")
        ? lastDigit == 1 && lastTwoDigits != 11 : value == 1;
    const bool few = (pluralRule == QStringLiteral("slavic") ||
                      pluralRule == QStringLiteral("slavic_east"))
        ? lastDigit >= 2 && lastDigit <= 4 && !(lastTwoDigits >= 12 && lastTwoDigits <= 14)
        : pluralRule == QStringLiteral("romanian")
            ? (value == 0 || (value >= 2 && value <= 19))
            : value >= 2 && value <= 4;
    const QString form = one ? QStringLiteral("one")
        : few ? QStringLiteral("few") : QStringLiteral("many");
    const auto choices = m_phrases.value(QStringLiteral("duration_%1_%2").arg(unit, form));
    if (choices.isEmpty()) return QString::number(value);
    QString text = choices.first();
    text.replace(QStringLiteral("{value}"), QString::number(value));
    return text;
}

QString VoiceCoach::durationText(int seconds) const
{
    const int minutes = seconds / 60;
    const int remainder = seconds % 60;
    QStringList parts;
    if (minutes > 0) parts << durationUnit(QStringLiteral("minute"), minutes);
    if (remainder > 0 || parts.isEmpty())
        parts << durationUnit(QStringLiteral("second"), remainder);
    return parts.join(QStringLiteral(" %1 ").arg(m_phrases.value(QStringLiteral("duration_join")).value(0, QStringLiteral("and"))));
}

QString VoiceCoach::rideDurationText(int seconds) const
{
    const int hours = seconds / 3600;
    const int minutes = (seconds % 3600) / 60;
    if (hours == 0) return durationText(seconds);
    QStringList parts{durationUnit(QStringLiteral("hour"), hours)};
    if (minutes > 0) parts << durationUnit(QStringLiteral("minute"), minutes);
    return parts.join(QStringLiteral(" %1 ").arg(m_phrases.value(QStringLiteral("duration_join")).value(0, QStringLiteral("and"))));
}

QString VoiceCoach::fill(const QString &key, const QHash<QString, QString> &values) const
{
    const auto choices = m_phrases.value(key);
    if (choices.isEmpty()) return {};
    QString text = choices.at(QRandomGenerator::global()->bounded(static_cast<int>(choices.size())));
    for (auto it = values.cbegin(); it != values.cend(); ++it)
        text.replace(QLatin1Char('{') + it.key() + QLatin1Char('}'), it.value());
    return text;
}

QString VoiceCoach::finishText(int elapsedSeconds) const
{
    QString text = phrase(QStringLiteral("finished"));
    if (m_powerCount > 0) {
        text += QLatin1Char(' ') + fill(QStringLiteral("summary"), {
            {QStringLiteral("duration"), rideDurationText(elapsedSeconds)},
            {QStringLiteral("avg_watts"), QString::number(qRound(m_powerSum / m_powerCount))},
            {QStringLiteral("max_watts"), QString::number(qRound(m_maxPower))}});
    } else if (elapsedSeconds > 0) {
        text += QLatin1Char(' ') + fill(QStringLiteral("summary_time"),
            {{QStringLiteral("duration"), rideDurationText(elapsedSeconds)}});
    }
    if (m_cadenceCount > 0) {
        const int cadence = qRound(static_cast<double>(m_cadenceSum) / m_cadenceCount);
        if (cadence > 0)
            text += QLatin1Char(' ') + fill(QStringLiteral("summary_cadence"),
                {{QStringLiteral("cadence"), QString::number(cadence)}});
    }
    return text;
}

void VoiceCoach::reset()
{
    cancel();
    m_powerSum = m_maxPower = 0.0;
    m_powerCount = m_cadenceCount = 0;
    m_cadenceSum = 0;
    m_interval = -1;
    m_previousRemaining = -1;
    m_lastHour = 0;
    m_lastCorrectionSeconds = -30;
    m_running = false;
    m_started = false;
    m_enabled = false;
    m_warning = false;
    m_nearEnd = false;
    m_finishAnnounced = false;
}

void VoiceCoach::cancel()
{
    m_pending.clear();
    m_current = {};
    m_stop();
    m_previousRemaining = -1;
    m_nearEnd = false;
}

void VoiceCoach::discardIntervalMessages()
{
    m_pending.removeIf([](const Message &m) { return m.kind != Kind::Milestone; });
}

void VoiceCoach::enqueue(const Message &message, qint64 nowMs, bool interrupt)
{
    if (message.text.isEmpty()) return;
    if (interrupt && !m_ready()) {
        if (m_current.kind == Kind::Milestone && m_current.expires > nowMs)
            m_pending.append(m_current);
        m_stop();
        m_current = {};
    }
    m_pending.append(message);
    poll(nowMs);
}

void VoiceCoach::poll(qint64 nowMs)
{
    m_pending.removeIf([nowMs](const Message &m) { return m.expires <= nowMs; });
    if (!m_ready()) return;
    m_current = {};
    if (m_pending.isEmpty()) return;
    auto best = m_pending.end();
    for (auto it = m_pending.begin(); it != m_pending.end(); ++it) {
        if (it->startAt > nowMs) continue;
        if (m_nearEnd && it->kind == Kind::Milestone) continue;
        if (best == m_pending.end() || static_cast<int>(it->kind) > static_cast<int>(best->kind))
            best = it;
    }
    if (best == m_pending.end()) return;
    const Message message = *best;
    m_pending.erase(best);
    m_speakingCountdown = message.kind == Kind::Countdown;
    if (m_speak(message.text)) m_current = message;
}

void VoiceCoach::countdown(int number, qint64 nowMs)
{
    if (number < 1 || number > 3) return;
    m_pending.removeIf([](const Message &m) { return m.kind == Kind::Countdown; });
    const qint64 startAt = nowMs + 3000;
    enqueue({Kind::Countdown, phrase(QStringLiteral("countdown"), number), startAt + 3000, -1, startAt}, nowMs, true);
}

bool VoiceCoach::busy() const
{
    return !m_pending.isEmpty() || (m_current.kind != Kind::None && !m_ready());
}

void VoiceCoach::observe(const WorkoutSnapshot &s, const Workout &workout,
                         int ftp, bool enabled, qint64 nowMs)
{
    const bool running = s.state == WorkoutSnapshot::State::Running;
    if (running && s.intervalIndex >= 0 && s.intervalIndex < workout.intervals.size()) {
        if (s.telemetry.powerAvailable) {
            m_powerSum += s.telemetry.powerWatts;
            m_maxPower = qMax(m_maxPower, s.telemetry.powerWatts);
            ++m_powerCount;
        }
        if (s.telemetry.cadenceAvailable && s.telemetry.cadenceRpm > 0) {
            m_cadenceSum += s.telemetry.cadenceRpm;
            ++m_cadenceCount;
        }
    }
    if (enabled && s.state == WorkoutSnapshot::State::Finished && m_started && !m_finishAnnounced) {
        m_finishAnnounced = true;
        cancel();
        m_enabled = false;
        m_running = false;
        // Held back until the FINISH overlay (3 s) is gone so the subtitle is visible.
        const qint64 startAt = nowMs + 3100;
        enqueue({Kind::Warning, finishText(s.elapsedSeconds), startAt + 30000, -1, startAt}, nowMs);
        return;
    }
    if (!enabled || !running || s.intervalIndex < 0 || s.intervalIndex >= workout.intervals.size()) {
        if (m_enabled || m_running) cancel();
        if (running && s.intervalIndex >= 0 && s.intervalIndex < workout.intervals.size()) {
            m_started = true;
            m_interval = s.intervalIndex;
            m_lastHour = s.elapsedSeconds / 3600;
        }
        m_enabled = false;
        m_running = false;
        return;
    }
    const bool resumed = !m_running;
    const bool newInterval = s.intervalIndex != m_interval;
    m_enabled = true;
    m_running = true;
    m_nearEnd = s.interval.durationMeters <= 0 && s.intervalRemainingSeconds <= 22;
    if (newInterval) {
        discardIntervalMessages();
        m_interval = s.intervalIndex;
        m_previousRemaining = -1;
        m_warning = false;
        const int watts = qRound(s.targetPowerWatts);
        if (!m_started) {
            m_started = true;
            enqueue({Kind::Segment, phrase(QStringLiteral("start")), nowMs + 2500, m_interval}, nowMs);
            const QString key = s.interval.durationMeters > 0 ? QStringLiteral("first_distance") : QStringLiteral("first_timed");
            enqueue({Kind::Segment, phrase(key, 0, watts, durationText(s.interval.durationSeconds)),
                     nowMs + 12000, m_interval}, nowMs);
        } else {
            enqueue({Kind::Segment, phrase(QStringLiteral("segment"), 0, watts), nowMs + 6000, m_interval}, nowMs);
        }
    }

    const bool timed = s.interval.durationMeters <= 0;
    const int remaining = s.intervalRemainingSeconds;
    if (timed && !resumed && m_previousRemaining > 10 && remaining <= 10 && remaining >= 6 && !m_warning) {
        m_warning = true;
        const bool hasNext = s.intervalIndex + 1 < workout.intervals.size();
        QString key = QStringLiteral("final");
        int watts = 0;
        if (hasNext) {
            watts = qRound(workout.intervals.at(s.intervalIndex + 1).startPowerFraction * ftp);
            if (watts < qRound(s.targetPowerWatts)) key = QStringLiteral("recovery");
            else if (watts >= qRound(ftp * 0.9)) key = QStringLiteral("tough");
            else if (watts >= qRound(s.targetPowerWatts) + 10) key = QStringLiteral("harder");
            else key = QStringLiteral("steady");
        }
        enqueue({Kind::Warning, phrase(key, remaining, watts), nowMs + (remaining - 4) * 1000, m_interval},
                nowMs, m_current.kind == Kind::Milestone);
    }
    if (timed && remaining >= 1 && remaining <= 3 &&
        ((!resumed && m_previousRemaining > remaining) ||
         (newInterval && s.intervalElapsedSeconds == 0))) {
        m_pending.removeIf([](const Message &m) { return m.kind == Kind::Countdown; });
        // Schedule just before the nominal 900 ms hand-off. The first-interval
        // announcement may finish on the same poll tick; using an earlier due
        // time avoids leaving the countdown queued until a later workout update.
        const qint64 startAt = nowMs + 800;
        enqueue({Kind::Countdown, phrase(QStringLiteral("countdown"), remaining),
                 startAt + 2100, m_interval, startAt}, nowMs, true);
    }
    m_previousRemaining = remaining;

    const int hour = s.elapsedSeconds / 3600;
    if (hour > m_lastHour) {
        m_lastHour = hour;
        const QString key = hour == 1 ? QStringLiteral("hour_one")
            : hour == 2 ? QStringLiteral("hour_two") : QStringLiteral("hour_many");
        m_pending.append({Kind::Milestone, phrase(key, 0, 0, {}, hour), nowMs + 3600000, -1});
    }
    const bool nearEnd = m_nearEnd;
    if (!nearEnd && s.telemetry.powerAvailable && s.targetPowerWatts > 0 &&
        s.elapsedSeconds - m_lastCorrectionSeconds >= 30) {
        const double difference = s.telemetry.powerWatts - s.targetPowerWatts;
        if (difference <= -10 || difference >= 10) {
            if (m_ready() && m_pending.isEmpty()) {
                m_lastCorrectionSeconds = s.elapsedSeconds;
                enqueue({Kind::Correction, phrase(difference < 0 ? QStringLiteral("low") : QStringLiteral("high"),
                                                   0, qRound(s.targetPowerWatts)),
                         nowMs + 1000, m_interval}, nowMs);
            }
        }
    }
    poll(nowMs);
}
