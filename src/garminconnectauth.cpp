#include "garminconnectauth.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>
#include <QRegularExpression>
#include <QRandomGenerator>
#include <QByteArray>
#include <algorithm>

namespace {
const QByteArray kUserAgent("GCM-iOS-5.7.2.1");
const QByteArray kConsumerUrl("https://thegarth.s3.amazonaws.com/oauth_consumer.json");

QByteArray hmacSha1(const QByteArray &key, const QByteArray &message)
{
    QByteArray k = key;
    if (k.size() > 64) k = QCryptographicHash::hash(k, QCryptographicHash::Sha1);
    k = k.leftJustified(64, '\0', true);
    QByteArray inner(64, '\0'), outer(64, '\0');
    for (int i = 0; i < 64; ++i) {
        inner[i] = char(uchar(k[i]) ^ 0x36);
        outer[i] = char(uchar(k[i]) ^ 0x5c);
    }
    return QCryptographicHash::hash(
        outer + QCryptographicHash::hash(inner + message, QCryptographicHash::Sha1),
        QCryptographicHash::Sha1);
}

QString randomNonce()
{
    QByteArray b(16, '\0');
    for (auto &v : b) v = char(QRandomGenerator::global()->generate() & 0xff);
    return QString::fromLatin1(b.toHex());
}

QString formValue(const QString &v)
{
    return QString::fromLatin1(QUrl::toPercentEncoding(v, QByteArray("-._~")));
}

QString formatHttpFailure(const QString &prefix, int status, const QNetworkReply *reply)
{
    if (status <= 0 && reply && reply->error() != QNetworkReply::NoError) {
        return QStringLiteral("%1: %2").arg(prefix, reply->errorString());
    }
    return QStringLiteral("%1 (HTTP %2).").arg(prefix).arg(status);
}
} // namespace

GarminConnectAuth::GarminConnectAuth(QObject *parent) : QObject(parent), m_network()
{
    m_network.setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
}

QString GarminConnectAuth::sanitizeDomain(const QString &domain)
{
    return domain.trimmed().compare(QStringLiteral("garmin.cn"), Qt::CaseInsensitive) == 0
        ? QStringLiteral("garmin.cn")
        : QStringLiteral("garmin.com");
}

void GarminConnectAuth::setDomain(const QString &domain)
{
    m_domain = sanitizeDomain(domain);
}

QString GarminConnectAuth::domain() const { return m_domain; }

QString GarminConnectAuth::encodeOAuth(const QString &v) { return formValue(v); }

QString GarminConnectAuth::oauth1Header(const QByteArray &method, const QUrl &url,
                                         const QString &token, const QString &tokenSecret,
                                         const QMap<QString, QString> &extra) const
{
    if (m_oauthConsumerKey.isEmpty() || m_oauthConsumerSecret.isEmpty()) return {};
    QMap<QString, QString> params;
    params.insert(QStringLiteral("oauth_consumer_key"), m_oauthConsumerKey);
    params.insert(QStringLiteral("oauth_nonce"), randomNonce());
    params.insert(QStringLiteral("oauth_signature_method"), QStringLiteral("HMAC-SHA1"));
    params.insert(QStringLiteral("oauth_timestamp"), QString::number(QDateTime::currentSecsSinceEpoch()));
    params.insert(QStringLiteral("oauth_version"), QStringLiteral("1.0"));
    if (!token.isEmpty()) params.insert(QStringLiteral("oauth_token"), token);
    for (auto it = extra.cbegin(); it != extra.cend(); ++it) params.insert(it.key(), it.value());
    QStringList pairs;
    for (auto it = params.cbegin(); it != params.cend(); ++it) {
        pairs << encodeOAuth(it.key()) + QStringLiteral("=") + encodeOAuth(it.value());
    }
    std::sort(pairs.begin(), pairs.end());
    const QString baseUrl = url.adjusted(QUrl::RemoveQuery | QUrl::RemoveFragment).toString(QUrl::FullyEncoded);
    const QString base = encodeOAuth(QString::fromLatin1(method).toUpper()) + QStringLiteral("&")
        + encodeOAuth(baseUrl) + QStringLiteral("&") + encodeOAuth(pairs.join(QLatin1Char('&')));
    const QByteArray signingKey = (encodeOAuth(m_oauthConsumerSecret) + QStringLiteral("&") + encodeOAuth(tokenSecret)).toLatin1();
    const QString signature = QString::fromLatin1(hmacSha1(signingKey, base.toLatin1()).toBase64());
    params.insert(QStringLiteral("oauth_signature"), signature);
    QStringList header;
    for (auto it = params.cbegin(); it != params.cend(); ++it) {
        if (it.key().startsWith(QStringLiteral("oauth_"))) {
            header << encodeOAuth(it.key()) + QStringLiteral("=\"") + encodeOAuth(it.value()) + QStringLiteral("\"");
        }
    }
    std::sort(header.begin(), header.end());
    return QStringLiteral("OAuth ") + header.join(QStringLiteral(", "));
}

