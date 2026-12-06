#pragma once
#include "workout.h"
#include <QHash>
#include <QSqlDatabase>
#include <QJsonObject>
#include <QString>
struct ActivityUploadState {
    QString status = QStringLiteral("none");
    QString remoteActivityId;
    bool isPrivate = true;
    int attemptCount = 0;
    QString lastError;
    qint64 lastAttemptAt = 0;
    qint64 uploadedAt = 0;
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
    bool setGarminPreferences(bool autoUpload, bool uploadPrivate, qint64 legalAcceptedAt, QString *error = nullptr);
    bool garminAutoUpload() const;
    bool garminUploadPrivate() const;
    qint64 garminLegalAcceptedAt() const;
    bool saveGarminSecrets(const QJsonObject &secrets, QString *error = nullptr);
    bool loadGarminSecrets(QJsonObject *secrets, QString *error = nullptr) const;
    bool clearGarminSecrets(QString *error = nullptr);
    bool saveGarminUploadState(qint64 activityId, const ActivityUploadState &state, QString *error = nullptr);
    bool garminUploadState(qint64 activityId, ActivityUploadState *state, QString *error = nullptr) const;
    QHash<qint64, ActivityUploadState> garminUploadStatesByActivity(QString *error = nullptr) const;
private:
    bool openAndRecover();
    bool initialize(QString *error);
    bool verifyIntegrity(QString *error);
    void removeDatabaseFiles() const;
    QSqlDatabase m_db;
    QString m_connectionName, m_databasePath;
};
