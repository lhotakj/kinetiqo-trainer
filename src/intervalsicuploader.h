#pragma once

#include <QByteArray>
#include <QNetworkAccessManager>
#include <QObject>
#include <QUrl>

class IntervalsIcuUploader final : public QObject
{
    Q_OBJECT
public:
    enum class AuthMode {
        ApiKey,
        Bearer
    };

    explicit IntervalsIcuUploader(QObject *parent = nullptr);
    explicit IntervalsIcuUploader(const QUrl &apiBaseUrl, QObject *parent = nullptr);

    void cancelAll();
    void testConnection(const QString &credential, const QString &athleteId = QStringLiteral("0"),
                        AuthMode authMode = AuthMode::ApiKey);
    void uploadFit(qint64 localActivityId, const QByteArray &fitPayload,
                   const QString &accessToken, const QString &activityName = {},
                   const QString &description = {},
                   AuthMode authMode = AuthMode::Bearer);

    static QByteArray buildAuthorizationHeader(const QString &credential, AuthMode authMode);
    static QUrl buildAthleteUrl(const QUrl &apiBaseUrl, const QString &athleteId);
    static QUrl buildUploadUrl(const QUrl &apiBaseUrl, const QString &activityName,
                               const QString &description, const QString &externalId);
    static bool parseUploadResponse(const QByteArray &body, QString *remoteActivityId,
                                    QString *errorMessage);

signals:
    void connectionTested(bool success, const QString &athleteId,
                          const QString &athleteName, const QString &message);
    void uploadFinished(qint64 localActivityId, bool success,
                        const QString &remoteActivityId, const QString &message);

private:
    QNetworkAccessManager m_network;
    QUrl m_apiBaseUrl;
    quint64 m_generation = 0;
};
