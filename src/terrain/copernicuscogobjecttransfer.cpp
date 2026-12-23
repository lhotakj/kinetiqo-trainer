#include "copernicuscogobjecttransfer.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QStringList>
#include <QSslError>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimer>

namespace Terrain3D {
namespace {
constexpr qint64 RangeChunkBytes = 4LL * 1024LL * 1024LL;

bool isTransientStatus(int status)
{
    return status == 0 || status == 408 || status == 429 || status >= 500;
}

QString strongEtag(const QByteArray &header)
{
    const QString value = QString::fromUtf8(header).trimmed();
    return value.startsWith(QLatin1String("W/")) ? QString() : value;
}
} // namespace

CopernicusCogObjectTransfer::CopernicusCogObjectTransfer(QObject *parent)
    : QObject(parent)
{
}

CopernicusCogObjectTransfer::~CopernicusCogObjectTransfer()
{
    cancel();
}

void CopernicusCogObjectTransfer::start(const QUrl &url,
                                         const QString &destinationPath,
                                         qint64 maximumBytes,
                                         int maximumRetries)
{
    if (m_requestKind != RequestKind::None || m_reply) {
        fail(QStringLiteral("Copernicus transfer is already active."));
        return;
    }
    bool secureUrl = url.scheme() == QLatin1String("https");
#ifdef KINETIQO_TERRAIN_TESTING
    secureUrl = secureUrl ||
        (url.scheme() == QLatin1String("http") &&
         (url.host() == QLatin1String("127.0.0.1") ||
          url.host() == QLatin1String("localhost")));
#endif
    if (!url.isValid() || !secureUrl ||
        url.host().isEmpty() || destinationPath.trimmed().isEmpty() ||
        maximumBytes <= 0 || maximumBytes > 128LL * 1024LL * 1024LL ||
        maximumRetries < 0 || maximumRetries > 10) {
        fail(QStringLiteral("Copernicus COG transfer parameters are invalid."));
        return;
    }

    m_url = url;
    m_destinationPath = destinationPath;
    m_partialPath = destinationPath + QStringLiteral(".partial");
    m_partialFile.setFileName(m_partialPath);
    m_metadataPath = m_partialPath + QStringLiteral(".json");
    m_maximumBytes = maximumBytes;
    m_maximumRetries = maximumRetries;
    m_attempts = 0;
    m_cancelled = false;
    m_paused = false;
    m_restartedForIdentity = false;
    m_requestKind = RequestKind::Head;
    requestHead();
}

void CopernicusCogObjectTransfer::pause()
{
    m_paused = true;
}

void CopernicusCogObjectTransfer::resume()
{
    if (!m_paused) return;
    m_paused = false;
    if (!m_reply) continueTransfer();
}

void CopernicusCogObjectTransfer::cancel()
{
    m_cancelled = true;
    if (m_reply) {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->abort();
        reply->deleteLater();
    }
    if (m_partialFile.isOpen()) m_partialFile.close();
    if (m_requestKind == RequestKind::Full)
        QFile::remove(m_partialPath);
    m_requestKind = RequestKind::None;
}

bool CopernicusCogObjectTransfer::parseContentRange(const QByteArray &header,
                                                      qint64 *first,
                                                      qint64 *last,
                                                      qint64 *total)
{
    if (!first || !last || !total) return false;
    static const QRegularExpression expression(
        QStringLiteral("^bytes ([0-9]+)-([0-9]+)/([0-9]+)$"));
    const auto match = expression.match(QString::fromLatin1(header).trimmed());
    if (!match.hasMatch()) return false;
    bool firstOk = false, lastOk = false, totalOk = false;
    const qint64 parsedFirst = match.captured(1).toLongLong(&firstOk);
    const qint64 parsedLast = match.captured(2).toLongLong(&lastOk);
    const qint64 parsedTotal = match.captured(3).toLongLong(&totalOk);
    if (!firstOk || !lastOk || !totalOk || parsedFirst < 0 ||
        parsedLast < parsedFirst || parsedTotal <= parsedLast)
        return false;
    *first = parsedFirst;
    *last = parsedLast;
    *total = parsedTotal;
    return true;
}

void CopernicusCogObjectTransfer::observeReply(QNetworkReply *reply, const QString &stage)
{
    if (!reply) return;
    const QString requestUrl = reply->url().adjusted(QUrl::RemoveQuery | QUrl::RemoveFragment).toString();
    QElapsedTimer timer;
    timer.start();
    qInfo().noquote() << QStringLiteral("[TERRAIN-NET] Copernicus %1 request started url=%2")
                         .arg(stage, requestUrl);
    connect(reply, &QNetworkReply::sslErrors, this,
            [stage, requestUrl](const QList<QSslError> &errors) {
        QStringList details;
        for (const QSslError &error : errors) details.append(error.errorString());
        qWarning().noquote() << QStringLiteral("[TERRAIN-NET] Copernicus TLS errors stage=%1 url=%2 errors=%3")
                                .arg(stage, requestUrl, details.join(QStringLiteral("; ")));
    });
    connect(reply, &QNetworkReply::errorOccurred, this,
            [stage, requestUrl](QNetworkReply::NetworkError error) {
        qWarning().noquote() << QStringLiteral("[TERRAIN-NET] Copernicus network error stage=%1 url=%2 code=%3")
                                .arg(stage, requestUrl).arg(static_cast<int>(error));
    });
    connect(reply, &QNetworkReply::finished, this, [reply, stage, requestUrl, timer] {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto error = reply->error();
        qInfo().noquote() << QStringLiteral("[TERRAIN-NET] Copernicus response stage=%1 http=%2 networkError=%3 errorText=%4 elapsedMs=%5 bytesAvailable=%6 url=%7")
                             .arg(stage).arg(status).arg(static_cast<int>(error))
                             .arg(reply->errorString()).arg(timer.elapsed())
                             .arg(reply->bytesAvailable()).arg(requestUrl);
    });
}

void CopernicusCogObjectTransfer::requestHead()
{
    if (m_cancelled || m_paused) return;
    m_requestKind = RequestKind::Head;
    QNetworkRequest request(m_url);
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("KinetiqoTrainer/3D-Terrain"));
    request.setTransferTimeout(30000);
    m_reply = m_network.head(request);
    observeReply(m_reply, QStringLiteral("HEAD"));
    QNetworkReply *reply = m_reply;
    connect(reply, &QNetworkReply::finished, this,
            [this, reply] { handleFinished(reply); });
}

