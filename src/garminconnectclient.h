#pragma once

#include "garminconnectauth.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSet>
#include <functional>

class GarminConnectClient final : public QObject {
    Q_OBJECT
public:
    struct Response {
        int status = 0;
        QNetworkReply::NetworkError networkError = QNetworkReply::NoError;
        QString errorString;
        QByteArray body;
        QByteArray rawLocation;
        QUrl location;
        QUrl finalUrl;
    };

    using RequestCallback = std::function<void(const Response &)>;

    explicit GarminConnectClient(GarminConnectAuth &auth, QObject *parent = nullptr);

    bool isAuthenticated() const;
    bool isRefreshing() const;
    void send(const QNetworkRequest &request, const QByteArray &method,
              const QByteArray &body, RequestCallback callback);
    void cancelAll();

signals:
    void authenticationRequired();
    void authenticationError(const QString &message);

private:
    struct PendingRequest {
        QNetworkRequest request;
        QByteArray method;
        QByteArray body;
        RequestCallback callback;
        int retryCount = 0;
        QString sentToken;
    };

    void dispatch(PendingRequest request);
    void sendNow(PendingRequest request);
    void refreshForPendingRequests();
    static Response failureResponse(QNetworkReply::NetworkError error, const QString &message);

    GarminConnectAuth &m_auth;
    QNetworkAccessManager m_network;
    QList<PendingRequest> m_waitingRequests;
    QSet<QNetworkReply *> m_replies;
    bool m_refreshing = false;
};
