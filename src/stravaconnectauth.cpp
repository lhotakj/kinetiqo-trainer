#include "stravaconnectauth.h"
#include <QDateTime>
#include <QDebug>
#include <QDesktopServices>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>
#include <QTimer>

namespace {
const QString kStravaTokenUrl = QStringLiteral("https://www.strava.com/oauth/token");
const QString kStravaAuthorizeUrl = QStringLiteral("https://www.strava.com/oauth/authorize");
const QString kStravaAthleteUrl = QStringLiteral("https://www.strava.com/api/v3/athlete");
// Least privilege for athlete identity, private-activity verification and uploads.
const QString kStravaScopes = QStringLiteral("read,activity:read_all,activity:write");
constexpr qint64 kRefreshSkewSeconds = 120; // Matches Python StravaClient._get_access_token

QString summarizeHtmlOrJson(const QByteArray &body)
{
    const QString text = QString::fromUtf8(body).trimmed();
    if (text.startsWith(QStringLiteral("<!"), Qt::CaseInsensitive)
        || text.startsWith(QStringLiteral("<html"), Qt::CaseInsensitive)) {
        return QStringLiteral("[HTML response]");
    }
    return text.left(280).simplified();
}

void writeHttpHtmlResponse(QTcpSocket *socket, int statusCode, const QString &statusText,
                           const QString &heading, const QString &bodyText, bool isError)
{
    if (!socket) return;
    const QString accent = isError ? QStringLiteral("#ff647c") : QStringLiteral("#69ff94");
    const QString html = QStringLiteral(
        "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
        "<title>Kinetiqo Trainer - Strava</title>"
        "<style>body{margin:0;min-height:100vh;display:flex;align-items:center;justify-content:center;"
        "background:#0d1117;color:#eef2f8;font-family:system-ui,-apple-system,Segoe UI,sans-serif;}"
        ".card{max-width:480px;padding:32px;border-radius:18px;background:#161b22;"
        "border:1px solid rgba(255,255,255,0.14);text-align:center;}"
        "h1{margin:0 0 12px;font-size:22px;color:%1;}p{margin:0;color:#b8c5d6;line-height:1.5;}"
        "</style></head><body><div class=\"card\"><h1>%2</h1><p>%3</p></div></body></html>")
        .arg(accent, heading.toHtmlEscaped(), bodyText.toHtmlEscaped());
    const QByteArray htmlBytes = html.toUtf8();
    const QByteArray header = QStringLiteral(
        "HTTP/1.1 %1 %2\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Content-Length: %3\r\n"
        "Connection: close\r\n\r\n")
        .arg(statusCode).arg(statusText).arg(htmlBytes.size()).toUtf8();
    socket->write(header + htmlBytes);
    socket->flush();
    socket->disconnectFromHost();
}
} // namespace

StravaConnectAuth::StravaConnectAuth(QObject *parent)
    : QObject(parent), m_network(this)
{
}

StravaConnectAuth::~StravaConnectAuth()
{
    stopLoopbackServer();
}

bool StravaConnectAuth::hasUploadScope(const QString &scope)
{
    static const QRegularExpression kScopeSeparator(QStringLiteral("[,\\s+]+"));
    const QStringList granted = scope.split(kScopeSeparator, Qt::SkipEmptyParts);
    return granted.contains(QStringLiteral("activity:write"));
}

bool StravaConnectAuth::parseLoopbackRequest(const QByteArray &buffer, QUrl *requestUrl, bool *isComplete)
{
    // Parse only after the complete HTTP header arrives; localhost TCP reads
    // are not guaranteed to align with request-line or header boundaries.
    if (isComplete) *isComplete = false;
    if (buffer.size() > 8192) {
        if (isComplete) *isComplete = true;
        return false;
    }
    const qsizetype headerEnd = buffer.indexOf("\r\n\r\n");
    if (headerEnd < 0) return false;

    if (isComplete) *isComplete = true;
    const qsizetype lineEnd = buffer.indexOf("\r\n");
    if (lineEnd < 0 || lineEnd > headerEnd) return false;
    const QList<QByteArray> parts = buffer.left(lineEnd).trimmed().split(' ');
    if (parts.size() != 3 || parts.at(0) != "GET" || !parts.at(2).startsWith("HTTP/1.")) {
        return false;
    }

    const QUrl parsed(QStringLiteral("http://localhost") + QString::fromUtf8(parts.at(1)));
    if (!parsed.isValid() || !parsed.path().startsWith(QLatin1Char('/'))) return false;
    if (requestUrl) *requestUrl = parsed;
    return true;
}