void CopernicusCogObjectTransfer::requestRange()
{
    if (m_cancelled || m_paused) return;
    if (m_nextOffset >= m_totalBytes) {
        completeTransfer();
        return;
    }
    const qint64 first = m_nextOffset;
    const qint64 last = qMin(m_totalBytes - 1, first + RangeChunkBytes - 1);
    m_requestedRangeEnd = last;
    QNetworkRequest request(m_url);
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("KinetiqoTrainer/3D-Terrain"));
    request.setRawHeader("Range", QByteArray("bytes=") +
                         QByteArray::number(first) + "-" + QByteArray::number(last));
    if (!m_etag.isEmpty())
        request.setRawHeader("If-Match", m_etag.toUtf8());
    else if (!m_lastModified.isEmpty())
        request.setRawHeader("If-Unmodified-Since", m_lastModified.toUtf8());
    request.setTransferTimeout(30000);
    m_requestKind = RequestKind::Range;
    m_reply = m_network.get(request);
    observeReply(m_reply, QStringLiteral("RANGE bytes=%1-%2").arg(first).arg(last));
    const qint64 expectedChunkBytes = last - first + 1;
    connect(m_reply, &QNetworkReply::metaDataChanged, this, [this, reply = m_reply] {
        if (m_reply != reply) return;
        if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200) {
            // Detect a server that ignored Range before buffering its complete
            // object body; abort this response and use the bounded streaming GET.
            m_reply = nullptr;
            reply->abort();
            reply->deleteLater();
            requestFull();
        }
    });
    QNetworkReply *rangeReply = m_reply;
    connect(rangeReply, &QNetworkReply::downloadProgress, this,
            [this, rangeReply, first, expectedChunkBytes](qint64 received, qint64) {
        // A 200 response may have already been replaced by the full-GET
        // fallback. Ignore late progress signals from that aborted reply.
        if (m_reply != rangeReply) return;
        const int status = rangeReply->attribute(
            QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (received > m_maximumBytes ||
            (status != 200 && received > expectedChunkBytes)) {
            fail(QStringLiteral("Copernicus range response exceeded the requested byte window."));
            return;
        }
        if (!m_cancelled && status != 200)
            emit progress(first + qMax<qint64>(0, received), m_totalBytes);
    });
    connect(rangeReply, &QNetworkReply::finished, this,
            [this, rangeReply] { handleFinished(rangeReply); });
}

