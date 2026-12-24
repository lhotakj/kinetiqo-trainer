#pragma once
#include "workout.h"
#include "telemetrylinestyle.h"
#include <QHash>
#include <QSqlDatabase>
#include <QJsonObject>
#include <QString>
#include <QStringList>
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
    int restoreStarterWorkouts(QString *error = nullptr);
    bool updateWorkout(const Workout &workout, QString *error = nullptr);
    bool deleteWorkout(qint64 workoutId, QString *error = nullptr);
    bool workoutById(qint64 id, Workout *workout, QString *error = nullptr) const;
    bool addActivity(const RecordedActivity &activity, qint64 *insertedId = nullptr, QString *error = nullptr);
    QList<RecordedActivity> activities(QString *error = nullptr) const;
    bool deleteActivity(qint64 activityId, QString *error = nullptr);
    bool activityById(qint64 activityId, RecordedActivity *activity, QString *error = nullptr) const;
    bool latestActivityForWorkout(qint64 workoutId, RecordedActivity *activity, QString *error = nullptr) const;
    QHash<qint64, qint64> latestActivityIdsByWorkout(QString *error = nullptr) const;
    TelemetryLineStyle heartRateLineStyle() const;
    TelemetryLineStyle powerLineStyle() const;
    TelemetryLineStyle hrvLineStyle() const;
    bool setHeartRateLineStyle(const TelemetryLineStyle &style, QString *error = nullptr);
    bool setPowerLineStyle(const TelemetryLineStyle &style, QString *error = nullptr);
    bool setHrvLineStyle(const TelemetryLineStyle &style, QString *error = nullptr);
    int ftp() const;
    bool setFtp(int watts, QString *error = nullptr);
    QString settingValue(const QString &key, const QString &fallback = QString()) const;
    bool setSettingValue(const QString &key, const QString &value, QString *error = nullptr);
    QStringList consoleHistory(int limit = 200) const;
    bool appendConsoleHistory(const QString &command, int maxEntries = 200, QString *error = nullptr);
    bool setGarminPreferences(bool autoUpload, bool uploadPrivate, qint64 legalAcceptedAt, QString *error = nullptr);
    bool garminAutoUpload() const;
    bool garminUploadPrivate() const;
    qint64 garminLegalAcceptedAt() const;
    bool saveGarminSecrets(const QJsonObject &secrets, QString *error = nullptr);
    bool loadGarminSecrets(QJsonObject *secrets, QString *error = nullptr) const;
    bool clearGarminSecrets(QString *error = nullptr);
    bool saveGarminCredentialRecord(const QByteArray &encryptedData, const QByteArray &salt,
                                    int encryptionVersion, QString *error = nullptr);
    bool loadGarminCredentialRecord(QByteArray *encryptedData, QByteArray *salt, int *encryptionVersion,
                                   bool *found, QString *error = nullptr) const;
    bool clearGarminCredentialData(QString *error = nullptr);
    bool saveGarminUploadState(qint64 activityId, const ActivityUploadState &state, QString *error = nullptr);
    bool garminUploadState(qint64 activityId, ActivityUploadState *state, QString *error = nullptr) const;
    QHash<qint64, ActivityUploadState> garminUploadStatesByActivity(QString *error = nullptr) const;

    bool setStravaPreferences(bool autoUpload, bool uploadPrivate, qint64 legalAcceptedAt, QString *error = nullptr);
    bool stravaAutoUpload() const;
    bool stravaUploadPrivate() const;
    qint64 stravaLegalAcceptedAt() const;
    bool saveStravaSecrets(const QJsonObject &secrets, QString *error = nullptr);
    bool loadStravaSecrets(QJsonObject *secrets, QString *error = nullptr) const;
    bool clearStravaSecrets(QString *error = nullptr);
    bool saveStravaUploadState(qint64 activityId, const ActivityUploadState &state, QString *error = nullptr);
    bool stravaUploadState(qint64 activityId, ActivityUploadState *state, QString *error = nullptr) const;
    QHash<qint64, ActivityUploadState> stravaUploadStatesByActivity(QString *error = nullptr) const;

    bool setIntervalsPreferences(bool autoUpload, bool uploadPrivate, qint64 legalAcceptedAt, QString *error = nullptr);
    bool intervalsAutoUpload() const;
    bool intervalsUploadPrivate() const;
    qint64 intervalsLegalAcceptedAt() const;
    bool saveIntervalsSecrets(const QJsonObject &secrets, QString *error = nullptr);
    bool loadIntervalsSecrets(QJsonObject *secrets, QString *error = nullptr) const;
    bool clearIntervalsSecrets(QString *error = nullptr);
    bool saveIntervalsUploadState(qint64 activityId, const ActivityUploadState &state, QString *error = nullptr);
    bool intervalsUploadState(qint64 activityId, ActivityUploadState *state, QString *error = nullptr) const;
    QHash<qint64, ActivityUploadState> intervalsUploadStatesByActivity(QString *error = nullptr) const;
private:
    bool setProviderPreferences(const QString &prefix, bool autoUpload, bool uploadPrivate, qint64 legalAcceptedAt, QString *error);
    bool saveProviderSecrets(const QString &key, const QByteArray &aad, const QByteArray &formatTag, const QJsonObject &secrets, QString *error);
    bool loadProviderSecrets(const QString &key, const QByteArray &aad, const QByteArray &formatTag, QJsonObject *secrets, QString *error) const;
    bool clearProviderSecrets(const QString &key, QString *error);
    bool saveProviderUploadState(const QString &provider, qint64 activityId, const ActivityUploadState &state, QString *error);
    bool providerUploadState(const QString &provider, qint64 activityId, ActivityUploadState *state, QString *error) const;
    QHash<qint64, ActivityUploadState> providerUploadStatesByActivity(const QString &provider, QString *error) const;
    bool openAndRecover();
    bool initialize(QString *error);
    void seedStarterWorkoutsIfNeeded();
    bool verifyIntegrity(QString *error);
    void removeDatabaseFiles() const;
    QSqlDatabase m_db;
    QString m_connectionName, m_databasePath;
};
