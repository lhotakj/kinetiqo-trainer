#pragma once
#include "stravaconnectauth.h"
#include "stravaconnectuploader.h"
#include "workoutrepository.h"
#include <QObject>
#include <QQueue>
#include <QSet>
#include <QString>
#include <QUrl>

class StravaSyncService final : public QObject {
    Q_OBJECT
public:
    enum class AuthState {
        Disconnected,
        SigningIn,
        AwaitingBrowserOAuth,
        Connected,
        ReauthRequired,
        Error
    };
    Q_ENUM(AuthState)

    explicit StravaSyncService(WorkoutRepository &repository, QObject *parent = nullptr);

    void loadFromRepository();

    AuthState authState() const;
    bool isConnected() const;
    bool hasCredentials() const;
    bool isBusy() const;
    QString displayName() const;
    QString athleteId() const;
    QString clientId() const;
    qint64 tokenExpiresAt() const;
    bool hasRefreshCredentials() const;
    QString statusText() const;

    bool autoUpload() const;
    bool uploadPrivate() const;
    qint64 legalAcceptedAt() const;
    bool setPreferences(bool autoUpload, bool uploadPrivate, qint64 legalAcceptedAt, QString *error = nullptr);

    void connectWithTokens(const QString &clientId, const QString &clientSecret, const QString &refreshToken);
    void beginBrowserOAuth(const QString &clientId, const QString &clientSecret);
    void cancelBrowserOAuth();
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
    bool persistTokens(const QJsonObject &tokens);
    void recoverInterruptedUploads();
    void processNextUpload();
    void dispatchUpload(qint64 activityId);
    void failQueuedUpload(qint64 activityId, const QString &message);

    WorkoutRepository &m_repository;
    StravaConnectAuth m_auth;
    StravaConnectUploader m_uploader;

    AuthState m_authState = AuthState::Disconnected;
    QString m_statusText = QStringLiteral("Not connected");
    QQueue<qint64> m_uploadQueue;
    QSet<qint64> m_queuedOrActiveIds;
    qint64 m_activeUploadId = 0;
    bool m_waitingForRefreshToUpload = false;
    bool m_retriedRefreshForActiveUpload = false;
    bool m_tokenPersistenceFailed = false;
};
