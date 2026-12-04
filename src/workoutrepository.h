#pragma once
#include "workout.h"
#include <QSqlDatabase>
#include <QString>
class WorkoutRepository {
public:
    WorkoutRepository();
    ~WorkoutRepository();
    bool isOpen() const;
    QString errorString() const;
    QString databasePath() const;
    QList<Workout> workouts(QString *error = nullptr) const;
    bool addWorkout(const Workout &workout, QString *error = nullptr);
    bool workoutById(qint64 id, Workout *workout, QString *error = nullptr) const;
    int ftp() const;
    bool setFtp(int watts, QString *error = nullptr);
private:
    bool initialize(QString *error);
    QSqlDatabase m_db;
    QString m_connectionName, m_databasePath;
};