void GarminConnectAuth::ensureConsumerCredentials(const std::function<void()> &onReady)
{
    if (!m_oauthConsumerKey.isEmpty() && !m_oauthConsumerSecret.isEmpty()) {
        if (onReady) onReady();
        return;
    }
    QNetworkRequest req{QUrl(QString::fromLatin1(kConsumerUrl))};
    req.setTransferTimeout(10000);
    req.setRawHeader("User-Agent", kUserAgent);
    auto *r = m_network.get(req);
    connect(r, &QNetworkReply::finished, this, [this, r, onReady] {
        const auto body = r->readAll();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString errStr = r->errorString();
        const auto netErr = r->error();
        r->deleteLater();
        const auto doc = QJsonDocument::fromJson(body);
        m_oauthConsumerKey = doc.object().value(QStringLiteral("consumer_key")).toString();
        m_oauthConsumerSecret = doc.object().value(QStringLiteral("consumer_secret")).toString();
        if (status < 200 || status >= 300 || m_oauthConsumerKey.isEmpty() || m_oauthConsumerSecret.isEmpty()) {
            const QString msg = (status <= 0 && netErr != QNetworkReply::NoError)
                ? QStringLiteral("Could not retrieve Garmin OAuth consumer credentials: %1").arg(errStr)
                : QStringLiteral("Could not retrieve Garmin OAuth consumer credentials.");
            fail(msg);
            return;
        }
        if (onReady) onReady();
    });
}

void GarminConnectAuth::beginLogin(const QString &email, const QString &password)
{
    if (m_busy) {
        fail(QStringLiteral("A Garmin authentication request is already running."));
        return;
    }
    if (email.trimmed().isEmpty() || password.isEmpty()) {
        fail(QStringLiteral("Enter your Garmin Connect email and password."));
        return;
    }
    const QString keptDomain = m_domain;
    clearSession();
    m_domain = keptDomain;
    m_email = email.trimmed();
    m_password = password;
    m_busy = true;
    m_retryRefreshOnVerify401 = false;
    ensureConsumerCredentials([this] { fetchSignInPage(); });
}

void GarminConnectAuth::fetchSignInPage()
{
    const QString sso = QStringLiteral("https://sso.") + m_domain + QStringLiteral("/sso");
    QUrl url(sso + QStringLiteral("/signin"));
    QUrlQuery q;
    const QString embed = sso + QStringLiteral("/embed");
    q.addQueryItem(QStringLiteral("id"), QStringLiteral("gauth-widget"));
    q.addQueryItem(QStringLiteral("embedWidget"), QStringLiteral("true"));
    q.addQueryItem(QStringLiteral("gauthHost"), sso);
    q.addQueryItem(QStringLiteral("service"), embed);
    q.addQueryItem(QStringLiteral("source"), embed);
    q.addQueryItem(QStringLiteral("redirectAfterAccountLoginUrl"), embed);
    q.addQueryItem(QStringLiteral("redirectAfterAccountCreationUrl"), embed);
    url.setQuery(q);
    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    req.setRawHeader("User-Agent", kUserAgent);
    auto *r = m_network.get(req);
    connect(r, &QNetworkReply::finished, this, [this, r] {
        const QByteArray body = r->readAll();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        r->deleteLater();
        if (status < 200 || status >= 300) {
            fail(formatHttpFailure(QStringLiteral("Garmin sign-in page failed"), status, r));
            return;
        }
        m_csrf = csrfFromHtml(body);
        postCredentials();
    });
}

