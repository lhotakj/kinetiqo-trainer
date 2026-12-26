#pragma once

#include "terrainprovider.h"
#include "copernicuscogobjecttransfer.h"

#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QQueue>
#include <QSet>
#include <memory>

class QNetworkReply;

namespace Terrain3D {

struct TerrainTileDownload {
    QString taskId;
    std::shared_ptr<const ITerrainProvider> provider;
    TerrainTileKey tileKey;
    QString destinationPath;
    int maximumRetries = 3;
};

class TerrainTileDownloadManager final : public QObject {
    Q_OBJECT
public:
    explicit TerrainTileDownloadManager(QObject *parent = nullptr);

    bool enqueue(const TerrainTileDownload &task, QString *error = nullptr);
    void setMaximumConcurrentDownloads(int maximum);
    int maximumConcurrentDownloads() const { return m_maximumConcurrent; }
    int pendingCount() const { return m_pending.size(); }
    int activeCount() const { return m_active.size() + m_activeCog.size(); }
    bool isPaused() const { return m_paused; }

public slots:
    void pause();
    void resume();
    void cancelAll();

signals:
    void taskStarted(const QString &taskId, const QUrl &url);
    void taskProgress(const QString &taskId, qint64 receivedBytes, qint64 totalBytes);
    void taskCompleted(const QString &taskId, const QString &path,
                       const QString &sha256, qint64 sizeBytes);
    void taskFailed(const QString &taskId, const QString &reason);
    void queueChanged(int pending, int active, bool paused);

private:
    struct QueuedTask {
        TerrainTileDownload request;
        int attempts = 0;
        quint64 generation = 0;
    };

    void startNext();
    void finishReply(QNetworkReply *reply, const QueuedTask &task);
    void retryOrFail(const QueuedTask &task, const QString &reason, bool retryable);

    QNetworkAccessManager m_network;
    QQueue<QueuedTask> m_pending;
    QHash<QNetworkReply *, QueuedTask> m_active;
    QHash<CopernicusCogObjectTransfer *, QueuedTask> m_activeCog;
    QSet<QString> m_taskIds;
    QSet<QNetworkReply *> m_oversizedReplies;
    int m_maximumConcurrent = 3;
    bool m_paused = false;
    quint64 m_generation = 1;
};

} // namespace Terrain3D
