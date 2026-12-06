#include "garminconnectauth.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>
#include <QRegularExpression>
#include <QRandomGenerator>
#include <QProcessEnvironment>
#include <QByteArray>
#include <algorithm>

namespace {
const QByteArray kUserAgent("GCM-iOS-5.7.2.1");
const QByteArray kConsumerUrl("https://thegarth.s3.amazonaws.com/oauth_consumer.json");
QByteArray hmacSha1(const QByteArray &key, const QByteArray &message) {
    QByteArray k = key;
    if (k.size() > 64) k = QCryptographicHash::hash(k, QCryptographicHash::Sha1);
    k = k.leftJustified(64, '\0', true);
    QByteArray inner(64, '\0'), outer(64, '\0');
    for (int i=0;i<64;++i) { inner[i]=char(uchar(k[i]) ^ 0x36); outer[i]=char(uchar(k[i]) ^ 0x5c); }
    return QCryptographicHash::hash(outer + QCryptographicHash::hash(inner + message, QCryptographicHash::Sha1), QCryptographicHash::Sha1);
}
QString randomNonce() {
    QByteArray b(16, '\0');
    for (auto &v : b) v = char(QRandomGenerator::global()->generate() & 0xff);
    return QString::fromLatin1(b.toHex());
}
QString formValue(const QString &v) { return QString::fromLatin1(QUrl::toPercentEncoding(v, QByteArray("-._~"))); }
}

GarminConnectAuth::GarminConnectAuth(QObject *parent) : QObject(parent), m_network() {}

QString GarminConnectAuth::encodeOAuth(const QString &v) { return formValue(v); }

QString GarminConnectAuth::oauth1Header(const QByteArray &method, const QUrl &url,
                                         const QString &token, const QString &tokenSecret,
                                         const QMap<QString, QString> &extra) const {
    if (m_oauthConsumerKey.isEmpty() || m_oauthConsumerSecret.isEmpty()) return {};
    QMap<QString, QString> params;
    params.insert("oauth_consumer_key", m_oauthConsumerKey);
    params.insert("oauth_nonce", randomNonce());
    params.insert("oauth_signature_method", "HMAC-SHA1");
    params.insert("oauth_timestamp", QString::number(QDateTime::currentSecsSinceEpoch()));
    params.insert("oauth_version", "1.0");
    if (!token.isEmpty()) params.insert("oauth_token", token);
    for (auto it=extra.cbegin(); it!=extra.cend(); ++it) params.insert(it.key(), it.value());
    QStringList pairs;
    for (auto it=params.cbegin(); it!=params.cend(); ++it)
        pairs << encodeOAuth(it.key()) + "=" + encodeOAuth(it.value());
    std::sort(pairs.begin(), pairs.end());
    const QString baseUrl = url.adjusted(QUrl::RemoveQuery | QUrl::RemoveFragment).toString(QUrl::FullyEncoded);
    const QString base = encodeOAuth(QString::fromLatin1(method).toUpper()) + "&" +
                         encodeOAuth(baseUrl) + "&" + encodeOAuth(pairs.join('&'));
    const QByteArray signingKey = (encodeOAuth(m_oauthConsumerSecret) + "&" + encodeOAuth(tokenSecret)).toLatin1();
    const QString signature = QString::fromLatin1(hmacSha1(signingKey, base.toLatin1()).toBase64());
    params.insert("oauth_signature", signature);
    QStringList header;
    for (auto it=params.cbegin(); it!=params.cend(); ++it) {
        if (it.key().startsWith("oauth_"))
            header << encodeOAuth(it.key()) + "=\"" + encodeOAuth(it.value()) + "\"";
    }
    std::sort(header.begin(), header.end());
    return "OAuth " + header.join(", ");
}

void GarminConnectAuth::beginLogin(const QString &email, const QString &password) {
    if (m_busy) { fail("A Garmin authentication request is already running."); return; }
    if (email.trimmed().isEmpty() || password.isEmpty()) { fail("Enter your Garmin Connect email and password."); return; }
    m_email=email.trimmed(); m_password=password; m_busy=true;
    const QString envKey = qEnvironmentVariable("GARMIN_OAUTH_CONSUMER_KEY").trimmed();
    const QString envSecret = qEnvironmentVariable("GARMIN_OAUTH_CONSUMER_SECRET").trimmed();
    if (!envKey.isEmpty() && !envSecret.isEmpty()) {
        m_oauthConsumerKey = envKey;
        m_oauthConsumerSecret = envSecret;
        fetchSignInPage();
        return;
    }
    QNetworkRequest req(QUrl(kConsumerUrl));
    req.setTransferTimeout(10000);
    req.setRawHeader("User-Agent", kUserAgent);
    auto *r=m_network.get(req);
    connect(r,&QNetworkReply::finished,this,[this,r]{
        const auto body=r->readAll(); const int status=r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); r->deleteLater();
        const auto doc=QJsonDocument::fromJson(body);
        m_oauthConsumerKey=doc.object().value("consumer_key").toString();
        m_oauthConsumerSecret=doc.object().value("consumer_secret").toString();
        if(status<200||status>=300||m_oauthConsumerKey.isEmpty()||m_oauthConsumerSecret.isEmpty()){ fail("Could not retrieve Garmin OAuth consumer credentials."); return; }
        fetchSignInPage();
    });
}

