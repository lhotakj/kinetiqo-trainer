#pragma once
#include "workout.h"
#include <QHash>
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
    bool updateWorkout(const Workout &workout, QString *error = nullptr);
    bool deleteWorkout(qint64 workoutId, QString *error = nullptr);
    bool workoutById(qint64 id, Workout *workout, QString *error = nullptr) const;
    bool addActivity(const RecordedActivity &activity, qint64 *insertedId = nullptr, QString *error = nullptr);
    QList<RecordedActivity> activities(QString *error = nullptr) const;
    bool deleteActivity(qint64 activityId, QString *error = nullptr);
    bool activityById(qint64 activityId, RecordedActivity *activity, QString *error = nullptr) const;
    bool latestActivityForWorkout(qint64 workoutId, RecordedActivity *activity, QString *error = nullptr) const;
    QHash<qint64, qint64> latestActivityIdsByWorkout(QString *error = nullptr) const;
    int ftp() const;
    bool setFtp(int watts, QString *error = nullptr);
private:
    bool openAndRecover();
    bool initialize(QString *error);
    bool verifyIntegrity(QString *error);
    void removeDatabaseFiles() const;
    QSqlDatabase m_db;
    QString m_connectionName, m_databasePath;
};