QUrl StravaConnectAuth::buildAuthorizeUrl(const QString &clientId, const QString &redirectUri, const QString &state)
{
    QUrl url(kStravaAuthorizeUrl);
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("client_id"), clientId.trimmed());
    q.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
    q.addQueryItem(QStringLiteral("approval_prompt"), QStringLiteral("force"));
    q.addQueryItem(QStringLiteral("scope"), kStravaScopes);
    q.addQueryItem(QStringLiteral("redirect_uri"), redirectUri);
    q.addQueryItem(QStringLiteral("state"), state);
    url.setQuery(q);
    return url;
}

bool StravaConnectAuth::parseRateLimitHeader(const QString &headerValue, QPair<int, int> *outPair)
{
    if (!outPair) return false;
    const QString trimmed = headerValue.trimmed();
    if (trimmed.isEmpty()) return false;
    const QStringList parts = trimmed.split(QLatin1Char(','));
    bool ok1 = false;
    const int first = parts.at(0).trimmed().toInt(&ok1);
    if (!ok1) return false;
    if (parts.size() >= 2) {
        bool ok2 = false;
        const int second = parts.at(1).trimmed().toInt(&ok2);
        if (!ok2) return false;
        *outPair = qMakePair(first, second);
        return true;
    }
    *outPair = qMakePair(first, first);
    return true;
}

QString StravaConnectAuth::checkRateLimitWarning(const QString &limitHeader, const QString &usageHeader,
                                                 const QString &readLimitHeader, const QString &readUsageHeader)
{
    struct Window {
        const char *label;
        int limit;
        int usage;
    };
    QList<Window> windows;
    QPair<int, int> lim, use;
    if (parseRateLimitHeader(limitHeader, &lim) && parseRateLimitHeader(usageHeader, &use)) {
        if (lim.first > 0) windows.append({"15-minute", lim.first, use.first});
        if (lim.second > 0) windows.append({"daily", lim.second, use.second});
    }
    if (parseRateLimitHeader(readLimitHeader, &lim) && parseRateLimitHeader(readUsageHeader, &use)) {
        if (lim.first > 0) windows.append({"15-minute read", lim.first, use.first});
        if (lim.second > 0) windows.append({"daily read", lim.second, use.second});
    }
    QStringList exceeded;
    for (const auto &w : windows) {
        if (static_cast<double>(w.usage) / static_cast<double>(w.limit) >= 0.90) {
            exceeded << QStringLiteral("%1: %2/%3 requests used, %4 remaining")
                .arg(QLatin1String(w.label)).arg(w.usage).arg(w.limit).arg(qMax(0, w.limit - w.usage));
        }
    }
    if (exceeded.isEmpty()) return {};
    return QStringLiteral("Strava API rate limit warning: 90% limit reached (%1).").arg(exceeded.join(QStringLiteral("; ")));
}

QString StravaConnectAuth::extractStravaErrorMessage(const QByteArray &body, int httpStatus, const QString &networkError)
{
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    if (doc.isObject()) {
        const QJsonObject obj = doc.object();
        const QString msg = obj.value(QStringLiteral("message")).toString().trimmed();
        const QJsonArray errors = obj.value(QStringLiteral("errors")).toArray();
        QStringList details;
        for (const QJsonValue &ev : errors) {
            const QJsonObject eo = ev.toObject();
            const QString resource = eo.value(QStringLiteral("resource")).toString();
            const QString field = eo.value(QStringLiteral("field")).toString();
            const QString code = eo.value(QStringLiteral("code")).toString();
            QString item;
            if (!resource.isEmpty()) item += resource;
            if (!field.isEmpty()) item += (item.isEmpty() ? QString() : QStringLiteral(".")) + field;
            if (!code.isEmpty()) item += (item.isEmpty() ? QString() : QStringLiteral(": ")) + code;
            if (!item.isEmpty()) details << item;
        }
        if (!msg.isEmpty() && !details.isEmpty()) {
            return QStringLiteral("%1 (%2)").arg(msg, details.join(QStringLiteral(", ")));
        }
        if (!msg.isEmpty()) return msg;
    }
    if (httpStatus > 0) {
        const QString snippet = summarizeHtmlOrJson(body);
        return snippet.isEmpty()
            ? QStringLiteral("Strava HTTP %1 error.").arg(httpStatus)
            : QStringLiteral("Strava HTTP %1: %2").arg(httpStatus).arg(snippet);
    }
    return networkError.isEmpty() ? QStringLiteral("Network error contacting Strava.") : networkError;
}

