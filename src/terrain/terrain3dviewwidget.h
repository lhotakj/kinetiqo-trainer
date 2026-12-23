#pragma once

#include "terrainrenderworker.h"
#include "terraincameracontroller.h"

#include <QImage>
#include <QThread>
#include <QWidget>
#include <memory>
#include <atomic>

namespace Terrain3D {

class Terrain3DViewWidget final : public QWidget {
    Q_OBJECT
public:
    explicit Terrain3DViewWidget(QWidget *parent = nullptr);
    ~Terrain3DViewWidget() override;

    void setTerrainMesh(std::shared_ptr<const TerrainMesh> mesh);
    void setRenderOptions(const SoftwareRenderOptions &options);
    void setCameraPose(const TerrainCameraPose &pose);
    void clearCameraPose();
    bool hasTerrain() const { return static_cast<bool>(m_mesh); }

signals:
    void renderFailed(const QString &reason);
    void renderPerformanceChanged(double averageRenderTimeMs, double resolutionScale);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void requestRender();

    QThread m_renderThread;
    TerrainRenderWorker *m_worker = nullptr;
    std::shared_ptr<const TerrainMesh> m_mesh;
    SoftwareRenderOptions m_options;
    AdaptiveRenderQualityController m_qualityController;
    QImage m_frame;
    quint64 m_latestRequestId = 0;
    std::atomic_bool m_renderPending{false};
};

} // namespace Terrain3D