void GarminConnectAuth::fetchSignInPage() {
    const QString sso="https://sso."+m_domain+"/sso";
    QUrl url(sso+"/signin"); QUrlQuery q;
    const QString embed=sso+"/embed";
    q.addQueryItem("id","gauth-widget"); q.addQueryItem("embedWidget","true");
    q.addQueryItem("gauthHost",sso); q.addQueryItem("service",embed); q.addQueryItem("source",embed);
    q.addQueryItem("redirectAfterAccountLoginUrl",embed); q.addQueryItem("redirectAfterAccountCreationUrl",embed); url.setQuery(q);
    QNetworkRequest req(url); req.setRawHeader("User-Agent",kUserAgent);
    auto *r=m_network.get(req);
    connect(r,&QNetworkReply::finished,this,[this,r]{
        const QByteArray body=r->readAll(); const int status=r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); r->deleteLater();
        if(status<200||status>=300){fail(QString("Garmin sign-in page failed (HTTP %1).").arg(status));return;}
        m_csrf=csrfFromHtml(body); postCredentials();
    });
}

QString GarminConnectAuth::csrfFromHtml(const QByteArray &html) {
    QRegularExpression re("name=[\\"']_csrf[\\"']\\s+value=[\\"']([^\\"']*)[\\"']",QRegularExpression::CaseInsensitiveOption);
    auto m=re.match(QString::fromUtf8(html)); return m.hasMatch()?m.captured(1):QString();
}

void GarminConnectAuth::postCredentials() {
    const QString sso="https://sso."+m_domain+"/sso";
    QUrl url(sso+"/signin"); QUrlQuery q;
    const QString embed=sso+"/embed";
    q.addQueryItem("id","gauth-widget"); q.addQueryItem("embedWidget","true"); q.addQueryItem("gauthHost",sso);
    q.addQueryItem("service",embed); q.addQueryItem("source",embed);
    q.addQueryItem("redirectAfterAccountLoginUrl",embed); q.addQueryItem("redirectAfterAccountCreationUrl",embed); url.setQuery(q);
    QUrlQuery form; form.addQueryItem("username",m_email); form.addQueryItem("password",m_password);
    form.addQueryItem("embed","true"); form.addQueryItem("_csrf",m_csrf);
    QNetworkRequest req(url); req.setHeader(QNetworkRequest::ContentTypeHeader,"application/x-www-form-urlencoded");
    req.setRawHeader("User-Agent",kUserAgent); req.setRawHeader("Origin",("https://sso."+m_domain).toUtf8());
    req.setRawHeader("Referer",url.toString().toUtf8());
    auto *r=m_network.post(req,form.query(QUrl::FullyEncoded).toUtf8());
    connect(r,&QNetworkReply::finished,this,[this,r]{
        const QByteArray body=r->readAll(); const QUrl finalUrl=r->url(); const int status=r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); r->deleteLater();
        m_password.clear();
        if(status==429){fail("Garmin login rate limited. Try again later.");return;}
        if(status==401||status==403||status<200||status>=400){fail(QString("Garmin login failed or was blocked (HTTP %1).").arg(status));return;}
        const QString html=QString::fromUtf8(body);
        if(html.contains("<title>MFA",Qt::CaseInsensitive) || html.contains("verifyMFA",Qt::CaseInsensitive)){
            m_csrf=csrfFromHtml(body);
            QRegularExpression action("action=[\\"']([^\\"']*verifyMFA[^\\"']*)",QRegularExpression::CaseInsensitive);
            auto m=action.match(html);
            m_mfaUrl=m.hasMatch()?QUrl(finalUrl).resolved(QUrl(m.captured(1))).toString():"https://sso."+m_domain+"/sso/verifyMFA/loginEnterMfaCode";
            m_referer=finalUrl.toString(); m_busy=false; emit mfaRequired(); return;
        }
        const QString ticket=extractTicket(finalUrl,body);
        if(ticket.isEmpty()){fail("Garmin SSO did not return a service ticket. Check credentials or account status.");return;}
        completeTicket(ticket);
    });
}

