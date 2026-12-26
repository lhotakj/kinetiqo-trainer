#include "osmfeaturedownloader.h"

#include <QJsonDocument>
#include <QDebug>
#include <QStringList>
#include <QSslError>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

namespace Terrain3D {
namespace {
constexpr int MaximumQueries = 64;
constexpr qint64 MaximumResponseBytes = 16LL * 1024LL * 1024LL;
constexpr qint64 MaximumCombinedBytes = 64LL * 1024LL * 1024LL;
constexpr int MaximumElements = 500000;
constexpr int MaximumAttempts = 6;

QStringList defaultOverpassEndpoints()
{
    return {
        QStringLiteral("https://overpass-api.de/api/interpreter"),
        QStringLiteral("https://overpass.private.coffee/api/interpreter"),
        QStringLiteral("https://maps.mail.ru/osm/tools/overpass/api/interpreter")
    };
}

bool allowedEndpoint(const QUrl &url)
{
    if (!url.isValid() || url.host().isEmpty()) return false;
    if (url.scheme() == QLatin1String("https")) return true;
#ifdef KINETIQO_TERRAIN_TESTING
    return url.scheme() == QLatin1String("http") &&
        (url.host() == QLatin1String("127.0.0.1") ||
         url.host() == QLatin1String("localhost"));
#else
    return false;
#endif
}
} // namespace

OsmFeatureDownloader::OsmFeatureDownloader(QObject *parent)
    : QObject(parent)
{
}

OsmFeatureDownloader::~OsmFeatureDownloader()
{
    cancel();
}

void OsmFeatureDownloader::start(const QStringList &queries,
                                 const QStringList &endpoints)
{
    if (m_active) {
        fail(QStringLiteral("OpenStreetMap acquisition is already active."));
        return;
    }
    const QStringList selectedEndpoints = endpoints.isEmpty()
        ? defaultOverpassEndpoints() : endpoints;
    if (queries.isEmpty() || queries.size() > MaximumQueries ||
        selectedEndpoints.isEmpty() || selectedEndpoints.size() > 8) {
        fail(QStringLiteral("OpenStreetMap query count or endpoint list is invalid."));
        return;
    }
    for (const QString &query : queries) {
        if (query.trimmed().isEmpty() || query.size() > 256 * 1024) {
            fail(QStringLiteral("OpenStreetMap query is empty or exceeds its size limit."));
            return;
        }
    }
    for (const QString &endpoint : selectedEndpoints) {
        if (!allowedEndpoint(QUrl(endpoint))) {
            fail(QStringLiteral("OpenStreetMap endpoint must use HTTPS."));
            return;
        }
    }

    m_queries = queries;
    m_endpoints = selectedEndpoints;
    m_elements = {};
    m_seenElements.clear();
    m_currentBody.clear();
    m_queryIndex = 0;
    m_endpointIndex = 0;
    m_attempts = 0;
    m_totalResponseBytes = 0;
    m_active = true;
    m_paused = false;
    m_cancelled = false;
    requestCurrentQuery();
}

void OsmFeatureDownloader::pause()
{
    if (m_active) m_paused = true;
}

void OsmFeatureDownloader::resume()
{
    if (!m_active || !m_paused) return;
    m_paused = false;
    if (!m_reply) requestCurrentQuery();
}

void OsmFeatureDownloader::cancel()
{
    m_cancelled = true;
    m_active = false;
    if (m_reply) {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->abort();
        reply->deleteLater();
    }
    m_currentBody.clear();
    m_queries.clear();
    m_elements = {};
    m_seenElements.clear();
}

void OsmFeatureDownloader::requestCurrentQuery()
{
    if (!m_active || m_cancelled || m_paused || m_reply) return;
    if (m_queryIndex >= m_queries.size()) {
        finish();
        return;
    }

    const QUrl endpoint(m_endpoints.at(m_endpointIndex % m_endpoints.size()));
    QNetworkRequest request(endpoint);
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("KinetiqoTrainer/3D-Terrain (+https://kinetiqo.org)"));
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      QStringLiteral("application/x-www-form-urlencoded"));
    request.setTransferTimeout(120000);
    const QByteArray body = QByteArray("data=") +
        QUrl::toPercentEncoding(m_queries.at(m_queryIndex));
    m_currentBody.clear();
    m_reply = m_network.post(request, body);
    QNetworkReply *reply = m_reply;
    const QString requestUrl = endpoint.toString();
    qInfo().noquote() << QStringLiteral("[TERRAIN-NET] Overpass request started query=%1/%2 endpoint=%3 attempt=%4")
                         .arg(m_queryIndex + 1).arg(m_queries.size())
                         .arg(requestUrl).arg(m_attempts + 1);
    connect(reply, &QNetworkReply::sslErrors, this,
            [requestUrl](const QList<QSslError> &errors) {
        QStringList details;
        for (const QSslError &error : errors) details.append(error.errorString());
        qWarning().noquote() << QStringLiteral("[TERRAIN-NET] Overpass TLS errors endpoint=%1 errors=%2")
                                .arg(requestUrl, details.join(QStringLiteral("; ")));
    });
    connect(reply, &QNetworkReply::errorOccurred, this,
            [requestUrl](QNetworkReply::NetworkError error) {
        qWarning().noquote() << QStringLiteral("[TERRAIN-NET] Overpass network error endpoint=%1 code=%2")
                                .arg(requestUrl).arg(static_cast<int>(error));
    });
    connect(reply, &QNetworkReply::readyRead, this,
            [this, reply] { if (m_reply == reply) drainReply(reply); });
    connect(reply, &QNetworkReply::finished, this,
            [this, reply] { handleFinished(reply); });
}

