#include "workoutrepository.h"
#include "garminsecretstore.h"
#include "secretstore.h"
#include "zwoimporter.h"
#include <QDateTime>
#include <QJsonDocument>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QColor>
#include <QStandardPaths>
#include <QUuid>
#include <QDebug>
#include <QSet>

WorkoutRepository::WorkoutRepository()
    : m_connectionName("kinetiqo-" + QUuid::createUuid().toString(QUuid::WithoutBraces))
{
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);
    m_databasePath = dataDir + "/kinetiqo-trainer.sqlite";
    m_db = QSqlDatabase::addDatabase("QSQLITE", m_connectionName);
    m_db.setDatabaseName(m_databasePath);
    openAndRecover();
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

void WorkoutRepository::removeDatabaseFiles() const
{
    for (const QString &suffix : {QString(), QStringLiteral("-wal"), QStringLiteral("-shm"), QStringLiteral("-journal")}) {
        const QString filePath = m_databasePath + suffix;
        if (QFileInfo::exists(filePath) && !QFile::remove(filePath)) {
            qWarning() << "[DB] Could not remove corrupted database file" << filePath;
        }
    }
}

bool WorkoutRepository::verifyIntegrity(QString *error)
{
    QSqlQuery q(m_db);
    if (!q.exec(QStringLiteral("PRAGMA integrity_check(1)")) || !q.next()) {
        if (error) *error = q.lastError().text().isEmpty() ? QStringLiteral("PRAGMA integrity_check failed") : q.lastError().text();
        return false;
    }
    const QString result = q.value(0).toString().trimmed();
    if (result.compare(QStringLiteral("ok"), Qt::CaseInsensitive) != 0) {
        if (error) *error = QStringLiteral("Integrity check returned: %1").arg(result);
        return false;
    }
    for (const char *probeSql : {
             "SELECT COUNT(*) FROM workouts",
             "SELECT COUNT(*) FROM workout_intervals",
             "SELECT COUNT(*) FROM activities",
             "SELECT COUNT(*) FROM settings",
             "SELECT COUNT(*) FROM activity_uploads",
             "SELECT COUNT(*) FROM console_history"}) {
        if (!q.exec(QString::fromLatin1(probeSql))) {
            if (error) *error = q.lastError().text();
            return false;
        }
    }
    return true;
}

bool WorkoutRepository::openAndRecover()
{
    const bool existedBefore = QFileInfo::exists(m_databasePath);
    if (!existedBefore) {
        qInfo() << "[DB] Database file does not exist; creating silently at" << m_databasePath;
    }

    QString error;
    if (m_db.open() && initialize(&error) && verifyIntegrity(&error)) {
        qDebug() << "[DB] Database ready at" << m_databasePath;
        return true;
    }

    const QString initialErr = error.isEmpty() ? m_db.lastError().text() : error;
    qCritical() << "[DB] Database open/integrity check failed (" << initialErr
                << "); recreating silently at" << m_databasePath;

    if (m_db.isOpen()) {
        m_db.close();
    }
    removeDatabaseFiles();

    error.clear();
    if (m_db.open() && initialize(&error) && verifyIntegrity(&error)) {
        qInfo() << "[DB] Recreated database silently at" << m_databasePath;
        return true;
    }

    const QString finalErr = error.isEmpty() ? m_db.lastError().text() : error;
    qCritical() << "[DB] Failed to recreate database at" << m_databasePath << ":" << finalErr;
    return false;
}
bool WorkoutRepository::initialize(QString *error)
{
    QSqlQuery query(m_db);
    const QStringList statements = {
        "CREATE TABLE IF NOT EXISTS workouts (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL DEFAULT '', description TEXT DEFAULT '', source_path TEXT DEFAULT '', duration_seconds INTEGER NOT NULL DEFAULT 0, created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)",
        "CREATE TABLE IF NOT EXISTS settings (key TEXT PRIMARY KEY, value TEXT NOT NULL)",
        "CREATE TABLE IF NOT EXISTS console_history (id INTEGER PRIMARY KEY AUTOINCREMENT, command TEXT NOT NULL, created_at INTEGER NOT NULL DEFAULT 0)",
        "CREATE TABLE IF NOT EXISTS garmin_credentials ("
        "id INTEGER PRIMARY KEY CHECK(id=1), "
        "encrypted_data BLOB NOT NULL, "
        "kdf_salt BLOB NOT NULL, "
        "encryption_version INTEGER NOT NULL DEFAULT 1, "
        "created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP, "
        "updated_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)",
        "CREATE TABLE IF NOT EXISTS activity_uploads (id INTEGER PRIMARY KEY AUTOINCREMENT, activity_id INTEGER NOT NULL, provider TEXT NOT NULL DEFAULT 'garmin', status TEXT NOT NULL DEFAULT 'none', remote_activity_id TEXT NOT NULL DEFAULT '', is_private INTEGER NOT NULL DEFAULT 1, attempt_count INTEGER NOT NULL DEFAULT 0, last_error TEXT NOT NULL DEFAULT '', last_attempt_at INTEGER NOT NULL DEFAULT 0, uploaded_at INTEGER NOT NULL DEFAULT 0, UNIQUE(activity_id, provider), FOREIGN KEY(activity_id) REFERENCES activities(id) ON DELETE CASCADE)",
        "CREATE TABLE IF NOT EXISTS workout_intervals (workout_id INTEGER PRIMARY KEY, intervals_json TEXT NOT NULL DEFAULT '[]', FOREIGN KEY(workout_id) REFERENCES workouts(id) ON DELETE CASCADE)",
        "CREATE TABLE IF NOT EXISTS activities ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT, "
        "workout_id INTEGER NOT NULL DEFAULT 0, "
        "workout_name TEXT DEFAULT '', "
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
        "route_id INTEGER NOT NULL DEFAULT 0, "
        "route_name TEXT NOT NULL DEFAULT '', "
        "route_distance_meters REAL NOT NULL DEFAULT 0, "
        "route_completed_distance_meters REAL NOT NULL DEFAULT 0, "
        "route_ascent_meters REAL NOT NULL DEFAULT 0, "
        "route_descent_meters REAL NOT NULL DEFAULT 0, "
        "created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP, "
        "FOREIGN KEY(workout_id) REFERENCES workouts(id) ON DELETE CASCADE)"
    };
    for (const QString &statement : statements) {
        if (!query.exec(statement)) { if (error) *error = query.lastError().text(); return false; }
    }

    // Add route metadata to existing activity databases without rebuilding or
    // replacing any user data. The migration is idempotent on every startup.
    QSet<QString> activityColumns;
    if (!query.exec(QStringLiteral("PRAGMA table_info(activities)"))) {
        if (error) *error = query.lastError().text();
        return false;
    }
    while (query.next()) activityColumns.insert(query.value(1).toString());
    const QList<QPair<QString, QString>> routeColumns = {
        {QStringLiteral("route_id"), QStringLiteral("INTEGER NOT NULL DEFAULT 0")},
        {QStringLiteral("route_name"), QStringLiteral("TEXT NOT NULL DEFAULT ''")},
        {QStringLiteral("route_distance_meters"), QStringLiteral("REAL NOT NULL DEFAULT 0")},
        {QStringLiteral("route_completed_distance_meters"), QStringLiteral("REAL NOT NULL DEFAULT 0")},
        {QStringLiteral("route_ascent_meters"), QStringLiteral("REAL NOT NULL DEFAULT 0")},
        {QStringLiteral("route_descent_meters"), QStringLiteral("REAL NOT NULL DEFAULT 0")}
    };
    for (const auto &column : routeColumns) {
        if (activityColumns.contains(column.first)) continue;
        const QString alter = QStringLiteral("ALTER TABLE activities ADD COLUMN %1 %2")
            .arg(column.first, column.second);
        if (!query.exec(alter)) {
            if (error) *error = query.lastError().text();
            return false;
        }
    }

    query.prepare("INSERT OR IGNORE INTO settings(key, value) VALUES('ftp', '200')");
    if (!query.exec()) { if (error) *error = query.lastError().text(); return false; }
    
    // Initialize morphing background effect defaults
    const QList<QPair<QString, QString>> morphingDefaults = {
        {QStringLiteral("ui/morphing/ambientEnabled"), QStringLiteral("1")},
        {QStringLiteral("ui/morphing/animatedEnabled"), QStringLiteral("1")},
        {QStringLiteral("ui/morphing/blackOpacity"), QStringLiteral("80")},
        {QStringLiteral("ui/morphing/blob0Color"), QStringLiteral("#124DA5")},
        {QStringLiteral("ui/morphing/blob0Intensity"), QStringLiteral("100")},
        {QStringLiteral("ui/morphing/blob1Color"), QStringLiteral("#5F1599")},
        {QStringLiteral("ui/morphing/blob1Intensity"), QStringLiteral("100")},
        {QStringLiteral("ui/morphing/blob2Color"), QStringLiteral("#129191")},
        {QStringLiteral("ui/morphing/blob2Intensity"), QStringLiteral("100")}
    };
    for (const auto &[key, defaultValue] : morphingDefaults) {
        query.prepare("INSERT OR IGNORE INTO settings(key, value) VALUES(?, ?)");
        query.addBindValue(key);
        query.addBindValue(defaultValue);
        if (!query.exec()) { if (error) *error = query.lastError().text(); return false; }
    }
    
    seedStarterWorkoutsIfNeeded();
    return true;
}

