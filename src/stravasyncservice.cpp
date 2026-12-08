#include "stravasyncservice.h"
#include "fitexporter.h"
#include <QDateTime>
#include <QDebug>

StravaSyncService::StravaSyncService(WorkoutRepository &repository, QObject *parent)
    : QObject(parent), m_repository(repository), m_auth(this), m_uploader(this)
{
    connect(&m_uploader, &StravaConnectUploader::rateLimitWarning, this, [this](const QString &warning) {
        emit statusMessageChanged(warning, true);
    });

    connect(&m_auth, &StravaConnectAuth::browserAuthorizationStarted, this, [this](const QUrl &) {
        setAuthState(AuthState::AwaitingBrowserOAuth,
                     QStringLiteral("Complete Strava authorization in your browser…"), false);
    });

    connect(&m_auth, &StravaConnectAuth::tokensUpdated, this, [this](const QJsonObject &tokens) {
        m_tokenPersistenceFailed = !persistTokens(tokens);
        if (m_tokenPersistenceFailed) {
            setAuthState(AuthState::ReauthRequired,
                         QStringLiteral("Strava rotated its refresh token, but the new credentials could not be saved. Reconnect in Integrations before uploading."),
                         true);
            if (m_waitingForRefreshToUpload && m_activeUploadId > 0) {
                const qint64 failedId = m_activeUploadId;
                m_waitingForRefreshToUpload = false;
                m_activeUploadId = 0;
                m_retriedRefreshForActiveUpload = false;
                failQueuedUpload(failedId, QStringLiteral("New Strava credentials could not be saved; upload was stopped to avoid losing the rotated refresh token."));
                processNextUpload();
            }
            return;
        }
        if (m_waitingForRefreshToUpload && m_activeUploadId > 0) {
            m_waitingForRefreshToUpload = false;
            setAuthState(AuthState::Connected,
                         m_auth.displayName().isEmpty()
                             ? QStringLiteral("Connected to Strava")
                             : QStringLiteral("Connected to Strava as %1").arg(m_auth.displayName()),
                         false);
            dispatchUpload(m_activeUploadId);
        }
    });

    connect(&m_auth, &StravaConnectAuth::authenticated, this, [this](const QString &name, const QString &) {
        if (m_tokenPersistenceFailed) return;
        const QString msg = name.trimmed().isEmpty()
            ? QStringLiteral("Connected to Strava.")
            : QStringLiteral("Connected to Strava as %1.").arg(name.trimmed());
        setAuthState(AuthState::Connected, msg, false);
        if (m_waitingForRefreshToUpload && m_activeUploadId > 0) {
            m_waitingForRefreshToUpload = false;
            dispatchUpload(m_activeUploadId);
        }
    });

    connect(&m_auth, &StravaConnectAuth::authenticationFailed, this, [this](const QString &message) {
        const bool wasWaitingForUpload = m_waitingForRefreshToUpload;
        m_waitingForRefreshToUpload = false;
        const AuthState nextState = m_auth.hasAnyToken() ? AuthState::ReauthRequired : AuthState::Error;
        setAuthState(nextState, message, true);
        if (wasWaitingForUpload && m_activeUploadId > 0) {
            const qint64 failedId = m_activeUploadId;
            m_activeUploadId = 0;
            m_retriedRefreshForActiveUpload = false;
            failQueuedUpload(failedId, QStringLiteral("Strava authorization expired — open Integrations to reconnect."));
            processNextUpload();
        }
    });

    connect(&m_auth, &StravaConnectAuth::rateLimitWarning, this, [this](const QString &warning) {
        emit statusMessageChanged(warning, true);
    });

    connect(&m_uploader, &StravaConnectUploader::uploadFinished, this,
            [this](qint64 localActivityId, bool success, bool isDuplicate,
                   const QString &remoteActivityId, const QString &message) {
        if (!success && !m_retriedRefreshForActiveUpload && m_auth.hasRefreshCredentials()
            && message.contains(QStringLiteral("HTTP 401"), Qt::CaseInsensitive)) {
            m_retriedRefreshForActiveUpload = true;
            m_waitingForRefreshToUpload = true;
            m_auth.refresh();
            return;
        }

        m_activeUploadId = 0;
        m_retriedRefreshForActiveUpload = false;

        ActivityUploadState state;
        m_repository.stravaUploadState(localActivityId, &state);
        const bool privacyUnconfirmed = message.contains(
            QStringLiteral("Private visibility could not be confirmed"), Qt::CaseInsensitive);
        state.isPrivate = uploadPrivate() && !isDuplicate && !privacyUnconfirmed;
        state.lastAttemptAt = QDateTime::currentSecsSinceEpoch();

        if (success) {
            state.status = QStringLiteral("uploaded");
            if (!remoteActivityId.isEmpty()) {
                state.remoteActivityId = remoteActivityId;
            }
            state.uploadedAt = QDateTime::currentSecsSinceEpoch();
            if (isDuplicate || privacyUnconfirmed) {
                state.lastError = message;
            } else {
                state.lastError.clear();
            }
        } else {
            state.status = QStringLiteral("failed");
            state.lastError = message;
            if (message.contains(QStringLiteral("expired"), Qt::CaseInsensitive)
                || message.contains(QStringLiteral("activity:write"), Qt::CaseInsensitive)) {
                setAuthState(AuthState::ReauthRequired,
                             QStringLiteral("Strava authorization expired or lacks scope — reconnect in Integrations."), true);
            }
        }

        QString dbErr;
        if (!m_repository.saveStravaUploadState(localActivityId, state, &dbErr)) {
            qWarning() << "[Strava] Could not save upload state for activity id=" << localActivityId << ":" << dbErr;
            emit statusMessageChanged(QStringLiteral("Strava upload finished, but its result could not be saved: %1").arg(dbErr), true);
        }
        m_queuedOrActiveIds.remove(localActivityId);
        emit activityUploadChanged(localActivityId);
        emit uploadCompleted(localActivityId, success, message);
        processNextUpload();
    });

    loadFromRepository();
}

