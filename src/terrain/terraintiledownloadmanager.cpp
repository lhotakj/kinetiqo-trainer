#include "terraintiledownloadmanager.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QStringList>
#include <QSslError>
#include <QDir>
#include <QFileInfo>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <utility>

namespace Terrain3D {

TerrainTileDownloadManager::TerrainTileDownloadManager(QObject *parent)
    : QObject(parent)
{
}

bool TerrainTileDownloadManager::enqueue(const TerrainTileDownload &task,
                                          QString *error)
{
    if (task.taskId.trimmed().isEmpty() || !task.provider ||
        task.provider->licenceUrl().isEmpty() || task.provider->attribution().isEmpty() ||
        task.destinationPath.trimmed().isEmpty() ||
        task.maximumRetries < 0 || task.maximumRetries > 10) {
        if (error) *error = QStringLiteral("Terrain tile download task is invalid.");
        return false;
    }
    const QUrl url = task.provider->tileUrl(task.tileKey);
    if (!url.isValid() || url.scheme() != QLatin1String("https") || url.host().isEmpty()) {
        if (error) *error = QStringLiteral("Terrain provider returned an invalid or non-HTTPS tile URL.");
        return false;
    }
    if (m_taskIds.contains(task.taskId)) {
        if (error) *error = QStringLiteral("Terrain tile task ID is already queued or active.");
        return false;
    }

    QueuedTask queued;
    queued.request = task;
    queued.generation = m_generation;
    m_pending.enqueue(std::move(queued));
    m_taskIds.insert(task.taskId);
    if (error) error->clear();
    emit queueChanged(m_pending.size(), activeCount(), m_paused);
    startNext();
    return true;
}

void TerrainTileDownloadManager::setMaximumConcurrentDownloads(int maximum)
{
    m_maximumConcurrent = qBound(1, maximum, 8);
    startNext();
}

void TerrainTileDownloadManager::pause()
{
    if (m_paused) return;
    m_paused = true;
    // QNetworkReply has no explicit pause operation. A small read buffer
    // applies back-pressure to active transfers until resume() lifts it.
    for (QNetworkReply *reply : m_active.keys()) {
        if (reply) reply->setReadBufferSize(64 * 1024);
    }
    for (CopernicusCogObjectTransfer *transfer : m_activeCog.keys()) {
        if (transfer) transfer->pause();
    }
    emit queueChanged(m_pending.size(), activeCount(), m_paused);
}

void TerrainTileDownloadManager::resume()
{
    if (!m_paused) return;
    m_paused = false;
    for (QNetworkReply *reply : m_active.keys()) {
        if (reply) reply->setReadBufferSize(0);
    }
    for (CopernicusCogObjectTransfer *transfer : m_activeCog.keys()) {
        if (transfer) transfer->resume();
    }
    emit queueChanged(m_pending.size(), activeCount(), m_paused);
    startNext();
}

void TerrainTileDownloadManager::cancelAll()
{
    ++m_generation;
    m_pending.clear();
    m_taskIds.clear();
    const auto replies = m_active.keys();
    for (QNetworkReply *reply : replies) {
        if (reply) reply->abort();
    }
    const auto transfers = m_activeCog.keys();
    m_activeCog.clear();
    for (CopernicusCogObjectTransfer *transfer : transfers) {
        if (!transfer) continue;
        disconnect(transfer, nullptr, this, nullptr);
        transfer->cancel();
        transfer->deleteLater();
    }
    emit queueChanged(m_pending.size(), activeCount(), m_paused);
}

void TerrainTileDownloadManager::startNext()
{
    if (m_paused) return;
    while (activeCount() < m_maximumConcurrent && !m_pending.isEmpty()) {
        QueuedTask task = m_pending.dequeue();
        if (task.generation != m_generation) continue;
        const QUrl url = task.request.provider->tileUrl(task.request.tileKey);
        if (task.request.provider->providerId() == QLatin1String("copernicus-glo30")) {
            auto *transfer = new CopernicusCogObjectTransfer(this);
            m_activeCog.insert(transfer, task);
            connect(transfer, &CopernicusCogObjectTransfer::progress, this,
                    [this, task](qint64 received, qint64 total) {
                if (task.generation == m_generation)
                    emit taskProgress(task.request.taskId, received, total);
            });
            connect(transfer, &CopernicusCogObjectTransfer::completed, this,
                    [this, transfer, task](const QString &path,
                                           const QString &sha256, qint64 sizeBytes) {
                m_activeCog.remove(transfer);
                transfer->deleteLater();
                if (task.generation == m_generation) {
                    m_taskIds.remove(task.request.taskId);
                    emit taskCompleted(task.request.taskId, path, sha256, sizeBytes);
                }
                emit queueChanged(m_pending.size(), activeCount(), m_paused);
                startNext();
            });
            connect(transfer, &CopernicusCogObjectTransfer::failed, this,
                    [this, transfer, task](const QString &reason) {
                m_activeCog.remove(transfer);
                transfer->deleteLater();
                if (task.generation == m_generation) {
                    m_taskIds.remove(task.request.taskId);
                    emit taskFailed(task.request.taskId, reason);
                }
                emit queueChanged(m_pending.size(), activeCount(), m_paused);
                startNext();
            });
            transfer->start(url, task.request.destinationPath,
                            task.request.provider->maximumDownloadBytes(),
                            task.request.maximumRetries);
            emit taskStarted(task.request.taskId, url);
            continue;
        }

        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::UserAgentHeader,
                          QStringLiteral("KinetiqoTrainer/3D-Terrain"));
        request.setTransferTimeout(30000);
        QNetworkReply *reply = m_network.get(request);
        const QString requestUrl = url.adjusted(QUrl::RemoveQuery | QUrl::RemoveFragment).toString();
        qInfo().noquote() << QStringLiteral("[TERRAIN-NET] Tile request started task=%1 provider=%2 url=%3")
                             .arg(task.request.taskId, task.request.provider->providerId(), requestUrl);
        connect(reply, &QNetworkReply::sslErrors, this,
                [task, requestUrl](const QList<QSslError> &errors) {
            QStringList details;
            for (const QSslError &error : errors) details.append(error.errorString());
            qWarning().noquote() << QStringLiteral("[TERRAIN-NET] Tile TLS errors task=%1 url=%2 errors=%3")
                                    .arg(task.request.taskId, requestUrl,
                                         details.join(QStringLiteral("; ")));
        });
        connect(reply, &QNetworkReply::errorOccurred, this,
                [task, requestUrl](QNetworkReply::NetworkError error) {
            qWarning().noquote() << QStringLiteral("[TERRAIN-NET] Tile network error task=%1 url=%2 code=%3")
                                    .arg(task.request.taskId, requestUrl)
                                    .arg(static_cast<int>(error));
        });
        m_active.insert(reply, task);
        connect(reply, &QNetworkReply::downloadProgress, this,
                [this, task, reply](qint64 received, qint64 total) {
            const qint64 maximumBytes = task.request.provider->maximumDownloadBytes();
            if (maximumBytes <= 0 || maximumBytes > 128LL * 1024LL * 1024LL ||
                received > maximumBytes) {
                m_oversizedReplies.insert(reply);
                reply->abort();
                return;
            }
            if (task.generation == m_generation)
                emit taskProgress(task.request.taskId, received, total);
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply, task] {
            finishReply(reply, task);
        });
        emit taskStarted(task.request.taskId, url);
    }
    emit queueChanged(m_pending.size(), activeCount(), m_paused);
}

