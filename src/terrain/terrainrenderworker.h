#pragma once

#include "softwarerenderer.h"
#include "terrainmeshchunker.h"

#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QSize>
#include <memory>

namespace Terrain3D {

class TerrainRenderWorker final : public QObject {
    Q_OBJECT
public:
    static constexpr qsizetype DefaultVisibleMeshCacheLimitBytes = 32LL * 1024LL * 1024LL;
    static constexpr qsizetype MaximumVisibleMeshCacheLimitBytes = 128LL * 1024LL * 1024LL;

    void setTerrainLodEnabled(bool enabled);
    bool terrainLodEnabled() const { return m_lodEnabled; }
    void setTerrainLodPolicy(const TerrainLodPolicy &policy);
    TerrainLodPolicy terrainLodPolicy() const { return m_lodPolicy; }
    TerrainChunkLodMap lastLodLevels() const { return m_previousLodLevels; }
    SoftwareRenderStats lastRenderStats() const { return m_lastRenderStats; }

    void setVisibleMeshCacheLimitBytes(qsizetype limitBytes);
    qsizetype visibleMeshCacheLimitBytes() const { return m_cacheLimitBytes; }
    qsizetype visibleMeshCacheBytes() const { return m_cacheBytes; }
    qsizetype visibleMeshCacheEntryCount() const;
    quint64 visibleMeshCacheHits() const { return m_cacheHits; }
    quint64 visibleMeshCacheMisses() const { return m_cacheMisses; }
    quint64 visibleMeshCacheEvictions() const { return m_cacheEvictions; }
    void clearVisibleMeshCache();

    void renderFrame(std::shared_ptr<const TerrainMesh> mesh, const QSize &size,
                     const SoftwareRenderOptions &options, quint64 requestId);
    void renderChunkFrame(std::shared_ptr<const QVector<TerrainMeshChunk>> chunks,
                          const QSize &size, const SoftwareRenderOptions &options,
                          quint64 requestId);

signals:
    void frameReady(const QImage &frame, quint64 requestId, qint64 renderTimeMs);
    void renderFailed(const QString &reason, quint64 requestId);
    void chunkVisibilityReady(int visibleChunks, int totalChunks,
                              qint64 visibleTriangles, qint64 totalTriangles,
                              quint64 requestId);

private:
    struct CachedVisibleMesh {
        std::weak_ptr<const QVector<TerrainMeshChunk>> source;
        QByteArray selectionKey;
        TerrainMesh mesh;
        qsizetype sizeBytes = 0;
        quint64 stamp = 0;
    };

    void pruneExpiredCacheEntries();
    void evictCacheToLimit(qsizetype requiredFreeBytes);

    // Per-worker cache keeps widget instances isolated and avoids cross-thread races.
    // Entries are keyed by source chunk-collection identity plus ordered selection keys.
    QHash<quint64, QVector<CachedVisibleMesh>> m_visibleMeshCache;
    qsizetype m_cacheLimitBytes = DefaultVisibleMeshCacheLimitBytes;
    qsizetype m_cacheBytes = 0;
    quint64 m_cacheClock = 0;
    quint64 m_cacheHits = 0;
    quint64 m_cacheMisses = 0;
    quint64 m_cacheEvictions = 0;
    bool m_lodEnabled = false;
    TerrainLodPolicy m_lodPolicy;
    std::weak_ptr<const QVector<TerrainMeshChunk>> m_lastLodSource;
    TerrainChunkLodMap m_previousLodLevels;
    SoftwareRenderScratch m_renderScratch;
    SoftwareRenderStats m_lastRenderStats;
};

} // namespace Terrain3D
