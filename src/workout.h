#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>

struct WorkoutInterval {
    QString name;
    int durationSeconds = 0;
    double startPowerFraction = 0.0;
    double endPowerFraction = 0.0;
    int cadenceTargetRpm = 0;
    QJsonObject toJson() const {
        return {{ "name", name }, { "duration", durationSeconds },
                { "startPower", startPowerFraction }, { "endPower", endPowerFraction },
                { "cadence", cadenceTargetRpm }};
    }
    static WorkoutInterval fromJson(const QJsonObject &o) {
        return {o.value("name").toString(), o.value("duration").toInt(),
                o.value("startPower").toDouble(), o.value("endPower").toDouble(),
                o.value("cadence").toInt()};
    }
};

struct Workout {
    qint64 id = 0;
    QString name;
    QString description;
    QString sourcePath;
    int durationSeconds = 0;
    QList<WorkoutInterval> intervals;

    QJsonArray intervalsToJson() const {
        QJsonArray result;
        for (const auto &interval : intervals) result.append(interval.toJson());
        return result;
    }
    static QList<WorkoutInterval> intervalsFromJson(const QString &json) {
        QList<WorkoutInterval> result;
        const auto array = QJsonDocument::fromJson(json.toUtf8()).array();
        for (const auto &value : array)
            if (value.isObject()) result.append(WorkoutInterval::fromJson(value.toObject()));
        return result;
    }
};
