#include "voicecoach.h"
#include "routerideengine.h"

#include <QDebug>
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
                              QStringLiteral("{cadence}"), QStringLiteral("{value}"),
                              QStringLiteral("{segment}"), QStringLiteral("{distance}"),
                              QStringLiteral("{grade}"), QStringLiteral("{approach}")};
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
    m_previewIndex = 0;
    return true;
}

static QString fillTemplate(QString text, const QHash<QString, QString> &values)
{
    for (auto it = values.cbegin(); it != values.cend(); ++it)
        text.replace(QLatin1Char('{') + it.key() + QLatin1Char('}'), it.value());
    return text;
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
    const QString text = choices.at(QRandomGenerator::global()->bounded(static_cast<int>(choices.size())));
    return fillTemplate(text, values);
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
    m_routeLastSegment = -1;
    m_routeAnnouncedUpcoming = -1;
    m_routeAnnouncedSummit = -1;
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
    m_pending.removeIf([](const Message &m) {
        if (m.kind != Kind::Milestone) {
            qDebug() << "[VoiceCoach] Discarding interval message kind=" << static_cast<int>(m.kind)
                     << "interval=" << m.interval;
            return true;
        }
        return false;
    });
}

void VoiceCoach::enqueue(const Message &message, qint64 nowMs, bool interrupt)
{
    if (message.text.isEmpty()) return;
    qDebug() << "[VoiceCoach] Enqueue kind=" << static_cast<int>(message.kind)
             << "interval=" << message.interval << "startAt=" << message.startAt
             << "expires=" << message.expires << "interrupt=" << interrupt;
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
    m_pending.removeIf([nowMs](const Message &m) {
        if (m.expires <= nowMs) {
            qDebug() << "[VoiceCoach] Expired message kind=" << static_cast<int>(m.kind)
                     << "interval=" << m.interval << "nowMs=" << nowMs << "expires=" << m.expires;
            return true;
        }
        return false;
    });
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
    qDebug() << "[VoiceCoach] Speaking kind=" << static_cast<int>(message.kind)
             << "interval=" << message.interval << "text=" << message.text;
    if (m_speak(message.text)) m_current = message;
}

void VoiceCoach::countdown(int number, qint64 nowMs)
{
    if (number < 1 || number > 3) return;
    m_pending.removeIf([](const Message &m) { return m.kind == Kind::Countdown; });
    // Speak the number as it appears; it is stale once the next number is shown.
    enqueue({Kind::Countdown, phrase(QStringLiteral("countdown"), number), nowMs + 1000, -1, nowMs}, nowMs, true);
}

bool VoiceCoach::busy() const
{
    return !m_pending.isEmpty() || (m_current.kind != Kind::None && !m_ready());
}

