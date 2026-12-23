#include "terrainrenderworker.h"

#include <QElapsedTimer>
#include <QByteArray>
#include <QHash>

namespace Terrain3D {
namespace {
struct CachedVisibleMesh { TerrainMesh mesh; quint64 stamp = 0; };
QHash<QByteArray, CachedVisibleMesh> &visibleMeshCache() { static QHash<QByteArray, CachedVisibleMesh> cache; return cache; }
quint64 &cacheClock() { static quint64 clock = 0; return clock; }
constexpr qsizetype MaximumCachedVisibleMeshes = 4;
QByteArray visibilityKey(const QVector<TerrainMeshChunk> &chunks, const QVector<int> &indices)
{
    QByteArray key;
    for (int index : indices) { const auto &chunk = chunks.at(index); key += QByteArray::number(chunk.column) + "," + QByteArray::number(chunk.row) + ":"; }
    return key;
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
    const QImage frame = SoftwareTerrainRenderer::render(*mesh, size, options);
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
    emit chunkVisibilityReady(selection.visibleChunkIndices.size(), static_cast<int>(chunks->size()),
                              selection.visibleTriangles, selection.totalTriangles,
                              requestId);
    if (selection.visibleChunkIndices.isEmpty()) {
        emit renderFailed(QStringLiteral("No terrain chunks intersect the active camera frustum."), requestId);
        return;
    }
    const QByteArray key = visibilityKey(*chunks, selection.visibleChunkIndices);
    auto &cache = visibleMeshCache();
    auto cached = cache.find(key);
    if (cached == cache.end()) {
        TerrainMesh assembled;
        QString error;
        if (!TerrainMeshChunker::assemble(*chunks, selection.visibleChunkIndices, &assembled, &error)) {
            emit renderFailed(error.isEmpty() ? QStringLiteral("Visible terrain chunk assembly failed.") : error, requestId);
            return;
        }
        if (cache.size() >= MaximumCachedVisibleMeshes) {
            auto oldest = cache.begin();
            for (auto it = cache.begin(); it != cache.end(); ++it) if (it->stamp < oldest->stamp) oldest = it;
            cache.erase(oldest);
        }
        cached = cache.insert(key, CachedVisibleMesh{std::move(assembled), 0});
    }
    cached->stamp = ++cacheClock();
    const QImage frame = SoftwareTerrainRenderer::render(cached->mesh, size, options);
    const qint64 renderTimeMs = timer.elapsed();
    if (frame.isNull()) {
        emit renderFailed(QStringLiteral("CPU terrain renderer returned an empty chunk frame."), requestId);
        return;
    }
    emit frameReady(frame, requestId, renderTimeMs);
}

} // namespace Terrain3D