void GarminConnectAuth::submitMfa(const QString &code) {
    if(m_busy){fail("A Garmin authentication request is already running.");return;}
    if(code.trimmed().isEmpty()||m_mfaUrl.isEmpty()){fail("No pending Garmin MFA challenge.");return;}
    m_busy=true; QUrl url(m_mfaUrl); QUrlQuery q(url); const QString sso="https://sso."+m_domain+"/sso";
    const QString embed=sso+"/embed";
    q.addQueryItem("id","gauth-widget");q.addQueryItem("embedWidget","true");q.addQueryItem("gauthHost",sso);
    q.addQueryItem("service",embed);q.addQueryItem("source",embed);q.addQueryItem("redirectAfterAccountLoginUrl",embed);q.addQueryItem("redirectAfterAccountCreationUrl",embed);url.setQuery(q);
    QUrlQuery form; form.addQueryItem("mfa-code",code.trimmed());form.addQueryItem("embed","true");form.addQueryItem("_csrf",m_csrf);form.addQueryItem("fromPage","setupEnterMfaCode");
    QNetworkRequest req(url);req.setHeader(QNetworkRequest::ContentTypeHeader,"application/x-www-form-urlencoded");
    req.setRawHeader("User-Agent",kUserAgent);req.setRawHeader("Origin",("https://sso."+m_domain).toUtf8());req.setRawHeader("Referer",m_referer.toUtf8());
    auto *r=m_network.post(req,form.query(QUrl::FullyEncoded).toUtf8());
    connect(r,&QNetworkReply::finished,this,[this,r]{
        const QByteArray body=r->readAll();const QUrl finalUrl=r->url();const int status=r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();r->deleteLater();
        if(status==429){fail("Garmin MFA rate limited. Try again later.");return;}
        if(status<200||status>=400){fail(QString("Garmin MFA verification failed (HTTP %1).").arg(status));return;}
        const QString ticket=extractTicket(finalUrl,body);
        if(ticket.isEmpty()){fail("Garmin MFA verification did not return a service ticket.");return;}
        completeTicket(ticket);
    });
}

QString GarminConnectAuth::extractTicket(const QUrl &url,const QByteArray &body) {
    QUrlQuery q(url); QString t=q.queryItemValue("ticket"); if(!t.isEmpty())return t;
    const QString s=QString::fromUtf8(body);
    QRegularExpression re("(?:embed\\?ticket=|[?&]ticket=)(ST-[^\\"'&\\s\\\\<>]+)");
    auto m=re.match(s);return m.hasMatch()?m.captured(1):QString();
}

void GarminConnectAuth::completeTicket(const QString &ticket) {
    QUrl url("https://connectapi."+m_domain+"/oauth-service/oauth/preauthorized");QUrlQuery q;
    q.addQueryItem("ticket",ticket);q.addQueryItem("login-url","https://sso."+m_domain+"/sso/embed");q.addQueryItem("accepts-mfa-tokens","true");url.setQuery(q);
    QNetworkRequest req(url);req.setRawHeader("User-Agent",kUserAgent);
    const QString auth=oauth1Header("GET",url,{}, {},{{"ticket",ticket},{"login-url","https://sso."+m_domain+"/sso/embed"},{"accepts-mfa-tokens","true"}});
    if(!auth.isEmpty())req.setRawHeader("Authorization",auth.toUtf8());
    auto *r=m_network.get(req);
    connect(r,&QNetworkReply::finished,this,[this,r]{
        const QByteArray body=r->readAll();const int status=r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();const QByteArray ct=r->header(QNetworkRequest::ContentTypeHeader).toByteArray();r->deleteLater();
        if(status<200||status>=300){fail(QString("Garmin service-ticket exchange failed (HTTP %1).").arg(status));return;}
        if(ct.contains("json"))m_oauth1=QJsonDocument::fromJson(body).object();
        else {QUrlQuery parsed(QString::fromUtf8(body));m_oauth1={{"oauth_token",parsed.queryItemValue("oauth_token")},{"oauth_token_secret",parsed.queryItemValue("oauth_token_secret")}};}
        if(m_oauth1.value("oauth_token").toString().isEmpty()||m_oauth1.value("oauth_token_secret").toString().isEmpty()){fail("Garmin did not return OAuth1 credentials.");return;}
        m_oauth1.insert("domain",m_domain);
        m_verifyAfterExchange=true;
        exchangeOAuth2();
    });
}

void GarminConnectAuth::exchangeOAuth2() {
    QUrl url("https://connectapi."+m_domain+"/oauth-service/oauth/exchange/user/2.0");
    QUrlQuery form; const QString mfa=m_oauth1.value("mfa_token").toString(); if(!mfa.isEmpty())form.addQueryItem("mfa_token",mfa);
    QNetworkRequest req(url);req.setRawHeader("User-Agent",kUserAgent);
    const QString auth=oauth1Header("POST",url,m_oauth1.value("oauth_token").toString(),m_oauth1.value("oauth_token_secret").toString(),mfa.isEmpty()?QMap<QString,QString>{}:QMap<QString,QString>{{"mfa_token",mfa}});
    if(!auth.isEmpty())req.setRawHeader("Authorization",auth.toUtf8());
    if(!mfa.isEmpty()) {
        req.setHeader(QNetworkRequest::ContentTypeHeader,"application/x-www-form-urlencoded");
        auto *r=m_network.post(req,form.query(QUrl::FullyEncoded).toUtf8());
        connect(r,&QNetworkReply::finished,this,[this,r]{
            const QByteArray body=r->readAll(); const int status=r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); r->deleteLater();
            if(status==429){fail("Garmin rate limited the token exchange.");return;}
            if(status==401||status==403){fail("Garmin OAuth1 -> OAuth2 exchange unauthorized. Reconnect your Garmin account.");return;}
            if(status<200||status>=300){fail(QString("Garmin OAuth1-to-OAuth2 exchange failed (HTTP %1).").arg(status));return;}
            m_oauth2=QJsonDocument::fromJson(body).object();
            if(m_oauth2.value("expires_at").isUndefined()&&!m_oauth2.value("expires_in").isUndefined())
                m_oauth2.insert("expires_at",QDateTime::currentSecsSinceEpoch()+m_oauth2.value("expires_in").toInt());
            emit tokensUpdated(tokens());
            if (m_verifyAfterExchange) verifySession();
            else m_busy = false;
        });
        return;
    }
    auto *r=m_network.sendCustomRequest(req, "POST");
    connect(r,&QNetworkReply::finished,this,[this,r]{
        const QByteArray body=r->readAll();const int status=r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();r->deleteLater();
        if(status==429){fail("Garmin rate limited the token exchange.");return;}
        if(status==401||status==403){fail("Garmin OAuth1 -> OAuth2 exchange unauthorized. Reconnect your Garmin account.");return;}
        if(status<200||status>=300){fail(QString("Garmin OAuth1-to-OAuth2 exchange failed (HTTP %1).").arg(status));return;}
        m_oauth2=QJsonDocument::fromJson(body).object();
        if(m_oauth2.value("expires_at").isUndefined()&&!m_oauth2.value("expires_in").isUndefined())
            m_oauth2.insert("expires_at",QDateTime::currentSecsSinceEpoch()+m_oauth2.value("expires_in").toInt());
        emit tokensUpdated(tokens());
        if (m_verifyAfterExchange) verifySession();
        else m_busy = false;
    });
}

