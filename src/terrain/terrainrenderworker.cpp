#include "terrainrenderworker.h"

namespace Terrain3D {

void TerrainRenderWorker::renderFrame(std::shared_ptr<const TerrainMesh> mesh,
                                      const QSize &size,
                                      const SoftwareRenderOptions &options,
                                      quint64 requestId)
{
    if (!mesh) return;
    const QImage frame = SoftwareTerrainRenderer::render(*mesh, size, options);
    if (!frame.isNull()) emit frameReady(frame, requestId);
}

} // namespace Terrain3D
