#pragma once
#include <QObject>
#include <QByteArray>
#include <QNetworkAccessManager>
#include <QString>
#include <QUrl>

class QNetworkReply;

class GarminConnectUploader final : public QObject {
    Q_OBJECT
public:
    explicit GarminConnectUploader(QObject *parent = nullptr);
    // Injectable API root enables deterministic multipart-upload tests against a local HTTP server.
    explicit GarminConnectUploader(const QUrl &apiBaseUrl, QObject *parent = nullptr);
    // Uses Garmin Connect's unofficial import-style endpoint. accessToken must
    // be a valid Garmin Connect OAuth2 bearer token; this class never logs it.
    void cancelAll();
    void uploadFit(qint64 localActivityId, const QByteArray &fitPayload,
                   const QString &accessToken, bool makePrivate = true,
                   const QString &domain = QStringLiteral("garmin.com"),
                   qint64 activityStartedAtSec = 0);

    static bool looksLikeFitFile(const QByteArray &payload);
    static QString importFailureMessage(const QByteArray &responseBody);
    static QString findMatchingActivityId(const QByteArray &searchJson, qint64 expectedStartSec);

signals:
    void uploadFinished(qint64 localActivityId, bool success, bool isDuplicate,
                        const QString &remoteActivityId, const QString &message);

private:
    void pollUploadStatus(qint64 localActivityId, const QUrl &statusUrl,
                          const QString &uploadId, const QString &accessToken,
                          bool makePrivate, const QString &domain,
                          qint64 activityStartedAtSec, int attempt);
    void lookupUploadedActivity(qint64 localActivityId, const QString &uploadId,
                                const QString &accessToken, bool makePrivate,
                                const QString &domain, qint64 activityStartedAtSec, int attempt);
    void applyPrivacyAndFinish(qint64 localActivityId, const QString &remoteId,
                               const QString &accessToken, bool makePrivate,
                               const QString &domain);
    static QString sanitizeDomain(const QString &domain);
    QUrl apiBaseUrl(const QString &domain) const;

    QNetworkAccessManager m_network;
    quint64 m_generation = 0;
    QUrl m_apiBaseUrlOverride;
};