void StravaConnectAuth::beginConnectWithTokens(const QString &clientId, const QString &clientSecret, const QString &refreshToken)
{
    if (m_busy) {
        fail(QStringLiteral("A Strava authentication request is already running."));
        return;
    }
    const QString cid = clientId.trimmed();
    const QString csec = clientSecret.trimmed();
    const QString rtok = refreshToken.trimmed();
    if (cid.isEmpty() || csec.isEmpty()) {
        fail(QStringLiteral("Enter your Strava API Client ID and Client Secret."));
        return;
    }
    if (rtok.isEmpty()) {
        fail(QStringLiteral("Enter your Strava Refresh Token, or click Authorize in Browser."));
        return;
    }

    stopLoopbackServer();
    m_clientId = cid;
    m_clientSecret = csec;
    m_refreshToken = rtok;
    m_scope.clear();
    m_accessToken.clear();
    m_expiresAt = 0;
    m_busy = true;
    m_verifyAfterExchange = true;
    m_retryRefreshOnVerify401 = false;

    qInfo() << "[StravaAuth] Connecting with client_id=" << m_clientId << "via refresh_token grant";
    exchangeToken(QStringLiteral("refresh_token"), m_refreshToken);
}

void StravaConnectAuth::beginBrowserOAuth(const QString &clientId, const QString &clientSecret)
{
    if (m_busy) {
        fail(QStringLiteral("A Strava authentication request is already running."));
        return;
    }
    const QString cid = clientId.trimmed();
    const QString csec = clientSecret.trimmed();
    if (cid.isEmpty() || csec.isEmpty()) {
        fail(QStringLiteral("Enter your Strava API Client ID and Client Secret before authorizing in browser."));
        return;
    }

    stopLoopbackServer();
    m_loopbackServer = new QTcpServer(this);
    if (!m_loopbackServer->listen(QHostAddress::LocalHost, 0)) {
        const QString err = m_loopbackServer->errorString();
        stopLoopbackServer();
        fail(QStringLiteral("Could not start local OAuth callback listener: %1").arg(err));
        return;
    }

    const quint16 port = m_loopbackServer->serverPort();
    m_clientId = cid;
    m_clientSecret = csec;
    m_scope.clear();
    m_oauthState = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_redirectUri = QStringLiteral("http://localhost:%1/callback").arg(port);
    m_busy = true;
    m_verifyAfterExchange = true;
    m_retryRefreshOnVerify401 = false;

    connect(m_loopbackServer, &QTcpServer::newConnection, this, &StravaConnectAuth::handleLoopbackConnection);
    QTcpServer *serverForTimeout = m_loopbackServer;
    QTimer::singleShot(300000, this, [this, serverForTimeout] {
        // An older OAuth attempt must never time out a newer browser session.
        if (m_loopbackServer == serverForTimeout) {
            stopLoopbackServer();
            fail(QStringLiteral("Strava browser authorization timed out. Please try again."));
        }
    });

    const QUrl authUrl = buildAuthorizeUrl(m_clientId, m_redirectUri, m_oauthState);
    qInfo() << "[StravaAuth] Starting browser OAuth flow on localhost port=" << port;
    emit browserAuthorizationStarted(authUrl);
    if (!QDesktopServices::openUrl(authUrl)) {
        stopLoopbackServer();
        fail(QStringLiteral("Could not open your web browser for Strava authorization."));
    }
}

void StravaConnectAuth::cancelBrowserOAuth()
{
    if (!m_loopbackServer && !m_busy) return;
    stopLoopbackServer();
    m_busy = false;
    const auto replies = m_network.findChildren<QNetworkReply *>();
    for (QNetworkReply *reply : replies) {
        if (reply && reply->isRunning()) reply->abort();
    }
    qInfo() << "[StravaAuth] Browser OAuth flow cancelled";
    emit authenticationFailed(QStringLiteral("Strava browser authorization cancelled."));
}

