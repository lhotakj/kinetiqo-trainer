#include "garminsyncservice.h"
#include "fitexporter.h"
#include <QDateTime>
#include <QDebug>

GarminSyncService::GarminSyncService(WorkoutRepository &repository, QObject *parent)
    : QObject(parent), m_repository(repository), m_auth(this), m_uploader(this)
{
    connect(&m_auth, &GarminConnectAuth::mfaRequired, this, [this] {
        setAuthState(AuthState::MfaRequired,
                     QStringLiteral("Enter the verification code from Garmin MFA."), false);
        emit mfaRequired();
    });

    connect(&m_auth, &GarminConnectAuth::tokensUpdated, this, [this](const QJsonObject &tokens) {
        m_tokenPersistenceFailed = !persistTokens(tokens);
        if (m_tokenPersistenceFailed) {
            setAuthState(AuthState::ReauthRequired,
                         QStringLiteral("Garmin credentials could not be saved securely. Reconnect in Integrations before uploading."), true);
            if (m_waitingForRefreshToUpload && m_activeUploadId > 0) {
                const qint64 failedId = m_activeUploadId;
                m_waitingForRefreshToUpload = false;
                m_activeUploadId = 0;
                m_retriedRefreshForActiveUpload = false;
                failQueuedUpload(failedId, QStringLiteral("Updated Garmin credentials could not be saved; upload was stopped to avoid losing the refreshed session."));
                processNextUpload();
            }
            return;
        }
        if (m_waitingForRefreshToUpload && m_activeUploadId > 0) {
            m_waitingForRefreshToUpload = false;
            setAuthState(AuthState::Connected,
                         m_auth.displayName().isEmpty()
                             ? QStringLiteral("Connected to Garmin Connect")
                             : QStringLiteral("Connected as %1").arg(m_auth.displayName()),
                         false);
            dispatchUpload(m_activeUploadId);
        }
    });

    connect(&m_auth, &GarminConnectAuth::authenticated, this, [this](const QString &name, const QString &) {
        if (!persistTokens(m_auth.tokens())) {
            m_tokenPersistenceFailed = true;
            setAuthState(AuthState::ReauthRequired,
                         QStringLiteral("Garmin credentials could not be saved securely. Reconnect in Integrations before uploading."), true);
            if (m_waitingForRefreshToUpload && m_activeUploadId > 0) {
                const qint64 failedId = m_activeUploadId;
                m_waitingForRefreshToUpload = false;
                m_activeUploadId = 0;
                m_retriedRefreshForActiveUpload = false;
                failQueuedUpload(failedId, QStringLiteral("Garmin credentials could not be saved; upload was stopped."));
                processNextUpload();
            }
            return;
        }
        m_tokenPersistenceFailed = false;
        const QString msg = name.trimmed().isEmpty()
            ? QStringLiteral("Connected to Garmin Connect.")
            : QStringLiteral("Connected to Garmin Connect as %1.").arg(name.trimmed());
        setAuthState(AuthState::Connected, msg, false);
        if (m_waitingForRefreshToUpload && m_activeUploadId > 0) {
            m_waitingForRefreshToUpload = false;
            dispatchUpload(m_activeUploadId);
        }
    });

    connect(&m_auth, &GarminConnectAuth::authenticationFailed, this, [this](const QString &message) {
        const bool wasWaitingForUpload = m_waitingForRefreshToUpload;
        m_waitingForRefreshToUpload = false;
        const AuthState nextState = m_auth.hasPendingMfa()
            ? AuthState::MfaRequired
            : (m_auth.hasAnyToken() ? AuthState::ReauthRequired : AuthState::Error);
        setAuthState(nextState, message, true);
        if (wasWaitingForUpload && m_activeUploadId > 0) {
            const qint64 failedId = m_activeUploadId;
            m_activeUploadId = 0;
            m_retriedRefreshForActiveUpload = false;
            failQueuedUpload(failedId, QStringLiteral("Garmin session expired — open Integrations to reconnect."));
            processNextUpload();
        }
    });

    connect(&m_uploader, &GarminConnectUploader::uploadFinished, this,
            [this](qint64 localActivityId, bool success, bool isDuplicate,
                   const QString &remoteActivityId, const QString &message) {
        if (!success && !m_retriedRefreshForActiveUpload && m_auth.hasRefreshCredentials()
            && (message.contains(QStringLiteral("expired"), Qt::CaseInsensitive)
                || message.contains(QStringLiteral("denied"), Qt::CaseInsensitive))) {
            m_retriedRefreshForActiveUpload = true;
            m_waitingForRefreshToUpload = true;
            m_auth.refresh();
            return;
        }

        m_activeUploadId = 0;
        m_retriedRefreshForActiveUpload = false;

        ActivityUploadState state;
        m_repository.garminUploadState(localActivityId, &state);
        // Only report Private when Garmin confirmed the visibility update.
        // A duplicate's existing visibility is also unknown to this client.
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
            if (isDuplicate || message.contains(QStringLiteral("could not be confirmed"), Qt::CaseInsensitive)) {
                state.lastError = message;
            } else {
                state.lastError.clear();
            }
        } else {
            state.status = QStringLiteral("failed");
            state.lastError = message;
            if (message.contains(QStringLiteral("expired"), Qt::CaseInsensitive)
                || message.contains(QStringLiteral("denied"), Qt::CaseInsensitive)) {
                setAuthState(AuthState::ReauthRequired,
                             QStringLiteral("Garmin authorization expired — reconnect or update token."), true);
            }
        }

        QString dbErr;
        if (!m_repository.saveGarminUploadState(localActivityId, state, &dbErr)) {
            qWarning() << "[Garmin] Could not save upload state for activity id=" << localActivityId << ":" << dbErr;
        }
        m_queuedOrActiveIds.remove(localActivityId);
        emit activityUploadChanged(localActivityId);
        emit uploadCompleted(localActivityId, success, message);
        processNextUpload();
    });

    loadFromRepository();
}