void StravaSyncService::loadFromRepository()
{
    recoverInterruptedUploads();
    QJsonObject secrets;
    QString err;
    if (!m_repository.loadStravaSecrets(&secrets, &err)) {
        qWarning() << "[Strava] Failed to load saved credentials:" << err;
        setAuthState(AuthState::Error, err, true);
        return;
    }
    if (secrets.isEmpty()) {
        m_auth.clearSession();
        setAuthState(AuthState::Disconnected, QStringLiteral("Not connected"), false);
        return;
    }

    m_auth.restoreTokens(secrets);
    if (m_auth.isAuthenticated() || m_auth.hasRefreshCredentials()) {
        if (!StravaConnectAuth::hasUploadScope(m_auth.scope())) {
            setAuthState(AuthState::ReauthRequired,
                         QStringLiteral("Saved Strava authorization is missing activity:write. Reconnect using Authorize in Browser."),
                         true);
            return;
        }
        const QString name = m_auth.displayName();
        setAuthState(AuthState::Connected,
                     name.isEmpty()
                         ? QStringLiteral("Connected to Strava")
                         : QStringLiteral("Connected to Strava as %1").arg(name),
                     false);
    } else if (m_auth.hasAnyToken()) {
        setAuthState(AuthState::ReauthRequired,
                     QStringLiteral("Saved Strava token expired. Reconnect in Integrations."), true);
    } else {
        setAuthState(AuthState::Disconnected, QStringLiteral("Not connected"), false);
    }
}

StravaSyncService::AuthState StravaSyncService::authState() const { return m_authState; }
bool StravaSyncService::isConnected() const { return m_authState == AuthState::Connected; }
bool StravaSyncService::hasCredentials() const { return m_auth.hasAnyToken(); }
bool StravaSyncService::isBusy() const { return m_auth.isBusy() || m_activeUploadId > 0; }
QString StravaSyncService::displayName() const { return m_auth.displayName(); }
QString StravaSyncService::athleteId() const { return m_auth.athleteId(); }
QString StravaSyncService::clientId() const { return m_auth.clientId(); }
qint64 StravaSyncService::tokenExpiresAt() const { return m_auth.tokenExpiresAt(); }
bool StravaSyncService::hasRefreshCredentials() const { return m_auth.hasRefreshCredentials(); }
QString StravaSyncService::statusText() const { return m_statusText; }

bool StravaSyncService::autoUpload() const { return m_repository.stravaAutoUpload(); }
bool StravaSyncService::uploadPrivate() const { return m_repository.stravaUploadPrivate(); }
qint64 StravaSyncService::legalAcceptedAt() const { return m_repository.stravaLegalAcceptedAt(); }

bool StravaSyncService::setPreferences(bool autoUpload, bool uploadPrivate, qint64 legalAcceptedAt, QString *error)
{
    return m_repository.setStravaPreferences(autoUpload, uploadPrivate, legalAcceptedAt, error);
}

