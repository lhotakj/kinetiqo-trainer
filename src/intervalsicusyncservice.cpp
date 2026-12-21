#include "intervalsicusyncservice.h"
#include "fitexporter.h"
#include <QDateTime>
#include <QDebug>
#include <QJsonObject>

IntervalsIcuSyncService::IntervalsIcuSyncService(WorkoutRepository &repository, QObject *parent)
    : QObject(parent), m_repository(repository), m_uploader(this)
{
    connect(&m_uploader, &IntervalsIcuUploader::connectionTested, this,
            [this](bool success, const QString &athleteId, const QString &athleteName, const QString &message) {
        const QString candidateKey = m_isTestingExisting ? m_apiKey : m_pendingApiKey;
        const bool wasTestingExisting = m_isTestingExisting;
        m_isTestingExisting = false;
        m_pendingApiKey.clear();
        m_pendingAthleteId.clear();

        if (!success) {
            if (wasTestingExisting && !m_apiKey.isEmpty()) {
                setAuthState(AuthState::ReauthRequired, message, true);
            } else {
                setAuthState(AuthState::Error, message, true);
            }
            return;
        }

        m_apiKey = candidateKey;
        m_athleteId = athleteId;
        m_displayName = athleteName;
        if (!persistSecrets()) {
            setAuthState(AuthState::Error,
                         QStringLiteral("Connected to Intervals.icu, but credentials could not be saved securely."),
                         true);
            return;
        }
        setAuthState(AuthState::Connected, message, false);
    });

    connect(&m_uploader, &IntervalsIcuUploader::uploadFinished, this,
            [this](qint64 localActivityId, bool success, const QString &remoteActivityId, const QString &message) {
        m_activeUploadId = 0;

        ActivityUploadState state;
        m_repository.intervalsUploadState(localActivityId, &state);
        state.isPrivate = false;
        state.lastAttemptAt = QDateTime::currentSecsSinceEpoch();

        if (success) {
            state.status = QStringLiteral("uploaded");
            if (!remoteActivityId.isEmpty()) {
                state.remoteActivityId = remoteActivityId;
            }
            state.uploadedAt = QDateTime::currentSecsSinceEpoch();
            state.lastError.clear();
        } else {
            state.status = QStringLiteral("failed");
            state.lastError = message;
            if (message.contains(QStringLiteral("invalid"), Qt::CaseInsensitive)
                || message.contains(QStringLiteral("expired"), Qt::CaseInsensitive)) {
                setAuthState(AuthState::ReauthRequired,
                             QStringLiteral("Intervals.icu API key is invalid or expired — reconnect in Integrations."), true);
            }
        }

        QString dbErr;
        if (!m_repository.saveIntervalsUploadState(localActivityId, state, &dbErr)) {
            qWarning() << "[Intervals] Could not save upload state for activity id=" << localActivityId << ":" << dbErr;
            emit statusMessageChanged(QStringLiteral("Intervals.icu upload finished, but its result could not be saved: %1").arg(dbErr), true);
        }
        emit activityUploadChanged(localActivityId);
        emit uploadCompleted(localActivityId, success, message);
        processNextUpload();
    });

    loadFromRepository();
}

void IntervalsIcuSyncService::loadFromRepository()
{
    QJsonObject secrets;
    QString err;
    if (!m_repository.loadIntervalsSecrets(&secrets, &err)) {
        m_apiKey.clear();
        m_athleteId.clear();
        m_displayName.clear();
        setAuthState(AuthState::ReauthRequired,
                     QStringLiteral("Saved Intervals.icu credentials could not be decrypted. Please reconnect."),
                     true);
        recoverInterruptedUploads();
        return;
    }

    m_apiKey = secrets.value(QStringLiteral("api_key")).toString().trimmed();
    m_athleteId = secrets.value(QStringLiteral("athlete_id")).toString().trimmed();
    m_displayName = secrets.value(QStringLiteral("display_name")).toString().trimmed();

    if (m_apiKey.isEmpty()) {
        setAuthState(AuthState::Disconnected, QStringLiteral("Not connected"));
    } else {
        setAuthState(AuthState::Connected,
                     m_displayName.isEmpty()
                         ? QStringLiteral("Connected to Intervals.icu")
                         : QStringLiteral("Connected to Intervals.icu as %1").arg(m_displayName));
    }
    recoverInterruptedUploads();
}