void GarminSyncService::loadFromRepository()
{
    recoverInterruptedUploads();
    QJsonObject secrets;
    QString err;
    if (!m_repository.loadGarminSecrets(&secrets, &err)) {
        qWarning() << "[Garmin] Failed to load saved credentials:" << err;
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
        const QString name = m_auth.displayName();
        setAuthState(AuthState::Connected,
                     name.isEmpty()
                         ? QStringLiteral("Connected to Garmin Connect")
                         : QStringLiteral("Connected as %1").arg(name),
                     false);
    } else if (m_auth.hasAnyToken()) {
        setAuthState(AuthState::ReauthRequired,
                     QStringLiteral("Saved token expired. Sign in or paste a new token."), true);
    } else {
        setAuthState(AuthState::Disconnected, QStringLiteral("Not connected"), false);
    }
}

GarminSyncService::AuthState GarminSyncService::authState() const { return m_authState; }
bool GarminSyncService::isConnected() const { return m_authState == AuthState::Connected; }
bool GarminSyncService::hasCredentials() const { return m_auth.hasAnyToken(); }
bool GarminSyncService::isBusy() const { return m_auth.isBusy() || m_activeUploadId > 0; }
QString GarminSyncService::displayName() const { return m_auth.displayName(); }
QString GarminSyncService::userId() const { return m_auth.userId(); }
QString GarminSyncService::email() const { return m_auth.email(); }
QString GarminSyncService::domain() const { return m_auth.domain(); }
qint64 GarminSyncService::tokenExpiresAt() const { return m_auth.tokenExpiresAt(); }
bool GarminSyncService::hasRefreshCredentials() const { return m_auth.hasRefreshCredentials(); }
QString GarminSyncService::statusText() const { return m_statusText; }

bool GarminSyncService::autoUpload() const { return m_repository.garminAutoUpload(); }
bool GarminSyncService::uploadPrivate() const { return m_repository.garminUploadPrivate(); }
qint64 GarminSyncService::legalAcceptedAt() const { return m_repository.garminLegalAcceptedAt(); }

bool GarminSyncService::setPreferences(bool autoUpload, bool uploadPrivate, qint64 legalAcceptedAt, QString *error)
{
    return m_repository.setGarminPreferences(autoUpload, uploadPrivate, legalAcceptedAt, error);
}

void GarminSyncService::setDomain(const QString &domain)
{
    m_auth.setDomain(domain);
}

void GarminSyncService::beginLogin(const QString &email, const QString &password)
{
    if (legalAcceptedAt() <= 0) {
        setAuthState(m_authState, QStringLiteral("Accept the Garmin data transfer & legal terms before signing in."), true);
        return;
    }
    setAuthState(AuthState::SigningIn, QStringLiteral("Signing in to Garmin Connect…"), false);
    m_auth.beginLogin(email, password);
}

void GarminSyncService::submitMfa(const QString &code)
{
    setAuthState(AuthState::SigningIn, QStringLiteral("Verifying Garmin MFA code…"), false);
    m_auth.submitMfa(code);
}

void GarminSyncService::importToken(const QString &rawTokenText)
{
    if (legalAcceptedAt() <= 0) {
        setAuthState(m_authState, QStringLiteral("Accept the Garmin data transfer & legal terms before adding a token."), true);
        return;
    }
    setAuthState(AuthState::SigningIn, QStringLiteral("Verifying Garmin Connect token…"), false);
    m_auth.importToken(rawTokenText);
}

void GarminSyncService::testConnection()
{
    setAuthState(AuthState::SigningIn, QStringLiteral("Checking Garmin Connect session…"), false);
    m_auth.verifyCurrentSession();
}

void GarminSyncService::disconnectAccount()
{
    m_uploader.cancelAll();
    m_uploadQueue.clear();
    m_queuedOrActiveIds.clear();
    m_activeUploadId = 0;
    m_waitingForRefreshToUpload = false;
    m_retriedRefreshForActiveUpload = false;
    m_auth.clearSession();
    QString err;
    if (!m_repository.clearGarminSecrets(&err)) {
        qWarning() << "[Garmin] Failed to clear saved secrets:" << err;
    }
    setAuthState(AuthState::Disconnected, QStringLiteral("Disconnected from Garmin Connect."), false);
}