void OsmFeatureDownloader::drainReply(QNetworkReply *reply)
{
    if (!reply || m_reply != reply) return;
    const QByteArray chunk = reply->readAll();
    if (chunk.isEmpty()) return;
    if (m_currentBody.size() + chunk.size() > MaximumResponseBytes) {
        fail(QStringLiteral("OpenStreetMap response exceeded the 16 MiB per-query limit."));
        return;
    }
    m_currentBody.append(chunk);
}

void OsmFeatureDownloader::handleFinished(QNetworkReply *reply)
{
    if (!reply) return;
    if (m_reply != reply) {
        reply->deleteLater();
        return;
    }
    drainReply(reply);
    if (m_reply != reply) {
        reply->deleteLater();
        return;
    }
    m_reply = nullptr;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto networkError = reply->error();
    const QString networkErrorText = reply->errorString();
    const QString responseUrl = reply->url().toString();
    qInfo().noquote() << QStringLiteral("[TERRAIN-NET] Overpass response query=%1/%2 http=%3 networkError=%4 errorText=%5 bytes=%6 endpoint=%7")
                         .arg(m_queryIndex + 1).arg(m_queries.size()).arg(status)
                         .arg(static_cast<int>(networkError)).arg(networkErrorText)
                         .arg(m_currentBody.size()).arg(responseUrl);
    reply->deleteLater();

    if (networkError != QNetworkReply::NoError || status != 200) {
        retryCurrent(QStringLiteral("Overpass query %1 failed (HTTP %2, QNetworkReply error %3): %4 [endpoint=%5]")
                         .arg(m_queryIndex + 1).arg(status)
                         .arg(static_cast<int>(networkError)).arg(networkErrorText, responseUrl));
        return;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(m_currentBody, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject() ||
        !document.object().value(QStringLiteral("elements")).isArray() ||
        !document.object().value(QStringLiteral("remark")).toString().isEmpty()) {
        retryCurrent(QStringLiteral("Overpass query %1 returned invalid JSON or an API remark.")
                         .arg(m_queryIndex + 1));
        return;
    }

    const QJsonArray elements = document.object().value(QStringLiteral("elements")).toArray();
    if (m_elements.size() + elements.size() > MaximumElements ||
        m_totalResponseBytes + m_currentBody.size() > MaximumCombinedBytes) {
        fail(QStringLiteral("Combined OpenStreetMap response exceeds the element or byte budget."));
        return;
    }
    for (const QJsonValue &value : elements) {
        if (!value.isObject()) continue;
        const QJsonObject element = value.toObject();
        const QString type = element.value(QStringLiteral("type")).toString();
        const QString id = element.value(QStringLiteral("id")).toVariant().toString();
        if (type.isEmpty() || id.isEmpty()) continue;
        const QString key = type + QLatin1Char('/') + id;
        if (m_seenElements.contains(key)) continue;
        m_seenElements.insert(key);
        m_elements.append(value);
    }
    m_totalResponseBytes += m_currentBody.size();
    m_currentBody.clear();
    ++m_queryIndex;
    m_attempts = 0;
    emit progress(m_queryIndex, m_queries.size());
    if (m_queryIndex >= m_queries.size()) {
        finish();
    } else if (!m_paused) {
        QTimer::singleShot(1000, this, &OsmFeatureDownloader::requestCurrentQuery);
    }
}

void OsmFeatureDownloader::retryCurrent(const QString &reason)
{
    if (m_cancelled) return;
    if (m_attempts + 1 >= MaximumAttempts) {
        fail(reason);
        return;
    }
    ++m_attempts;
    const int delayMs = qMin(30000, m_attempts == 1 ? 2000
                                    : m_attempts == 2 ? 4000
                                    : m_attempts == 3 ? 6000
                                    : m_attempts == 4 ? 10000
                                    : 15000);
    qWarning().noquote() << QStringLiteral("[TERRAIN-NET] Overpass retry query=%1/%2 attempt=%3/%4 delayMs=%5 nextEndpoint=%6 reason=%7")
                            .arg(m_queryIndex + 1).arg(m_queries.size())
                            .arg(m_attempts + 1).arg(MaximumAttempts).arg(delayMs)
                            .arg(m_endpoints.at((m_endpointIndex + 1) % m_endpoints.size()), reason);
    m_endpointIndex = (m_endpointIndex + 1) % m_endpoints.size();
    QTimer::singleShot(delayMs, this, &OsmFeatureDownloader::requestCurrentQuery);
}

void OsmFeatureDownloader::finish()
{
    if (!m_active || m_cancelled) return;
    const QJsonObject object{{QStringLiteral("elements"), m_elements}};
    const QByteArray merged = QJsonDocument(object).toJson(QJsonDocument::Compact);
    if (merged.isEmpty() || merged.size() > MaximumCombinedBytes) {
        fail(QStringLiteral("Merged OpenStreetMap response is empty or exceeds its size limit."));
        return;
    }
    m_active = false;
    m_queries.clear();
    m_endpoints.clear();
    emit completed(merged);
}

void OsmFeatureDownloader::fail(const QString &reason)
{
    if (m_reply) {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->abort();
        reply->deleteLater();
    }
    m_active = false;
    m_cancelled = true;
    emit failed(reason);
}

} // namespace Terrain3D
