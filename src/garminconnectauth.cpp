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
#include <QDebug>
#include <algorithm>
#include <limits>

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

QString unescapeHtml(const QString &raw)
{
    if (!raw.contains(QLatin1Char('&'))) {
        return raw;
    }
    QString out = raw;
    out.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    out.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    out.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    out.replace(QStringLiteral("&apos;"), QStringLiteral("'"));
    out.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    out.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    return out;
}

QString htmlAttrValue(const QString &attrs, const QString &attrName)
{
    const QRegularExpression re(
        QStringLiteral(R"re((?:^|\s)%1\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>]+)))re")
            .arg(QRegularExpression::escape(attrName)),
        QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(attrs);
    if (!m.hasMatch()) return {};
    if (!m.captured(1).isNull()) return unescapeHtml(m.captured(1));
    if (!m.captured(2).isNull()) return unescapeHtml(m.captured(2));
    return unescapeHtml(m.captured(3));
}

QString extractHtmlTitle(const QString &html)
{
    static const QRegularExpression re(
        QStringLiteral(R"(<title[^>]*>\s*([^<]*?)\s*</title>)"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    const auto m = re.match(html);
    return m.hasMatch() ? unescapeHtml(m.captured(1)).simplified() : QString();
}

QString extractHtmlStatusSnippet(const QString &html)
{
    static const QRegularExpression alertRe(
        QStringLiteral(R"(<(?:div|p|span)[^>]*class=["'][^"']*(?:alert|error|status|message|warning)[^"']*["'][^>]*>(.*?)</(?:div|p|span)>)"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    auto it = alertRe.globalMatch(html);
    while (it.hasNext()) {
        const auto m = it.next();
        QString text = m.captured(1);
        text.remove(QRegularExpression(QStringLiteral("<[^>]+>")));
        text = unescapeHtml(text).simplified();
        if (!text.isEmpty() && text.size() <= 200) {
            return text;
        }
    }
    return {};
}

QString safeUrlForLog(const QUrl &url)
{
    return url.isValid() ? (url.host() + url.path()) : QStringLiteral("<invalid>");
}
} // namespace

GarminConnectAuth::GarminConnectAuth(QObject *parent)
    : GarminConnectAuth(Endpoints{}, parent)
{
}

GarminConnectAuth::GarminConnectAuth(const Endpoints &endpoints, QObject *parent)
    : QObject(parent), m_network(), m_endpoints(endpoints)
{
    m_network.setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
}

QUrl GarminConnectAuth::connectApiUrl(const QString &path) const
{
    if (!m_endpoints.connectApiBase.isValid() || m_endpoints.connectApiBase.isEmpty()) {
        return QUrl(QStringLiteral("https://connectapi.") + m_domain + path);
    }

    QUrl url = m_endpoints.connectApiBase;
    QString basePath = url.path();
    if (!basePath.endsWith(QLatin1Char('/'))) basePath.append(QLatin1Char('/'));
    url.setPath(basePath + path.mid(1));
    return url;
}

void GarminConnectAuth::setCredentialPersister(CredentialPersister persister)
{
    m_credentialPersister = std::move(persister);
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
    qInfo() << "[GarminAuth] Fetching OAuth consumer credentials";
    const QUrl consumerUrl = m_endpoints.oauthConsumerCredentials.isValid()
        && !m_endpoints.oauthConsumerCredentials.isEmpty()
        ? m_endpoints.oauthConsumerCredentials : QUrl(QString::fromLatin1(kConsumerUrl));
    QNetworkRequest req{consumerUrl};
    req.setTransferTimeout(10000);
    req.setRawHeader("User-Agent", kUserAgent);
    auto *r = m_network.get(req);
    const quint64 generation = m_generation;
    connect(r, &QNetworkReply::finished, this, [this, r, onReady, generation] {
        if (generation != m_generation) {
            r->deleteLater();
            return;
        }
        const auto body = r->readAll();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString errStr = r->errorString();
        const auto netErr = r->error();
        r->deleteLater();
        const auto doc = QJsonDocument::fromJson(body);
        m_oauthConsumerKey = doc.object().value(QStringLiteral("consumer_key")).toString();
        m_oauthConsumerSecret = doc.object().value(QStringLiteral("consumer_secret")).toString();
        qInfo() << "[GarminAuth] Consumer credentials response status=" << status
                << "netErr=" << netErr << "hasKey=" << !m_oauthConsumerKey.isEmpty();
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
    qInfo() << "[GarminAuth] Starting SSO login domain=" << m_domain;
    ensureConsumerCredentials([this] { fetchSignInPage(); });
}

void GarminConnectAuth::fetchSignInPage()
{
    const QUrl url = buildSsoEmbedUrl(
        QUrl(QStringLiteral("https://sso.") + m_domain + QStringLiteral("/sso/signin")),
        m_domain);
    qInfo() << "[GarminAuth] GET" << safeUrlForLog(url);
    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    req.setRawHeader("User-Agent", kUserAgent);
    auto *r = m_network.get(req);
    const quint64 generation = m_generation;
    connect(r, &QNetworkReply::finished, this, [this, r, generation] {
        if (generation != m_generation) {
            r->deleteLater();
            return;
        }
        const QByteArray body = r->readAll();
        const QUrl finalUrl = r->url();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = r->error();
        r->deleteLater();
        m_csrf = csrfFromHtml(body);
        m_referer = finalUrl.toString();
        qInfo() << "[GarminAuth] Sign-in page status=" << status << "netErr=" << netErr
                << "final=" << safeUrlForLog(finalUrl)
                << "bytes=" << body.size() << "csrfLen=" << m_csrf.size()
                << "title=" << extractHtmlTitle(QString::fromUtf8(body));
        if (status < 200 || status >= 300) {
            fail(formatHttpFailure(QStringLiteral("Garmin sign-in page failed"), status, r));
            return;
        }
        postCredentials();
    });
}

QUrl GarminConnectAuth::buildSsoEmbedUrl(const QUrl &baseUrl, const QString &domain)
{
    const QString cleanDomain = sanitizeDomain(domain);
    const QString sso = QStringLiteral("https://sso.") + cleanDomain + QStringLiteral("/sso");
    const QString embed = sso + QStringLiteral("/embed");
    QUrl url(baseUrl);
    QUrlQuery q(url);
    const QList<QPair<QString, QString>> params = {
        {QStringLiteral("id"), QStringLiteral("gauth-widget")},
        {QStringLiteral("embedWidget"), QStringLiteral("true")},
        {QStringLiteral("gauthHost"), sso},
        {QStringLiteral("service"), embed},
        {QStringLiteral("source"), embed},
        {QStringLiteral("redirectAfterAccountLoginUrl"), embed},
        {QStringLiteral("redirectAfterAccountCreationUrl"), embed}
    };
    for (const auto &item : params) {
        if (!q.hasQueryItem(item.first)) {
            q.addQueryItem(item.first, item.second);
        }
    }
    url.setQuery(q);
    return url;
}

QString GarminConnectAuth::csrfFromHtml(const QByteArray &html)
{
    const QString text = QString::fromUtf8(html);
    static const QRegularExpression inputRe(
        QStringLiteral(R"(<input\b([^>]*)>)"),
        QRegularExpression::CaseInsensitiveOption);
    auto it = inputRe.globalMatch(text);
    while (it.hasNext()) {
        const QString attrs = it.next().captured(1);
        if (htmlAttrValue(attrs, QStringLiteral("name")).compare(QStringLiteral("_csrf"), Qt::CaseInsensitive) == 0) {
            const QString val = htmlAttrValue(attrs, QStringLiteral("value"));
            if (!val.isEmpty()) return val;
        }
    }
    static const QRegularExpression metaRe(
        QStringLiteral(R"(<meta\b([^>]*)>)"),
        QRegularExpression::CaseInsensitiveOption);
    auto mit = metaRe.globalMatch(text);
    while (mit.hasNext()) {
        const QString attrs = mit.next().captured(1);
        if (htmlAttrValue(attrs, QStringLiteral("name")).compare(QStringLiteral("_csrf"), Qt::CaseInsensitive) == 0) {
            const QString val = htmlAttrValue(attrs, QStringLiteral("content"));
            if (!val.isEmpty()) return val;
        }
    }
    return QString();
}

bool GarminConnectAuth::parseMfaChallenge(const QUrl &baseUrl, const QByteArray &html, const QString &domain,
                                          QString *outActionUrl, QMap<QString, QString> *outHiddenFields,
                                          QString *outCsrf)
{
    const QString text = QString::fromUtf8(html);
    const QString cleanDomain = sanitizeDomain(domain);
    const QString fallbackUrl = QStringLiteral("https://sso.") + cleanDomain + QStringLiteral("/sso/verifyMFA/loginEnterMfaCode");

    static const QRegularExpression formRe(
        QStringLiteral(R"(<form\b([^>]*)>(.*?)</form>)"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    QString formAttrs;
    QString formBody = text;
    auto fit = formRe.globalMatch(text);
    while (fit.hasNext()) {
        const auto m = fit.next();
        const QString attrs = m.captured(1);
        const QString body = m.captured(2);
        const QString action = htmlAttrValue(attrs, QStringLiteral("action"));
        if (action.contains(QStringLiteral("verifyMFA"), Qt::CaseInsensitive)
            || body.contains(QStringLiteral("mfa-code"), Qt::CaseInsensitive)) {
            formAttrs = attrs;
            formBody = body;
            break;
        }
        if (formAttrs.isEmpty()) {
            formAttrs = attrs;
            formBody = body;
        }
    }

    QString actionRaw = htmlAttrValue(formAttrs, QStringLiteral("action"));
    QString resolvedUrl = actionRaw.isEmpty()
        ? fallbackUrl
        : baseUrl.resolved(QUrl(actionRaw)).toString();
    if (outActionUrl) *outActionUrl = resolvedUrl;

    QMap<QString, QString> hidden;
    static const QRegularExpression inputRe(
        QStringLiteral(R"(<input\b([^>]*)>)"),
        QRegularExpression::CaseInsensitiveOption);
    auto iit = inputRe.globalMatch(formBody);
    while (iit.hasNext()) {
        const QString attrs = iit.next().captured(1);
        const QString type = htmlAttrValue(attrs, QStringLiteral("type"));
        const QString name = htmlAttrValue(attrs, QStringLiteral("name"));
        if (name.isEmpty()) continue;
        if (type.compare(QStringLiteral("hidden"), Qt::CaseInsensitive) == 0
            || name.compare(QStringLiteral("_csrf"), Qt::CaseInsensitive) == 0) {
            hidden.insert(name, htmlAttrValue(attrs, QStringLiteral("value")));
        }
    }
    const QString parsedCsrf = hidden.value(QStringLiteral("_csrf"), csrfFromHtml(html));
    if (!parsedCsrf.isEmpty()) {
        hidden.insert(QStringLiteral("_csrf"), parsedCsrf);
    }
    if (outHiddenFields) *outHiddenFields = hidden;
    if (outCsrf && !parsedCsrf.isEmpty()) *outCsrf = parsedCsrf;
    return !resolvedUrl.isEmpty();
}

void GarminConnectAuth::postCredentials()
{
    const QUrl url = buildSsoEmbedUrl(
        QUrl(QStringLiteral("https://sso.") + m_domain + QStringLiteral("/sso/signin")),
        m_domain);
    QUrlQuery form;
    form.addQueryItem(QStringLiteral("username"), m_email);
    form.addQueryItem(QStringLiteral("password"), m_password);
    form.addQueryItem(QStringLiteral("embed"), QStringLiteral("true"));
    form.addQueryItem(QStringLiteral("_csrf"), m_csrf);
    const QString referer = m_referer.isEmpty() ? url.toString() : m_referer;
    qInfo() << "[GarminAuth] POST" << safeUrlForLog(url) << "csrfPresent=" << !m_csrf.isEmpty();
    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    req.setRawHeader("User-Agent", kUserAgent);
    req.setRawHeader("Origin", (QStringLiteral("https://sso.") + m_domain).toUtf8());
    req.setRawHeader("Referer", referer.toUtf8());
    auto *r = m_network.post(req, form.query(QUrl::FullyEncoded).toUtf8());
    const quint64 generation = m_generation;
    connect(r, &QNetworkReply::finished, this, [this, r, generation] {
        if (generation != m_generation) {
            r->deleteLater();
            return;
        }
        const QByteArray body = r->readAll();
        const QUrl finalUrl = r->url();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = r->error();
        const QString errStr = r->errorString();
        r->deleteLater();
        m_password.clear();
        const QString html = QString::fromUtf8(body);
        const QString title = extractHtmlTitle(html);
        qInfo() << "[GarminAuth] Sign-in POST status=" << status << "netErr=" << netErr
                << "final=" << safeUrlForLog(finalUrl) << "bytes=" << body.size() << "title=" << title;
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
        if (html.contains(QStringLiteral("<title>MFA"), Qt::CaseInsensitive)
            || html.contains(QStringLiteral("verifyMFA"), Qt::CaseInsensitive)
            || html.contains(QStringLiteral("mfa-code"), Qt::CaseInsensitive)) {
            parseMfaChallenge(finalUrl, body, m_domain, &m_mfaUrl, &m_mfaHiddenFields, &m_csrf);
            m_referer = finalUrl.toString();
            qInfo() << "[GarminAuth] MFA required action=" << safeUrlForLog(QUrl(m_mfaUrl))
                    << "csrfLen=" << m_csrf.size()
                    << "hiddenKeys=" << m_mfaHiddenFields.keys();
            m_busy = false;
            emit mfaRequired();
            return;
        }
        const QString ticket = extractTicket(finalUrl, body);
        qInfo() << "[GarminAuth] Direct sign-in ticketFound=" << !ticket.isEmpty();
        if (ticket.isEmpty()) {
            const QString snippet = extractHtmlStatusSnippet(html);
            if (!snippet.isEmpty()) {
                qWarning() << "[GarminAuth] Sign-in page message:" << snippet;
            }
            if (html.contains(QStringLiteral("captcha"), Qt::CaseInsensitive)
                || html.contains(QStringLiteral("cloudflare"), Qt::CaseInsensitive)) {
                fail(QStringLiteral("Garmin SSO requested anti-bot verification. Import an OAuth token instead or try again later."));
            } else if (html.contains(QStringLiteral("locked"), Qt::CaseInsensitive)) {
                fail(QStringLiteral("Garmin account appears locked or requires web verification on connect.garmin.com."));
            } else if (!snippet.isEmpty()) {
                fail(QStringLiteral("Garmin SSO rejected sign-in: %1").arg(snippet));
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
    const QUrl url = buildSsoEmbedUrl(QUrl(m_mfaUrl), m_domain);
    QMap<QString, QString> fields = m_mfaHiddenFields;
    if (!fields.contains(QStringLiteral("embed"))) {
        fields.insert(QStringLiteral("embed"), QStringLiteral("true"));
    }
    if (!fields.contains(QStringLiteral("fromPage"))) {
        fields.insert(QStringLiteral("fromPage"), QStringLiteral("setupEnterMfaCode"));
    }
    if (!m_csrf.isEmpty() && fields.value(QStringLiteral("_csrf")).isEmpty()) {
        fields.insert(QStringLiteral("_csrf"), m_csrf);
    }
    fields.insert(QStringLiteral("mfa-code"), code.trimmed());

    QUrlQuery form;
    for (auto it = fields.cbegin(); it != fields.cend(); ++it) {
        form.addQueryItem(it.key(), it.value());
    }
    qInfo() << "[GarminAuth] POST MFA" << safeUrlForLog(url)
            << "queryKeys=" << QUrlQuery(url).queryItems().size()
            << "formKeys=" << fields.keys()
            << "csrfPresent=" << !fields.value(QStringLiteral("_csrf")).isEmpty();

    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    req.setRawHeader("User-Agent", kUserAgent);
    req.setRawHeader("Origin", (QStringLiteral("https://sso.") + m_domain).toUtf8());
    req.setRawHeader("Referer", m_referer.toUtf8());
    auto *r = m_network.post(req, form.query(QUrl::FullyEncoded).toUtf8());
    const quint64 generation = m_generation;
    connect(r, &QNetworkReply::finished, this, [this, r, generation] {
        if (generation != m_generation) {
            r->deleteLater();
            return;
        }
        const QByteArray body = r->readAll();
        const QUrl finalUrl = r->url();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = r->error();
        const QString errStr = r->errorString();
        r->deleteLater();
        const QString html = QString::fromUtf8(body);
        const QString title = extractHtmlTitle(html);
        qInfo() << "[GarminAuth] MFA POST response status=" << status << "netErr=" << netErr
                << "final=" << safeUrlForLog(finalUrl) << "bytes=" << body.size() << "title=" << title;
        if (status == 429) {
            m_mfaUrl.clear();
            m_mfaHiddenFields.clear();
            fail(QStringLiteral("Garmin MFA rate limited. Try again later."));
            return;
        }
        if (status < 200 || status >= 400) {
            const QString snippet = extractHtmlStatusSnippet(html);
            if (!snippet.isEmpty()) {
                qWarning() << "[GarminAuth] MFA HTTP error snippet:" << snippet;
            }
            if (status <= 0 && netErr != QNetworkReply::NoError) {
                fail(QStringLiteral("Garmin MFA network error: %1").arg(errStr));
            } else if (!snippet.isEmpty()) {
                fail(QStringLiteral("Garmin MFA verification failed (HTTP %1): %2").arg(status).arg(snippet));
            } else {
                fail(QStringLiteral("Garmin MFA verification failed (HTTP %1).").arg(status));
            }
            return;
        }
        const QString ticket = extractTicket(finalUrl, body);
        qInfo() << "[GarminAuth] MFA ticketFound=" << !ticket.isEmpty();
        if (ticket.isEmpty()) {
            const QString snippet = extractHtmlStatusSnippet(html);
            if (!snippet.isEmpty()) {
                qWarning() << "[GarminAuth] MFA page message:" << snippet;
            }
            if (html.contains(QStringLiteral("verifyMFA"), Qt::CaseInsensitive)
                || html.contains(QStringLiteral("mfa-code"), Qt::CaseInsensitive)) {
                parseMfaChallenge(finalUrl, body, m_domain, &m_mfaUrl, &m_mfaHiddenFields, &m_csrf);
                m_referer = finalUrl.toString();
            } else {
                m_mfaUrl.clear();
                m_mfaHiddenFields.clear();
            }
            if (html.contains(QStringLiteral("captcha"), Qt::CaseInsensitive)
                || html.contains(QStringLiteral("cloudflare"), Qt::CaseInsensitive)) {
                fail(QStringLiteral("Garmin SSO requested anti-bot verification after MFA. Import an OAuth token instead or try again later."));
            } else if (html.contains(QStringLiteral("locked"), Qt::CaseInsensitive)) {
                fail(QStringLiteral("Garmin account appears locked or requires web verification on connect.garmin.com."));
            } else if (!snippet.isEmpty()) {
                fail(QStringLiteral("Garmin MFA rejected: %1").arg(snippet));
            } else {
                fail(QStringLiteral("Garmin MFA verification did not return a service ticket. Check the MFA code."));
            }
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
    QUrl url = connectApiUrl(QStringLiteral("/oauth-service/oauth/preauthorized"));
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
    const quint64 generation = m_generation;
    connect(r, &QNetworkReply::finished, this, [this, r, generation] {
        if (generation != m_generation) {
            r->deleteLater();
            return;
        }
        const QByteArray body = r->readAll();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray ct = r->header(QNetworkRequest::ContentTypeHeader).toByteArray();
        const auto netErr = r->error();
        const QString errStr = r->errorString();
        r->deleteLater();
        qInfo() << "[GarminAuth] preauthorized status=" << status << "netErr=" << netErr
                << "ct=" << ct << "bytes=" << body.size();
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
            QJsonObject obj;
            for (const auto &item : parsed.queryItems(QUrl::FullyDecoded)) {
                obj.insert(item.first, item.second);
            }
            m_oauth1 = obj;
        }
        qInfo() << "[GarminAuth] OAuth1 keys=" << m_oauth1.keys();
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
        QUrl url = connectApiUrl(QStringLiteral("/oauth-service/oauth/exchange/user/2.0"));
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
        const quint64 generation = m_generation;
        connect(r, &QNetworkReply::finished, this, [this, r, generation] {
            if (generation != m_generation) {
                r->deleteLater();
                return;
            }
            const QByteArray body = r->readAll();
            const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const auto netErr = r->error();
            const QString errStr = r->errorString();
            r->deleteLater();
            qInfo() << "[GarminAuth] OAuth2 exchange status=" << status << "netErr=" << netErr
                    << "usedMfa=" << !m_oauth1.value(QStringLiteral("mfa_token")).toString().isEmpty()
                    << "bytes=" << body.size();
            if (status == 429) {
                fail(QStringLiteral("Garmin rate limited the token exchange."), RefreshFailure::Temporary);
                return;
            }
            if (status == 401 || status == 403) {
                fail(QStringLiteral("Garmin OAuth1 -> OAuth2 exchange unauthorized. Reconnect your Garmin account."),
                     RefreshFailure::CredentialsRejected);
                return;
            }
            if (status < 200 || status >= 300) {
                if (status <= 0 && netErr != QNetworkReply::NoError) {
                    fail(QStringLiteral("Garmin OAuth1-to-OAuth2 exchange network error: %1").arg(errStr),
                         RefreshFailure::Temporary);
                } else {
                    fail(QStringLiteral("Garmin OAuth1-to-OAuth2 exchange failed (HTTP %1).").arg(status),
                         RefreshFailure::Temporary);
                }
                return;
            }

            QJsonParseError parseError;
            const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
            if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
                fail(QStringLiteral("Garmin returned an invalid OAuth2 token response."),
                     RefreshFailure::InvalidResponse);
                return;
            }
            QJsonObject refreshedOAuth2 = document.object();
            if (refreshedOAuth2.value(QStringLiteral("access_token")).toString().trimmed().isEmpty()) {
                fail(QStringLiteral("Garmin returned an OAuth2 response without an access token."),
                     RefreshFailure::InvalidResponse);
                return;
            }
            QJsonValue expiryValue = refreshedOAuth2.value(QStringLiteral("expires_at"));
            if (expiryValue.isUndefined() || expiryValue.isNull()) {
                bool expiresInValid = false;
                const qint64 expiresIn = refreshedOAuth2.value(QStringLiteral("expires_in"))
                                             .toVariant().toLongLong(&expiresInValid);
                if (!expiresInValid || expiresIn <= 0
                    || expiresIn > std::numeric_limits<qint64>::max() - QDateTime::currentSecsSinceEpoch()) {
                    fail(QStringLiteral("Garmin returned an OAuth2 token without valid expiration information."),
                         RefreshFailure::InvalidResponse);
                    return;
                }
                refreshedOAuth2.insert(QStringLiteral("expires_at"),
                                       QDateTime::currentSecsSinceEpoch() + expiresIn);
                expiryValue = refreshedOAuth2.value(QStringLiteral("expires_at"));
            }
            bool expiryValid = false;
            const qint64 expiration = expiryValue.toVariant().toLongLong(&expiryValid);
            if (!expiryValid || expiration <= QDateTime::currentSecsSinceEpoch()) {
                fail(QStringLiteral("Garmin returned an OAuth2 token with invalid expiration information."),
                     RefreshFailure::InvalidResponse);
                return;
            }

            const QJsonObject previousOAuth2 = m_oauth2;
            m_oauth2 = refreshedOAuth2;
            if (m_isRefreshOperation) {
                QString persistenceError;
                if (!persistCredentials(tokens(), &persistenceError)) {
                    m_oauth2 = previousOAuth2;
                    fail(QStringLiteral("Could not save refreshed Garmin credentials: %1").arg(persistenceError),
                         RefreshFailure::Storage);
                    return;
                }
                m_busy = false;
                m_isRefreshOperation = false;
                emit tokensUpdated(tokens());
                emit refreshCompleted(true, RefreshFailure::None, QString());
                return;
            }
            if (m_verifyAfterExchange) {
                verifySession();
            } else {
                m_busy = false;
                emit tokensUpdated(tokens());
            }
        });
    });
}

void GarminConnectAuth::verifySession()
{
    QNetworkRequest req(connectApiUrl(QStringLiteral("/userprofile-service/socialProfile")));
    req.setTransferTimeout(15000);
    req.setRawHeader("Authorization", (QStringLiteral("Bearer ") + accessToken()).toUtf8());
    req.setRawHeader("User-Agent", kUserAgent);
    auto *r = m_network.get(req);
    const quint64 generation = m_generation;
    connect(r, &QNetworkReply::finished, this, [this, r, generation] {
        if (generation != m_generation) {
            r->deleteLater();
            return;
        }
        const QByteArray body = r->readAll();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = r->error();
        const QString errStr = r->errorString();
        r->deleteLater();
        qInfo() << "[GarminAuth] verifySession status=" << status << "netErr=" << netErr << "bytes=" << body.size();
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
                fail(QStringLiteral("Garmin session verification was denied (HTTP %1).").arg(status),
                     status == 401 ? RefreshFailure::CredentialsRejected : RefreshFailure::Temporary);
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
        QString persistenceError;
        if (!persistCredentials(tokens(), &persistenceError)) {
            fail(QStringLiteral("Could not save Garmin credentials: %1").arg(persistenceError));
            return;
        }
        m_busy = false;
        m_mfaUrl.clear();
        m_mfaHiddenFields.clear();
        qInfo() << "[GarminAuth] Authenticated profileIdPresent=" << !m_userId.isEmpty();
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
    ++m_generation;
    const auto replies = m_network.findChildren<QNetworkReply *>();
    for (QNetworkReply *reply : replies) {
        if (reply && reply->isRunning()) reply->abort();
    }
    m_email.clear();
    m_password.clear();
    m_csrf.clear();
    m_mfaUrl.clear();
    m_mfaHiddenFields.clear();
    m_referer.clear();
    m_displayName.clear();
    m_userId.clear();
    m_oauth1 = QJsonObject{};
    m_oauth2 = QJsonObject{};
    m_busy = false;
    m_verifyAfterExchange = true;
    m_retryRefreshOnVerify401 = false;
    m_isRefreshOperation = false;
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
        || expiry.toVariant().toLongLong() > QDateTime::currentSecsSinceEpoch() + 60;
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
    if (m_busy) {
        if (!m_isRefreshOperation) {
            emit refreshCompleted(false, RefreshFailure::Temporary,
                                  QStringLiteral("Another Garmin authentication operation is in progress."));
        }
        return;
    }
    if (!hasRefreshCredentials()) {
        emit refreshCompleted(false, RefreshFailure::CredentialsRejected,
                              QStringLiteral("Garmin refresh credentials are missing. Please reconnect or paste a new token."));
        return;
    }
    m_busy = true;
    m_isRefreshOperation = true;
    m_verifyAfterExchange = false;
    exchangeOAuth2();
}

bool GarminConnectAuth::persistCredentials(const QJsonObject &credentials, QString *error) const
{
    return !m_credentialPersister || m_credentialPersister(credentials, error);
}

void GarminConnectAuth::fail(const QString &message, RefreshFailure refreshFailure)
{
    qWarning() << "[GarminAuth] Authentication failed:" << message;
    const bool wasRefresh = m_isRefreshOperation;
    m_busy = false;
    m_password.clear();
    m_retryRefreshOnVerify401 = false;
    m_isRefreshOperation = false;
    if (wasRefresh) {
        emit refreshCompleted(false, refreshFailure, message);
        return;
    }
    emit authenticationIssue(refreshFailure, message);
    emit authenticationFailed(message);
}
