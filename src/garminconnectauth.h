#pragma once
#include <QObject>
#include <QMap>
#include <QNetworkAccessManager>
#include <QJsonObject>
#include <QString>
#include <QUrl>
#include <functional>

class QNetworkReply;

// Unofficial Garmin Connect SSO/MFA + OAuth1-to-OAuth2 token exchange.
// This mirrors the working Kinetiqo Python client. Garmin may change these
// private endpoints without notice; no Garmin password is persisted.
class GarminConnectAuth final : public QObject {
    Q_OBJECT
public:
    struct Endpoints {
        QUrl oauthConsumerCredentials;
        QUrl connectApiBase;
    };

    enum class RefreshFailure {
        None,
        Temporary,
        CredentialsRejected,
        InvalidResponse,
        Storage
    };
    Q_ENUM(RefreshFailure)

    using CredentialPersister = std::function<bool(const QJsonObject &, QString *)>;

    explicit GarminConnectAuth(QObject *parent = nullptr);
    GarminConnectAuth(const Endpoints &endpoints, QObject *parent = nullptr);

    void setCredentialPersister(CredentialPersister persister);
    void setDomain(const QString &domain);
    QString domain() const;

    void beginLogin(const QString &email, const QString &password);
    void submitMfa(const QString &code);
    void importToken(const QString &rawTokenText);
    void verifyCurrentSession();
    void restoreTokens(const QJsonObject &tokens);
    void refresh();
    void clearSession();

    QString accessToken() const;
    QJsonObject tokens() const;
    QString displayName() const;
    QString userId() const;
    QString email() const;
    qint64 tokenExpiresAt() const;
    bool isAuthenticated() const;
    bool hasRefreshCredentials() const;
    bool hasAnyToken() const;
    bool isBusy() const;
    bool hasPendingMfa() const;

    static bool parseTokenInput(const QString &rawTokenText, QJsonObject *outBundle, QString *error = nullptr);
    static QString csrfFromHtml(const QByteArray &html);
    static QUrl buildSsoEmbedUrl(const QUrl &baseUrl, const QString &domain);
    static bool parseMfaChallenge(const QUrl &baseUrl, const QByteArray &html, const QString &domain,
                                  QString *outActionUrl, QMap<QString, QString> *outHiddenFields,
                                  QString *outCsrf = nullptr);

signals:
    void mfaRequired();
    void authenticated(const QString &displayName, const QString &userId);
    void authenticationFailed(const QString &message);
    void authenticationIssue(GarminConnectAuth::RefreshFailure failure, const QString &message);
    void tokensUpdated(const QJsonObject &tokens);
    void refreshCompleted(bool success, GarminConnectAuth::RefreshFailure failure,
                          const QString &message);

private:
    void ensureConsumerCredentials(const std::function<void()> &onReady);
    QUrl connectApiUrl(const QString &path) const;
    void fetchSignInPage();
    void postCredentials();
    void completeTicket(const QString &ticket);
    void exchangeOAuth2();
    void verifySession();
    void fail(const QString &message, RefreshFailure refreshFailure = RefreshFailure::Temporary);
    bool persistCredentials(const QJsonObject &credentials, QString *error) const;
    QString oauth1Header(const QByteArray &method, const QUrl &url,
                         const QString &token = {}, const QString &tokenSecret = {},
                         const QMap<QString, QString> &extra = {}) const;
    static QString extractTicket(const QUrl &url, const QByteArray &body);
    static QString encodeOAuth(const QString &value);
    static QString sanitizeDomain(const QString &domain);

    QNetworkAccessManager m_network;
    Endpoints m_endpoints;
    CredentialPersister m_credentialPersister;
    QString m_domain = QStringLiteral("garmin.com");
    QString m_email, m_password, m_csrf, m_mfaUrl, m_referer;
    QMap<QString, QString> m_mfaHiddenFields;
    QString m_displayName, m_userId;
    QString m_oauthConsumerKey, m_oauthConsumerSecret;
    QJsonObject m_oauth1, m_oauth2;
    bool m_busy = false;
    bool m_verifyAfterExchange = true;
    bool m_retryRefreshOnVerify401 = false;
    bool m_isRefreshOperation = false;
    quint64 m_generation = 0;
};
