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
                   const QString &accessToken, bool makePrivate = true);
signals:
    void uploadFinished(qint64 localActivityId, bool success,
                        const QString &remoteActivityId, const QString &message);
private:
    static bool looksLikeFitFile(const QByteArray &payload);
    static QString importFailureMessage(const QByteArray &responseBody);
    QNetworkAccessManager m_network;
};