QString VoiceCoach::previewText()
{
    struct Entry {
        QString key;
        QString text;
        int variant = 0;
    };
    static const QStringList previewKeys{
        QStringLiteral("first_timed"),
        QStringLiteral("first_distance"),
        QStringLiteral("recovery"),
        QStringLiteral("harder"),
        QStringLiteral("tough"),
        QStringLiteral("steady"),
        QStringLiteral("final"),
        QStringLiteral("segment"),
        QStringLiteral("low"),
        QStringLiteral("high"),
        QStringLiteral("hour_one"),
        QStringLiteral("hour_two"),
        QStringLiteral("hour_many"),
        QStringLiteral("finished"),
        QStringLiteral("summary"),
        QStringLiteral("summary_time"),
        QStringLiteral("summary_cadence"),
        QStringLiteral("start"),
        QStringLiteral("countdown"),
    };

    QList<Entry> entries;
    for (const QString &key : previewKeys) {
        const QStringList choices = m_phrases.value(key);
        for (int i = 0; i < choices.size(); ++i)
            entries.append({key, choices.at(i), i});
    }
    if (entries.isEmpty())
        return {};

    const int index = m_previewIndex % entries.size();
    m_previewIndex = (index + 1) % entries.size();
    const Entry &selected = entries.at(index);

    const bool isSummary = selected.key == QStringLiteral("summary") ||
                           selected.key == QStringLiteral("summary_time");
    static constexpr int intervalDurations[] = {150, 300, 90, 240};
    static constexpr int rideDurations[] = {5400, 7200, 4500, 6300};
    static constexpr int steadyWatts[] = {180, 210, 235, 195};
    static constexpr int harderWatts[] = {260, 290, 310, 275};
    static constexpr int toughWatts[] = {450, 600, 520, 580};
    static constexpr int lowWatts[] = {220, 240, 200, 250};
    static constexpr int highWatts[] = {175, 190, 165, 205};
    static constexpr int avgWattsList[] = {215, 230, 195, 245};
    static constexpr int maxWattsList[] = {580, 600, 540, 595};
    static constexpr int cadences[] = {88, 92, 85, 90};
    static constexpr int warningSeconds[] = {10, 8, 9, 7};

    const int v = selected.variant % 4;
    int watts = steadyWatts[v];
    if (selected.key == QStringLiteral("harder")) watts = harderWatts[v];
    else if (selected.key == QStringLiteral("tough")) watts = toughWatts[v];
    else if (selected.key == QStringLiteral("low")) watts = lowWatts[v];
    else if (selected.key == QStringLiteral("high")) watts = highWatts[v];

    const int seconds = selected.key == QStringLiteral("countdown") ? 3 : warningSeconds[v];
    const QString duration = isSummary
        ? rideDurationText(rideDurations[v])
        : durationText(intervalDurations[v]);

    return fillTemplate(selected.text, {
        {QStringLiteral("seconds"), QString::number(seconds)},
        {QStringLiteral("watts"), QString::number(watts)},
        {QStringLiteral("duration"), duration},
        {QStringLiteral("hours"), durationUnit(QStringLiteral("hour"), 3)},
        {QStringLiteral("avg_watts"), QString::number(avgWattsList[v])},
        {QStringLiteral("max_watts"), QString::number(maxWattsList[v])},
        {QStringLiteral("cadence"), QString::number(cadences[v])},
    });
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
            // Preserve initial workout and first-interval announcements across slow TTS startup;
            // discardIntervalMessages() still drops them if the interval ends first.
            enqueue({Kind::Segment, phrase(QStringLiteral("start")), nowMs + 30000, m_interval}, nowMs);
            const QString key = s.interval.durationMeters > 0 ? QStringLiteral("first_distance") : QStringLiteral("first_timed");
            enqueue({Kind::Segment, phrase(key, 0, watts, durationText(s.interval.durationSeconds)),
                     nowMs + 30000, m_interval}, nowMs);
        } else {
            enqueue({Kind::Segment, phrase(QStringLiteral("segment"), 0, watts), nowMs + 30000, m_interval}, nowMs);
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

void VoiceCoach::observeRoute(const RouteRideSnapshot &snapshot, const GpxRoute &route,
                              bool enabled, qint64 nowMs)
{
    m_enabled = enabled;
    if (!enabled) {
        if (m_running) cancel();
        m_running = false;
        return;
    }
    if (snapshot.state != RouteRideSnapshot::State::Running) {
        m_running = false;
        poll(nowMs);
        return;
    }
    m_running = true;

    const auto isClimb = [](TerrainKind kind) {
        return kind == TerrainKind::GentleClimb || kind == TerrainKind::Climb ||
               kind == TerrainKind::HardClimb || kind == TerrainKind::SteepClimb;
    };
    const auto formatDistance = [this](double meters) {
        if (meters >= 1000.0) {
            const QString val = QString::number(meters / 1000.0, 'f', 1);
            const QString tmpl = fill(QStringLiteral("route_distance_km"), {{QStringLiteral("value"), val}});
            return tmpl.isEmpty() ? QStringLiteral("%1 kilometers").arg(val) : tmpl;
        }
        const QString val = QString::number(qMax(50, qRound(meters / 50.0) * 50));
        const QString tmpl = fill(QStringLiteral("route_distance_m"), {{QStringLiteral("value"), val}});
        return tmpl.isEmpty() ? QStringLiteral("%1 meters").arg(val) : tmpl;
    };
    const auto segmentLabel = [this](TerrainKind kind) {
        QString key;
        QString fallback;
        switch (kind) {
        case TerrainKind::GentleClimb:
            key = QStringLiteral("route_segment_gentle_climb");
            fallback = QStringLiteral("a gentle climb");
            break;
        case TerrainKind::Climb:
            key = QStringLiteral("route_segment_climb");
            fallback = QStringLiteral("a climb");
            break;
        case TerrainKind::HardClimb:
            key = QStringLiteral("route_segment_hard_climb");
            fallback = QStringLiteral("a hard climb");
            break;
        case TerrainKind::SteepClimb:
            key = QStringLiteral("route_segment_steep_climb");
            fallback = QStringLiteral("a steep climb");
            break;
        case TerrainKind::Descent:
            key = QStringLiteral("route_segment_descent");
            fallback = QStringLiteral("a descent");
            break;
        default:
            key = QStringLiteral("route_segment_flat");
            fallback = QStringLiteral("a flat section");
            break;
        }
        const QString localized = fill(key, {});
        return localized.isEmpty() ? fallback : localized;
    };
    const auto climbKey = [](TerrainKind kind) {
        switch (kind) {
        case TerrainKind::GentleClimb: return QStringLiteral("route_climb_gentle");
        case TerrainKind::Climb: return QStringLiteral("route_climb_moderate");
        case TerrainKind::HardClimb: return QStringLiteral("route_climb_hard");
        case TerrainKind::SteepClimb: return QStringLiteral("route_climb_steep");
        default: return QStringLiteral("route_climb_moderate");
        }
    };

    if (!m_started) {
        m_started = true;
        if (snapshot.currentSegmentIndex >= 0 && snapshot.currentSegmentIndex < route.segments.size()) {
            m_routeLastSegment = snapshot.currentSegmentIndex;
            const RouteSegment &seg = route.segments.at(snapshot.currentSegmentIndex);
            const QHash<QString, QString> vals{
                {QStringLiteral("segment"), segmentLabel(seg.kind)},
                {QStringLiteral("distance"), formatDistance(seg.lengthMeters())},
                {QStringLiteral("grade"), QString::number(seg.averageGradePercent, 'f', 1)}
            };
            if (isClimb(seg.kind)) {
                QString text = fill(QStringLiteral("route_start_climb"), vals);
                if (text.isEmpty()) {
                    text = QStringLiteral("Let's start with %1 for %2 with %3 percent average.")
                        .arg(vals.value(QStringLiteral("segment")),
                             vals.value(QStringLiteral("distance")),
                             vals.value(QStringLiteral("grade")));
                }
                enqueue({Kind::Segment, text, nowMs + 15000, snapshot.currentSegmentIndex}, nowMs);
            } else {
                QString text = fill(QStringLiteral("route_start"), vals);
                if (text.isEmpty()) {
                    text = QStringLiteral("Let's start with %1 for %2.")
                        .arg(vals.value(QStringLiteral("segment")),
                             vals.value(QStringLiteral("distance")));
                }
                enqueue({Kind::Segment, text, nowMs + 15000, snapshot.currentSegmentIndex}, nowMs);
            }
        }
        poll(nowMs);
        return;
    }

    if (!route.hasElevation) {
        poll(nowMs);
        return;
    }

    if (snapshot.currentSegmentIndex >= 0 && snapshot.currentSegmentIndex < route.segments.size() &&
        snapshot.currentSegmentIndex != m_routeLastSegment) {
        m_routeLastSegment = snapshot.currentSegmentIndex;
        const RouteSegment &seg = route.segments.at(snapshot.currentSegmentIndex);
        const QHash<QString, QString> vals{
            {QStringLiteral("segment"), segmentLabel(seg.kind)},
            {QStringLiteral("distance"), formatDistance(seg.lengthMeters())},
            {QStringLiteral("grade"), QString::number(seg.averageGradePercent, 'f', 1)},
            {QStringLiteral("approach"), formatDistance(0)}
        };
        if (seg.kind == TerrainKind::Descent && seg.lengthMeters() >= 250.0) {
            QString text = fill(QStringLiteral("route_descent"), vals);
            if (text.isEmpty()) {
                text = QStringLiteral("Descent for %1 at %2 percent.")
                    .arg(vals.value(QStringLiteral("distance")),
                         vals.value(QStringLiteral("grade")));
            }
            enqueue({Kind::Segment, text, nowMs + 15000, snapshot.currentSegmentIndex}, nowMs);
        } else if (seg.kind == TerrainKind::Flat && seg.lengthMeters() >= 400.0) {
            QString text = fill(QStringLiteral("route_flat"), vals);
            if (text.isEmpty()) {
                text = QStringLiteral("Flat section for %1.").arg(vals.value(QStringLiteral("distance")));
            }
            enqueue({Kind::Segment, text, nowMs + 15000, snapshot.currentSegmentIndex}, nowMs);
        }
    }

    if (snapshot.currentSegmentIndex >= 0 && snapshot.currentSegmentIndex < route.segments.size()) {
        const RouteSegment &seg = route.segments.at(snapshot.currentSegmentIndex);
        const double remainingInSeg = seg.endDistanceMeters - snapshot.routePositionMeters;
        if (isClimb(seg.kind) && seg.lengthMeters() >= 300.0 &&
            remainingInSeg > 30.0 && remainingInSeg <= 160.0 &&
            m_routeAnnouncedSummit != snapshot.currentSegmentIndex) {
            m_routeAnnouncedSummit = snapshot.currentSegmentIndex;
            const QString distStr = formatDistance(remainingInSeg);
            QString text = fill(QStringLiteral("route_summit"), {{QStringLiteral("distance"), distStr}});
            if (text.isEmpty()) text = QStringLiteral("Summit in %1.").arg(distStr);
            enqueue({Kind::Milestone, text, nowMs + 12000, snapshot.currentSegmentIndex}, nowMs);
        }
    }

    if (snapshot.nextSegmentIndex >= 0 && snapshot.nextSegmentIndex < route.segments.size() &&
        snapshot.nextSegmentIndex != m_routeAnnouncedUpcoming &&
        snapshot.distanceToNextSegmentMeters > 50.0 &&
        snapshot.distanceToNextSegmentMeters <= 300.0) {
        const RouteSegment &next = route.segments.at(snapshot.nextSegmentIndex);
        if (isClimb(next.kind) && next.lengthMeters() >= 150.0) {
            m_routeAnnouncedUpcoming = snapshot.nextSegmentIndex;
            const QHash<QString, QString> vals{
                {QStringLiteral("approach"), formatDistance(snapshot.distanceToNextSegmentMeters)},
                {QStringLiteral("distance"), formatDistance(next.lengthMeters())},
                {QStringLiteral("grade"), QString::number(next.averageGradePercent, 'f', 1)}
            };
            QString text = fill(climbKey(next.kind), vals);
            if (text.isEmpty()) {
                text = QStringLiteral("Climb ahead in %1 for %2 at %3 percent.")
                    .arg(vals.value(QStringLiteral("approach")),
                         vals.value(QStringLiteral("distance")),
                         vals.value(QStringLiteral("grade")));
            }
            enqueue({Kind::Segment, text, nowMs + 15000, snapshot.nextSegmentIndex}, nowMs);
        }
    }

    poll(nowMs);
}