void WorkoutRepository::seedStarterWorkoutsIfNeeded()
{
    if (settingValue(QStringLiteral("library/starter_seeded"), QStringLiteral("0")) == QStringLiteral("1")) {
        return;
    }
    QSqlQuery countQuery(m_db);
    if (countQuery.exec(QStringLiteral("SELECT COUNT(*) FROM workouts")) && countQuery.next()) {
        if (countQuery.value(0).toInt() > 0) {
            setSettingValue(QStringLiteral("library/starter_seeded"), QStringLiteral("1"));
            return;
        }
    }
    QDir starterDir(QStringLiteral(":/workouts"));
    if (!starterDir.exists() || starterDir.entryList({QStringLiteral("*.zwo")}, QDir::Files).isEmpty()) {
        return;
    }
    QString err;
    if (restoreStarterWorkouts(&err) >= 0) {
        setSettingValue(QStringLiteral("library/starter_seeded"), QStringLiteral("1"));
    }
}

int WorkoutRepository::restoreStarterWorkouts(QString *error)
{
    QDir starterDir(QStringLiteral(":/workouts"));
    const QStringList entries = starterDir.entryList({QStringLiteral("*.zwo")}, QDir::Files, QDir::Name);
    if (entries.isEmpty()) return 0;

    const QList<Workout> existing = workouts(error);
    QSet<QString> existingSources;
    QSet<QString> existingNames;
    for (const auto &w : existing) {
        if (!w.sourcePath.isEmpty()) existingSources.insert(w.sourcePath);
        if (!w.name.isEmpty()) existingNames.insert(w.name);
    }

    int added = 0;
    for (int i = entries.size() - 1; i >= 0; --i) {
        const QString resourcePath = QStringLiteral(":/workouts/") + entries.at(i);
        Workout parsed;
        QString impErr;
        if (!ZwoImporter::readFile(resourcePath, &parsed, &impErr)) {
            qWarning() << "[DB] Failed to import starter workout" << resourcePath << ":" << impErr;
            continue;
        }
        parsed.sourcePath = resourcePath;
        if (existingSources.contains(resourcePath) || existingNames.contains(parsed.name)) {
            continue;
        }
        if (!addWorkout(parsed, error)) {
            return -1;
        }
        ++added;
    }
    return added;
}
namespace {
QString nonNullText(const QString &value)
{
    return value.isNull() ? QStringLiteral("") : value;
}
} // namespace