void StravaConnectAuth::handleLoopbackConnection()
{
    if (!m_loopbackServer) return;
    QTcpSocket *socket = m_loopbackServer->nextPendingConnection();
    if (!socket) return;

    socket->setProperty("oauthRequestBuffer", QByteArray());
    socket->setProperty("oauthRequestHandled", false);
    connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
        if (socket->property("oauthRequestHandled").toBool()) return;
        QByteArray buffered = socket->property("oauthRequestBuffer").toByteArray();
        buffered += socket->readAll();
        if (buffered.size() > 8192) {
            socket->setProperty("oauthRequestHandled", true);
            writeHttpHtmlResponse(socket, 413, QStringLiteral("Payload Too Large"),
                                  QStringLiteral("Invalid OAuth Callback"),
                                  QStringLiteral("The local callback request was unexpectedly large."), true);
            return;
        }
        socket->setProperty("oauthRequestBuffer", buffered);
        QUrl reqUrl;
        bool requestComplete = false;
        if (!parseLoopbackRequest(buffered, &reqUrl, &requestComplete)) {
            if (!requestComplete) return; // TCP may deliver the HTTP request in fragments.
            socket->setProperty("oauthRequestHandled", true);
            writeHttpHtmlResponse(socket, 400, QStringLiteral("Bad Request"),
                                  QStringLiteral("Invalid OAuth Callback"),
                                  QStringLiteral("Malformed HTTP request received."), true);
            return;
        }
        socket->setProperty("oauthRequestHandled", true);
        if (reqUrl.path() != QStringLiteral("/callback")) {
            writeHttpHtmlResponse(socket, 404, QStringLiteral("Not Found"),
                                  QStringLiteral("Not Found"),
                                  QStringLiteral("Waiting for Strava OAuth callback."), true);
            return;
        }

        const QUrlQuery query(reqUrl);
        const QString err = query.queryItemValue(QStringLiteral("error"), QUrl::FullyDecoded);
        const QString code = query.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded);
        const QString state = query.queryItemValue(QStringLiteral("state"), QUrl::FullyDecoded);
        const QString scope = query.queryItemValue(QStringLiteral("scope"), QUrl::FullyDecoded);

        // Validate state before trusting either the authorization code or error.
        if (state.isEmpty() || state != m_oauthState) {
            writeHttpHtmlResponse(socket, 400, QStringLiteral("Bad Request"),
                                  QStringLiteral("State Verification Failed"),
                                  QStringLiteral("OAuth state parameter did not match. Return to Kinetiqo Trainer and try again."),
                                  true);
            fail(QStringLiteral("Strava OAuth state did not match. Please try again."));
            return;
        }
        if (!scope.isEmpty()) m_scope = scope;
        stopLoopbackServer();

        if (!err.isEmpty()) {
            writeHttpHtmlResponse(socket, 200, QStringLiteral("OK"),
                                  QStringLiteral("Strava Authorization Cancelled"),
                                  QStringLiteral("Strava returned: %1. You can close this tab and return to Kinetiqo Trainer.").arg(err),
                                  true);
            fail(QStringLiteral("Strava authorization cancelled (%1).").arg(err));
            return;
        }
        if (code.isEmpty()) {
            writeHttpHtmlResponse(socket, 400, QStringLiteral("Bad Request"),
                                  QStringLiteral("Missing Authorization Code"),
                                  QStringLiteral("Strava did not return an authorization code. Return to Kinetiqo Trainer and try again."),
                                  true);
            fail(QStringLiteral("Strava did not return an authorization code."));
            return;
        }

        writeHttpHtmlResponse(socket, 200, QStringLiteral("OK"),
                              QStringLiteral("Strava Connected"),
                              QStringLiteral("Authorization received. You can close this browser tab and return to Kinetiqo Trainer."),
                              false);

        qInfo() << "[StravaAuth] Received OAuth callback code; exchanging for tokens";
        exchangeToken(QStringLiteral("authorization_code"), code);
    });
    QTcpServer *serverForTimeout = m_loopbackServer;
    QTimer::singleShot(10000, socket, [this, socket, serverForTimeout] {
        if (socket && !socket->property("oauthRequestHandled").toBool()) {
            socket->setProperty("oauthRequestHandled", true);
            writeHttpHtmlResponse(socket, 408, QStringLiteral("Request Timeout"),
                                  QStringLiteral("OAuth Callback Timed Out"),
                                  QStringLiteral("The local callback request was incomplete. Please retry authorization."), true);
            // Fail the current attempt immediately so the user can retry now.
            if (m_loopbackServer == serverForTimeout)
                fail(QStringLiteral("The local Strava OAuth callback was incomplete. Please retry authorization."));
        }
    });
    connect(socket, &QTcpSocket::disconnected, socket, &QTcpSocket::deleteLater);
}

