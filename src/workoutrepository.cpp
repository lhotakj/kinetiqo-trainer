#include "workoutrepository.h"
#include <QDir>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>
#include <QDebug>
WorkoutRepository::WorkoutRepository()
    : m_connectionName("kinetiqo-" + QUuid::createUuid().toString(QUuid::WithoutBraces))
{
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);
    m_databasePath = dataDir + "/kinetiqo-trainer.sqlite";
    m_db = QSqlDatabase::addDatabase("QSQLITE", m_connectionName);
    m_db.setDatabaseName(m_databasePath);
    QString error;
    if (!m_db.open() || !initialize(&error))
        qWarning("Kinetiqo database initialization failed: %s", qPrintable(error.isEmpty() ? m_db.lastError().text() : error));
}
WorkoutRepository::~WorkoutRepository()
{
    const QString name = m_connectionName;
    m_db.close();
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(name);
}
bool WorkoutRepository::isOpen() const { return m_db.isOpen(); }
QString WorkoutRepository::errorString() const { return m_db.lastError().text(); }
QString WorkoutRepository::databasePath() const { return m_databasePath; }
bool WorkoutRepository::initialize(QString *error)
{
    QSqlQuery query(m_db);
    const QStringList statements = {
        "CREATE TABLE IF NOT EXISTS workouts (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, description TEXT NOT NULL DEFAULT '', source_path TEXT NOT NULL DEFAULT '', duration_seconds INTEGER NOT NULL DEFAULT 0, created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)",
        "CREATE TABLE IF NOT EXISTS settings (key TEXT PRIMARY KEY, value TEXT NOT NULL)",
        "CREATE TABLE IF NOT EXISTS workout_intervals (workout_id INTEGER PRIMARY KEY, intervals_json TEXT NOT NULL DEFAULT '[]', FOREIGN KEY(workout_id) REFERENCES workouts(id) ON DELETE CASCADE)",
        "CREATE TABLE IF NOT EXISTS activities ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT, "
        "workout_id INTEGER NOT NULL DEFAULT 0, "
        "workout_name TEXT NOT NULL DEFAULT '', "
        "started_at INTEGER NOT NULL DEFAULT 0, "
        "ended_at INTEGER NOT NULL DEFAULT 0, "
        "duration_seconds INTEGER NOT NULL DEFAULT 0, "
        "elapsed_seconds INTEGER NOT NULL DEFAULT 0, "
        "ftp_watts INTEGER NOT NULL DEFAULT 200, "
        "avg_power_watts REAL NOT NULL DEFAULT 0, "
        "max_power_watts REAL NOT NULL DEFAULT 0, "
        "normalized_power_watts REAL NOT NULL DEFAULT 0, "
        "intensity_factor REAL NOT NULL DEFAULT 0, "
        "tss REAL NOT NULL DEFAULT 0, "
        "total_work_kj REAL NOT NULL DEFAULT 0, "
        "avg_heart_rate INTEGER NOT NULL DEFAULT 0, "
        "max_heart_rate INTEGER NOT NULL DEFAULT 0, "
        "avg_cadence INTEGER NOT NULL DEFAULT 0, "
        "max_cadence INTEGER NOT NULL DEFAULT 0, "
        "avg_speed_kmh REAL NOT NULL DEFAULT 0, "
        "max_speed_kmh REAL NOT NULL DEFAULT 0, "
        "distance_meters REAL NOT NULL DEFAULT 0, "
        "samples_json TEXT NOT NULL DEFAULT '[]', "
        "laps_json TEXT NOT NULL DEFAULT '[]', "
        "created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP, "
        "FOREIGN KEY(workout_id) REFERENCES workouts(id) ON DELETE CASCADE)"
    };
    for (const QString &statement : statements) {
        if (!query.exec(statement)) { if (error) *error = query.lastError().text(); return false; }
    }
    query.prepare("INSERT OR IGNORE INTO settings(key, value) VALUES('ftp', '200')");
    if (!query.exec()) { if (error) *error = query.lastError().text(); return false; }
    return true;
}
QList<Workout> WorkoutRepository::workouts(QString *error) const
{
    QList<Workout> result;
    if (!m_db.isOpen()) { if (error) *error = m_db.lastError().text(); return result; }
    QSqlQuery query(m_db);
    if (!query.exec("SELECT w.id,w.name,w.description,w.source_path,w.duration_seconds,COALESCE(i.intervals_json,'[]') FROM workouts w LEFT JOIN workout_intervals i ON i.workout_id=w.id ORDER BY w.created_at DESC,w.id DESC")) {
        if (error) *error = query.lastError().text(); return result;
    }
    while (query.next()) {
        Workout w;
        w.id=query.value(0).toLongLong(); w.name=query.value(1).toString();
        w.description=query.value(2).toString(); w.sourcePath=query.value(3).toString();
        w.durationSeconds=query.value(4).toInt();
        w.intervals=Workout::intervalsFromJson(query.value(5).toString());
        result.append(w);
    }
    return result;
}
bool WorkoutRepository::addWorkout(const Workout &workout, QString *error)
{
    if (!m_db.transaction()) { if (error) *error=m_db.lastError().text(); return false; }
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO workouts(name,description,source_path,duration_seconds) VALUES(?,?,?,?)");
    query.addBindValue(workout.name); query.addBindValue(workout.description);
    query.addBindValue(workout.sourcePath); query.addBindValue(workout.durationSeconds);
    if (!query.exec()) { if(error)*error=query.lastError().text(); m_db.rollback(); return false; }
    const qint64 id=query.lastInsertId().toLongLong();
    QSqlQuery intervals(m_db);
    intervals.prepare("INSERT INTO workout_intervals(workout_id,intervals_json) VALUES(?,?)");
    intervals.addBindValue(id);
    intervals.addBindValue(QString::fromUtf8(QJsonDocument(workout.intervalsToJson()).toJson(QJsonDocument::Compact)));
    if (!intervals.exec() || !m_db.commit()) {
        if(error)*error=intervals.lastError().text().isEmpty()?m_db.lastError().text():intervals.lastError().text();
        m_db.rollback(); return false;
    }
    return true;
}
bool WorkoutRepository::updateWorkout(const Workout &workout, QString *error)
{
    if (workout.id <= 0) { if (error) *error = QStringLiteral("Invalid workout ID."); return false; }
    if (!m_db.transaction()) { if (error) *error = m_db.lastError().text(); return false; }
    QSqlQuery query(m_db);
    query.prepare("UPDATE workouts SET name=?, description=?, source_path=?, duration_seconds=? WHERE id=?");
    query.addBindValue(workout.name);
    query.addBindValue(workout.description);
    query.addBindValue(workout.sourcePath);
    query.addBindValue(workout.durationSeconds);
    query.addBindValue(workout.id);
    if (!query.exec()) {
        if (error) *error = query.lastError().text();
        m_db.rollback();
        return false;
    }
    QSqlQuery intervals(m_db);
    intervals.prepare("INSERT INTO workout_intervals(workout_id,intervals_json) VALUES(?,?) ON CONFLICT(workout_id) DO UPDATE SET intervals_json=excluded.intervals_json");
    intervals.addBindValue(workout.id);
    intervals.addBindValue(QString::fromUtf8(QJsonDocument(workout.intervalsToJson()).toJson(QJsonDocument::Compact)));
    if (!intervals.exec() || !m_db.commit()) {
        if (error) *error = intervals.lastError().text().isEmpty() ? m_db.lastError().text() : intervals.lastError().text();
        m_db.rollback();
        return false;
    }
    return true;
}
bool WorkoutRepository::deleteWorkout(qint64 workoutId, QString *error)
{
    if (workoutId <= 0) { if (error) *error = QStringLiteral("Invalid workout ID."); return false; }
    if (!m_db.transaction()) { if (error) *error = m_db.lastError().text(); return false; }
    QSqlQuery q(m_db);
    for (const char *sql : {
             "DELETE FROM activities WHERE workout_id=?",
             "DELETE FROM workout_intervals WHERE workout_id=?",
             "DELETE FROM workouts WHERE id=?"}) {
        q.prepare(QString::fromLatin1(sql));
        q.addBindValue(workoutId);
        if (!q.exec()) {
            if (error) *error = q.lastError().text();
            m_db.rollback();
            return false;
        }
    }
    if (!m_db.commit()) {
        if (error) *error = m_db.lastError().text();
        m_db.rollback();
        return false;
    }
    return true;
}
bool WorkoutRepository::workoutById(qint64 id, Workout *workout, QString *error) const
{
    if (!workout) { if(error)*error="No workout output provided."; return false; }
    QSqlQuery q(m_db);
    q.prepare("SELECT w.id,w.name,w.description,w.source_path,w.duration_seconds,COALESCE(i.intervals_json,'[]') FROM workouts w LEFT JOIN workout_intervals i ON i.workout_id=w.id WHERE w.id=?");
    q.addBindValue(id);
    if(!q.exec() || !q.next()) { if(error)*error=q.lastError().text().isEmpty()?"Workout not found.":q.lastError().text(); return false; }
    workout->id=q.value(0).toLongLong(); workout->name=q.value(1).toString();
    workout->description=q.value(2).toString(); workout->sourcePath=q.value(3).toString();
    workout->durationSeconds=q.value(4).toInt(); workout->intervals=Workout::intervalsFromJson(q.value(5).toString());
    return true;
}
namespace {
RecordedActivity activityFromQuery(const QSqlQuery &q)
{
    RecordedActivity a;
    a.id = q.value(0).toLongLong();
    a.workoutId = q.value(1).toLongLong();
    a.workoutName = q.value(2).toString();
    a.startedAtSec = q.value(3).toLongLong();
    a.endedAtSec = q.value(4).toLongLong();
    a.durationSeconds = q.value(5).toInt();
    a.elapsedSeconds = q.value(6).toInt();
    a.ftpWatts = q.value(7).toInt();
    a.avgPowerWatts = q.value(8).toDouble();
    a.maxPowerWatts = q.value(9).toDouble();
    a.normalizedPowerWatts = q.value(10).toDouble();
    a.intensityFactor = q.value(11).toDouble();
    a.tss = q.value(12).toDouble();
    a.totalWorkKj = q.value(13).toDouble();
    a.avgHeartRate = q.value(14).toInt();
    a.maxHeartRate = q.value(15).toInt();
    a.avgCadence = q.value(16).toInt();
    a.maxCadence = q.value(17).toInt();
    a.avgSpeedKmh = q.value(18).toDouble();
    a.maxSpeedKmh = q.value(19).toDouble();
    a.distanceMeters = q.value(20).toDouble();
    a.samples = RecordedActivity::samplesFromJson(q.value(21).toString());
    a.laps = RecordedActivity::lapsFromJson(q.value(22).toString());
    return a;
}
} // namespace
bool WorkoutRepository::addActivity(const RecordedActivity &activity, qint64 *insertedId, QString *error)
{
    if (!m_db.isOpen()) { if (error) *error = m_db.lastError().text(); return false; }
    QSqlQuery q(m_db);
    q.prepare(
        "INSERT INTO activities("
        "workout_id,workout_name,started_at,ended_at,duration_seconds,elapsed_seconds,"
        "ftp_watts,avg_power_watts,max_power_watts,normalized_power_watts,intensity_factor,"
        "tss,total_work_kj,avg_heart_rate,max_heart_rate,avg_cadence,max_cadence,"
        "avg_speed_kmh,max_speed_kmh,distance_meters,samples_json,laps_json) "
        "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
    q.addBindValue(activity.workoutId);
    q.addBindValue(activity.workoutName);
    q.addBindValue(activity.startedAtSec);
    q.addBindValue(activity.endedAtSec);
    q.addBindValue(activity.durationSeconds);
    q.addBindValue(activity.elapsedSeconds);
    q.addBindValue(activity.ftpWatts);
    q.addBindValue(activity.avgPowerWatts);
    q.addBindValue(activity.maxPowerWatts);
    q.addBindValue(activity.normalizedPowerWatts);
    q.addBindValue(activity.intensityFactor);
    q.addBindValue(activity.tss);
    q.addBindValue(activity.totalWorkKj);
    q.addBindValue(activity.avgHeartRate);
    q.addBindValue(activity.maxHeartRate);
    q.addBindValue(activity.avgCadence);
    q.addBindValue(activity.maxCadence);
    q.addBindValue(activity.avgSpeedKmh);
    q.addBindValue(activity.maxSpeedKmh);
    q.addBindValue(activity.distanceMeters);
    q.addBindValue(QString::fromUtf8(QJsonDocument(activity.samplesToJson()).toJson(QJsonDocument::Compact)));
    q.addBindValue(QString::fromUtf8(QJsonDocument(activity.lapsToJson()).toJson(QJsonDocument::Compact)));
    if (!q.exec()) {
        if (error) *error = q.lastError().text();
        return false;
    }
    if (insertedId) *insertedId = q.lastInsertId().toLongLong();
    return true;
}
bool WorkoutRepository::activityById(qint64 activityId, RecordedActivity *activity, QString *error) const
{
    if (!activity) { if (error) *error = QStringLiteral("No activity output provided."); return false; }
    QSqlQuery q(m_db);
    q.prepare(
        "SELECT id,workout_id,workout_name,started_at,ended_at,duration_seconds,elapsed_seconds,"
        "ftp_watts,avg_power_watts,max_power_watts,normalized_power_watts,intensity_factor,"
        "tss,total_work_kj,avg_heart_rate,max_heart_rate,avg_cadence,max_cadence,"
        "avg_speed_kmh,max_speed_kmh,distance_meters,samples_json,laps_json "
        "FROM activities WHERE id=?");
    q.addBindValue(activityId);
    if (!q.exec() || !q.next()) {
        if (error) *error = q.lastError().text().isEmpty() ? QStringLiteral("Activity not found.") : q.lastError().text();
        return false;
    }
    *activity = activityFromQuery(q);
    return true;
}
bool WorkoutRepository::latestActivityForWorkout(qint64 workoutId, RecordedActivity *activity, QString *error) const
{
    if (!activity) { if (error) *error = QStringLiteral("No activity output provided."); return false; }
    QSqlQuery q(m_db);
    q.prepare(
        "SELECT id,workout_id,workout_name,started_at,ended_at,duration_seconds,elapsed_seconds,"
        "ftp_watts,avg_power_watts,max_power_watts,normalized_power_watts,intensity_factor,"
        "tss,total_work_kj,avg_heart_rate,max_heart_rate,avg_cadence,max_cadence,"
        "avg_speed_kmh,max_speed_kmh,distance_meters,samples_json,laps_json "
        "FROM activities WHERE workout_id=? ORDER BY ended_at DESC, id DESC LIMIT 1");
    q.addBindValue(workoutId);
    if (!q.exec() || !q.next()) {
        if (error) *error = q.lastError().text().isEmpty() ? QStringLiteral("No recorded activity found.") : q.lastError().text();
        return false;
    }
    *activity = activityFromQuery(q);
    return true;
}
QHash<qint64, qint64> WorkoutRepository::latestActivityIdsByWorkout(QString *error) const
{
    QHash<qint64, qint64> result;
    if (!m_db.isOpen()) { if (error) *error = m_db.lastError().text(); return result; }
    QSqlQuery q(m_db);
    if (!q.exec("SELECT workout_id, MAX(id) FROM activities GROUP BY workout_id")) {
        if (error) *error = q.lastError().text();
        return result;
    }
    while (q.next()) {
        result.insert(q.value(0).toLongLong(), q.value(1).toLongLong());
    }
    return result;
}
int WorkoutRepository::ftp() const
{
    QSqlQuery q(m_db); q.prepare("SELECT value FROM settings WHERE key='ftp'");
    return q.exec() && q.next() ? q.value(0).toInt() : 200;
}
bool WorkoutRepository::setFtp(int watts, QString *error)
{
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO settings(key,value) VALUES('ftp',?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
    q.addBindValue(QString::number(watts));
    if(q.exec()) return true; if(error)*error=q.lastError().text(); return false;
}
