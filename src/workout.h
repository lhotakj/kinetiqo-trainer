#pragma once
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QString>

struct WorkoutTextEvent {
    int offsetSeconds = 0;   // seconds from start of this interval
    int durationSeconds = 8; // display duration (default 8s)
    QString message;

    QJsonObject toJson() const {
        return {{"offset", offsetSeconds}, {"duration", durationSeconds}, {"message", message}};
    }
    static WorkoutTextEvent fromJson(const QJsonObject &o) {
        WorkoutTextEvent ev;
        ev.offsetSeconds = o.value("offset").toInt();
        ev.durationSeconds = qMax(1, o.value("duration").toInt(8));
        ev.message = o.value("message").toString();
        return ev;
    }
};

struct WorkoutInterval {
    QString name = QStringLiteral("");
    int durationSeconds = 0;
    double startPowerFraction = 0.0;
    double endPowerFraction = 0.0;
    int cadenceTargetRpm = 0;
    int cadenceMinRpm = 0;
    int cadenceMaxRpm = 0;
    // Distance-based FIT steps use metres and advance from measured trainer speed.
    double durationMeters = 0.0;
    bool isFreeRide = false;
    QList<WorkoutTextEvent> textEvents;
    QJsonObject toJson() const {
        QJsonObject obj{{"name", name}, {"duration", durationSeconds}, {"distance", durationMeters},
                        {"startPower", startPowerFraction}, {"endPower", endPowerFraction},
                        {"cadence", cadenceTargetRpm}, {"cadenceMin", cadenceMinRpm},
                        {"cadenceMax", cadenceMaxRpm}};
        if (isFreeRide) obj.insert("freeRide", true);
        if (!textEvents.isEmpty()) {
            QJsonArray arr;
            for (const auto &ev : textEvents) arr.append(ev.toJson());
            obj.insert("textEvents", arr);
        }
        return obj;
    }
    static WorkoutInterval fromJson(const QJsonObject &o) {
        WorkoutInterval interval;
        interval.name = o.value("name").toString();
        interval.durationSeconds = o.value("duration").toInt();
        interval.durationMeters = o.value("distance").toDouble();
        interval.startPowerFraction = o.value("startPower").toDouble();
        interval.endPowerFraction = o.value("endPower").toDouble();
        interval.cadenceTargetRpm = o.value("cadence").toInt();
        interval.cadenceMinRpm = o.value("cadenceMin").toInt();
        interval.cadenceMaxRpm = o.value("cadenceMax").toInt();
        interval.isFreeRide = o.value("freeRide").toBool(false);
        for (const auto &v : o.value("textEvents").toArray()) {
            if (v.isObject()) interval.textEvents.append(WorkoutTextEvent::fromJson(v.toObject()));
        }
        return interval;
    }
};

struct Workout {
    qint64 id = 0;
    QString name = QStringLiteral("");
    QString description = QStringLiteral("");
    QString sourcePath = QStringLiteral("");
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

struct ActivitySample {
    qint64 timestampSec = 0;
    int elapsedSec = 0;
    int intervalIndex = -1;
    double powerWatts = 0.0;
    double targetPowerWatts = 0.0;
    int cadenceRpm = 0;
    int heartRateBpm = 0;
    double speedKmh = 0.0;
    double distanceMeters = 0.0;
    double caloriesKcal = 0.0;
    bool hasPower = false;
    bool hasCadence = false;
    bool hasHeartRate = false;
    QList<double> rrIntervalsMs;
    double respirationRateBrpm = 0.0;
    bool hasRespirationRate = false;
    double latitude = 0.0;
    double longitude = 0.0;
    double elevationMeters = 0.0;
    bool hasPosition = false;
    bool hasElevation = false;

