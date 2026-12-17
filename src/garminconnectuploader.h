#pragma once
#include "garminconnectclient.h"
#include <QObject>
#include <QByteArray>
#include <QString>
#include <QUrl>

class GarminConnectUploader final : public QObject {
    Q_OBJECT
public:
    explicit GarminConnectUploader(GarminConnectClient &client, QObject *parent = nullptr);
    GarminConnectUploader(GarminConnectClient &client, const QUrl &apiBaseUrl, QObject *parent = nullptr);

    void cancelAll();
    void uploadFit(qint64 localActivityId, const QByteArray &fitPayload,
                   bool makePrivate = true,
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
                          const QString &uploadId,
                          bool makePrivate, const QString &domain,
                          qint64 activityStartedAtSec, int attempt);
    void lookupUploadedActivity(qint64 localActivityId, const QString &uploadId,
                                bool makePrivate,
                                const QString &domain, qint64 activityStartedAtSec, int attempt);
    void applyPrivacyAndFinish(qint64 localActivityId, const QString &remoteId,
                               bool makePrivate,
                               const QString &domain);
    static QString sanitizeDomain(const QString &domain);
    QUrl apiBaseUrl(const QString &domain) const;

    GarminConnectClient &m_client;
    quint64 m_generation = 0;
    QUrl m_apiBaseUrlOverride;
};