void StravaConnectAuth::exchangeToken(const QString &grantType, const QString &codeOrToken)
{
    QUrlQuery params;
    params.addQueryItem(QStringLiteral("client_id"), m_clientId);
    params.addQueryItem(QStringLiteral("client_secret"), m_clientSecret);
    params.addQueryItem(QStringLiteral("grant_type"), grantType);
    if (grantType == QStringLiteral("authorization_code")) {
        params.addQueryItem(QStringLiteral("code"), codeOrToken);
    } else {
        params.addQueryItem(QStringLiteral("refresh_token"), codeOrToken);
    }

    QNetworkRequest req{QUrl(kStravaTokenUrl)};
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    req.setTransferTimeout(20000);

    QNetworkReply *reply = m_network.post(req, params.toString(QUrl::FullyEncoded).toUtf8());
    connect(reply, &QNetworkReply::finished, this, [this, reply, grantType] {
        if (!m_busy) {
            reply->deleteLater();
            return;
        }
        observeRateLimits(reply);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const auto netErr = reply->error();
        const QString netErrStr = reply->errorString();
        reply->deleteLater();

        if (netErr != QNetworkReply::NoError || status != 200) {
            qWarning() << "[StravaAuth] Token exchange failed grant=" << grantType << "status=" << status;
            if (status == 400 || status == 401) {
                fail(QStringLiteral("Strava rejected the credentials or token (%1).")
                    .arg(extractStravaErrorMessage(body, status, netErrStr)));
            } else {
                fail(extractStravaErrorMessage(body, status, netErrStr));
            }
            return;
        }

        const QJsonDocument doc = QJsonDocument::fromJson(body);
        if (!doc.isObject()) {
            fail(QStringLiteral("Strava token response was not valid JSON."));
            return;
        }
        const QJsonObject obj = doc.object();
        const QString returnedScope = obj.value(QStringLiteral("scope")).toString().trimmed();
        if (!returnedScope.isEmpty()) m_scope = returnedScope;
        const QString access = obj.value(QStringLiteral("access_token")).toString().trimmed();
        if (access.isEmpty()) {
            fail(QStringLiteral("Strava token response did not include an access token."));
            return;
        }
        m_accessToken = access;

        const qint64 expAt = obj.value(QStringLiteral("expires_at")).toVariant().toLongLong();
        const qint64 expIn = obj.value(QStringLiteral("expires_in")).toVariant().toLongLong();
        if (expAt > 0) {
            m_expiresAt = expAt;
        } else if (expIn > 0) {
            m_expiresAt = QDateTime::currentSecsSinceEpoch() + expIn;
        }

        // Strava rotates refresh_token on every exchange and invalidates the old one.
        const QString newRefresh = obj.value(QStringLiteral("refresh_token")).toString().trimmed();
        if (!newRefresh.isEmpty()) {
            m_refreshToken = newRefresh;
        }

        if (obj.contains(QStringLiteral("athlete")) && obj.value(QStringLiteral("athlete")).isObject()) {
            const QJsonObject ath = obj.value(QStringLiteral("athlete")).toObject();
            const qint64 aid = ath.value(QStringLiteral("id")).toVariant().toLongLong();
            if (aid > 0) m_athleteId = QString::number(aid);
            const QString first = ath.value(QStringLiteral("firstname")).toString().trimmed();
            const QString last = ath.value(QStringLiteral("lastname")).toString().trimmed();
            const QString combined = QStringLiteral("%1 %2").arg(first, last).trimmed();
            if (!combined.isEmpty()) m_displayName = combined;
        }

        if (!hasUploadScope(m_scope)) {
            // Persist the rotated refresh token before asking the user to re-authorize.
            emit tokensUpdated(tokens());
            fail(QStringLiteral("Strava authorization is missing activity:write. Reconnect using Authorize in Browser and grant upload permission."));
            return;
        }

        qInfo() << "[StravaAuth] Token exchange succeeded expiresAt=" << m_expiresAt;
        emit tokensUpdated(tokens());

        if (m_verifyAfterExchange) {
            fetchAthleteProfile();
        } else {
            m_busy = false;
            emit authenticated(m_displayName, m_athleteId);
        }
    });
}