void GarminConnectAuth::verifySession() {
    QNetworkRequest req(QUrl("https://connectapi."+m_domain+"/userprofile-service/socialProfile"));
    req.setRawHeader("Authorization",("Bearer "+accessToken()).toUtf8());req.setRawHeader("User-Agent",kUserAgent);
    auto *r=m_network.get(req);
    connect(r,&QNetworkReply::finished,this,[this,r]{
        const QByteArray body=r->readAll();const int status=r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();r->deleteLater();
        if(status<200||status>=300){fail(QString("Garmin session verification failed (HTTP %1).").arg(status));return;}
        const auto o=QJsonDocument::fromJson(body).object();m_busy=false;m_mfaUrl.clear();
        emit authenticated(o.value("displayName").toString(o.value("fullName").toString()),
                           o.value("profileId").toVariant().toString());
    });
}

void GarminConnectAuth::restoreTokens(const QJsonObject &t) {
    m_oauth1=t.value("oauth1_token").toObject();
    m_oauth2=t.value("oauth2_token").toObject();
    m_domain = m_oauth1.value("domain").toString() == QStringLiteral("garmin.cn")
        ? QStringLiteral("garmin.cn") : QStringLiteral("garmin.com");
}
QString GarminConnectAuth::accessToken() const {return m_oauth2.value("access_token").toString();}
QJsonObject GarminConnectAuth::tokens() const {return {{ "oauth1_token",m_oauth1 },{ "oauth2_token",m_oauth2 }};}
bool GarminConnectAuth::isAuthenticated() const {
    if (accessToken().isEmpty()) return false;
    const QJsonValue expiry = m_oauth2.value("expires_at");
    return expiry.isUndefined() || expiry.isNull()
        || expiry.toVariant().toLongLong() > QDateTime::currentSecsSinceEpoch() + 30;
}
void GarminConnectAuth::refresh() {
    if(m_busy)return;
    if(m_oauth1.value("oauth_token").toString().isEmpty()){fail("Garmin refresh credentials are missing. Please reconnect.");return;}
    m_busy=true;
    m_verifyAfterExchange=false;
    exchangeOAuth2();
}
void GarminConnectAuth::fail(const QString &message) {m_busy=false;m_password.clear();emit authenticationFailed(message);}
