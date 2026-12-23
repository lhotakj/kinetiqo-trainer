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

} // namespace Terrain3D