void StravaConnectAuth::fetchAthleteProfile()
{
    QNetworkRequest req{QUrl(kStravaAthleteUrl)};
    req.setRawHeader("Authorization", QByteArrayLiteral("Bearer ") + m_accessToken.toUtf8());
    req.setTransferTimeout(15000);

    QNetworkReply *reply = m_network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        if (!m_busy) {
            reply->deleteLater();
            return;
        }
        observeRateLimits(reply);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const auto netErr = reply->error();
        const QString netErrStr = reply->errorString();
        reply->deleteLater();

        if (status == 401 && !m_retryRefreshOnVerify401 && hasRefreshCredentials()) {
            qInfo() << "[StravaAuth] Athlete profile returned 401; attempting refresh";
            m_retryRefreshOnVerify401 = true;
            m_verifyAfterExchange = true;
            exchangeToken(QStringLiteral("refresh_token"), m_refreshToken);
            return;
        }

        if (netErr != QNetworkReply::NoError || status < 200 || status >= 300) {
            fail(extractStravaErrorMessage(body, status, netErrStr));
            return;
        }

        const QJsonDocument doc = QJsonDocument::fromJson(body);
        if (doc.isObject()) {
            const QJsonObject ath = doc.object();
            const qint64 aid = ath.value(QStringLiteral("id")).toVariant().toLongLong();
            if (aid > 0) m_athleteId = QString::number(aid);
            const QString first = ath.value(QStringLiteral("firstname")).toString().trimmed();
            const QString last = ath.value(QStringLiteral("lastname")).toString().trimmed();
            const QString username = ath.value(QStringLiteral("username")).toString().trimmed();
            const QString fullName = QStringLiteral("%1 %2").arg(first, last).trimmed();
            m_displayName = !fullName.isEmpty() ? fullName : username;
        }

        m_busy = false;
        m_retryRefreshOnVerify401 = false;
        qInfo() << "[StravaAuth] Authenticated athleteId=" << m_athleteId << "name=" << m_displayName;
        emit tokensUpdated(tokens());
        emit authenticated(m_displayName, m_athleteId);
    });
}

void StravaConnectAuth::verifyCurrentSession()
{
    if (m_busy) {
        fail(QStringLiteral("A Strava authentication request is already running."));
        return;
    }
    if (!hasAnyToken()) {
        fail(QStringLiteral("No Strava credentials are saved."));
        return;
    }
    m_busy = true;
    m_verifyAfterExchange = true;
    m_retryRefreshOnVerify401 = false;
    if (!isAuthenticated() && hasRefreshCredentials()) {
        exchangeToken(QStringLiteral("refresh_token"), m_refreshToken);
    } else {
        fetchAthleteProfile();
    }
}

void StravaConnectAuth::refresh()
{
    if (m_busy) return;
    if (!hasRefreshCredentials()) {
        fail(QStringLiteral("Missing Strava Client ID, Client Secret, or Refresh Token."));
        return;
    }
    m_busy = true;
    m_verifyAfterExchange = false;
    m_retryRefreshOnVerify401 = false;
    exchangeToken(QStringLiteral("refresh_token"), m_refreshToken);
}

void StravaConnectAuth::restoreTokens(const QJsonObject &tokens)
{
    m_clientId = tokens.value(QStringLiteral("client_id")).toString().trimmed();
    m_clientSecret = tokens.value(QStringLiteral("client_secret")).toString().trimmed();
    m_refreshToken = tokens.value(QStringLiteral("refresh_token")).toString().trimmed();
    m_accessToken = tokens.value(QStringLiteral("access_token")).toString().trimmed();
    m_expiresAt = tokens.value(QStringLiteral("expires_at")).toVariant().toLongLong();
    m_scope = tokens.value(QStringLiteral("scope")).toString().trimmed();
    m_displayName = tokens.value(QStringLiteral("display_name")).toString().trimmed();
    m_athleteId = tokens.value(QStringLiteral("athlete_id")).toString().trimmed();
}