    QJsonObject toJson() const {
        return {{"ts", static_cast<double>(timestampSec)},
                {"el", elapsedSec},
                {"iv", intervalIndex},
                {"p", powerWatts},
                {"tp", targetPowerWatts},
                {"c", cadenceRpm},
                {"hr", heartRateBpm},
                {"spd", speedKmh},
                {"dist", distanceMeters},
                {"kcal", caloriesKcal},
                {"hp", hasPower},
                {"hc", hasCadence},
                {"hh", hasHeartRate},
                {"rr", [&] { QJsonArray a; for (double v : rrIntervalsMs) a.append(v); return a; }()},
                {"resp", respirationRateBrpm}, {"hresp", hasRespirationRate},
                {"lat", latitude}, {"lon", longitude}, {"ele", elevationMeters},
                {"hpos", hasPosition}, {"hele", hasElevation}};
    }
    static ActivitySample fromJson(const QJsonObject &o) {
        ActivitySample s;
        s.timestampSec = static_cast<qint64>(o.value("ts").toDouble());
        s.elapsedSec = o.value("el").toInt();
        s.intervalIndex = o.value("iv").toInt(-1);
        s.powerWatts = o.value("p").toDouble();
        s.targetPowerWatts = o.value("tp").toDouble();
        s.cadenceRpm = o.value("c").toInt();
        s.heartRateBpm = o.value("hr").toInt();
        s.speedKmh = o.value("spd").toDouble();
        s.distanceMeters = o.value("dist").toDouble();
        s.caloriesKcal = o.value("kcal").toDouble();
        s.hasPower = o.value("hp").toBool();
        s.hasCadence = o.value("hc").toBool();
        s.hasHeartRate = o.value("hh").toBool();
        for (const auto &v : o.value("rr").toArray()) if (v.isDouble() && v.toDouble() >= 250.0 && v.toDouble() <= 2500.0) s.rrIntervalsMs.append(v.toDouble());
        s.respirationRateBrpm = o.value("resp").toDouble();
        s.hasRespirationRate = o.value("hresp").toBool();
        s.latitude = o.value("lat").toDouble();
        s.longitude = o.value("lon").toDouble();
        s.elevationMeters = o.value("ele").toDouble();
        s.hasPosition = o.value("hpos").toBool();
        s.hasElevation = o.value("hele").toBool();
        return s;
    }
};

struct ActivityLap {
    int lapIndex = 0;
    QString name = QStringLiteral("");
    qint64 startTimeSec = 0;
    int totalElapsedSec = 0;
    int totalTimerSec = 0;
    double distanceMeters = 0.0;
    double avgPowerWatts = 0.0;
    double maxPowerWatts = 0.0;
    int avgHeartRate = 0;
    int maxHeartRate = 0;
    int avgCadence = 0;
    int maxCadence = 0;
    double avgSpeedKmh = 0.0;
    double maxSpeedKmh = 0.0;

    QJsonObject toJson() const {
        return {{"idx", lapIndex},
                {"name", name},
                {"st", static_cast<double>(startTimeSec)},
                {"el", totalElapsedSec},
                {"tm", totalTimerSec},
                {"dist", distanceMeters},
                {"ap", avgPowerWatts},
                {"mp", maxPowerWatts},
                {"ahr", avgHeartRate},
                {"mhr", maxHeartRate},
                {"ac", avgCadence},
                {"mc", maxCadence},
                {"aspd", avgSpeedKmh},
                {"mspd", maxSpeedKmh}};
    }
    static ActivityLap fromJson(const QJsonObject &o) {
        ActivityLap l;
        l.lapIndex = o.value("idx").toInt();
        l.name = o.value("name").toString();
        l.startTimeSec = static_cast<qint64>(o.value("st").toDouble());
        l.totalElapsedSec = o.value("el").toInt();
        l.totalTimerSec = o.value("tm").toInt();
        l.distanceMeters = o.value("dist").toDouble();
        l.avgPowerWatts = o.value("ap").toDouble();
        l.maxPowerWatts = o.value("mp").toDouble();
        l.avgHeartRate = o.value("ahr").toInt();
        l.maxHeartRate = o.value("mhr").toInt();
        l.avgCadence = o.value("ac").toInt();
        l.maxCadence = o.value("mc").toInt();
        l.avgSpeedKmh = o.value("aspd").toDouble();
        l.maxSpeedKmh = o.value("mspd").toDouble();
        return l;
    }
};

struct RecordedActivity {
    qint64 id = 0;
    qint64 workoutId = 0;
    QString workoutName = QStringLiteral("");
    qint64 startedAtSec = 0;
    qint64 endedAtSec = 0;
    int durationSeconds = 0;
    int elapsedSeconds = 0;
    int ftpWatts = 200;
    double avgPowerWatts = 0.0;
    double maxPowerWatts = 0.0;
    double normalizedPowerWatts = 0.0;
    double intensityFactor = 0.0;
    double tss = 0.0;
    double totalWorkKj = 0.0;
    int avgHeartRate = 0;
    int maxHeartRate = 0;
    int avgCadence = 0;
    int maxCadence = 0;
    double avgSpeedKmh = 0.0;
    double maxSpeedKmh = 0.0;
    double distanceMeters = 0.0;
    // Route metadata is stored as a snapshot so historical activities remain
    // understandable even after the source route is renamed or deleted.
    qint64 routeId = 0;
    QString routeName;
    double routeDistanceMeters = 0.0;
    double routeCompletedDistanceMeters = 0.0;
    double routeAscentMeters = 0.0;
    double routeDescentMeters = 0.0;
    QList<ActivitySample> samples;
    QList<ActivityLap> laps;