void TerrainTileDownloadManager::finishReply(QNetworkReply *reply,
                                               const QueuedTask &task)
{
    m_active.remove(reply);
    const bool oversized = m_oversizedReplies.remove(reply);
    if (task.generation != m_generation) {
        reply->deleteLater();
        emit queueChanged(m_pending.size(), activeCount(), m_paused);
        startNext();
        return;
    }

    if (oversized) {
        reply->deleteLater();
        retryOrFail(task, QStringLiteral("Terrain tile response exceeds the 8 MiB safety limit."),
                    false);
        startNext();
        return;
    }
    const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QNetworkReply::NetworkError networkError = reply->error();
    const QString networkErrorText = reply->errorString();
    const QString requestUrl = reply->url().adjusted(QUrl::RemoveQuery | QUrl::RemoveFragment).toString();
    qInfo().noquote() << QStringLiteral("[TERRAIN-NET] Tile response task=%1 provider=%2 http=%3 networkError=%4 errorText=%5 url=%6")
                         .arg(task.request.taskId, task.request.provider->providerId())
                         .arg(statusCode).arg(static_cast<int>(networkError))
                         .arg(networkErrorText, requestUrl);
    const QByteArray bytes = reply->readAll();
    reply->deleteLater();

    if (networkError != QNetworkReply::NoError || statusCode != 200) {
        const bool retryable = statusCode == 0 || statusCode == 408 ||
                               statusCode == 429 || statusCode >= 500;
        const QString reason = QStringLiteral("Terrain tile request failed (HTTP %1, QNetworkReply error %2): %3 [task=%4 provider=%5 url=%6]")
                                   .arg(statusCode).arg(static_cast<int>(networkError))
                                   .arg(networkErrorText, task.request.taskId,
                                        task.request.provider->providerId(), requestUrl);
        retryOrFail(task, reason, retryable);
        startNext();
        return;
    }
    const qint64 maximumBytes = task.request.provider->maximumDownloadBytes();
    if (bytes.isEmpty() || maximumBytes <= 0 || maximumBytes > 128LL * 1024LL * 1024LL ||
        bytes.size() > maximumBytes) {
        retryOrFail(task, QStringLiteral("Terrain response is empty or exceeds the provider's bounded download limit."),
                    false);
        startNext();
        return;
    }

    ElevationRaster decoded;
    QString decodeError;
    if (!task.request.provider->decodeTile(bytes, task.request.tileKey,
                                            &decoded, &decodeError)) {
        retryOrFail(task, QStringLiteral("Downloaded terrain tile failed validation: %1")
                              .arg(decodeError), false);
        startNext();
        return;
    }

    const QFileInfo destinationInfo(task.request.destinationPath);
    if (!QDir().mkpath(destinationInfo.absolutePath())) {
        retryOrFail(task, QStringLiteral("Could not create terrain cache directory."),
                    true);
        startNext();
        return;
    }
    QSaveFile file(task.request.destinationPath);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() ||
        !file.commit()) {
        const QString reason = file.errorString();
        file.cancelWriting();
        retryOrFail(task, QStringLiteral("Could not atomically store terrain tile: %1")
                              .arg(reason), true);
        startNext();
        return;
    }

    const QString sha256 = QString::fromLatin1(
        QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    m_taskIds.remove(task.request.taskId);
    emit taskCompleted(task.request.taskId, task.request.destinationPath,
                       sha256, bytes.size());
    emit queueChanged(m_pending.size(), activeCount(), m_paused);
    startNext();
}

