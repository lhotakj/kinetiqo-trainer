#pragma once

#include "terrainrenderworker.h"
#include "terraincameracontroller.h"

#include <QImage>
#include <QThread>
#include <QWidget>
#include <QSettings>
#include <memory>
#include <atomic>

namespace Terrain3D {

class Terrain3DViewWidget final : public QWidget {
    Q_OBJECT
public:
    explicit Terrain3DViewWidget(QWidget *parent = nullptr);
    ~Terrain3DViewWidget() override;

    void setTerrainMesh(std::shared_ptr<const TerrainMesh> mesh);
    void setTerrainChunks(std::shared_ptr<const QVector<TerrainMeshChunk>> chunks);
    void setRenderOptions(const SoftwareRenderOptions &options);
    void setCameraPose(const TerrainCameraPose &pose);
    void clearCameraPose();
    void setDiagnosticsEnabled(bool enabled);
    bool diagnosticsEnabled() const { return m_diagnosticsEnabled; }
    bool hasTerrain() const { return static_cast<bool>(m_mesh) || static_cast<bool>(m_chunks); }

signals:
    void renderFailed(const QString &reason);
    void renderPerformanceChanged(double averageRenderTimeMs, double resolutionScale);
    void chunkVisibilityChanged(int visibleChunks, int totalChunks,
                                qint64 visibleTriangles, qint64 totalTriangles);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void requestRender();

    QThread m_renderThread;
    TerrainRenderWorker *m_worker = nullptr;
    std::shared_ptr<const TerrainMesh> m_mesh;
    std::shared_ptr<const QVector<TerrainMeshChunk>> m_chunks;
    SoftwareRenderOptions m_options;
    AdaptiveRenderQualityController m_qualityController;
    QImage m_frame;
    quint64 m_latestRequestId = 0;
    std::atomic_bool m_renderPending{false};
    bool m_diagnosticsEnabled = false;
    double m_lastRenderMs = 0.0;
    int m_visibleChunks = 0;
    int m_totalChunks = 0;
    qint64 m_visibleTriangles = 0;
    qint64 m_totalTriangles = 0;
};

} // namespace Terrain3D
