#include "terrainrenderworker.h"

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
    const QImage frame = SoftwareTerrainRenderer::render(*mesh, size, options);
    if (frame.isNull()) {
        emit renderFailed(QStringLiteral("CPU terrain renderer returned an empty frame."), requestId);
        return;
    }
    emit frameReady(frame, requestId);
}

} // namespace Terrain3D