void StravaSyncService::connectWithTokens(const QString &clientId, const QString &clientSecret, const QString &refreshToken)
{
    if (legalAcceptedAt() <= 0) {
        setAuthState(m_authState, QStringLiteral("Accept the Strava upload & data notice before connecting."), true);
        return;
    }
    setAuthState(AuthState::SigningIn, QStringLiteral("Connecting to Strava…"), false);
    m_auth.beginConnectWithTokens(clientId, clientSecret, refreshToken);
}

void StravaSyncService::beginBrowserOAuth(const QString &clientId, const QString &clientSecret)
{
    if (legalAcceptedAt() <= 0) {
        setAuthState(m_authState, QStringLiteral("Accept the Strava upload & data notice before authorizing."), true);
        return;
    }
    setAuthState(AuthState::SigningIn, QStringLiteral("Opening Strava authorization in your browser…"), false);
    m_auth.beginBrowserOAuth(clientId, clientSecret);
}

void StravaSyncService::cancelBrowserOAuth()
{
    m_auth.cancelBrowserOAuth();
}

void StravaSyncService::testConnection()
{
    setAuthState(AuthState::SigningIn, QStringLiteral("Checking Strava session…"), false);
    m_auth.verifyCurrentSession();
}

void StravaSyncService::disconnectAccount()
{
    m_uploader.cancelAll();
    m_uploadQueue.clear();
    m_queuedOrActiveIds.clear();
    m_activeUploadId = 0;
    m_waitingForRefreshToUpload = false;
    m_retriedRefreshForActiveUpload = false;
    m_auth.clearSession();
    QString err;
    if (!m_repository.clearStravaSecrets(&err)) {
        qWarning() << "[Strava] Failed to clear saved secrets:" << err;
    }
    setAuthState(AuthState::Disconnected, QStringLiteral("Disconnected from Strava."), false);
}

bool StravaSyncService::isUploadingActivity(qint64 activityId) const
{
    return m_queuedOrActiveIds.contains(activityId);
}

void StravaSyncService::handleActivityRecorded(qint64 activityId)
{
    if (activityId <= 0) return;
    if (!autoUpload() || !hasCredentials()) return;
    uploadActivity(activityId);
}

void StravaSyncService::uploadActivity(qint64 activityId)
{
    if (activityId <= 0) return;
    if (m_queuedOrActiveIds.contains(activityId)) return;

    // Consent is a hard boundary, not just an Integrations-screen checkbox.
    // Re-check it for both manual and automatic uploads immediately before queueing.
    if (legalAcceptedAt() <= 0) {
        failQueuedUpload(activityId, QStringLiteral("Accept the Strava upload & data notice in Integrations before uploading."));
        return;
    }

    if (!m_auth.hasAnyToken()) {
        failQueuedUpload(activityId, QStringLiteral("Connect your Strava account in Integrations first."));
        return;
    }

    ActivityUploadState state;
    m_repository.stravaUploadState(activityId, &state);
    state.status = QStringLiteral("uploading");
    state.attemptCount += 1;
    state.lastAttemptAt = QDateTime::currentSecsSinceEpoch();
    state.lastError.clear();
    state.isPrivate = uploadPrivate();
    // Persist the queue intent before any network request; never upload an
    // activity whose retry/status state cannot be recovered after a restart.
    QString saveErr;
    if (!m_repository.saveStravaUploadState(activityId, state, &saveErr)) {
        emit statusMessageChanged(QStringLiteral("Could not queue Strava upload because its state could not be saved: %1").arg(saveErr), true);
        emit uploadCompleted(activityId, false, QStringLiteral("Could not save upload state: %1").arg(saveErr));
        return;
    }

    m_queuedOrActiveIds.insert(activityId);
    m_uploadQueue.enqueue(activityId);
    emit activityUploadChanged(activityId);
    processNextUpload();
}

void StravaSyncService::setAuthState(AuthState state, const QString &statusMsg, bool isError)
{
    m_authState = state;
    if (!statusMsg.isEmpty()) {
        m_statusText = statusMsg;
    }
    if (isError) {
        qWarning() << "[Strava] State=" << static_cast<int>(state) << "error=" << statusMsg;
    } else if (!statusMsg.isEmpty()) {
        qInfo() << "[Strava] State=" << static_cast<int>(state) << "status=" << statusMsg;
    }
    emit authStateChanged();
    if (!statusMsg.isEmpty()) {
        emit statusMessageChanged(statusMsg, isError);
    }
}