void CopernicusCogObjectTransfer::requestFull()
{
    m_requestKind = RequestKind::Full;
    if (m_cancelled || m_paused) return;
    resetPartial();
    if (!m_partialFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        fail(QStringLiteral("Could not open bounded Copernicus fallback staging file: %1")
                 .arg(m_partialFile.errorString()));
        return;
    }
    QNetworkRequest request(m_url);
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("KinetiqoTrainer/3D-Terrain"));
    request.setTransferTimeout(60000);
    m_requestKind = RequestKind::Full;
    m_reply = m_network.get(request);
    observeReply(m_reply, QStringLiteral("FULL GET"));
    connect(m_reply, &QNetworkReply::readyRead, this,
            [this] { if (m_reply) drainFullReply(m_reply); });
    connect(m_reply, &QNetworkReply::downloadProgress, this,
            [this](qint64 received, qint64 total) {
        if (!m_cancelled) emit progress(received, total);
    });
    QNetworkReply *reply = m_reply;
    connect(reply, &QNetworkReply::finished, this,
            [this, reply] { handleFinished(reply); });
}

void CopernicusCogObjectTransfer::handleFinished(QNetworkReply *reply)
{
    if (!reply) return;
    if (m_reply != reply) {
        reply->deleteLater();
        return;
    }
    m_reply = nullptr;
    if (m_cancelled) {
        reply->deleteLater();
        return;
    }

    switch (m_requestKind) {
    case RequestKind::Head: handleHead(reply); break;
    case RequestKind::Range: handleRange(reply); break;
    case RequestKind::Full: handleFull(reply); break;
    case RequestKind::None: reply->deleteLater(); break;
    }
}

void CopernicusCogObjectTransfer::handleHead(QNetworkReply *reply)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto error = reply->error();
    const QString errorText = reply->errorString();
    const qint64 contentLength = reply->rawHeader("Content-Length").toLongLong();
    const QByteArray acceptRanges = reply->rawHeader("Accept-Ranges").trimmed().toLower();
    const QString etag = strongEtag(reply->rawHeader("ETag"));
    const QString modified = QString::fromUtf8(reply->rawHeader("Last-Modified")).trimmed();
    reply->deleteLater();

    if (error != QNetworkReply::NoError || status != 200) {
        if (status == 405 || status == 501) {
            requestFull();
            return;
        }
        retryCurrent(QStringLiteral("Copernicus COG HEAD failed (HTTP %1): %2")
                         .arg(status).arg(errorText), isTransientStatus(status));
        return;
    }
    if (contentLength <= 0 || contentLength > m_maximumBytes) {
        fail(QStringLiteral("Copernicus COG Content-Length is missing or exceeds the %1-byte limit.")
                 .arg(m_maximumBytes));
        return;
    }
    // Preserve HEAD identity even when range support is unavailable. A
    // subsequent bounded full GET must still return this same object.
    m_totalBytes = contentLength;
    m_etag = etag;
    m_lastModified = modified;
    if (!acceptRanges.split(',').contains(QByteArray("bytes")) ||
        (etag.isEmpty() && modified.isEmpty())) {
        // A resumable range transfer requires both byte-range support and a
        // validator that binds every chunk to the same immutable object.
        // Without ranges, retain any available validator for the full GET.
        requestFull();
        return;
    }
    m_rangeSupported = true;
    if (!loadResumeMetadata()) resetPartial();
    m_requestKind = RequestKind::Range;
    emit progress(m_nextOffset, m_totalBytes);
    m_attempts = 0;
    continueTransfer();
}