bool GarminSyncService::isUploadingActivity(qint64 activityId) const
{
    return m_queuedOrActiveIds.contains(activityId);
}

void GarminSyncService::handleActivityRecorded(qint64 activityId)
{
    if (activityId <= 0) return;
    if (!autoUpload() || !hasCredentials()) return;
    uploadActivity(activityId);
}

void GarminSyncService::uploadActivity(qint64 activityId)
{
    if (activityId <= 0) return;
    if (m_queuedOrActiveIds.contains(activityId)) return;

    if (legalAcceptedAt() <= 0) {
        failQueuedUpload(activityId, QStringLiteral("Accept the Garmin upload & data notice in Integrations before uploading."));
        return;
    }
    if (m_tokenPersistenceFailed) {
        failQueuedUpload(activityId, QStringLiteral("Garmin credentials could not be saved securely. Reconnect in Integrations before uploading."));
        return;
    }

    if (!m_auth.hasAnyToken()) {
        failQueuedUpload(activityId, QStringLiteral("Connect your Garmin Connect account in Integrations first."));
        return;
    }

    ActivityUploadState state;
    m_repository.garminUploadState(activityId, &state);
    state.status = QStringLiteral("uploading");
    state.attemptCount += 1;
    state.lastAttemptAt = QDateTime::currentSecsSinceEpoch();
    state.lastError.clear();
    state.isPrivate = uploadPrivate();
    QString saveErr;
    if (!m_repository.saveGarminUploadState(activityId, state, &saveErr)) {
        const QString message = QStringLiteral("Could not queue Garmin upload because its state could not be saved: %1").arg(saveErr);
        emit statusMessageChanged(message, true);
        emit uploadCompleted(activityId, false, message);
        return;
    }

    m_queuedOrActiveIds.insert(activityId);
    m_uploadQueue.enqueue(activityId);
    emit activityUploadChanged(activityId);
    processNextUpload();
}

void GarminSyncService::setAuthState(AuthState state, const QString &statusMsg, bool isError)
{
    m_authState = state;
    if (!statusMsg.isEmpty()) {
        m_statusText = statusMsg;
    }
    if (isError) {
        qWarning() << "[Garmin] State=" << static_cast<int>(state) << "error=" << statusMsg;
    } else if (!statusMsg.isEmpty()) {
        qInfo() << "[Garmin] State=" << static_cast<int>(state) << "status=" << statusMsg;
    }
    emit authStateChanged();
    if (!statusMsg.isEmpty()) {
        emit statusMessageChanged(statusMsg, isError);
    }
}

bool GarminSyncService::persistTokens(const QJsonObject &tokens)
{
    QString err;
    if (!m_repository.saveGarminSecrets(tokens, &err)) {
        qWarning() << "[Garmin] Failed to persist encrypted tokens:" << err;
        emit statusMessageChanged(QStringLiteral("Could not persist encrypted Garmin tokens: %1").arg(err), true);
        return false;
    }
    return true;
}

void GarminSyncService::recoverInterruptedUploads()
{
    QString err;
    const auto states = m_repository.garminUploadStatesByActivity(&err);
    if (!err.isEmpty()) {
        qWarning() << "[Garmin] Could not inspect upload states during startup recovery:" << err;
        return;
    }
    for (auto it = states.cbegin(); it != states.cend(); ++it) {
        ActivityUploadState state = it.value();
        if (state.status != QStringLiteral("uploading") && state.status != QStringLiteral("pending")) continue;
        state.status = QStringLiteral("failed");
        state.lastError = QStringLiteral("Upload was interrupted when Kinetiqo Trainer closed. Retry manually after checking Garmin Connect for duplicates.");
        if (!m_repository.saveGarminUploadState(it.key(), state, &err))
            qWarning() << "[Garmin] Could not recover interrupted upload state for activity" << it.key() << ":" << err;
    }
}

void GarminSyncService::processNextUpload()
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
        failQueuedUpload(id, QStringLiteral("Garmin token expired — open Integrations to sign in or add a fresh token."));
        processNextUpload();
        return;
    }

    dispatchUpload(m_activeUploadId);
}

void GarminSyncService::dispatchUpload(qint64 activityId)
{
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
                         m_auth.domain(), activity.startedAtSec);
}

void GarminSyncService::failQueuedUpload(qint64 activityId, const QString &message)
{
    ActivityUploadState state;
    m_repository.garminUploadState(activityId, &state);
    state.status = QStringLiteral("failed");
    state.lastAttemptAt = QDateTime::currentSecsSinceEpoch();
    state.lastError = message;
    m_repository.saveGarminUploadState(activityId, state);
    m_queuedOrActiveIds.remove(activityId);
    emit activityUploadChanged(activityId);
    emit uploadCompleted(activityId, false, message);
}
