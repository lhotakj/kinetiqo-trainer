#include "terrainrenderworker.h"

#include <QElapsedTimer>

namespace Terrain3D {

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
    emit chunkVisibilityReady(selection.visibleChunkIndices.size(), chunks->size(),
                              selection.visibleTriangles, selection.totalTriangles,
                              requestId);
    if (selection.visibleChunkIndices.isEmpty()) {
        emit renderFailed(QStringLiteral("No terrain chunks intersect the active camera frustum."), requestId);
        return;
    }
    TerrainMesh visibleMesh;
    QString error;
    if (!TerrainMeshChunker::assemble(*chunks, selection.visibleChunkIndices,
                                      &visibleMesh, &error)) {
        emit renderFailed(error.isEmpty()
            ? QStringLiteral("Visible terrain chunk assembly failed.") : error, requestId);
        return;
    }
    const QImage frame = SoftwareTerrainRenderer::render(visibleMesh, size, options);
    const qint64 renderTimeMs = timer.elapsed();
    if (frame.isNull()) {
        emit renderFailed(QStringLiteral("CPU terrain renderer returned an empty chunk frame."), requestId);
        return;
    }
    emit frameReady(frame, requestId, renderTimeMs);
}

} // namespace Terrain3D