void CopernicusCogObjectTransfer::handleRange(QNetworkReply *reply)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto networkError = reply->error();
    const QString networkErrorText = reply->errorString();
    const QByteArray responseEtag = reply->rawHeader("ETag");
    const QByteArray responseModified = reply->rawHeader("Last-Modified");
    const QByteArray contentRange = reply->rawHeader("Content-Range");
    const QByteArray bytes = reply->readAll();
    reply->deleteLater();

    if (status == 200) {
        // Server ignored Range. Never interpret a complete 200 response as a
        // partial chunk; restart using the bounded full-object path.
        requestFull();
        return;
    }
    if (status == 412 || status == 416 ||
        (!m_etag.isEmpty() && !responseEtag.isEmpty() &&
         strongEtag(responseEtag) != m_etag) ||
        (m_etag.isEmpty() && !m_lastModified.isEmpty() &&
         !responseModified.isEmpty() &&
         QString::fromUtf8(responseModified).trimmed() != m_lastModified)) {
        if (!m_restartedForIdentity) {
            m_restartedForIdentity = true;
            resetPartial();
            m_attempts = 0;
            requestHead();
        } else {
            fail(QStringLiteral("Copernicus COG object identity changed during range acquisition."));
        }
        return;
    }
    if (networkError != QNetworkReply::NoError || status != 206) {
        retryCurrent(QStringLiteral("Copernicus COG range request failed (HTTP %1): %2")
                         .arg(status).arg(networkErrorText), isTransientStatus(status));
        return;
    }
    if ((!m_etag.isEmpty() && strongEtag(responseEtag) != m_etag) ||
        (m_etag.isEmpty() &&
         QString::fromUtf8(responseModified).trimmed() != m_lastModified)) {
        if (!m_restartedForIdentity) {
            m_restartedForIdentity = true;
            resetPartial();
            requestHead();
        } else {
            fail(QStringLiteral("Copernicus COG response validator does not match the HEAD object."));
        }
        return;
    }

    qint64 first = -1, last = -1, total = -1;
    if (!parseContentRange(contentRange, &first, &last, &total) ||
        first != m_nextOffset || last != m_requestedRangeEnd ||
        total != m_totalBytes || last >= total ||
        bytes.size() != m_requestedRangeEnd - m_nextOffset + 1) {
        fail(QStringLiteral("Copernicus COG server returned an invalid Content-Range or chunk length."));
        return;
    }
    if (!m_partialFile.isOpen() &&
        !m_partialFile.open(QIODevice::ReadWrite)) {
        fail(QStringLiteral("Could not open Copernicus partial-object cache: %1")
                 .arg(m_partialFile.errorString()));
        return;
    }
    if (!m_partialFile.seek(first) || m_partialFile.write(bytes) != bytes.size() ||
        !m_partialFile.flush()) {
        fail(QStringLiteral("Could not persist Copernicus COG byte range: %1")
                 .arg(m_partialFile.errorString()));
        return;
    }
    m_nextOffset = last + 1;
    if (!saveResumeMetadata()) {
        fail(QStringLiteral("Could not persist Copernicus COG resume metadata."));
        return;
    }
    m_attempts = 0;
    emit progress(m_nextOffset, m_totalBytes);
    continueTransfer();
}