QString GarminConnectAuth::csrfFromHtml(const QByteArray &html)
{
    QRegularExpression re(R"(name=["']_csrf["']\s+value=["']([^"']*)["'])", QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(QString::fromUtf8(html));
    return m.hasMatch() ? m.captured(1) : QString();
}

void GarminConnectAuth::postCredentials()
{
    const QString sso = QStringLiteral("https://sso.") + m_domain + QStringLiteral("/sso");
    QUrl url(sso + QStringLiteral("/signin"));
    QUrlQuery q;
    const QString embed = sso + QStringLiteral("/embed");
    q.addQueryItem(QStringLiteral("id"), QStringLiteral("gauth-widget"));
    q.addQueryItem(QStringLiteral("embedWidget"), QStringLiteral("true"));
    q.addQueryItem(QStringLiteral("gauthHost"), sso);
    q.addQueryItem(QStringLiteral("service"), embed);
    q.addQueryItem(QStringLiteral("source"), embed);
    q.addQueryItem(QStringLiteral("redirectAfterAccountLoginUrl"), embed);
    q.addQueryItem(QStringLiteral("redirectAfterAccountCreationUrl"), embed);
    url.setQuery(q);
    QUrlQuery form;
    form.addQueryItem(QStringLiteral("username"), m_email);
    form.addQueryItem(QStringLiteral("password"), m_password);
    form.addQueryItem(QStringLiteral("embed"), QStringLiteral("true"));
    form.addQueryItem(QStringLiteral("_csrf"), m_csrf);
    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    req.setRawHeader("User-Agent", kUserAgent);
    req.setRawHeader("Origin", (QStringLiteral("https://sso.") + m_domain).toUtf8());
    req.setRawHeader("Referer", url.toString().toUtf8());
    auto *r = m_network.post(req, form.query(QUrl::FullyEncoded).toUtf8());
    connect(r, &QNetworkReply::finished, this, [this, r] {
        const QByteArray body = r->readAll();
        const QUrl finalUrl = r->url();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = r->error();
        const QString errStr = r->errorString();
        r->deleteLater();
        m_password.clear();
        if (status == 429) {
            fail(QStringLiteral("Garmin login rate limited. Try again later or import an existing token."));
            return;
        }
        if (status == 401 || status == 403 || status < 200 || status >= 400) {
            if (status <= 0 && netErr != QNetworkReply::NoError) {
                fail(QStringLiteral("Garmin login network error: %1").arg(errStr));
            } else {
                fail(QStringLiteral("Garmin login failed or was blocked (HTTP %1). You can also import a token in Integrations.").arg(status));
            }
            return;
        }
        const QString html = QString::fromUtf8(body);
        if (html.contains(QStringLiteral("<title>MFA"), Qt::CaseInsensitive)
            || html.contains(QStringLiteral("verifyMFA"), Qt::CaseInsensitive)) {
            m_csrf = csrfFromHtml(body);
            QRegularExpression action(R"(action=["']([^"']*verifyMFA[^"']*))", QRegularExpression::CaseInsensitiveOption);
            const auto m = action.match(html);
            m_mfaUrl = m.hasMatch()
                ? QUrl(finalUrl).resolved(QUrl(m.captured(1))).toString()
                : QStringLiteral("https://sso.") + m_domain + QStringLiteral("/sso/verifyMFA/loginEnterMfaCode");
            m_referer = finalUrl.toString();
            m_busy = false;
            emit mfaRequired();
            return;
        }
        const QString ticket = extractTicket(finalUrl, body);
        if (ticket.isEmpty()) {
            if (html.contains(QStringLiteral("captcha"), Qt::CaseInsensitive)
                || html.contains(QStringLiteral("cloudflare"), Qt::CaseInsensitive)) {
                fail(QStringLiteral("Garmin SSO requested anti-bot verification. Import an OAuth token instead or try again later."));
            } else if (html.contains(QStringLiteral("locked"), Qt::CaseInsensitive)) {
                fail(QStringLiteral("Garmin account appears locked or requires web verification on connect.garmin.com."));
            } else {
                fail(QStringLiteral("Garmin SSO did not return a service ticket. Check credentials or account status."));
            }
            return;
        }
        completeTicket(ticket);
    });
}

