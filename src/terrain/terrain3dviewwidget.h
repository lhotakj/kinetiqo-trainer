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
    void applyQualityPresetPolicy();
    bool sampleGroundOrRoadZ(double x, double y, float *zOut) const;
    bool cameraHitsBuilding(const QVector3D &camPos, const QVector3D &targetPos) const;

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
    double m_lastRenderMs = 0.0;
    int m_visibleChunks = 0;
    int m_totalChunks = 0;
    qint64 m_visibleTriangles = 0;
    qint64 m_totalTriangles = 0;
};

} // namespace Terrain3D