void TerrainTileDownloadManager::retryOrFail(const QueuedTask &task,
                                              const QString &reason,
                                              bool retryable)
{
    if (task.generation != m_generation) return;
    if (retryable && task.attempts < task.request.maximumRetries) {
        qWarning().noquote() << QStringLiteral("[TERRAIN-NET] Tile retry task=%1 attempt=%2/%3 reason=%4")
                                .arg(task.request.taskId).arg(task.attempts + 1)
                                .arg(task.request.maximumRetries).arg(reason);
        QueuedTask retry = task;
        ++retry.attempts;
        const int delayMs = qMin(30000, 1000 * (1 << qMin(retry.attempts - 1, 5)));
        QTimer::singleShot(delayMs, this, [this, retry] {
            if (retry.generation != m_generation) return;
            m_pending.enqueue(retry);
            emit queueChanged(m_pending.size(), activeCount(), m_paused);
            startNext();
        });
        return;
    }
    m_taskIds.remove(task.request.taskId);
    qCritical().noquote() << QStringLiteral("[TERRAIN-NET] Tile permanently failed task=%1 reason=%2")
                              .arg(task.request.taskId, reason);
    emit taskFailed(task.request.taskId, reason);
    emit queueChanged(m_pending.size(), activeCount(), m_paused);
}

} // namespace Terrain3D