void GarminConnectAuth::submitMfa(const QString &code)
{
    if (m_busy) {
        fail(QStringLiteral("A Garmin authentication request is already running."));
        return;
    }
    if (code.trimmed().isEmpty() || m_mfaUrl.isEmpty()) {
        fail(QStringLiteral("No pending Garmin MFA challenge."));
        return;
    }
    m_busy = true;
    QUrl url(m_mfaUrl);
    QUrlQuery q(url);
    const QString sso = QStringLiteral("https://sso.") + m_domain + QStringLiteral("/sso");
    const QString embed = sso + QStringLiteral("/embed");
    q.addQueryItem(QStringLiteral("id"), QStringLiteral("gauth-widget"));
    q.addQueryItem(QStringLiteral("embedWidget"), QStringLiteral("true"));
    q.addQueryItem(QStringLiteral("gauthHost"), sso);
    q.addQueryItem(QStringLiteral("service"), embed);
    q.addQueryItem(QStringLiteral("source"), embed);
    q.addQueryItem(QStringLiteral("redirectAfterAccountLoginUrl"), embed);
    q.addQueryItem(QStringLiteral("redirectAfterAccountCreationUrl"), embed);
    url.setQuery(q);
    QUrlQuery form;
    form.addQueryItem(QStringLiteral("mfa-code"), code.trimmed());
    form.addQueryItem(QStringLiteral("embed"), QStringLiteral("true"));
    form.addQueryItem(QStringLiteral("_csrf"), m_csrf);
    form.addQueryItem(QStringLiteral("fromPage"), QStringLiteral("setupEnterMfaCode"));
    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    req.setRawHeader("User-Agent", kUserAgent);
    req.setRawHeader("Origin", (QStringLiteral("https://sso.") + m_domain).toUtf8());
    req.setRawHeader("Referer", m_referer.toUtf8());
    auto *r = m_network.post(req, form.query(QUrl::FullyEncoded).toUtf8());
    connect(r, &QNetworkReply::finished, this, [this, r] {
        const QByteArray body = r->readAll();
        const QUrl finalUrl = r->url();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = r->error();
        const QString errStr = r->errorString();
        r->deleteLater();
        if (status == 429) {
            fail(QStringLiteral("Garmin MFA rate limited. Try again later."));
            return;
        }
        if (status < 200 || status >= 400) {
            if (status <= 0 && netErr != QNetworkReply::NoError) {
                fail(QStringLiteral("Garmin MFA network error: %1").arg(errStr));
            } else {
                fail(QStringLiteral("Garmin MFA verification failed (HTTP %1).").arg(status));
            }
            return;
        }
        const QString ticket = extractTicket(finalUrl, body);
        if (ticket.isEmpty()) {
            fail(QStringLiteral("Garmin MFA verification did not return a service ticket. Check the MFA code."));
            return;
        }
        completeTicket(ticket);
    });
}