void StravaConnectAuth::clearSession()
{
    stopLoopbackServer();
    m_clientId.clear();
    m_clientSecret.clear();
    m_refreshToken.clear();
    m_accessToken.clear();
    m_scope.clear();
    m_displayName.clear();
    m_athleteId.clear();
    m_oauthState.clear();
    m_redirectUri.clear();
    m_expiresAt = 0;
    m_busy = false;
    m_retryRefreshOnVerify401 = false;
}

QString StravaConnectAuth::clientId() const { return m_clientId; }
QString StravaConnectAuth::clientSecret() const { return m_clientSecret; }
QString StravaConnectAuth::refreshToken() const { return m_refreshToken; }
QString StravaConnectAuth::accessToken() const { return m_accessToken; }

QJsonObject StravaConnectAuth::tokens() const
{
    QJsonObject obj;
    if (!m_clientId.isEmpty()) obj.insert(QStringLiteral("client_id"), m_clientId);
    if (!m_clientSecret.isEmpty()) obj.insert(QStringLiteral("client_secret"), m_clientSecret);
    if (!m_refreshToken.isEmpty()) obj.insert(QStringLiteral("refresh_token"), m_refreshToken);
    if (!m_accessToken.isEmpty()) obj.insert(QStringLiteral("access_token"), m_accessToken);
    if (m_expiresAt > 0) obj.insert(QStringLiteral("expires_at"), m_expiresAt);
    if (!m_scope.isEmpty()) obj.insert(QStringLiteral("scope"), m_scope);
    if (!m_displayName.isEmpty()) obj.insert(QStringLiteral("display_name"), m_displayName);
    if (!m_athleteId.isEmpty()) obj.insert(QStringLiteral("athlete_id"), m_athleteId);
    return obj;
}

QString StravaConnectAuth::displayName() const { return m_displayName; }
QString StravaConnectAuth::athleteId() const { return m_athleteId; }
QString StravaConnectAuth::scope() const { return m_scope; }
qint64 StravaConnectAuth::tokenExpiresAt() const { return m_expiresAt; }

bool StravaConnectAuth::isAuthenticated() const
{
    if (m_accessToken.isEmpty()) return false;
    if (m_expiresAt <= 0) return true;
    return QDateTime::currentSecsSinceEpoch() < (m_expiresAt - kRefreshSkewSeconds);
}

bool StravaConnectAuth::hasRefreshCredentials() const
{
    return !m_clientId.isEmpty() && !m_clientSecret.isEmpty() && !m_refreshToken.isEmpty();
}

bool StravaConnectAuth::hasAnyToken() const
{
    return !m_accessToken.isEmpty() || hasRefreshCredentials();
}

bool StravaConnectAuth::isBusy() const { return m_busy; }
bool StravaConnectAuth::isAwaitingBrowserOAuth() const { return m_loopbackServer != nullptr; }

void StravaConnectAuth::observeRateLimits(QNetworkReply *reply)
{
    if (!reply) return;
    const QString warn = checkRateLimitWarning(
        QString::fromLatin1(reply->rawHeader("X-RateLimit-Limit")),
        QString::fromLatin1(reply->rawHeader("X-RateLimit-Usage")),
        QString::fromLatin1(reply->rawHeader("X-ReadRateLimit-Limit")),
        QString::fromLatin1(reply->rawHeader("X-ReadRateLimit-Usage")));
    if (!warn.isEmpty()) {
        qWarning() << "[StravaAuth]" << warn;
        emit rateLimitWarning(warn);
    }
}

void StravaConnectAuth::stopLoopbackServer()
{
    if (m_loopbackServer) {
        m_loopbackServer->close();
        m_loopbackServer->deleteLater();
        m_loopbackServer = nullptr;
    }
}

void StravaConnectAuth::fail(const QString &message)
{
    stopLoopbackServer();
    m_busy = false;
    m_retryRefreshOnVerify401 = false;
    qWarning() << "[StravaAuth]" << message;
    emit authenticationFailed(message);
}