void CopernicusCogObjectTransfer::handleFull(QNetworkReply *reply)
{
    drainFullReply(reply);
    if (m_requestKind != RequestKind::Full) {
        reply->deleteLater();
        return;
    }
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto networkError = reply->error();
    const QString networkErrorText = reply->errorString();
    const QString responseEtag = strongEtag(reply->rawHeader("ETag"));
    const QString responseModified =
        QString::fromUtf8(reply->rawHeader("Last-Modified")).trimmed();
    reply->deleteLater();

    if (m_partialFile.isOpen()) m_partialFile.close();
    const qint64 size = QFileInfo(m_partialPath).size();
    if (networkError != QNetworkReply::NoError || status != 200) {
        QFile::remove(m_partialPath);
        retryCurrent(QStringLiteral("Copernicus full-object fallback failed (HTTP %1): %2")
                         .arg(status).arg(networkErrorText), isTransientStatus(status));
        return;
    }
    const bool identityMismatch =
        (!m_etag.isEmpty() && responseEtag != m_etag) ||
        (m_etag.isEmpty() && !m_lastModified.isEmpty() &&
         responseModified != m_lastModified);
    if (size <= 0 || size > m_maximumBytes || identityMismatch) {
        QFile::remove(m_partialPath);
        fail(QStringLiteral("Copernicus full-object fallback failed size or object-identity validation."));
        return;
    }
    m_totalBytes = size;
    m_nextOffset = size;
    completeTransfer();
}

void CopernicusCogObjectTransfer::drainFullReply(QNetworkReply *reply)
{
    if (!reply || !m_partialFile.isOpen()) return;
    const QByteArray chunk = reply->readAll();
    if (chunk.isEmpty()) return;
    if (m_partialFile.size() + chunk.size() > m_maximumBytes ||
        m_partialFile.write(chunk) != chunk.size()) {
        reply->abort();
        if (m_partialFile.isOpen()) m_partialFile.close();
        QFile::remove(m_partialPath);
        fail(QStringLiteral("Copernicus full-object response exceeded its bounded transfer limit."));
    }
}

void CopernicusCogObjectTransfer::retryCurrent(const QString &reason,
                                                 bool retryable)
{
    if (!retryable || m_attempts >= m_maximumRetries) {
        fail(reason);
        return;
    }
    ++m_attempts;
    qWarning().noquote() << QStringLiteral("[TERRAIN-NET] Copernicus retry stage=%1 attempt=%2/%3 reason=%4")
                            .arg(static_cast<int>(m_requestKind)).arg(m_attempts)
                            .arg(m_maximumRetries).arg(reason);
    const int delayMs = qMin(30000, 1000 * (1 << qMin(m_attempts - 1, 5)));
    QTimer::singleShot(delayMs, this, [this] {
        if (m_cancelled || m_paused) return;
        switch (m_requestKind) {
        case RequestKind::Head: requestHead(); break;
        case RequestKind::Range: requestRange(); break;
        case RequestKind::Full: requestFull(); break;
        case RequestKind::None: break;
        }
    });
}