QString GarminConnectAuth::extractTicket(const QUrl &url, const QByteArray &body)
{
    const QUrlQuery q(url);
    const QString t = q.queryItemValue(QStringLiteral("ticket"));
    if (!t.isEmpty()) return t;

    QString s = QString::fromUtf8(body);
    s.replace(QStringLiteral("\\u002F"), QStringLiteral("/"));
    s.replace(QStringLiteral("\\u003D"), QStringLiteral("="));
    s.replace(QStringLiteral("\\u0026"), QStringLiteral("&"));
    s.replace(QStringLiteral("\\/"), QStringLiteral("/"));
    QRegularExpression re(R"((?:embed\?ticket=|[?&]ticket=)(ST-[^"'&\s\\<>]+))");
    const auto m = re.match(s);
    if (!m.hasMatch()) return QString();
    return QUrl::fromPercentEncoding(m.captured(1).toUtf8());
}

void GarminConnectAuth::completeTicket(const QString &ticket)
{
    QUrl url(QStringLiteral("https://connectapi.") + m_domain + QStringLiteral("/oauth-service/oauth/preauthorized"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("ticket"), ticket);
    q.addQueryItem(QStringLiteral("login-url"), QStringLiteral("https://sso.") + m_domain + QStringLiteral("/sso/embed"));
    q.addQueryItem(QStringLiteral("accepts-mfa-tokens"), QStringLiteral("true"));
    url.setQuery(q);
    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    req.setRawHeader("User-Agent", kUserAgent);
    const QString auth = oauth1Header(
        "GET", url, {}, {},
        {{QStringLiteral("ticket"), ticket},
         {QStringLiteral("login-url"), QStringLiteral("https://sso.") + m_domain + QStringLiteral("/sso/embed")},
         {QStringLiteral("accepts-mfa-tokens"), QStringLiteral("true")}});
    if (!auth.isEmpty()) req.setRawHeader("Authorization", auth.toUtf8());
    auto *r = m_network.get(req);
    connect(r, &QNetworkReply::finished, this, [this, r] {
        const QByteArray body = r->readAll();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray ct = r->header(QNetworkRequest::ContentTypeHeader).toByteArray();
        const auto netErr = r->error();
        const QString errStr = r->errorString();
        r->deleteLater();
        if (status < 200 || status >= 300) {
            if (status <= 0 && netErr != QNetworkReply::NoError) {
                fail(QStringLiteral("Garmin service-ticket exchange network error: %1").arg(errStr));
            } else {
                fail(QStringLiteral("Garmin service-ticket exchange failed (HTTP %1).").arg(status));
            }
            return;
        }
        if (ct.contains("json")) {
            m_oauth1 = QJsonDocument::fromJson(body).object();
        } else {
            const QUrlQuery parsed(QString::fromUtf8(body));
            m_oauth1 = {
                {QStringLiteral("oauth_token"), parsed.queryItemValue(QStringLiteral("oauth_token"))},
                {QStringLiteral("oauth_token_secret"), parsed.queryItemValue(QStringLiteral("oauth_token_secret"))}
            };
        }
        if (m_oauth1.value(QStringLiteral("oauth_token")).toString().isEmpty()
            || m_oauth1.value(QStringLiteral("oauth_token_secret")).toString().isEmpty()) {
            fail(QStringLiteral("Garmin did not return OAuth1 credentials."));
            return;
        }
        m_oauth1.insert(QStringLiteral("domain"), m_domain);
        m_verifyAfterExchange = true;
        exchangeOAuth2();
    });
}

void GarminConnectAuth::exchangeOAuth2()
{
    ensureConsumerCredentials([this] {
        QUrl url(QStringLiteral("https://connectapi.") + m_domain + QStringLiteral("/oauth-service/oauth/exchange/user/2.0"));
        QUrlQuery form;
        const QString mfa = m_oauth1.value(QStringLiteral("mfa_token")).toString();
        if (!mfa.isEmpty()) form.addQueryItem(QStringLiteral("mfa_token"), mfa);
        QNetworkRequest req(url);
        req.setTransferTimeout(15000);
        req.setRawHeader("User-Agent", kUserAgent);
        const QString auth = oauth1Header(
            "POST", url,
            m_oauth1.value(QStringLiteral("oauth_token")).toString(),
            m_oauth1.value(QStringLiteral("oauth_token_secret")).toString(),
            mfa.isEmpty() ? QMap<QString, QString>{} : QMap<QString, QString>{{QStringLiteral("mfa_token"), mfa}});
        if (!auth.isEmpty()) req.setRawHeader("Authorization", auth.toUtf8());

        QNetworkReply *r = nullptr;
        if (!mfa.isEmpty()) {
            req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
            r = m_network.post(req, form.query(QUrl::FullyEncoded).toUtf8());
        } else {
            r = m_network.sendCustomRequest(req, "POST");
        }
        connect(r, &QNetworkReply::finished, this, [this, r] {
            const QByteArray body = r->readAll();
            const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const auto netErr = r->error();
            const QString errStr = r->errorString();
            r->deleteLater();
            if (status == 429) {
                fail(QStringLiteral("Garmin rate limited the token exchange."));
                return;
            }
            if (status == 401 || status == 403) {
                fail(QStringLiteral("Garmin OAuth1 -> OAuth2 exchange unauthorized. Reconnect your Garmin account."));
                return;
            }
            if (status < 200 || status >= 300) {
                if (status <= 0 && netErr != QNetworkReply::NoError) {
                    fail(QStringLiteral("Garmin OAuth1-to-OAuth2 exchange network error: %1").arg(errStr));
                } else {
                    fail(QStringLiteral("Garmin OAuth1-to-OAuth2 exchange failed (HTTP %1).").arg(status));
                }
                return;
            }
            m_oauth2 = QJsonDocument::fromJson(body).object();
            if (m_oauth2.value(QStringLiteral("expires_at")).isUndefined()
                && !m_oauth2.value(QStringLiteral("expires_in")).isUndefined()) {
                m_oauth2.insert(QStringLiteral("expires_at"),
                                QDateTime::currentSecsSinceEpoch() + m_oauth2.value(QStringLiteral("expires_in")).toInt());
            }
            emit tokensUpdated(tokens());
            if (m_verifyAfterExchange) {
                verifySession();
            } else {
                m_busy = false;
            }
        });
    });
}

void GarminConnectAuth::verifySession()
{
    QNetworkRequest req(QUrl(QStringLiteral("https://connectapi.") + m_domain + QStringLiteral("/userprofile-service/socialProfile")));
    req.setTransferTimeout(15000);
    req.setRawHeader("Authorization", (QStringLiteral("Bearer ") + accessToken()).toUtf8());
    req.setRawHeader("User-Agent", kUserAgent);
    auto *r = m_network.get(req);
    connect(r, &QNetworkReply::finished, this, [this, r] {
        const QByteArray body = r->readAll();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = r->error();
        const QString errStr = r->errorString();
        r->deleteLater();
        if ((status == 401 || status == 403) && m_retryRefreshOnVerify401 && hasRefreshCredentials()) {
            m_retryRefreshOnVerify401 = false;
            m_verifyAfterExchange = true;
            exchangeOAuth2();
            return;
        }
        m_retryRefreshOnVerify401 = false;
        if (status < 200 || status >= 300) {
            if (status <= 0 && netErr != QNetworkReply::NoError) {
                fail(QStringLiteral("Garmin session verification network error: %1").arg(errStr));
            } else if (status == 401 || status == 403) {
                fail(QStringLiteral("Garmin token was rejected or expired (HTTP %1). Sign in or paste a fresh token.").arg(status));
            } else {
                fail(QStringLiteral("Garmin session verification failed (HTTP %1).").arg(status));
            }
            return;
        }
        const auto o = QJsonDocument::fromJson(body).object();
        m_displayName = o.value(QStringLiteral("displayName")).toString(
            o.value(QStringLiteral("fullName")).toString(
                o.value(QStringLiteral("userName")).toString()));
        m_userId = o.value(QStringLiteral("profileId")).toVariant().toString();
        m_busy = false;
        m_mfaUrl.clear();
        emit tokensUpdated(tokens());
        emit authenticated(m_displayName, m_userId);
    });
}

bool GarminConnectAuth::parseTokenInput(const QString &rawTokenText, QJsonObject *outBundle, QString *error)
{
    if (!outBundle) {
        if (error) *error = QStringLiteral("Internal output error.");
        return false;
    }
    QString trimmed = rawTokenText.trimmed();
    if (trimmed.isEmpty()) {
        if (error) *error = QStringLiteral("Paste a Garmin OAuth token JSON or Bearer access token.");
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(trimmed.toUtf8(), &parseError);
    if (parseError.error == QJsonParseError::NoError) {
        if (doc.isObject()) {
            const QJsonObject obj = doc.object();
            if (obj.contains(QStringLiteral("oauth1_token")) || obj.contains(QStringLiteral("oauth2_token"))) {
                const QJsonObject o1 = obj.value(QStringLiteral("oauth1_token")).toObject();
                const QJsonObject o2 = obj.value(QStringLiteral("oauth2_token")).toObject();
                const bool hasO1 = !o1.value(QStringLiteral("oauth_token")).toString().isEmpty()
                    && !o1.value(QStringLiteral("oauth_token_secret")).toString().isEmpty();
                const bool hasO2 = !o2.value(QStringLiteral("access_token")).toString().isEmpty();
                if (!hasO1 && !hasO2) {
                    if (error) *error = QStringLiteral("Token JSON does not contain valid oauth1_token or oauth2_token credentials.");
                    return false;
                }
                *outBundle = obj;
                return true;
            }
            if (!obj.value(QStringLiteral("access_token")).toString().isEmpty()) {
                *outBundle = QJsonObject{{QStringLiteral("oauth2_token"), obj}};
                return true;
            }
            if (!obj.value(QStringLiteral("oauth_token")).toString().isEmpty()
                && !obj.value(QStringLiteral("oauth_token_secret")).toString().isEmpty()) {
                *outBundle = QJsonObject{{QStringLiteral("oauth1_token"), obj}};
                return true;
            }
            if (error) *error = QStringLiteral("JSON object does not contain access_token or oauth_token fields.");
            return false;
        }
        if (doc.isArray()) {
            const QJsonArray arr = doc.array();
            QJsonObject o1, o2;
            for (const QJsonValue &val : arr) {
                const QJsonObject item = val.toObject();
                if (!item.value(QStringLiteral("oauth_token")).toString().isEmpty()
                    && !item.value(QStringLiteral("oauth_token_secret")).toString().isEmpty()) {
                    o1 = item;
                } else if (!item.value(QStringLiteral("access_token")).toString().isEmpty()) {
                    o2 = item;
                }
            }
            if (o1.isEmpty() && o2.isEmpty()) {
                if (error) *error = QStringLiteral("Token array did not contain recognizable Garmin OAuth1 or OAuth2 objects.");
                return false;
            }
            QJsonObject bundle;
            if (!o1.isEmpty()) bundle.insert(QStringLiteral("oauth1_token"), o1);
            if (!o2.isEmpty()) bundle.insert(QStringLiteral("oauth2_token"), o2);
            *outBundle = bundle;
            return true;
        }
    }

    if (trimmed.startsWith(QStringLiteral("Bearer "), Qt::CaseInsensitive)) {
        trimmed = trimmed.mid(7).trimmed();
    }
    static const QRegularExpression kWhitespaceRe(QStringLiteral("\\s"));
    if (trimmed.contains(kWhitespaceRe) || trimmed.size() < 16) {
        if (error) *error = QStringLiteral("Invalid token format. Paste valid Garmin token JSON or a Bearer access token.");
        return false;
    }
    *outBundle = QJsonObject{
        {QStringLiteral("oauth2_token"), QJsonObject{{QStringLiteral("access_token"), trimmed}}}
    };
    return true;
}

void GarminConnectAuth::importToken(const QString &rawTokenText)
{
    if (m_busy) {
        fail(QStringLiteral("A Garmin authentication request is already running."));
        return;
    }
    QJsonObject bundle;
    QString parseErr;
    if (!parseTokenInput(rawTokenText, &bundle, &parseErr)) {
        fail(parseErr);
        return;
    }
    const QString keptDomain = m_domain;
    clearSession();
    m_domain = keptDomain;
    restoreTokens(bundle);
    m_busy = true;

    if (isAuthenticated()) {
        m_retryRefreshOnVerify401 = hasRefreshCredentials();
        verifySession();
    } else if (hasRefreshCredentials()) {
        m_verifyAfterExchange = true;
        exchangeOAuth2();
    } else if (!accessToken().isEmpty()) {
        m_retryRefreshOnVerify401 = false;
        verifySession();
    } else {
        fail(QStringLiteral("Imported token lacks usable access or refresh credentials."));
    }
}

void GarminConnectAuth::verifyCurrentSession()
{
    if (m_busy) {
        fail(QStringLiteral("A Garmin authentication request is already running."));
        return;
    }
    if (isAuthenticated()) {
        m_busy = true;
        m_retryRefreshOnVerify401 = hasRefreshCredentials();
        verifySession();
    } else if (hasRefreshCredentials()) {
        m_busy = true;
        m_verifyAfterExchange = true;
        exchangeOAuth2();
    } else {
        fail(QStringLiteral("No Garmin session or token is configured. Sign in or add a token first."));
    }
}

void GarminConnectAuth::restoreTokens(const QJsonObject &t)
{
    m_oauth1 = t.value(QStringLiteral("oauth1_token")).toObject();
    m_oauth2 = t.value(QStringLiteral("oauth2_token")).toObject();
    const QString savedDomain = t.value(QStringLiteral("domain")).toString(
        m_oauth1.value(QStringLiteral("domain")).toString());
    if (!savedDomain.isEmpty()) {
        m_domain = sanitizeDomain(savedDomain);
    }
    m_displayName = t.value(QStringLiteral("display_name")).toString();
    m_userId = t.value(QStringLiteral("user_id")).toString();
    m_email = t.value(QStringLiteral("email")).toString();
}

void GarminConnectAuth::clearSession()
{
    m_email.clear();
    m_password.clear();
    m_csrf.clear();
    m_mfaUrl.clear();
    m_referer.clear();
    m_displayName.clear();
    m_userId.clear();
    m_oauth1 = QJsonObject{};
    m_oauth2 = QJsonObject{};
    m_busy = false;
    m_verifyAfterExchange = true;
    m_retryRefreshOnVerify401 = false;
    m_network.setCookieJar(new QNetworkCookieJar(&m_network));
}

QString GarminConnectAuth::accessToken() const { return m_oauth2.value(QStringLiteral("access_token")).toString(); }

QJsonObject GarminConnectAuth::tokens() const
{
    QJsonObject out{
        {QStringLiteral("oauth1_token"), m_oauth1},
        {QStringLiteral("oauth2_token"), m_oauth2},
        {QStringLiteral("domain"), m_domain}
    };
    if (!m_displayName.isEmpty()) out.insert(QStringLiteral("display_name"), m_displayName);
    if (!m_userId.isEmpty()) out.insert(QStringLiteral("user_id"), m_userId);
    if (!m_email.isEmpty()) out.insert(QStringLiteral("email"), m_email);
    return out;
}

QString GarminConnectAuth::displayName() const { return m_displayName; }
QString GarminConnectAuth::userId() const { return m_userId; }
QString GarminConnectAuth::email() const { return m_email; }

qint64 GarminConnectAuth::tokenExpiresAt() const
{
    const QJsonValue expiry = m_oauth2.value(QStringLiteral("expires_at"));
    return (expiry.isUndefined() || expiry.isNull()) ? 0 : expiry.toVariant().toLongLong();
}

bool GarminConnectAuth::isAuthenticated() const
{
    if (accessToken().isEmpty()) return false;
    const QJsonValue expiry = m_oauth2.value(QStringLiteral("expires_at"));
    return expiry.isUndefined() || expiry.isNull()
        || expiry.toVariant().toLongLong() > QDateTime::currentSecsSinceEpoch() + 30;
}

bool GarminConnectAuth::hasRefreshCredentials() const
{
    return !m_oauth1.value(QStringLiteral("oauth_token")).toString().isEmpty()
        && !m_oauth1.value(QStringLiteral("oauth_token_secret")).toString().isEmpty();
}

bool GarminConnectAuth::hasAnyToken() const
{
    return !accessToken().isEmpty() || hasRefreshCredentials();
}

bool GarminConnectAuth::isBusy() const { return m_busy; }
bool GarminConnectAuth::hasPendingMfa() const { return !m_mfaUrl.isEmpty(); }

void GarminConnectAuth::refresh()
{
    if (m_busy) return;
    if (!hasRefreshCredentials()) {
        fail(QStringLiteral("Garmin refresh credentials are missing. Please reconnect or paste a new token."));
        return;
    }
    m_busy = true;
    m_verifyAfterExchange = false;
    exchangeOAuth2();
}

void GarminConnectAuth::fail(const QString &message)
{
    m_busy = false;
    m_password.clear();
    m_retryRefreshOnVerify401 = false;
    emit authenticationFailed(message);
}
