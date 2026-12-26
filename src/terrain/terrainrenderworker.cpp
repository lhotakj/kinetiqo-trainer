#include "terrainrenderworker.h"

#include <QElapsedTimer>
#include <algorithm>
#include <cstdint>
#include <limits>
#include <utility>

namespace Terrain3D {
namespace {

QByteArray visibilityKey(const QVector<TerrainMeshChunk> &chunks,
                         const QVector<int> &indices,
                         const QHash<int, TerrainChunkLodDecision> *lodDecisions)
{
    QByteArray key;
    key += QByteArray::number(chunks.size()) + "|";
    for (int index : indices) {
        const auto &chunk = chunks.at(index);
        key += QByteArray::number(chunk.column) + "," + QByteArray::number(chunk.row);
        if (lodDecisions) {
            const auto decision = lodDecisions->value(index);
            key += "@" + QByteArray::number(decision.lodLevel) +
                   "p" + QByteArray::number(decision.pinningBits());
        }
        key += ":";
    }
    return key;
}

quint64 bucketKey(const QByteArray &selectionKey)
{
    // Stable FNV-1a hash of the ordered chunk selection key. Full equality is
    // still verified against weak_ptr identity and exact selectionKey bytes.
    quint64 hash = 14695981039346656037ULL;
    for (unsigned char byte : selectionKey) {
        hash ^= static_cast<quint64>(byte);
        hash *= 1099511628211ULL;
    }
    return hash;
}

qsizetype meshPayloadBytes(const TerrainMesh &mesh)
{
    const qsizetype vertexBytes = mesh.vertices.size() * static_cast<qsizetype>(sizeof(QVector3D));
    const qsizetype indexBytes = mesh.indices.size() * static_cast<qsizetype>(sizeof(quint32));
    const qsizetype materialBytes = mesh.triangleMaterials.size() * static_cast<qsizetype>(sizeof(quint8));
    return vertexBytes + indexBytes + materialBytes;
}

} // namespace

void TerrainRenderWorker::setTerrainLodEnabled(bool enabled)
{
    if (m_lodEnabled == enabled) return;
    m_lodEnabled = enabled;
    m_previousLodLevels.clear();
    m_lastLodSource.reset();
}

void TerrainRenderWorker::setTerrainLodPolicy(const TerrainLodPolicy &policy)
{
    m_lodPolicy = policy;
    m_previousLodLevels.clear();
}

void TerrainRenderWorker::setVisibleMeshCacheLimitBytes(qsizetype limitBytes)
{
    m_cacheLimitBytes = qBound<qsizetype>(0, limitBytes, MaximumVisibleMeshCacheLimitBytes);
    pruneExpiredCacheEntries();
    evictCacheToLimit(0);
}

qsizetype TerrainRenderWorker::visibleMeshCacheEntryCount() const
{
    qsizetype count = 0;
    for (auto it = m_visibleMeshCache.cbegin(); it != m_visibleMeshCache.cend(); ++it)
        count += it.value().size();
    return count;
}

void TerrainRenderWorker::clearVisibleMeshCache()
{
    m_visibleMeshCache.clear();
    m_cacheBytes = 0;
}

void TerrainRenderWorker::pruneExpiredCacheEntries()
{
    for (auto bucketIt = m_visibleMeshCache.begin(); bucketIt != m_visibleMeshCache.end();) {
        auto &entries = bucketIt.value();
        for (qsizetype i = entries.size() - 1; i >= 0; --i) {
            if (entries.at(i).source.expired()) {
                m_cacheBytes = qMax<qsizetype>(0, m_cacheBytes - entries.at(i).sizeBytes);
                entries.removeAt(i);
                ++m_cacheEvictions;
            }
        }
        if (entries.isEmpty())
            bucketIt = m_visibleMeshCache.erase(bucketIt);
        else
            ++bucketIt;
    }
}

void TerrainRenderWorker::evictCacheToLimit(qsizetype requiredFreeBytes)
{
    if (requiredFreeBytes > m_cacheLimitBytes) return;
    const qsizetype targetUsedBytes = m_cacheLimitBytes - requiredFreeBytes;
    while (m_cacheBytes > targetUsedBytes && !m_visibleMeshCache.isEmpty()) {
        auto oldestBucket = m_visibleMeshCache.end();
        qsizetype oldestIndex = -1;
        quint64 oldestStamp = std::numeric_limits<quint64>::max();
        for (auto bucketIt = m_visibleMeshCache.begin(); bucketIt != m_visibleMeshCache.end(); ++bucketIt) {
            const auto &entries = bucketIt.value();
            for (qsizetype i = 0; i < entries.size(); ++i) {
                if (entries.at(i).stamp < oldestStamp) {
                    oldestStamp = entries.at(i).stamp;
                    oldestBucket = bucketIt;
                    oldestIndex = i;
                }
            }
        }
        if (oldestBucket == m_visibleMeshCache.end() || oldestIndex < 0) break;
        const qsizetype removedBytes = oldestBucket.value().at(oldestIndex).sizeBytes;
        oldestBucket.value().removeAt(oldestIndex);
        m_cacheBytes = qMax<qsizetype>(0, m_cacheBytes - removedBytes);
        ++m_cacheEvictions;
        if (oldestBucket.value().isEmpty())
            m_visibleMeshCache.erase(oldestBucket);
    }
}

void TerrainRenderWorker::renderFrame(std::shared_ptr<const TerrainMesh> mesh,
                                      const QSize &size,
                                      const SoftwareRenderOptions &options,
                                      quint64 requestId)
{
    if (!mesh) {
        emit renderFailed(QStringLiteral("No terrain scene was supplied to the renderer."), requestId);
        return;
    }
    QElapsedTimer timer;
    timer.start();
    const QImage frame = SoftwareTerrainRenderer::render(
        *mesh, size, options, &m_renderScratch, &m_lastRenderStats);
    const qint64 renderTimeMs = timer.elapsed();
    if (frame.isNull()) {
        emit renderFailed(QStringLiteral("CPU terrain renderer returned an empty frame."), requestId);
        return;
    }
    emit frameReady(frame, requestId, renderTimeMs);
}

void TerrainRenderWorker::renderChunkFrame(
    std::shared_ptr<const QVector<TerrainMeshChunk>> chunks, const QSize &size,
    const SoftwareRenderOptions &options, quint64 requestId)
{
    if (!chunks || chunks->isEmpty()) {
        emit renderFailed(QStringLiteral("No terrain chunks were supplied to the renderer."), requestId);
        return;
    }
    QElapsedTimer timer;
    timer.start();
    const TerrainChunkSelection selection =
        TerrainMeshChunker::selectVisible(*chunks, size, options);
    if (selection.visibleChunkIndices.isEmpty()) {
        emit chunkVisibilityReady(0, static_cast<int>(chunks->size()),
                                  0, selection.totalTriangles, requestId);
        emit renderFailed(QStringLiteral("No terrain chunks intersect the active camera frustum."), requestId);
        return;
    }

    QHash<int, TerrainChunkLodDecision> lodDecisions;
    const bool useLod = m_lodEnabled;
    if (useLod) {
        if (m_lastLodSource.lock() != chunks) {
            m_previousLodLevels.clear();
            m_lastLodSource = chunks;
        }
        TerrainChunkLodMap updatedLods;
        lodDecisions = TerrainLodSelector::select(
            *chunks, selection.visibleChunkIndices, size, options,
            m_previousLodLevels, m_lodPolicy, &updatedLods);
        m_previousLodLevels = std::move(updatedLods);
    }

    pruneExpiredCacheEntries();
    const QByteArray key = visibilityKey(*chunks, selection.visibleChunkIndices,
                                         useLod ? &lodDecisions : nullptr);
    const quint64 bucket = bucketKey(key);
    TerrainMesh assembled;
    const TerrainMesh *meshToRender = nullptr;
    qint64 reportedVisibleTriangles = selection.visibleTriangles;

    if (m_cacheLimitBytes > 0) {
        auto bucketIt = m_visibleMeshCache.find(bucket);
        if (bucketIt != m_visibleMeshCache.end()) {
            auto &entries = bucketIt.value();
            for (CachedVisibleMesh &entry : entries) {
                if (entry.selectionKey == key && entry.source.lock() == chunks) {
                    entry.stamp = ++m_cacheClock;
                    ++m_cacheHits;
                    meshToRender = &entry.mesh;
                    reportedVisibleTriangles = entry.mesh.triangleCount();
                    break;
                }
            }
        }
    }

    if (!meshToRender) {
        ++m_cacheMisses;
        QString error;
        bool assembledOk = false;
        if (useLod) {
            QVector<TerrainMeshChunk> lodChunks;
            lodChunks.reserve(selection.visibleChunkIndices.size());
            QVector<int> lodIndices;
            lodIndices.reserve(selection.visibleChunkIndices.size());
            assembledOk = true;
            for (int idx : selection.visibleChunkIndices) {
                const TerrainMeshChunk &sourceChunk = chunks->at(idx);
                const TerrainChunkLodDecision decision = lodDecisions.value(idx);
                if (sourceChunk.gridMetadata.isValid()) {
                    TerrainMeshChunk lodChunk;
                    lodChunk.column = sourceChunk.column;
                    lodChunk.row = sourceChunk.row;
                    lodChunk.worldOrigin = sourceChunk.worldOrigin;
                    if (!TerrainMeshChunker::buildTerrainLod(
                            sourceChunk, decision.lodLevel, decision.pinning,
                            &lodChunk.mesh, &error)) {
                        assembledOk = false;
                        break;
                    }
                    lodIndices.append(static_cast<int>(lodChunks.size()));
                    lodChunks.append(std::move(lodChunk));
                } else {
                    lodIndices.append(static_cast<int>(lodChunks.size()));
                    lodChunks.append(sourceChunk);
                }
            }
            if (assembledOk)
                assembledOk = TerrainMeshChunker::assemble(lodChunks, lodIndices, &assembled, &error);
        } else {
            assembledOk = TerrainMeshChunker::assemble(*chunks, selection.visibleChunkIndices, &assembled, &error);
        }
        if (!assembledOk) {
            emit chunkVisibilityReady(selection.visibleChunkIndices.size(), static_cast<int>(chunks->size()),
                                      0, selection.totalTriangles, requestId);
            emit renderFailed(error.isEmpty() ? QStringLiteral("Visible terrain chunk assembly failed.") : error, requestId);
            return;
        }
        reportedVisibleTriangles = assembled.triangleCount();
        const qsizetype entryBytes = meshPayloadBytes(assembled);
        if (m_cacheLimitBytes > 0 && entryBytes > 0 && entryBytes <= m_cacheLimitBytes) {
            evictCacheToLimit(entryBytes);
            CachedVisibleMesh entry;
            entry.source = chunks;
            entry.selectionKey = key;
            entry.mesh = std::move(assembled);
            entry.sizeBytes = entryBytes;
            entry.stamp = ++m_cacheClock;
            auto &entries = m_visibleMeshCache[bucket];
            entries.append(std::move(entry));
            m_cacheBytes += entryBytes;
            meshToRender = &entries.constLast().mesh;
        } else {
            meshToRender = &assembled;
        }
    }

    emit chunkVisibilityReady(selection.visibleChunkIndices.size(), static_cast<int>(chunks->size()),
                              reportedVisibleTriangles, selection.totalTriangles,
                              requestId);

    const QImage frame = SoftwareTerrainRenderer::render(
        *meshToRender, size, options, &m_renderScratch, &m_lastRenderStats);
    const qint64 renderTimeMs = timer.elapsed();
    if (frame.isNull()) {
        emit renderFailed(QStringLiteral("CPU terrain renderer returned an empty chunk frame."), requestId);
        return;
    }
    emit frameReady(frame, requestId, renderTimeMs);
}

} // namespace Terrain3D