IntervalsIcuSyncService::AuthState IntervalsIcuSyncService::authState() const { return m_authState; }
bool IntervalsIcuSyncService::isConnected() const { return m_authState == AuthState::Connected; }
bool IntervalsIcuSyncService::hasCredentials() const { return !m_apiKey.isEmpty(); }
bool IntervalsIcuSyncService::isBusy() const { return m_authState == AuthState::SigningIn; }
QString IntervalsIcuSyncService::displayName() const { return m_displayName; }
QString IntervalsIcuSyncService::athleteId() const { return m_athleteId; }
QString IntervalsIcuSyncService::statusText() const { return m_statusText; }

bool IntervalsIcuSyncService::autoUpload() const { return m_repository.intervalsAutoUpload(); }
bool IntervalsIcuSyncService::uploadPrivate() const { return m_repository.intervalsUploadPrivate(); }
qint64 IntervalsIcuSyncService::legalAcceptedAt() const { return m_repository.intervalsLegalAcceptedAt(); }

bool IntervalsIcuSyncService::setPreferences(bool autoUpload, bool uploadPrivate, qint64 legalAcceptedAt, QString *error)
{
    return m_repository.setIntervalsPreferences(autoUpload, uploadPrivate, legalAcceptedAt, error);
}

void IntervalsIcuSyncService::connectWithApiKey(const QString &apiKey, const QString &athleteId)
{
    if (apiKey.trimmed().isEmpty()) {
        setAuthState(AuthState::Error, QStringLiteral("Enter your Intervals.icu API key."), true);
        return;
    }
    m_isTestingExisting = false;
    m_pendingApiKey = apiKey.trimmed();
    m_pendingAthleteId = athleteId.trimmed();
    setAuthState(AuthState::SigningIn, QStringLiteral("Verifying Intervals.icu API key…"));
    m_uploader.testConnection(m_pendingApiKey, m_pendingAthleteId, IntervalsIcuUploader::AuthMode::ApiKey);
}

void IntervalsIcuSyncService::testConnection()
{
    if (m_apiKey.isEmpty()) {
        setAuthState(AuthState::Disconnected, QStringLiteral("No Intervals.icu API key stored."), false);
        return;
    }
    m_isTestingExisting = true;
    setAuthState(AuthState::SigningIn, QStringLiteral("Checking Intervals.icu connection…"));
    m_uploader.testConnection(m_apiKey, m_athleteId, IntervalsIcuUploader::AuthMode::ApiKey);
}

void IntervalsIcuSyncService::disconnectAccount()
{
    m_uploader.cancelAll();
    m_isTestingExisting = false;
    m_pendingApiKey.clear();
    m_pendingAthleteId.clear();
    m_apiKey.clear();
    m_athleteId.clear();
    m_displayName.clear();
    QString err;
    if (!m_repository.clearIntervalsSecrets(&err)) {
        qWarning() << "[Intervals] Failed to clear saved secrets:" << err;
    }
    setAuthState(AuthState::Disconnected, QStringLiteral("Disconnected from Intervals.icu."), false);
}

bool IntervalsIcuSyncService::isUploadingActivity(qint64 activityId) const
{
    return m_queuedOrActiveIds.contains(activityId);
}

void IntervalsIcuSyncService::handleActivityRecorded(qint64 activityId)
{
    if (activityId <= 0) return;
    if (!autoUpload() || !hasCredentials()) return;
    uploadActivity(activityId);
}

void IntervalsIcuSyncService::uploadActivity(qint64 activityId)
{
    if (activityId <= 0) return;
    if (m_queuedOrActiveIds.contains(activityId)) return;

    if (legalAcceptedAt() <= 0) {
        failQueuedUpload(activityId, QStringLiteral("Accept the Intervals.icu API data notice in Integrations before uploading."));
        return;
    }
    if (m_apiKey.isEmpty()) {
        failQueuedUpload(activityId, QStringLiteral("Connect your Intervals.icu API key in Integrations first."));
        return;
    }

    ActivityUploadState state;
    m_repository.intervalsUploadState(activityId, &state);
    state.status = QStringLiteral("uploading");
    state.attemptCount += 1;
    state.lastAttemptAt = QDateTime::currentSecsSinceEpoch();
    state.lastError.clear();
    state.isPrivate = false;
    QString saveErr;
    if (!m_repository.saveIntervalsUploadState(activityId, state, &saveErr)) {
        emit statusMessageChanged(QStringLiteral("Could not queue Intervals.icu upload because its state could not be saved: %1").arg(saveErr), true);
        emit uploadCompleted(activityId, false, QStringLiteral("Could not save upload state: %1").arg(saveErr));
        return;
    }

    m_queuedOrActiveIds.insert(activityId);
    m_uploadQueue.enqueue(activityId);
    emit activityUploadChanged(activityId);
    processNextUpload();
}

