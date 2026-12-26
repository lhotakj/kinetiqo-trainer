#pragma once

#include "terraincameracontroller.h"
#include "terrainmeshgpuconverter.h"
#include "terrainrenderbackend.h"

#include <QElapsedTimer>
#include <QHash>
#include <QPair>
#include <QRhiWidget>
#include <QVector>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

class QRhiBuffer;
class QRhiGraphicsPipeline;
class QRhiRenderPassDescriptor;
class QRhiResourceUpdateBatch;
class QRhiSampler;
class QRhiShaderResourceBindings;
class QRhiTexture;

namespace Terrain3D {

// Qt 6.12 QRhiWidget backend. Follows concepts/3d.md Section 1.1:
// - Uses platform-default QRhi API (D3D11 on Windows, OpenGL/GLES elsewhere).
// - Never attempts to switch QRhi backends inside the same top-level window.
// - All QRhi resources are created/updated/destroyed strictly on the owning
//   widget thread inside initialize(), render(), and releaseResources().
// - Mesh-to-vertex-buffer conversion runs asynchronously on a worker pool.
class QrhiTerrainViewWidget final : public QRhiWidget {
    Q_OBJECT
public:
    explicit QrhiTerrainViewWidget(const TerrainRenderConfig &config,
                                   QWidget *parent = nullptr);
    ~QrhiTerrainViewWidget() override;

    void setTerrainChunks(std::shared_ptr<const QVector<TerrainMeshChunk>> chunks,
                          quint64 sceneGeneration);
    void setTerrainMesh(std::shared_ptr<const TerrainMesh> mesh,
                        quint64 sceneGeneration);
    void setRenderOptions(const SoftwareRenderOptions &options);
    void setCameraPose(const QVector3D &camPos, const QVector3D &targetPos,
                       const QVector3D &upVec);
    void clearCameraPose();
    void setConfig(const TerrainRenderConfig &config);
    TerrainRenderDiagnostics diagnostics() const { return m_diag; }

signals:
    void fallbackRequested(const QString &reason);
    void diagnosticsUpdated(const TerrainRenderDiagnostics &diag);

protected:
    void initialize(QRhiCommandBuffer *cb) override;
    void render(QRhiCommandBuffer *cb) override;
    void releaseResources() override;

private:
    struct GpuChunkEntry {
        quint64 sceneGeneration = 0;
        qint64 column = 0;
        qint64 row = 0;
        QVector3D worldOrigin;
        QVector3D localMin;
        QVector3D localMax;
        qint64 sourceTriangles = 0;
        std::unique_ptr<QRhiBuffer> vertexBuffer;
        QVector<GpuMaterialBatch> batches;
        qsizetype byteSize = 0;
        quint64 lastUsedTick = 0;
    };

    bool createPipelines(QRhiRenderTarget *rt, QString *error);
    bool createTexturesAndSrbs(QRhiResourceUpdateBatch *updates, QString *error);
    bool ensureDynamicUboCapacity(int requiredDraws);
    void processPendingUploads(QRhiResourceUpdateBatch *updates);
    void evictChunkCacheIfNeeded(qsizetype incomingBytes);
    void startBackgroundConversion(
        std::shared_ptr<const QVector<TerrainMeshChunk>> chunks,
        quint64 sceneGeneration);
    void triggerFallback(const QString &reason);
    int srbIndexForBatch(quint8 materialKey) const;
    void updateGpsCameraMeta();
    void destroyGpuObjects();

    TerrainRenderConfig m_config;
    SoftwareRenderOptions m_options;
    bool m_hasCamera = false;
    QVector3D m_cameraPos;
    QVector3D m_cameraTarget;
    QVector3D m_cameraUp = QVector3D(0.0F, 0.0F, 1.0F);
    double m_avgFrameMs = 0.0;
    int m_consecutiveFrameErrors = 0;
    bool m_fallbackEmitted = false;
    bool m_firstFrameSucceeded = false;

    quint64 m_sceneGeneration = 0;
    std::shared_ptr<const QVector<TerrainMeshChunk>> m_sourceChunks;
    std::vector<GpuChunkPayload> m_pendingUploads;
    std::shared_ptr<std::atomic_bool> m_conversionCanceled =
        std::make_shared<std::atomic_bool>(false);
    std::shared_ptr<std::atomic<quint64>> m_activeSceneGeneration =
        std::make_shared<std::atomic<quint64>>(0);
    std::shared_ptr<std::mutex> m_lifetimeMutex =
        std::make_shared<std::mutex>();
    std::map<QPair<qint64, qint64>, GpuChunkEntry> m_gpuChunks;
    qint64 m_gpuBufferBytes = 0;
    qint64 m_gpuTextureBytes = 0;
    quint64 m_lruClock = 0;
    quint64 m_cacheHits = 0;
    quint64 m_cacheMisses = 0;
    quint64 m_cacheEvictions = 0;

    QRhi *m_rhi = nullptr;
    QRhiRenderPassDescriptor *m_pipelineRp = nullptr;
    int m_pipelineSamples = 0;
    bool m_texturesReady = false;
    bool m_pipelinesReady = false;
    QString m_loadedTexturePackPath;

    std::unique_ptr<QRhiSampler> m_sampler;
    std::unique_ptr<QRhiTexture> m_whiteTexture;
    std::unique_ptr<QRhiTexture> m_flatNormalTexture;
    std::map<QString, std::unique_ptr<QRhiTexture>> m_texturesByName;
    std::map<QString, std::unique_ptr<QRhiTexture>> m_normalTexturesByName;
    std::vector<std::unique_ptr<QRhiShaderResourceBindings>> m_materialSrbs;
    QHash<QString, int> m_srbIndexByTexName;
    int m_whiteSrbIndex = 0;

    std::unique_ptr<QRhiBuffer> m_skyUbo;
    std::unique_ptr<QRhiShaderResourceBindings> m_skySrb;
    std::unique_ptr<QRhiGraphicsPipeline> m_skyPipeline;

    std::unique_ptr<QRhiBuffer> m_frameUbo;
    int m_uboStrideBytes = 256;
    int m_frameUboCapacityDraws = 0;
    std::unique_ptr<QRhiGraphicsPipeline> m_terrainPipeline;
    QByteArray m_frameUboStaging;

    TerrainRenderDiagnostics m_diag;
};

} // namespace Terrain3D
