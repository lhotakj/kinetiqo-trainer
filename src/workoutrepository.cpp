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
        "CREATE TABLE IF NOT EXISTS workout_intervals (workout_id INTEGER PRIMARY KEY, intervals_json TEXT NOT NULL DEFAULT '[]', FOREIGN KEY(workout_id) REFERENCES workouts(id) ON DELETE CASCADE)"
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
