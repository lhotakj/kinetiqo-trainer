#include "garminconnectclient.h"

#include <QDebug>

GarminConnectClient::GarminConnectClient(GarminConnectAuth &auth, QObject *parent)
    : QObject(parent), m_auth(auth)
{
    m_network.setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    connect(&m_auth, &GarminConnectAuth::refreshCompleted, this,
            [this](bool success, GarminConnectAuth::RefreshFailure failure, const QString &message) {
        if (!m_refreshing) return;
        m_refreshing = false;
        QList<PendingRequest> waiting;
        waiting.swap(m_waitingRequests);
        if (!success) {
            if (failure == GarminConnectAuth::RefreshFailure::CredentialsRejected) {
                emit authenticationRequired();
            }
            emit authenticationError(message);
            const QNetworkReply::NetworkError networkError =
                failure == GarminConnectAuth::RefreshFailure::CredentialsRejected
                    ? QNetworkReply::AuthenticationRequiredError
                    : QNetworkReply::UnknownNetworkError;
            const Response response = failureResponse(networkError, message);
            for (const PendingRequest &request : waiting) {
                if (request.callback) request.callback(response);
            }
            return;
        }
        for (PendingRequest request : waiting) dispatch(std::move(request));
    });
}

bool GarminConnectClient::isAuthenticated() const
{
    return m_auth.isAuthenticated();
}

bool GarminConnectClient::isRefreshing() const
{
    return m_refreshing;
}

void GarminConnectClient::send(const QNetworkRequest &request, const QByteArray &method,
                               const QByteArray &body, RequestCallback callback)
{
    if (!callback) return;
    if (method.isEmpty()) {
        callback(failureResponse(QNetworkReply::ProtocolFailure, QStringLiteral("Invalid Garmin HTTP method.")));
        return;
    }
    dispatch(PendingRequest{request, method.toUpper(), body, std::move(callback), 0, {}});
}

void GarminConnectClient::dispatch(PendingRequest request)
{
    if (!m_auth.isAuthenticated()) {
        if (!m_auth.hasRefreshCredentials()) {
            const QString message = QStringLiteral("Garmin authentication is required.");
            emit authenticationRequired();
            if (request.callback) {
                request.callback(failureResponse(QNetworkReply::AuthenticationRequiredError, message));
            }
            return;
        }
        m_waitingRequests.append(std::move(request));
        refreshForPendingRequests();
        return;
    }
    sendNow(std::move(request));
}

void GarminConnectClient::sendNow(PendingRequest pending)
{
    const QString token = m_auth.accessToken();
    if (token.isEmpty()) {
        const QString message = QStringLiteral("Garmin authentication is required.");
        emit authenticationRequired();
        if (pending.callback) {
            pending.callback(failureResponse(QNetworkReply::AuthenticationRequiredError, message));
        }
        return;
    }

    QNetworkRequest request = pending.request;
    request.setRawHeader("Authorization", (QStringLiteral("Bearer ") + token).toUtf8());
    pending.sentToken = token;

    QNetworkReply *reply = m_network.sendCustomRequest(request, pending.method, pending.body);
    m_replies.insert(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, pending = std::move(pending)]() mutable {
        Response response;
        response.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        response.networkError = reply->error();
        response.errorString = reply->errorString();
        response.body = reply->readAll();
        response.rawLocation = reply->rawHeader("Location");
        response.location = reply->header(QNetworkRequest::LocationHeader).toUrl();
        response.finalUrl = reply->url();
        m_replies.remove(reply);
        reply->deleteLater();

        if (response.status == 401 && pending.retryCount == 0) {
            pending.retryCount = 1;
            if (pending.sentToken != m_auth.accessToken() && m_auth.isAuthenticated()) {
                dispatch(std::move(pending));
            } else {
                m_waitingRequests.append(std::move(pending));
                refreshForPendingRequests();
            }
            return;
        }
        if (pending.callback) pending.callback(response);
    });
}

void GarminConnectClient::refreshForPendingRequests()
{
    if (m_refreshing) return;
    m_refreshing = true;
    qInfo() << "[GarminClient] OAuth2 refresh started";
    m_auth.refresh();
}

void GarminConnectClient::cancelAll()
{
    m_waitingRequests.clear();
    m_refreshing = false;
    const auto replies = m_replies;
    for (QNetworkReply *reply : replies) {
        if (reply && reply->isRunning()) reply->abort();
    }
}

GarminConnectClient::Response GarminConnectClient::failureResponse(
    QNetworkReply::NetworkError error, const QString &message)
{
    Response response;
    response.networkError = error;
    response.errorString = message;
    return response;
}
