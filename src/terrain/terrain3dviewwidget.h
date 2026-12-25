#pragma once

#include "qrhiterrainviewwidget.h"
#include "terraincameracontroller.h"
#include "terrainoverlaywidget.h"
#include "terrainrenderbackend.h"
#include "terrainrenderworker.h"

#include <QImage>
#include <QSettings>
#include <QThread>
#include <QWidget>
#include <atomic>
#include <memory>

namespace Terrain3D {

// Public facade keeping 100% source compatibility with MainWindow.
// Hosts QrhiTerrainViewWidget (platform-default QRhi backend: Direct3D 11 on
// Windows, OpenGL / OpenGL ES elsewhere) by default, with automatic seamless
// fallback to the multi-threaded SoftwareTerrainRenderer CPU path and a
// transparent sibling TerrainOverlayWidget HUD.
class Terrain3DViewWidget final : public QWidget {
    Q_OBJECT
public:
    explicit Terrain3DViewWidget(QWidget *parent = nullptr);
    ~Terrain3DViewWidget() override;

    void setTerrainMesh(std::shared_ptr<const TerrainMesh> mesh);
    void setTerrainChunks(std::shared_ptr<const QVector<TerrainMeshChunk>> chunks);
    void setRouteOrigin(double latitude, double longitude);
    void setRenderOptions(const SoftwareRenderOptions &options);
    void setCameraPose(const TerrainCameraPose &pose);
    void clearCameraPose();
    void setDiagnosticsEnabled(bool enabled);
    bool diagnosticsEnabled() const { return m_diagnosticsEnabled; }
    void setQualityPreset(const QString &preset);
    QString qualityPreset() const { return m_qualityPreset; }
    void setLodEnabled(bool enabled);
    bool lodEnabled() const { return m_lodEnabled; }
    void setAtmosphereEnabled(bool enabled);
    bool atmosphereEnabled() const { return m_options.enableAtmosphere; }
    void setTexturesEnabled(bool enabled);
    bool texturesEnabled() const { return m_options.enableTextures; }
    void setTexturePackPath(const QString &path);
    QString texturePackPath() const { return m_options.texturePackPath; }
    void setAttributionText(const QString &text);
    QString attributionText() const { return m_attributionText; }
    bool hasTerrain() const { return static_cast<bool>(m_mesh) || static_cast<bool>(m_chunks); }
    bool isUsingGpu() const { return m_usingGpu; }
    TerrainRenderDiagnostics renderDiagnostics() const { return m_lastDiag; }

signals:
    void renderFailed(const QString &reason);
    void renderPerformanceChanged(double averageRenderTimeMs, double resolutionScale);
    void chunkVisibilityChanged(int visibleChunks, int totalChunks,
                                qint64 visibleTriangles, qint64 totalTriangles);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void activateCpuFallback(const QString &reason);
    void ensureCpuWorkerStarted();
    void requestRender();
    void applyQualityPresetPolicy();
    void updateOverlayGps();
    void syncChildGeometry();
    bool sampleGroundOrRoadZ(double x, double y, float *zOut) const;
    bool cameraHitsBuilding(const QVector3D &camPos, const QVector3D &targetPos) const;

    TerrainRenderConfig m_config;
    QrhiTerrainViewWidget *m_gpuWidget = nullptr;
    TerrainOverlayWidget *m_overlay = nullptr;
    bool m_usingGpu = false;
    bool m_cpuWorkerStarted = false;
    QThread m_renderThread;
    TerrainRenderWorker *m_worker = nullptr;
    std::shared_ptr<const TerrainMesh> m_mesh;
    std::shared_ptr<const QVector<TerrainMeshChunk>> m_chunks;
    quint64 m_sceneGeneration = 0;
    SoftwareRenderOptions m_options;
    AdaptiveRenderQualityController m_qualityController;
    QImage m_frame;
    quint64 m_latestRequestId = 0;
    std::atomic_bool m_renderPending{false};
    bool m_diagnosticsEnabled = false;
    bool m_lodEnabled = true;
    bool m_hasRouteOrigin = false;
    double m_originLatitude = 0.0;
    double m_originLongitude = 0.0;
    QVector3D m_lastCameraPos;
    QVector3D m_lastRawCameraPos;
    QVector3D m_lastRawTargetPos;
    QVector3D m_lastClampedTargetPos;
    mutable int m_lastGroundChunkIdx = -1;
    bool m_hasCameraPos = false;
    QString m_qualityPreset = QStringLiteral("balanced");
    QString m_attributionText;
    TerrainRenderDiagnostics m_lastDiag;
    double m_lastRenderMs = 0.0;
    int m_visibleChunks = 0;
    int m_totalChunks = 0;
    qint64 m_visibleTriangles = 0;
    qint64 m_totalTriangles = 0;
};

} // namespace Terrain3D
