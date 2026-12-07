#pragma once
#include <QJsonObject>
#include <QByteArray>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPair>
#include <QString>
#include <QUrl>

class QTcpServer;

// Strava API v3 OAuth2 client mirroring lhotakj/kinetiqo (src/kinetiqo/strava.py & web/app.py).
// Handles refresh_token rotation, authorization_code exchange (via local loopback callback),
// access token expiry checking (120s buffer), athlete profile verification, and rate-limit monitoring.
class StravaConnectAuth final : public QObject {
    Q_OBJECT
public:
    explicit StravaConnectAuth(QObject *parent = nullptr);
    ~StravaConnectAuth() override;

    void beginConnectWithTokens(const QString &clientId, const QString &clientSecret, const QString &refreshToken);
    void beginBrowserOAuth(const QString &clientId, const QString &clientSecret);
    void cancelBrowserOAuth();
    void verifyCurrentSession();
    void restoreTokens(const QJsonObject &tokens);
    void refresh();
    void clearSession();

    QString clientId() const;
    QString clientSecret() const;
    QString refreshToken() const;
    QString accessToken() const;
    QJsonObject tokens() const;
    QString displayName() const;
    QString athleteId() const;
    QString scope() const;
    qint64 tokenExpiresAt() const;

    bool isAuthenticated() const;
    bool hasRefreshCredentials() const;
    bool hasAnyToken() const;
    bool isBusy() const;
    bool isAwaitingBrowserOAuth() const;

    static bool hasUploadScope(const QString &scope);
    static bool parseLoopbackRequest(const QByteArray &buffer, QUrl *requestUrl, bool *isComplete);
    static QUrl buildAuthorizeUrl(const QString &clientId, const QString &redirectUri, const QString &state);
    static bool parseRateLimitHeader(const QString &headerValue, QPair<int, int> *outPair);
    static QString checkRateLimitWarning(const QString &limitHeader, const QString &usageHeader,
                                         const QString &readLimitHeader = {}, const QString &readUsageHeader = {});
    static QString extractStravaErrorMessage(const QByteArray &body, int httpStatus, const QString &networkError);

signals:
    void browserAuthorizationStarted(const QUrl &authorizeUrl);
    void authenticated(const QString &displayName, const QString &athleteId);
    void authenticationFailed(const QString &message);
    void tokensUpdated(const QJsonObject &tokens);
    void rateLimitWarning(const QString &warning);

private:
    void exchangeToken(const QString &grantType, const QString &codeOrToken);
    void fetchAthleteProfile();
    void handleLoopbackConnection();
    void observeRateLimits(class QNetworkReply *reply);
    void stopLoopbackServer();
    void fail(const QString &message);

    QNetworkAccessManager m_network;
    QTcpServer *m_loopbackServer = nullptr;
    QString m_clientId;
    QString m_clientSecret;
    QString m_refreshToken;
    QString m_accessToken;
    QString m_scope;
    QString m_displayName;
    QString m_athleteId;
    QString m_oauthState;
    QString m_redirectUri;
    qint64 m_expiresAt = 0;
    bool m_busy = false;
    bool m_verifyAfterExchange = true;
    bool m_retryRefreshOnVerify401 = false;
};