void IntervalsIcuSyncService::setAuthState(AuthState state, const QString &statusMsg, bool isError)
{
    m_authState = state;
    if (!statusMsg.isEmpty()) {
        m_statusText = statusMsg;
    }
    if (isError) {
        qWarning() << "[Intervals] State=" << static_cast<int>(state) << "error=" << statusMsg;
    } else if (!statusMsg.isEmpty()) {
        qInfo() << "[Intervals] State=" << static_cast<int>(state) << "status=" << statusMsg;
    }
    emit authStateChanged();
    if (!statusMsg.isEmpty()) {
        emit statusMessageChanged(statusMsg, isError);
    }
}

bool IntervalsIcuSyncService::persistSecrets()
{
    QJsonObject obj;
    obj.insert(QStringLiteral("api_key"), m_apiKey);
    obj.insert(QStringLiteral("athlete_id"), m_athleteId);
    obj.insert(QStringLiteral("display_name"), m_displayName);
    QString err;
    if (!m_repository.saveIntervalsSecrets(obj, &err)) {
        qWarning() << "[Intervals] Failed to persist encrypted API key:" << err;
        return false;
    }
    return true;
}

void IntervalsIcuSyncService::recoverInterruptedUploads()
{
    const auto states = m_repository.intervalsUploadStatesByActivity();
    for (auto it = states.cbegin(); it != states.cend(); ++it) {
        if (it.value().status == QStringLiteral("uploading")
            || it.value().status == QStringLiteral("pending")) {
            ActivityUploadState recovered = it.value();
            recovered.status = QStringLiteral("failed");
            recovered.lastError = QStringLiteral("Upload was interrupted before completion. Click to retry.");
            m_repository.saveIntervalsUploadState(it.key(), recovered);
        }
    }
}

void IntervalsIcuSyncService::processNextUpload()
{
    if (m_activeUploadId > 0 || m_uploadQueue.isEmpty()) return;
    const qint64 nextId = m_uploadQueue.dequeue();
    m_activeUploadId = nextId;
    dispatchUpload(nextId);
}

void IntervalsIcuSyncService::dispatchUpload(qint64 activityId)
{
    RecordedActivity activity;
    QString err;
    if (!m_repository.activityById(activityId, &activity, &err)) {
        m_activeUploadId = 0;
        m_queuedOrActiveIds.remove(activityId);
        failQueuedUpload(activityId, err.isEmpty() ? QStringLiteral("Activity could not be loaded.") : err);
        processNextUpload();
        return;
    }

    const QByteArray fitPayload = FitExporter::encodeActivity(activity, &err);
    if (fitPayload.isEmpty()) {
        m_activeUploadId = 0;
        m_queuedOrActiveIds.remove(activityId);
        failQueuedUpload(activityId, err.isEmpty() ? QStringLiteral("FIT encoding produced an empty file.") : err);
        processNextUpload();
        return;
    }

    m_queuedOrActiveIds.remove(activityId);
    const QString title = activity.workoutName.trimmed().isEmpty()
        ? QStringLiteral("Kinetiqo Trainer Ride")
        : activity.workoutName.trimmed();
    const QString desc = QStringLiteral("Recorded with Kinetiqo Trainer.");
    m_uploader.uploadFit(activityId, fitPayload, m_apiKey, title, desc,
                         IntervalsIcuUploader::AuthMode::ApiKey);
}

void IntervalsIcuSyncService::failQueuedUpload(qint64 activityId, const QString &message)
{
    ActivityUploadState state;
    m_repository.intervalsUploadState(activityId, &state);
    state.status = QStringLiteral("failed");
    state.lastAttemptAt = QDateTime::currentSecsSinceEpoch();
    state.lastError = message;
    m_repository.saveIntervalsUploadState(activityId, state);
    emit activityUploadChanged(activityId);
    emit uploadCompleted(activityId, false, message);
}