QList<Workout> WorkoutRepository::workouts(QString *error) const
{
    QList<Workout> result;
    if (!m_db.isOpen()) {
        const QString err = m_db.lastError().text();
        qCritical() << "[DB] Cannot query workouts; database is not open:" << err;
        if (error) *error = err;
        return result;
    }
    QSqlQuery query(m_db);
    if (!query.exec("SELECT w.id,COALESCE(w.name,''),COALESCE(w.description,''),COALESCE(w.source_path,''),w.duration_seconds,COALESCE(i.intervals_json,'[]') FROM workouts w LEFT JOIN workout_intervals i ON i.workout_id=w.id ORDER BY w.created_at DESC,w.id DESC")) {
        const QString err = query.lastError().text();
        qCritical() << "[DB] Failed to list workouts:" << err;
        if (error) *error = err;
        return result;
    }
    while (query.next()) {
        Workout w;
        w.id=query.value(0).toLongLong(); w.name=query.value(1).toString();
        w.description=query.value(2).toString(); w.sourcePath=query.value(3).toString();
        w.durationSeconds=query.value(4).toInt();
        w.intervals=Workout::intervalsFromJson(query.value(5).toString());
        result.append(w);
    }
    qDebug() << "[DB] Loaded" << result.size() << "workouts";
    return result;
}
bool WorkoutRepository::addWorkout(const Workout &workout, QString *error)
{
    if (!m_db.transaction()) {
        const QString err = m_db.lastError().text();
        qCritical() << "[DB] Failed to begin transaction for addWorkout:" << err;
        if (error) *error = err;
        return false;
    }
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO workouts(name,description,source_path,duration_seconds) VALUES(?,?,?,?)");
    query.addBindValue(nonNullText(workout.name));
    query.addBindValue(nonNullText(workout.description));
    query.addBindValue(nonNullText(workout.sourcePath));
    query.addBindValue(workout.durationSeconds);
    if (!query.exec()) {
        const QString err = query.lastError().text();
        qCritical() << "[DB] Failed to insert workout" << workout.name << ":" << err;
        if (error) *error = err;
        m_db.rollback();
        return false;
    }
    const qint64 id=query.lastInsertId().toLongLong();
    QSqlQuery intervals(m_db);
    intervals.prepare("INSERT INTO workout_intervals(workout_id,intervals_json) VALUES(?,?)");
    intervals.addBindValue(id);
    intervals.addBindValue(QString::fromUtf8(QJsonDocument(workout.intervalsToJson()).toJson(QJsonDocument::Compact)));
    if (!intervals.exec() || !m_db.commit()) {
        const QString err = intervals.lastError().text().isEmpty() ? m_db.lastError().text() : intervals.lastError().text();
        qCritical() << "[DB] Failed to save intervals for workout" << workout.name << ":" << err;
        if (error) *error = err;
        m_db.rollback();
        return false;
    }
    qInfo() << "[DB] Added workout id=" << id << "name=" << workout.name << "intervals=" << workout.intervals.size();
    return true;
}
bool WorkoutRepository::updateWorkout(const Workout &workout, QString *error)
{
    if (workout.id <= 0) { if (error) *error = QStringLiteral("Invalid workout ID."); return false; }
    if (!m_db.transaction()) {
        const QString err = m_db.lastError().text();
        qCritical() << "[DB] Failed to begin transaction for updateWorkout:" << err;
        if (error) *error = err;
        return false;
    }
    QSqlQuery query(m_db);
    query.prepare("UPDATE workouts SET name=?, description=?, source_path=?, duration_seconds=? WHERE id=?");
    query.addBindValue(nonNullText(workout.name));
    query.addBindValue(nonNullText(workout.description));
    query.addBindValue(nonNullText(workout.sourcePath));
    query.addBindValue(workout.durationSeconds);
    query.addBindValue(workout.id);
    if (!query.exec()) {
        const QString err = query.lastError().text();
        qCritical() << "[DB] Failed to update workout id=" << workout.id << ":" << err;
        if (error) *error = err;
        m_db.rollback();
        return false;
    }
    QSqlQuery intervals(m_db);
    intervals.prepare("INSERT INTO workout_intervals(workout_id,intervals_json) VALUES(?,?) ON CONFLICT(workout_id) DO UPDATE SET intervals_json=excluded.intervals_json");
    intervals.addBindValue(workout.id);
    intervals.addBindValue(QString::fromUtf8(QJsonDocument(workout.intervalsToJson()).toJson(QJsonDocument::Compact)));
    if (!intervals.exec() || !m_db.commit()) {
        const QString err = intervals.lastError().text().isEmpty() ? m_db.lastError().text() : intervals.lastError().text();
        qCritical() << "[DB] Failed to update intervals for workout id=" << workout.id << ":" << err;
        if (error) *error = err;
        m_db.rollback();
        return false;
    }
    qInfo() << "[DB] Updated workout id=" << workout.id << "name=" << workout.name;
    return true;
}
bool WorkoutRepository::deleteWorkout(qint64 workoutId, QString *error)
{
    if (workoutId <= 0) { if (error) *error = QStringLiteral("Invalid workout ID."); return false; }
    if (!m_db.transaction()) {
        const QString err = m_db.lastError().text();
        qCritical() << "[DB] Failed to begin transaction for deleteWorkout:" << err;
        if (error) *error = err;
        return false;
    }
    QSqlQuery q(m_db);
    for (const char *sql : {
             "DELETE FROM activity_uploads WHERE activity_id IN (SELECT id FROM activities WHERE workout_id=?)",
             "DELETE FROM activities WHERE workout_id=?",
             "DELETE FROM workout_intervals WHERE workout_id=?",
             "DELETE FROM workouts WHERE id=?"}) {
        q.prepare(QString::fromLatin1(sql));
        q.addBindValue(workoutId);
        if (!q.exec()) {
            const QString err = q.lastError().text();
            qCritical() << "[DB] Failed to delete workout id=" << workoutId << ":" << err;
            if (error) *error = err;
            m_db.rollback();
            return false;
        }
    }
    if (!m_db.commit()) {
        const QString err = m_db.lastError().text();
        qCritical() << "[DB] Failed to commit deleteWorkout id=" << workoutId << ":" << err;
        if (error) *error = err;
        m_db.rollback();
        return false;
    }
    qInfo() << "[DB] Deleted workout id=" << workoutId;
    return true;
}
bool WorkoutRepository::workoutById(qint64 id, Workout *workout, QString *error) const
{
    if (!workout) { if(error)*error="No workout output provided."; return false; }
    QSqlQuery q(m_db);
    q.prepare("SELECT w.id,COALESCE(w.name,''),COALESCE(w.description,''),COALESCE(w.source_path,''),w.duration_seconds,COALESCE(i.intervals_json,'[]') FROM workouts w LEFT JOIN workout_intervals i ON i.workout_id=w.id WHERE w.id=?");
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
    a.routeId = q.value(23).toLongLong();
    a.routeName = q.value(24).toString();
    a.routeDistanceMeters = q.value(25).toDouble();
    a.routeCompletedDistanceMeters = q.value(26).toDouble();
    a.routeAscentMeters = q.value(27).toDouble();
    a.routeDescentMeters = q.value(28).toDouble();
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
        "avg_speed_kmh,max_speed_kmh,distance_meters,samples_json,laps_json,"
        "route_id,route_name,route_distance_meters,route_completed_distance_meters,route_ascent_meters,route_descent_meters) "
        "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
    q.addBindValue(activity.workoutId);
    q.addBindValue(nonNullText(activity.workoutName));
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
    q.addBindValue(activity.routeId);
    q.addBindValue(nonNullText(activity.routeName));
    q.addBindValue(activity.routeDistanceMeters);
    q.addBindValue(activity.routeCompletedDistanceMeters);
    q.addBindValue(activity.routeAscentMeters);
    q.addBindValue(activity.routeDescentMeters);
    if (!q.exec()) {
        const QString err = q.lastError().text();
        qCritical() << "[DB] Failed to save activity for workout" << activity.workoutName << ":" << err;
        if (error) *error = err;
        return false;
    }
    const qint64 newId = q.lastInsertId().toLongLong();
    if (insertedId) *insertedId = newId;
    qInfo() << "[DB] Saved activity id=" << newId << "workout=" << activity.workoutName
            << "durationSec=" << activity.durationSeconds << "samples=" << activity.samples.size();
    return true;
}
QList<RecordedActivity> WorkoutRepository::activities(QString *error) const
{
    QList<RecordedActivity> result;
    if (!m_db.isOpen()) {
        const QString err = m_db.lastError().text();
        qCritical() << "[DB] Cannot query activities; database is not open:" << err;
        if (error) *error = err;
        return result;
    }
    QSqlQuery q(m_db);
    if (!q.exec(
            "SELECT id,workout_id,COALESCE(workout_name,''),started_at,ended_at,duration_seconds,elapsed_seconds,"
            "ftp_watts,avg_power_watts,max_power_watts,normalized_power_watts,intensity_factor,"
            "tss,total_work_kj,avg_heart_rate,max_heart_rate,avg_cadence,max_cadence,"
            "avg_speed_kmh,max_speed_kmh,distance_meters,'[]','[]',"
            "route_id,route_name,route_distance_meters,route_completed_distance_meters,route_ascent_meters,route_descent_meters "
            "FROM activities ORDER BY started_at DESC, id DESC")) {
        const QString err = q.lastError().text();
        qCritical() << "[DB] Failed to list activities:" << err;
        if (error) *error = err;
        return result;
    }
    while (q.next()) {
        result.append(activityFromQuery(q));
    }
    qDebug() << "[DB] Loaded" << result.size() << "activities";
    return result;
}
bool WorkoutRepository::deleteActivity(qint64 activityId, QString *error)
{
    if (activityId <= 0) { if (error) *error = QStringLiteral("Invalid activity ID."); return false; }
    if (!m_db.isOpen()) {
        const QString err = m_db.lastError().text();
        qCritical() << "[DB] Cannot delete activity; database is not open:" << err;
        if (error) *error = err;
        return false;
    }
    QSqlQuery q(m_db);
    q.prepare("DELETE FROM activity_uploads WHERE activity_id=?");
    q.addBindValue(activityId);
    if (!q.exec()) {
        const QString err = q.lastError().text();
        qCritical() << "[DB] Failed to delete upload state for activity id=" << activityId << ":" << err;
        if (error) *error = err;
        return false;
    }
    q.prepare("DELETE FROM activities WHERE id=?");
    q.addBindValue(activityId);
    if (!q.exec()) {
        const QString err = q.lastError().text();
        qCritical() << "[DB] Failed to delete activity id=" << activityId << ":" << err;
        if (error) *error = err;
        return false;
    }
    qInfo() << "[DB] Deleted activity id=" << activityId;
    return true;
}
bool WorkoutRepository::activityById(qint64 activityId, RecordedActivity *activity, QString *error) const
{
    if (!activity) { if (error) *error = QStringLiteral("No activity output provided."); return false; }
    QSqlQuery q(m_db);
    q.prepare(
        "SELECT id,workout_id,COALESCE(workout_name,''),started_at,ended_at,duration_seconds,elapsed_seconds,"
        "ftp_watts,avg_power_watts,max_power_watts,normalized_power_watts,intensity_factor,"
        "tss,total_work_kj,avg_heart_rate,max_heart_rate,avg_cadence,max_cadence,"
        "avg_speed_kmh,max_speed_kmh,distance_meters,samples_json,laps_json,"
        "route_id,route_name,route_distance_meters,route_completed_distance_meters,route_ascent_meters,route_descent_meters "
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
        "SELECT id,workout_id,COALESCE(workout_name,''),started_at,ended_at,duration_seconds,elapsed_seconds,"
        "ftp_watts,avg_power_watts,max_power_watts,normalized_power_watts,intensity_factor,"
        "tss,total_work_kj,avg_heart_rate,max_heart_rate,avg_cadence,max_cadence,"
        "avg_speed_kmh,max_speed_kmh,distance_meters,samples_json,laps_json,"
        "route_id,route_name,route_distance_meters,route_completed_distance_meters,route_ascent_meters,route_descent_meters "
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
TelemetryLineStyle WorkoutRepository::heartRateLineStyle() const
{
    TelemetryLineStyle style;
    QSqlQuery q(m_db);
    q.prepare("SELECT key,value FROM settings WHERE key IN (?,?,?,?)");
    q.addBindValue(QStringLiteral("presentation/hr/enabled"));
    q.addBindValue(QStringLiteral("presentation/hr/color"));
    q.addBindValue(QStringLiteral("presentation/hr/style"));
    q.addBindValue(QStringLiteral("presentation/hr/size"));
    if (q.exec()) {
        while (q.next()) {
            const QString key = q.value(0).toString();
            const QString value = q.value(1).toString();
            if (key == QStringLiteral("presentation/hr/enabled")) style.enabled = value == QStringLiteral("1");
            else if (key == QStringLiteral("presentation/hr/color")) style.color = value;
            else if (key == QStringLiteral("presentation/hr/style")) style.style = value;
            else if (key == QStringLiteral("presentation/hr/size")) style.size = value;
        }
    }
    return style;
}

bool WorkoutRepository::setHeartRateLineStyle(const TelemetryLineStyle &style, QString *error)
{
    const QColor color(style.color);
    if (!color.isValid()) {
        if (error) *error = QStringLiteral("Invalid heart-rate line color.");
        return false;
    }
    const QString lineStyle = (style.style == QStringLiteral("solid") || style.style == QStringLiteral("dashed"))
        ? style.style : QStringLiteral("dotted");
    const QString lineSize = (style.size == QStringLiteral("medium") || style.size == QStringLiteral("thick"))
        ? style.size : QStringLiteral("thin");
    if (!m_db.transaction()) {
        if (error) *error = m_db.lastError().text();
        return false;
    }
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO settings(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
    const QList<QPair<QString, QString>> values = {
        {QStringLiteral("presentation/hr/enabled"), style.enabled ? QStringLiteral("1") : QStringLiteral("0")},
        {QStringLiteral("presentation/hr/color"), color.name(QColor::HexRgb)},
        {QStringLiteral("presentation/hr/style"), lineStyle},
        {QStringLiteral("presentation/hr/size"), lineSize}
    };
    for (const auto &entry : values) {
        q.bindValue(0, entry.first);
        q.bindValue(1, entry.second);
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

TelemetryLineStyle WorkoutRepository::powerLineStyle() const
{
    TelemetryLineStyle style;
    style.enabled = true;
    style.color = QStringLiteral("#ffffff");
    style.style = QStringLiteral("solid");
    style.size = QStringLiteral("medium");
    QSqlQuery q(m_db);
    q.prepare("SELECT key,value FROM settings WHERE key IN (?,?,?,?)");
    q.addBindValue(QStringLiteral("presentation/watts/enabled"));
    q.addBindValue(QStringLiteral("presentation/watts/color"));
    q.addBindValue(QStringLiteral("presentation/watts/style"));
    q.addBindValue(QStringLiteral("presentation/watts/size"));
    if (q.exec()) while (q.next()) {
        const QString key=q.value(0).toString(), value=q.value(1).toString();
        if (key==QStringLiteral("presentation/watts/enabled")) style.enabled=value!=QStringLiteral("0");
        else if (key==QStringLiteral("presentation/watts/color")) style.color=value;
        else if (key==QStringLiteral("presentation/watts/style")) style.style=value;
        else if (key==QStringLiteral("presentation/watts/size")) style.size=value;
    }
    return style;
}

bool WorkoutRepository::setPowerLineStyle(const TelemetryLineStyle &style, QString *error)
{
    const QColor color(style.color);
    if (!color.isValid()) { if (error) *error=QStringLiteral("Invalid Watts line color."); return false; }
    const QString lineStyle=(style.style==QStringLiteral("dotted") || style.style==QStringLiteral("dashed")) ? style.style : QStringLiteral("solid");
    const QString lineSize=(style.size==QStringLiteral("thin") || style.size==QStringLiteral("thick")) ? style.size : QStringLiteral("medium");
    if (!m_db.transaction()) { if (error) *error=m_db.lastError().text(); return false; }
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO settings(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
    const QList<QPair<QString,QString>> values={
        {QStringLiteral("presentation/watts/enabled"),style.enabled?QStringLiteral("1"):QStringLiteral("0")},
        {QStringLiteral("presentation/watts/color"),color.name(QColor::HexRgb)},
        {QStringLiteral("presentation/watts/style"),lineStyle},
        {QStringLiteral("presentation/watts/size"),lineSize}
    };
    for(const auto &entry:values){q.bindValue(0,entry.first);q.bindValue(1,entry.second);if(!q.exec()){if(error)*error=q.lastError().text();m_db.rollback();return false;}}
    if(!m_db.commit()){if(error)*error=m_db.lastError().text();m_db.rollback();return false;}
    return true;
}

TelemetryLineStyle WorkoutRepository::hrvLineStyle() const
{
    TelemetryLineStyle style;
    style.enabled = false;
    style.color = QStringLiteral("#36c878");
    style.style = QStringLiteral("solid");
    style.size = QStringLiteral("thin");
    QSqlQuery q(m_db);
    q.prepare("SELECT key,value FROM settings WHERE key IN (?,?,?,?)");
    q.addBindValue(QStringLiteral("presentation/hrv/enabled"));
    q.addBindValue(QStringLiteral("presentation/hrv/color"));
    q.addBindValue(QStringLiteral("presentation/hrv/style"));
    q.addBindValue(QStringLiteral("presentation/hrv/size"));
    if (q.exec()) while (q.next()) {
        const QString key=q.value(0).toString(), value=q.value(1).toString();
        if(key==QStringLiteral("presentation/hrv/enabled")) style.enabled=value==QStringLiteral("1");
        else if(key==QStringLiteral("presentation/hrv/color")) style.color=value;
        else if(key==QStringLiteral("presentation/hrv/style")) style.style=value;
        else if(key==QStringLiteral("presentation/hrv/size")) style.size=value;
    }
    return style;
}

bool WorkoutRepository::setHrvLineStyle(const TelemetryLineStyle &style, QString *error)
{
    const QColor color(style.color);
    if(!color.isValid()){if(error)*error=QStringLiteral("Invalid HRV line color.");return false;}
    const QString lineStyle=(style.style==QStringLiteral("dotted")||style.style==QStringLiteral("dashed"))?style.style:QStringLiteral("solid");
    const QString lineSize=(style.size==QStringLiteral("medium")||style.size==QStringLiteral("thick"))?style.size:QStringLiteral("thin");
    if(!m_db.transaction()){if(error)*error=m_db.lastError().text();return false;}
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO settings(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
    const QList<QPair<QString,QString>> values={
        {QStringLiteral("presentation/hrv/enabled"),style.enabled?QStringLiteral("1"):QStringLiteral("0")},
        {QStringLiteral("presentation/hrv/color"),color.name(QColor::HexRgb)},
        {QStringLiteral("presentation/hrv/style"),lineStyle},
        {QStringLiteral("presentation/hrv/size"),lineSize}
    };
    for(const auto &entry:values){q.bindValue(0,entry.first);q.bindValue(1,entry.second);if(!q.exec()){if(error)*error=q.lastError().text();m_db.rollback();return false;}}
    if(!m_db.commit()){if(error)*error=m_db.lastError().text();m_db.rollback();return false;}
    return true;
}

int WorkoutRepository::ftp() const
{
    QSqlQuery q(m_db); q.prepare("SELECT value FROM settings WHERE key='ftp'");
    return q.exec() && q.next() ? q.value(0).toInt() : 200;
}
QString WorkoutRepository::settingValue(const QString &key, const QString &fallback) const
{
    if (!m_db.isOpen()) return fallback;
    QSqlQuery q(m_db);
    q.prepare("SELECT value FROM settings WHERE key=?");
    q.addBindValue(key);
    return q.exec() && q.next() ? q.value(0).toString() : fallback;
}

bool WorkoutRepository::setSettingValue(const QString &key, const QString &value, QString *error)
{
    if (!m_db.isOpen()) {
        if (error) *error = m_db.lastError().text();
        return false;
    }
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO settings(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
    q.addBindValue(key);
    // Null QString binds as SQL NULL, which violates settings.value NOT NULL.
    q.addBindValue(value.isNull() ? QStringLiteral("") : value);
    if (q.exec()) return true;
    if (error) *error = q.lastError().text();
    return false;
}

bool WorkoutRepository::setFtp(int watts, QString *error)
{
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO settings(key,value) VALUES('ftp',?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
    q.addBindValue(QString::number(watts));
    if (q.exec()) {
        qInfo() << "[DB] Saved FTP=" << watts;
        return true;
    }
    const QString err = q.lastError().text();
    qCritical() << "[DB] Failed to save FTP:" << err;
    if (error) *error = err;
    return false;
}

static QString readProviderSetting(const QSqlDatabase &db, const QString &key, const QString &fallback = QString())
{
    QSqlQuery q(db); q.prepare("SELECT value FROM settings WHERE key=?"); q.addBindValue(key);
    return q.exec() && q.next() ? q.value(0).toString() : fallback;
}

bool WorkoutRepository::setProviderPreferences(const QString &prefix, bool autoUpload, bool uploadPrivate,
                                             qint64 legalAcceptedAt, QString *error)
{
    if (!m_db.isOpen()) { if (error) *error = m_db.lastError().text(); return false; }
    if (!m_db.transaction()) { if (error) *error = m_db.lastError().text(); return false; }
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO settings(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
    const QList<QPair<QString, QString>> values = {
        {prefix + QStringLiteral("/auto_upload"), autoUpload ? QStringLiteral("1") : QStringLiteral("0")},
        {prefix + QStringLiteral("/upload_private"), uploadPrivate ? QStringLiteral("1") : QStringLiteral("0")},
        {prefix + QStringLiteral("/legal_accepted_at"), QString::number(legalAcceptedAt)}
    };
    for (const auto &v : values) {
        q.bindValue(0, v.first); q.bindValue(1, v.second);
        if (!q.exec()) { if (error) *error = q.lastError().text(); m_db.rollback(); return false; }
    }
    if (!m_db.commit()) { if (error) *error = m_db.lastError().text(); m_db.rollback(); return false; }
    return true;
}

bool WorkoutRepository::setGarminPreferences(bool autoUpload, bool uploadPrivate, qint64 legalAcceptedAt, QString *error)
{
    return setProviderPreferences(QStringLiteral("garmin"), autoUpload, uploadPrivate, legalAcceptedAt, error);
}
bool WorkoutRepository::garminAutoUpload() const { return readProviderSetting(m_db, QStringLiteral("garmin/auto_upload"), QStringLiteral("0")) == QStringLiteral("1"); }
bool WorkoutRepository::garminUploadPrivate() const { return readProviderSetting(m_db, QStringLiteral("garmin/upload_private"), QStringLiteral("1")) != QStringLiteral("0"); }
qint64 WorkoutRepository::garminLegalAcceptedAt() const { return readProviderSetting(m_db, QStringLiteral("garmin/legal_accepted_at"), QStringLiteral("0")).toLongLong(); }

bool WorkoutRepository::setStravaPreferences(bool autoUpload, bool uploadPrivate, qint64 legalAcceptedAt, QString *error)
{
    return setProviderPreferences(QStringLiteral("strava"), autoUpload, uploadPrivate, legalAcceptedAt, error);
}
bool WorkoutRepository::stravaAutoUpload() const { return readProviderSetting(m_db, QStringLiteral("strava/auto_upload"), QStringLiteral("0")) == QStringLiteral("1"); }
bool WorkoutRepository::stravaUploadPrivate() const { return readProviderSetting(m_db, QStringLiteral("strava/upload_private"), QStringLiteral("1")) != QStringLiteral("0"); }
qint64 WorkoutRepository::stravaLegalAcceptedAt() const { return readProviderSetting(m_db, QStringLiteral("strava/legal_accepted_at"), QStringLiteral("0")).toLongLong(); }

bool WorkoutRepository::setIntervalsPreferences(bool autoUpload, bool uploadPrivate, qint64 legalAcceptedAt, QString *error)
{
    return setProviderPreferences(QStringLiteral("intervals"), autoUpload, uploadPrivate, legalAcceptedAt, error);
}
bool WorkoutRepository::intervalsAutoUpload() const { return readProviderSetting(m_db, QStringLiteral("intervals/auto_upload"), QStringLiteral("0")) == QStringLiteral("1"); }
bool WorkoutRepository::intervalsUploadPrivate() const { return readProviderSetting(m_db, QStringLiteral("intervals/upload_private"), QStringLiteral("0")) != QStringLiteral("0"); }
qint64 WorkoutRepository::intervalsLegalAcceptedAt() const { return readProviderSetting(m_db, QStringLiteral("intervals/legal_accepted_at"), QStringLiteral("0")).toLongLong(); }

bool WorkoutRepository::saveProviderUploadState(const QString &provider, qint64 activityId, const ActivityUploadState &state, QString *error)
{
    if (activityId <= 0 || !m_db.isOpen()) { if (error) *error = QStringLiteral("Invalid activity or database is not open."); return false; }
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO activity_uploads(activity_id,provider,status,remote_activity_id,is_private,attempt_count,last_error,last_attempt_at,uploaded_at) VALUES(?,?,?,?,?,?,?,?,?) ON CONFLICT(activity_id,provider) DO UPDATE SET status=excluded.status,remote_activity_id=excluded.remote_activity_id,is_private=excluded.is_private,attempt_count=excluded.attempt_count,last_error=excluded.last_error,last_attempt_at=excluded.last_attempt_at,uploaded_at=excluded.uploaded_at");
    q.addBindValue(activityId); q.addBindValue(provider);
    q.addBindValue(nonNullText(state.status)); q.addBindValue(nonNullText(state.remoteActivityId));
    q.addBindValue(state.isPrivate ? 1 : 0); q.addBindValue(state.attemptCount); q.addBindValue(nonNullText(state.lastError));
    q.addBindValue(state.lastAttemptAt); q.addBindValue(state.uploadedAt);
    if (q.exec()) return true;
    if (error) *error = q.lastError().text();
    return false;
}
bool WorkoutRepository::providerUploadState(const QString &provider, qint64 activityId, ActivityUploadState *state, QString *error) const
{
    if (!state || activityId <= 0) { if (error) *error = QStringLiteral("Invalid activity or output."); return false; }
    QSqlQuery q(m_db); q.prepare("SELECT status,remote_activity_id,is_private,attempt_count,last_error,last_attempt_at,uploaded_at FROM activity_uploads WHERE activity_id=? AND provider=?");
    q.addBindValue(activityId); q.addBindValue(provider);
    if (!q.exec()) { if (error) *error = q.lastError().text(); return false; }
    if (!q.next()) { *state = ActivityUploadState{}; return true; }
    state->status=q.value(0).toString(); state->remoteActivityId=q.value(1).toString();
    state->isPrivate=q.value(2).toInt()!=0; state->attemptCount=q.value(3).toInt();
    state->lastError=q.value(4).toString(); state->lastAttemptAt=q.value(5).toLongLong();
    state->uploadedAt=q.value(6).toLongLong(); return true;
}
QHash<qint64, ActivityUploadState> WorkoutRepository::providerUploadStatesByActivity(const QString &provider, QString *error) const
{
    QHash<qint64, ActivityUploadState> result;
    if (!m_db.isOpen()) {
        if (error) *error = m_db.lastError().text();
        return result;
    }
    QSqlQuery q(m_db);
    q.prepare("SELECT activity_id,status,remote_activity_id,is_private,attempt_count,last_error,last_attempt_at,uploaded_at "
              "FROM activity_uploads WHERE provider=?");
    q.addBindValue(provider);
    if (!q.exec()) {
        if (error) *error = q.lastError().text();
        return result;
    }
    while (q.next()) {
        ActivityUploadState state;
        const qint64 activityId = q.value(0).toLongLong();
        state.status = q.value(1).toString();
        state.remoteActivityId = q.value(2).toString();
        state.isPrivate = q.value(3).toInt() != 0;
        state.attemptCount = q.value(4).toInt();
        state.lastError = q.value(5).toString();
        state.lastAttemptAt = q.value(6).toLongLong();
        state.uploadedAt = q.value(7).toLongLong();
        result.insert(activityId, state);
    }
    return result;
}

bool WorkoutRepository::saveGarminUploadState(qint64 activityId, const ActivityUploadState &state, QString *error)
{
    return saveProviderUploadState(QStringLiteral("garmin"), activityId, state, error);
}
bool WorkoutRepository::garminUploadState(qint64 activityId, ActivityUploadState *state, QString *error) const
{
    return providerUploadState(QStringLiteral("garmin"), activityId, state, error);
}
QHash<qint64, ActivityUploadState> WorkoutRepository::garminUploadStatesByActivity(QString *error) const
{
    return providerUploadStatesByActivity(QStringLiteral("garmin"), error);
}

bool WorkoutRepository::saveStravaUploadState(qint64 activityId, const ActivityUploadState &state, QString *error)
{
    return saveProviderUploadState(QStringLiteral("strava"), activityId, state, error);
}
bool WorkoutRepository::stravaUploadState(qint64 activityId, ActivityUploadState *state, QString *error) const
{
    return providerUploadState(QStringLiteral("strava"), activityId, state, error);
}
QHash<qint64, ActivityUploadState> WorkoutRepository::stravaUploadStatesByActivity(QString *error) const
{
    return providerUploadStatesByActivity(QStringLiteral("strava"), error);
}

bool WorkoutRepository::saveIntervalsUploadState(qint64 activityId, const ActivityUploadState &state, QString *error)
{
    return saveProviderUploadState(QStringLiteral("intervals"), activityId, state, error);
}
bool WorkoutRepository::intervalsUploadState(qint64 activityId, ActivityUploadState *state, QString *error) const
{
    return providerUploadState(QStringLiteral("intervals"), activityId, state, error);
}
QHash<qint64, ActivityUploadState> WorkoutRepository::intervalsUploadStatesByActivity(QString *error) const
{
    return providerUploadStatesByActivity(QStringLiteral("intervals"), error);
}

namespace {
const QByteArray kGarminSecretsAad("kinetiqo-trainer:garmin:account:primary:v1");
const QByteArray kGarminFormatTag("GCT1");
const QByteArray kStravaSecretsAad("kinetiqo-trainer:strava:account:primary:v1");
const QByteArray kStravaFormatTag("STR1");
const QByteArray kIntervalsSecretsAad("kinetiqo-trainer:intervals:account:primary:v1");
const QByteArray kIntervalsFormatTag("ICU1");
}

bool WorkoutRepository::saveProviderSecrets(const QString &key, const QByteArray &aad, const QByteArray &formatTag,
                                            const QJsonObject &secrets, QString *error)
{
    if (!m_db.isOpen()) { if (error) *error = m_db.lastError().text(); return false; }
    const QByteArray plain = QJsonDocument(secrets).toJson(QJsonDocument::Compact);
    const QByteArray encrypted = SecretStore::encrypt(plain, aad, formatTag, error);
    if (encrypted.isEmpty()) return false;
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO settings(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
    q.addBindValue(key);
    q.addBindValue(QString::fromLatin1(encrypted.toBase64()));
    if (q.exec()) return true;
    if (error) *error = q.lastError().text();
    return false;
}

bool WorkoutRepository::loadProviderSecrets(const QString &key, const QByteArray &aad, const QByteArray &formatTag,
                                            QJsonObject *secrets, QString *error) const
{
    if (!secrets || !m_db.isOpen()) { if (error) *error = QStringLiteral("Invalid output or database is not open."); return false; }
    QSqlQuery q(m_db);
    q.prepare("SELECT value FROM settings WHERE key=?");
    q.addBindValue(key);
    if (!q.exec()) { if (error) *error = q.lastError().text(); return false; }
    if (!q.next()) { *secrets = QJsonObject{}; return true; }
    const QByteArray envelope = QByteArray::fromBase64(q.value(0).toString().toLatin1());
    const QByteArray plain = SecretStore::decrypt(envelope, aad, formatTag, error);
    if (plain.isEmpty()) return false;
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(plain, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("Stored credentials are not valid JSON.");
        return false;
    }
    *secrets = doc.object();
    return true;
}

bool WorkoutRepository::clearProviderSecrets(const QString &key, QString *error)
{
    if (!m_db.isOpen()) { if (error) *error = m_db.lastError().text(); return false; }
    QSqlQuery q(m_db);
    q.prepare("DELETE FROM settings WHERE key=?");
    q.addBindValue(key);
    if (q.exec()) return true;
    if (error) *error = q.lastError().text();
    return false;
}

bool WorkoutRepository::saveGarminSecrets(const QJsonObject &secrets, QString *error)
{
    return saveProviderSecrets(QStringLiteral("garmin/credentials_v1"), kGarminSecretsAad, kGarminFormatTag, secrets, error);
}
bool WorkoutRepository::loadGarminSecrets(QJsonObject *secrets, QString *error) const
{
    return loadProviderSecrets(QStringLiteral("garmin/credentials_v1"), kGarminSecretsAad, kGarminFormatTag, secrets, error);
}
bool WorkoutRepository::clearGarminSecrets(QString *error)
{
    return clearProviderSecrets(QStringLiteral("garmin/credentials_v1"), error);
}

bool WorkoutRepository::saveGarminCredentialRecord(const QByteArray &encryptedData, const QByteArray &salt,
                                                    int encryptionVersion, QString *error)
{
    if (!m_db.isOpen() || encryptedData.isEmpty() || salt.size() < 16 || encryptionVersion != 1) {
        if (error) *error = QStringLiteral("Invalid Garmin credential record or database is not open.");
        return false;
    }
    if (!m_db.transaction()) {
        if (error) *error = m_db.lastError().text();
        return false;
    }
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT INTO garmin_credentials(id,encrypted_data,kdf_salt,encryption_version) VALUES(1,?,?,?) "
        "ON CONFLICT(id) DO UPDATE SET encrypted_data=excluded.encrypted_data, "
        "kdf_salt=excluded.kdf_salt,encryption_version=excluded.encryption_version,updated_at=CURRENT_TIMESTAMP");
    query.addBindValue(encryptedData);
    query.addBindValue(salt);
    query.addBindValue(encryptionVersion);
    if (!query.exec() || !m_db.commit()) {
        if (error) *error = query.lastError().text().isEmpty() ? m_db.lastError().text() : query.lastError().text();
        m_db.rollback();
        return false;
    }
    return true;
}

bool WorkoutRepository::loadGarminCredentialRecord(QByteArray *encryptedData, QByteArray *salt,
                                                    int *encryptionVersion, bool *found, QString *error) const
{
    if (!encryptedData || !salt || !encryptionVersion || !found || !m_db.isOpen()) {
        if (error) *error = QStringLiteral("Invalid Garmin credential output or database is not open.");
        return false;
    }
    QSqlQuery query(m_db);
    if (!query.exec("SELECT encrypted_data,kdf_salt,encryption_version FROM garmin_credentials WHERE id=1")) {
        if (error) *error = query.lastError().text();
        return false;
    }
    if (!query.next()) {
        *encryptedData = {};
        *salt = {};
        *encryptionVersion = 0;
        *found = false;
        return true;
    }
    *encryptedData = query.value(0).toByteArray();
    *salt = query.value(1).toByteArray();
    *encryptionVersion = query.value(2).toInt();
    *found = true;
    return true;
}

bool WorkoutRepository::clearGarminCredentialData(QString *error)
{
    if (!m_db.isOpen()) {
        if (error) *error = m_db.lastError().text();
        return false;
    }
    if (!m_db.transaction()) {
        if (error) *error = m_db.lastError().text();
        return false;
    }
    QSqlQuery credentials(m_db);
    QSqlQuery legacy(m_db);
    legacy.prepare("DELETE FROM settings WHERE key='garmin/credentials_v1'");
    if (!credentials.exec("DELETE FROM garmin_credentials") || !legacy.exec() || !m_db.commit()) {
        const QString queryError = !credentials.lastError().text().isEmpty()
            ? credentials.lastError().text() : legacy.lastError().text();
        if (error) *error = queryError.isEmpty() ? m_db.lastError().text() : queryError;
        m_db.rollback();
        return false;
    }
    return true;
}

bool WorkoutRepository::saveStravaSecrets(const QJsonObject &secrets, QString *error)
{
    return saveProviderSecrets(QStringLiteral("strava/credentials_v1"), kStravaSecretsAad, kStravaFormatTag, secrets, error);
}
bool WorkoutRepository::loadStravaSecrets(QJsonObject *secrets, QString *error) const
{
    return loadProviderSecrets(QStringLiteral("strava/credentials_v1"), kStravaSecretsAad, kStravaFormatTag, secrets, error);
}
bool WorkoutRepository::clearStravaSecrets(QString *error)
{
    return clearProviderSecrets(QStringLiteral("strava/credentials_v1"), error);
}

bool WorkoutRepository::saveIntervalsSecrets(const QJsonObject &secrets, QString *error)
{
    return saveProviderSecrets(QStringLiteral("intervals/credentials_v1"), kIntervalsSecretsAad, kIntervalsFormatTag, secrets, error);
}
bool WorkoutRepository::loadIntervalsSecrets(QJsonObject *secrets, QString *error) const
{
    return loadProviderSecrets(QStringLiteral("intervals/credentials_v1"), kIntervalsSecretsAad, kIntervalsFormatTag, secrets, error);
}
bool WorkoutRepository::clearIntervalsSecrets(QString *error)
{
    return clearProviderSecrets(QStringLiteral("intervals/credentials_v1"), error);
}

QStringList WorkoutRepository::consoleHistory(int limit) const
{
    QStringList history;
    if (!m_db.isOpen() || limit <= 0) return history;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT command FROM (SELECT id, command FROM console_history ORDER BY id DESC LIMIT ?) ORDER BY id ASC"));
    q.addBindValue(limit);
    if (!q.exec()) return history;
    while (q.next()) {
        const QString cmd = q.value(0).toString().trimmed();
        if (!cmd.isEmpty()) history.append(cmd);
    }
    return history;
}

bool WorkoutRepository::appendConsoleHistory(const QString &command, int maxEntries, QString *error)
{
    const QString trimmed = command.trimmed();
    if (trimmed.isEmpty()) return true;
    if (!m_db.isOpen()) {
        if (error) *error = m_db.lastError().text();
        return false;
    }
    QSqlQuery lastQ(m_db);
    if (lastQ.exec(QStringLiteral("SELECT command FROM console_history ORDER BY id DESC LIMIT 1")) &&
        lastQ.next() && lastQ.value(0).toString() == trimmed) {
        return true;
    }
    QSqlQuery ins(m_db);
    ins.prepare(QStringLiteral("INSERT INTO console_history(command, created_at) VALUES(?, ?)"));
    ins.addBindValue(trimmed);
    ins.addBindValue(QDateTime::currentSecsSinceEpoch());
    if (!ins.exec()) {
        if (error) *error = ins.lastError().text();
        return false;
    }
    if (maxEntries > 0) {
        QSqlQuery trim(m_db);
        trim.prepare(QStringLiteral("DELETE FROM console_history WHERE id NOT IN (SELECT id FROM console_history ORDER BY id DESC LIMIT ?)"));
        trim.addBindValue(maxEntries);
        trim.exec();
    }
    return true;
}
