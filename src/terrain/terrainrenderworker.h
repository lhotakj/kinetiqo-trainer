#pragma once

#include "softwarerenderer.h"

#include <QObject>
#include <QImage>
#include <QSize>
#include <memory>

namespace Terrain3D {

class TerrainRenderWorker final : public QObject {
    Q_OBJECT
public:
    void renderFrame(std::shared_ptr<const TerrainMesh> mesh, const QSize &size,
                     const SoftwareRenderOptions &options, quint64 requestId);

signals:
    void frameReady(const QImage &frame, quint64 requestId, qint64 renderTimeMs);
    void renderFailed(const QString &reason, quint64 requestId);
};

} // namespace Terrain3D