bool CopernicusCogObjectTransfer::loadResumeMetadata()
{
    QFile metadata(m_metadataPath);
    QFileInfo partialInfo(m_partialPath);
    if (!metadata.open(QIODevice::ReadOnly) || !partialInfo.exists()) return false;
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(metadata.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return false;
    const QJsonObject object = document.object();
    const bool sameObject =
        object.value(QStringLiteral("schema_version")).toInt() == 1 &&
        object.value(QStringLiteral("url")).toString() == m_url.toString() &&
        object.value(QStringLiteral("etag")).toString() == m_etag &&
        object.value(QStringLiteral("last_modified")).toString() == m_lastModified &&
        object.value(QStringLiteral("total_bytes")).toVariant().toLongLong() == m_totalBytes;
    const qint64 offset = object.value(QStringLiteral("next_offset")).toVariant().toLongLong();
    if (!sameObject || offset < 0 || offset > m_totalBytes ||
        partialInfo.size() < offset || (m_etag.isEmpty() && m_lastModified.isEmpty()))
        return false;
    if (!m_partialFile.open(QIODevice::ReadWrite)) return false;
    if (!m_partialFile.resize(offset) || !m_partialFile.flush()) {
        m_partialFile.close();
        return false;
    }
    m_nextOffset = offset;
    return true;
}

bool CopernicusCogObjectTransfer::saveResumeMetadata()
{
    QJsonObject object;
    object.insert(QStringLiteral("schema_version"), 1);
    object.insert(QStringLiteral("url"), m_url.toString());
    object.insert(QStringLiteral("etag"), m_etag);
    object.insert(QStringLiteral("last_modified"), m_lastModified);
    object.insert(QStringLiteral("total_bytes"), static_cast<double>(m_totalBytes));
    object.insert(QStringLiteral("next_offset"), static_cast<double>(m_nextOffset));
    QSaveFile file(m_metadataPath);
    const QByteArray bytes = QJsonDocument(object).toJson(QJsonDocument::Compact);
    return file.open(QIODevice::WriteOnly) &&
           file.write(bytes) == bytes.size() && file.commit();
}

void CopernicusCogObjectTransfer::resetPartial()
{
    if (m_partialFile.isOpen()) m_partialFile.close();
    QFile::remove(m_partialPath);
    QFile::remove(m_metadataPath);
    m_nextOffset = 0;
}

void CopernicusCogObjectTransfer::completeTransfer()
{
    if (m_partialFile.isOpen()) m_partialFile.close();
    QFile source(m_partialPath);
    if (!source.open(QIODevice::ReadOnly) || source.size() <= 0 ||
        source.size() > m_maximumBytes || source.size() != m_totalBytes) {
        fail(QStringLiteral("Completed Copernicus object does not match its expected bounded size."));
        return;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!source.atEnd()) {
        const QByteArray chunk = source.read(1024 * 1024);
        if (chunk.isEmpty() && !source.atEnd()) {
            fail(QStringLiteral("Could not read completed Copernicus object for checksum."));
            return;
        }
        hash.addData(chunk);
    }
    source.close();
    // Publish through QSaveFile so an existing valid cache entry remains
    // intact until the fully verified replacement has been copied and committed.
    // Removing the old destination before QFile::rename() creates a cache gap
    // and can destroy a good object if the final rename fails.
    QSaveFile destination(m_destinationPath);
    if (!destination.open(QIODevice::WriteOnly)) {
        fail(QStringLiteral("Could not open atomic Copernicus cache destination: %1")
                 .arg(destination.errorString()));
        return;
    }
    QFile staged(m_partialPath);
    if (!staged.open(QIODevice::ReadOnly)) {
        destination.cancelWriting();
        fail(QStringLiteral("Could not reopen completed Copernicus staging object."));
        return;
    }
    while (!staged.atEnd()) {
        const QByteArray chunk = staged.read(1024 * 1024);
        if (chunk.isEmpty() && !staged.atEnd()) {
            staged.close();
            destination.cancelWriting();
            fail(QStringLiteral("Could not read completed Copernicus staging object for publication."));
            return;
        }
        if (destination.write(chunk) != chunk.size()) {
            staged.close();
            destination.cancelWriting();
            fail(QStringLiteral("Could not write atomic Copernicus cache destination: %1")
                     .arg(destination.errorString()));
            return;
        }
    }
    staged.close();
    if (!destination.commit()) {
        fail(QStringLiteral("Could not atomically publish completed Copernicus object: %1")
                 .arg(destination.errorString()));
        return;
    }
    QFile::remove(m_partialPath);
    QFile::remove(m_metadataPath);
    m_requestKind = RequestKind::None;
    emit completed(m_destinationPath,
                   QString::fromLatin1(hash.result().toHex()), m_totalBytes);
}

void CopernicusCogObjectTransfer::continueTransfer()
{
    if (m_cancelled || m_paused || m_reply) return;
    if (m_requestKind == RequestKind::Head) {
        requestHead();
    } else if (m_requestKind == RequestKind::Range) {
        requestRange();
    } else if (m_requestKind == RequestKind::Full) {
        requestFull();
    } else if (m_rangeSupported) {
        m_requestKind = RequestKind::Range;
        requestRange();
    }
}

void CopernicusCogObjectTransfer::fail(const QString &reason)
{
    if (m_cancelled) return;
    if (m_reply) {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->abort();
        reply->deleteLater();
    }
    if (m_partialFile.isOpen()) m_partialFile.close();
    m_requestKind = RequestKind::None;
    qCritical().noquote() << QStringLiteral("[TERRAIN-NET] Copernicus transfer failed url=%1 reason=%2")
                              .arg(m_url.adjusted(QUrl::RemoveQuery | QUrl::RemoveFragment).toString(), reason);
    emit failed(reason);
}

} // namespace Terrain3D
