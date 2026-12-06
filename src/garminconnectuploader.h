#pragma once
#include <QObject>
#include <QByteArray>
#include <QNetworkAccessManager>
#include <QString>

class QNetworkReply;

class GarminConnectUploader final : public QObject {
    Q_OBJECT
public:
    explicit GarminConnectUploader(QObject *parent = nullptr);
    // Uses Garmin Connect's unofficial import-style endpoint. accessToken must
    // be a valid Garmin Connect OAuth2 bearer token; this class never logs it.
    void uploadFit(qint64 localActivityId, const QByteArray &fitPayload,
                   const QString &accessToken, bool makePrivate = true,
                   const QString &domain = QStringLiteral("garmin.com"));

    static bool looksLikeFitFile(const QByteArray &payload);
    static QString importFailureMessage(const QByteArray &responseBody);

signals:
    void uploadFinished(qint64 localActivityId, bool success, bool isDuplicate,
                        const QString &remoteActivityId, const QString &message);

private:
    void pollUploadStatus(qint64 localActivityId, const QString &uploadId,
                          const QString &accessToken, bool makePrivate,
                          const QString &domain, int attempt);
    void applyPrivacyAndFinish(qint64 localActivityId, const QString &remoteId,
                               const QString &accessToken, bool makePrivate,
                               const QString &domain);
    static QString sanitizeDomain(const QString &domain);

    QNetworkAccessManager m_network;
};