bool StravaSyncService::persistTokens(const QJsonObject &tokens)
{
    // Strava invalidates the previous refresh token when rotating it. Callers
    // fail closed and stop upload dispatch unless this durable write succeeds.
    QString err;
    if (!m_repository.saveStravaSecrets(tokens, &err)) {
        qWarning() << "[Strava] Failed to persist encrypted tokens:" << err;
        emit statusMessageChanged(QStringLiteral("Could not persist encrypted Strava tokens: %1").arg(err), true);
        return false;
    }
    return true;
}

void StravaSyncService::recoverInterruptedUploads()
{
    QString err;
    const auto states = m_repository.stravaUploadStatesByActivity(&err);
    if (!err.isEmpty()) {
        qWarning() << "[Strava] Could not inspect upload states during startup recovery:" << err;
        return;
    }
    for (auto it = states.cbegin(); it != states.cend(); ++it) {
        ActivityUploadState state = it.value();
        if (state.status != QStringLiteral("uploading") && state.status != QStringLiteral("pending")) continue;
        state.status = QStringLiteral("failed");
        state.lastError = QStringLiteral("Upload was interrupted when Kinetiqo Trainer closed. Retry manually after checking Strava for duplicates.");
        if (!m_repository.saveStravaUploadState(it.key(), state, &err))
            qWarning() << "[Strava] Could not recover interrupted upload state for activity" << it.key() << ":" << err;
    }
}

void StravaSyncService::processNextUpload()
{
    if (m_activeUploadId > 0 || m_uploadQueue.isEmpty()) return;

    m_activeUploadId = m_uploadQueue.dequeue();
    m_retriedRefreshForActiveUpload = false;

    if (!m_auth.isAuthenticated()) {
        if (m_auth.hasRefreshCredentials()) {
            m_waitingForRefreshToUpload = true;
            m_auth.refresh();
            return;
        }
        const qint64 id = m_activeUploadId;
        m_activeUploadId = 0;
        failQueuedUpload(id, QStringLiteral("Strava token expired — open Integrations to reconnect."));
        processNextUpload();
        return;
    }

    dispatchUpload(m_activeUploadId);
}

void StravaSyncService::dispatchUpload(qint64 activityId)
{
    // Re-check consent immediately before the network request: a queued upload
    // may outlive a change to the user's legal acknowledgement.
    if (legalAcceptedAt() <= 0) {
        m_activeUploadId = 0;
        failQueuedUpload(activityId, QStringLiteral("Strava upload stopped because the upload & data notice is no longer accepted."));
        processNextUpload();
        return;
    }

    if (m_tokenPersistenceFailed) {
        m_activeUploadId = 0;
        failQueuedUpload(activityId, QStringLiteral("Strava credentials could not be saved securely. Reconnect in Integrations before uploading."));
        processNextUpload();
        return;
    }

    if (!StravaConnectAuth::hasUploadScope(m_auth.scope())) {
        m_activeUploadId = 0;
        setAuthState(AuthState::ReauthRequired,
                     QStringLiteral("Strava authorization is missing activity:write permission. Reconnect using Authorize in Browser."),
                     true);
        failQueuedUpload(activityId, QStringLiteral("Strava authorization is missing activity:write permission. Reconnect using Authorize in Browser."));
        processNextUpload();
        return;
    }

    RecordedActivity activity;
    QString err;
    if (!m_repository.activityById(activityId, &activity, &err)) {
        m_activeUploadId = 0;
        failQueuedUpload(activityId, err.isEmpty() ? QStringLiteral("Activity could not be loaded from database.") : err);
        processNextUpload();
        return;
    }

    const QByteArray fitPayload = FitExporter::encodeActivity(activity, &err);
    if (fitPayload.isEmpty()) {
        m_activeUploadId = 0;
        failQueuedUpload(activityId, err.isEmpty() ? QStringLiteral("FIT encoding produced an empty file.") : err);
        processNextUpload();
        return;
    }

    m_uploader.uploadFit(activityId, fitPayload, m_auth.accessToken(), uploadPrivate(),
                         activity.workoutName, activity.startedAtSec);
}

void StravaSyncService::failQueuedUpload(qint64 activityId, const QString &message)
{
    ActivityUploadState state;
    m_repository.stravaUploadState(activityId, &state);
    state.status = QStringLiteral("failed");
    state.lastAttemptAt = QDateTime::currentSecsSinceEpoch();
    state.lastError = message;
    QString saveErr;
    if (!m_repository.saveStravaUploadState(activityId, state, &saveErr)) {
        emit statusMessageChanged(QStringLiteral("Could not save failed Strava upload state: %1").arg(saveErr), true);
    }
    m_queuedOrActiveIds.remove(activityId);
    emit activityUploadChanged(activityId);
    emit uploadCompleted(activityId, false, message);
}
