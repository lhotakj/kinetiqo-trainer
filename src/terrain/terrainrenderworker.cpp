#include "terrainrenderworker.h"

namespace Terrain3D {

void TerrainRenderWorker::renderFrame(std::shared_ptr<const TerrainMesh> mesh,
                                      const QSize &size,
                                      const SoftwareRenderOptions &options,
                                      quint64 requestId)
{
    const QImage frame = mesh ? SoftwareTerrainRenderer::render(*mesh, size, options) : QImage{};
    emit frameReady(frame, requestId);
}

} // namespace Terrain3D