    QJsonArray samplesToJson() const {
        QJsonArray result;
        for (const auto &s : samples) result.append(s.toJson());
        return result;
    }
    static QList<ActivitySample> samplesFromJson(const QString &json) {
        QList<ActivitySample> result;
        const auto array = QJsonDocument::fromJson(json.toUtf8()).array();
        for (const auto &v : array)
            if (v.isObject()) result.append(ActivitySample::fromJson(v.toObject()));
        return result;
    }
    QJsonArray lapsToJson() const {
        QJsonArray result;
        for (const auto &l : laps) result.append(l.toJson());
        return result;
    }
    static QList<ActivityLap> lapsFromJson(const QString &json) {
        QList<ActivityLap> result;
        const auto array = QJsonDocument::fromJson(json.toUtf8()).array();
        for (const auto &v : array)
            if (v.isObject()) result.append(ActivityLap::fromJson(v.toObject()));
        return result;
    }
    QJsonObject toJson() const {
        return {
            {"workoutId", static_cast<double>(workoutId)},
            {"workoutName", workoutName},
            {"startedAtSec", static_cast<double>(startedAtSec)},
            {"endedAtSec", static_cast<double>(endedAtSec)},
            {"durationSeconds", durationSeconds},
            {"elapsedSeconds", elapsedSeconds},
            {"ftpWatts", ftpWatts},
            {"avgPowerWatts", avgPowerWatts},
            {"maxPowerWatts", maxPowerWatts},
            {"normalizedPowerWatts", normalizedPowerWatts},
            {"intensityFactor", intensityFactor},
            {"tss", tss},
            {"totalWorkKj", totalWorkKj},
            {"avgHeartRate", avgHeartRate},
            {"maxHeartRate", maxHeartRate},
            {"avgCadence", avgCadence},
            {"maxCadence", maxCadence},
            {"avgSpeedKmh", avgSpeedKmh},
            {"maxSpeedKmh", maxSpeedKmh},
            {"distanceMeters", distanceMeters},
            {"routeId", static_cast<double>(routeId)},
            {"routeName", routeName},
            {"routeDistanceMeters", routeDistanceMeters},
            {"routeCompletedDistanceMeters", routeCompletedDistanceMeters},
            {"routeAscentMeters", routeAscentMeters},
            {"routeDescentMeters", routeDescentMeters},
            {"samples", samplesToJson()},
            {"laps", lapsToJson()}
        };
    }
    static RecordedActivity fromJson(const QJsonObject &o) {
        RecordedActivity a;
        a.workoutId = static_cast<qint64>(o.value("workoutId").toDouble());
        a.workoutName = o.value("workoutName").toString();
        a.startedAtSec = static_cast<qint64>(o.value("startedAtSec").toDouble());
        a.endedAtSec = static_cast<qint64>(o.value("endedAtSec").toDouble());
        a.durationSeconds = o.value("durationSeconds").toInt();
        a.elapsedSeconds = o.value("elapsedSeconds").toInt();
        a.ftpWatts = o.value("ftpWatts").toInt(200);
        a.avgPowerWatts = o.value("avgPowerWatts").toDouble();
        a.maxPowerWatts = o.value("maxPowerWatts").toDouble();
        a.normalizedPowerWatts = o.value("normalizedPowerWatts").toDouble();
        a.intensityFactor = o.value("intensityFactor").toDouble();
        a.tss = o.value("tss").toDouble();
        a.totalWorkKj = o.value("totalWorkKj").toDouble();
        a.avgHeartRate = o.value("avgHeartRate").toInt();
        a.maxHeartRate = o.value("maxHeartRate").toInt();
        a.avgCadence = o.value("avgCadence").toInt();
        a.maxCadence = o.value("maxCadence").toInt();
        a.avgSpeedKmh = o.value("avgSpeedKmh").toDouble();
        a.maxSpeedKmh = o.value("maxSpeedKmh").toDouble();
        a.distanceMeters = o.value("distanceMeters").toDouble();
        a.routeId = static_cast<qint64>(o.value("routeId").toDouble());
        a.routeName = o.value("routeName").toString();
        a.routeDistanceMeters = o.value("routeDistanceMeters").toDouble();
        a.routeCompletedDistanceMeters = o.value("routeCompletedDistanceMeters").toDouble();
        a.routeAscentMeters = o.value("routeAscentMeters").toDouble();
        a.routeDescentMeters = o.value("routeDescentMeters").toDouble();
        for (const auto &v : o.value("samples").toArray())
            if (v.isObject()) a.samples.append(ActivitySample::fromJson(v.toObject()));
        for (const auto &v : o.value("laps").toArray())
            if (v.isObject()) a.laps.append(ActivityLap::fromJson(v.toObject()));
        return a;
    }
};
