#pragma once
#include <QByteArray>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QUrl>

class StravaConnectUploader final : public QObject {
    Q_OBJECT
public:
    explicit StravaConnectUploader(QObject *parent = nullptr);
    // Injectable API root keeps HTTP behavior testable against a local mock server.
    explicit StravaConnectUploader(const QUrl &apiBaseUrl, QObject *parent = nullptr);

    void cancelAll();
    void uploadFit(qint64 localActivityId, const QByteArray &fitPayload,
                   const QString &accessToken, bool makePrivate = true,
                   const QString &activityName = {}, qint64 activityStartedAtSec = 0);

    static bool parseUploadResponse(const QByteArray &jsonBody, QString *outUploadId,
                                    QString *outActivityId, QString *outError, QString *outStatus);
    static bool isDuplicateError(const QString &errorText);

signals:
    void rateLimitWarning(const QString &warning);
    void uploadFinished(qint64 localActivityId, bool success, bool isDuplicate,
                        const QString &remoteActivityId, const QString &message);

private:
    void pollUploadStatus(qint64 localActivityId, const QString &uploadId,
                          const QString &accessToken, bool makePrivate, int attempt,
                          qint64 startedAtMs, quint64 generation);
    void verifyActivityPrivacy(qint64 localActivityId, const QString &remoteActivityId,
                               const QString &accessToken, bool makePrivate, quint64 generation);

    QNetworkAccessManager m_network;
    quint64 m_generation = 0;
    QUrl m_apiBaseUrl;
};
