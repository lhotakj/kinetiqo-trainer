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
        "CREATE TABLE IF NOT EXISTS settings (key TEXT PRIMARY KEY, value TEXT NOT NULL)"
    };
    for (const QString &statement : statements) {
        if (!query.exec(statement)) {
            if (error) *error = query.lastError().text();
            return false;
        }
    }
    query.prepare("INSERT OR IGNORE INTO settings(key, value) VALUES('ftp', '200')");
    if (!query.exec()) {
        if (error) *error = query.lastError().text();
        return false;
    }
    return true;
}
QList<Workout> WorkoutRepository::workouts(QString *error) const
{
    QList<Workout> result;
    if (!m_db.isOpen()) {
        if (error) *error = m_db.lastError().text();
        return result;
    }
    QSqlQuery query(m_db);
    if (!query.exec("SELECT id, name, description, source_path, duration_seconds FROM workouts ORDER BY created_at DESC, id DESC")) {
        if (error) *error = query.lastError().text();
        return result;
    }
    while (query.next())
        result.append({query.value(0).toLongLong(), query.value(1).toString(), query.value(2).toString(), query.value(3).toString(), query.value(4).toInt()});
    return result;
}
bool WorkoutRepository::addWorkout(const Workout &workout, QString *error)
{
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO workouts(name, description, source_path, duration_seconds) VALUES(?, ?, ?, ?)");
    query.addBindValue(workout.name);
    query.addBindValue(workout.description);
    query.addBindValue(workout.sourcePath);
    query.addBindValue(workout.durationSeconds);
    if (query.exec()) return true;
    if (error) *error = query.lastError().text();
    return false;
}
int WorkoutRepository::ftp() const
{
    QSqlQuery query(m_db);
    query.prepare("SELECT value FROM settings WHERE key='ftp'");
    return query.exec() && query.next() ? query.value(0).toInt() : 200;
}
bool WorkoutRepository::setFtp(int watts, QString *error)
{
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO settings(key, value) VALUES('ftp', ?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
    query.addBindValue(QString::number(watts));
    if (query.exec()) return true;
    if (error) *error = query.lastError().text();
    return false;
}
