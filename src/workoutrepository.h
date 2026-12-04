#pragma once
#include <QList>
#include <QSqlDatabase>
#include <QString>
struct Workout {
    qint64 id = 0;
    QString name;
    QString description;
    QString sourcePath;
    int durationSeconds = 0;
};
class WorkoutRepository {
public:
    WorkoutRepository();
    ~WorkoutRepository();
    bool isOpen() const;
    QString errorString() const;
    QString databasePath() const;
    QList<Workout> workouts(QString *error = nullptr) const;
    bool addWorkout(const Workout &workout, QString *error = nullptr);
    int ftp() const;
    bool setFtp(int watts, QString *error = nullptr);
private:
    bool initialize(QString *error);
    QSqlDatabase m_db;
    QString m_connectionName;
    QString m_databasePath;
};
