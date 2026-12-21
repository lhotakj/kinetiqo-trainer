#pragma once
#include "intervalsicuploader.h"
#include "workoutrepository.h"
#include <QObject>
#include <QQueue>
#include <QSet>
#include <QString>

class IntervalsIcuSyncService final : public QObject {
    Q_OBJECT
public:
    enum class AuthState {
        Disconnected,
        SigningIn,
        Connected,
        ReauthRequired,
        Error
    };
    Q_ENUM(AuthState)

    explicit IntervalsIcuSyncService(WorkoutRepository &repository, QObject *parent = nullptr);

    void loadFromRepository();

    AuthState authState() const;
    bool isConnected() const;
    bool hasCredentials() const;
    bool isBusy() const;
    QString displayName() const;
    QString athleteId() const;
    QString statusText() const;

    bool autoUpload() const;
    bool uploadPrivate() const;
    qint64 legalAcceptedAt() const;
    bool setPreferences(bool autoUpload, bool uploadPrivate, qint64 legalAcceptedAt, QString *error = nullptr);

    void connectWithApiKey(const QString &apiKey, const QString &athleteId = QString());
    void testConnection();
    void disconnectAccount();

    bool isUploadingActivity(qint64 activityId) const;
    void handleActivityRecorded(qint64 activityId);
    void uploadActivity(qint64 activityId);

signals:
    void authStateChanged();
    void statusMessageChanged(const QString &message, bool isError);
    void activityUploadChanged(qint64 activityId);
    void uploadCompleted(qint64 activityId, bool success, const QString &message);

private:
    void setAuthState(AuthState state, const QString &statusMsg = QString(), bool isError = false);
    bool persistSecrets();
    void recoverInterruptedUploads();
    void processNextUpload();
    void dispatchUpload(qint64 activityId);
    void failQueuedUpload(qint64 activityId, const QString &message);

    WorkoutRepository &m_repository;
    IntervalsIcuUploader m_uploader;

    AuthState m_authState = AuthState::Disconnected;
    QString m_statusText = QStringLiteral("Not connected");
    QString m_apiKey;
    QString m_pendingApiKey;
    QString m_pendingAthleteId;
    QString m_athleteId;
    QString m_displayName;
    bool m_isTestingExisting = false;

    QQueue<qint64> m_uploadQueue;
    QSet<qint64> m_queuedOrActiveIds;
    qint64 m_activeUploadId = 0;
};
