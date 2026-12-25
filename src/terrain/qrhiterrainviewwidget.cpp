#include "qrhiterrainviewwidget.h"

#include <QColor>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMatrix4x4>
#include <QMetaObject>
#include <QPointer>
#include <QRunnable>
#include <QSettings>
#include <QThreadPool>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <rhi/qrhi.h>
#include <rhi/qshader.h>

namespace Terrain3D {
namespace {

struct SkyUboData {
    float zenith[4];
    float horizon[4];
    float sunDirAndGlow[4];
    float camForward[4];
    float camRight[4];
    float camUp[4];
};
static_assert(sizeof(SkyUboData) == 96);

struct FrameUboData {
    float mvp[16];
    float lightDirAndBias[4];
    float tintAndTexFlag[4];
    float fogColorAndStart[4];
    float fogParams[4];
    float chunkOffsetAndMeta[4];
    float pbrParams[4];
};
static_assert(sizeof(FrameUboData) == 160);

QShader loadShader(const QString &resourcePath)
{
    QFile f(resourcePath);
    if (!f.open(QIODevice::ReadOnly)) {
        qWarning().noquote() << QStringLiteral("[TERRAIN-GPU] Shader resource missing: %1").arg(resourcePath);
        return {};
    }
    const QShader shader = QShader::fromSerialized(f.readAll());
    if (!shader.isValid()) {
        qWarning().noquote() << QStringLiteral("[TERRAIN-GPU] Shader resource failed QShader::fromSerialized: %1").arg(resourcePath);
    }
    return shader;
}

QString deviceTypeString(QRhiDriverInfo::DeviceType type)
{
    switch (type) {
    case QRhiDriverInfo::DiscreteDevice: return QStringLiteral("discrete");
    case QRhiDriverInfo::IntegratedDevice: return QStringLiteral("integrated");
    case QRhiDriverInfo::VirtualDevice: return QStringLiteral("virtual");
    case QRhiDriverInfo::CpuDevice: return QStringLiteral("cpu");
    default: return QStringLiteral("unknown");
    }
}

bool chunkInFrustum(const QVector3D &chunkMin, const QVector3D &chunkMax,
                    const QVector3D &camPos, const QVector3D &forward,
                    const QVector3D &right, const QVector3D &up,
                    double tanX, double tanY, double farDepth)
{
    // Conservative 8-corner frustum test matching TerrainMeshChunker semantics.
    const float xs[2] = {chunkMin.x(), chunkMax.x()};
    const float ys[2] = {chunkMin.y(), chunkMax.y()};
    const float zs[2] = {chunkMin.z(), chunkMax.z()};
    int outNear = 0, outFar = 0, outLeft = 0, outRight = 0, outBottom = 0, outTop = 0;
    for (int ix = 0; ix < 2; ++ix) {
        for (int iy = 0; iy < 2; ++iy) {
            for (int iz = 0; iz < 2; ++iz) {
                const QVector3D rel(xs[ix] - camPos.x(), ys[iy] - camPos.y(), zs[iz] - camPos.z());
                const double d = QVector3D::dotProduct(rel, forward);
                const double x = QVector3D::dotProduct(rel, right);
                const double y = QVector3D::dotProduct(rel, up);
                if (d < 0.1) ++outNear;
                if (d > farDepth) ++outFar;
                if (x < -d * tanX) ++outLeft;
                if (x > d * tanX) ++outRight;
                if (y < -d * tanY) ++outBottom;
                if (y > d * tanY) ++outTop;
            }
        }
    }
    return !(outNear == 8 || outFar == 8 || outLeft == 8 ||
             outRight == 8 || outBottom == 8 || outTop == 8);
}

QImage loadTextureImage(const QString &overrideDir, const QString &filename)
{
    if (!overrideDir.isEmpty()) {
        const QString customPath = QDir(overrideDir).filePath(filename);
        if (QFileInfo::exists(customPath)) {
            QImage custom(customPath);
            if (!custom.isNull()) return custom;
        }
    }
    return QImage(QStringLiteral(":/textures/") + filename);
}

QStringList allBundledTextureNames()
{
    return {
        QStringLiteral("asphalt_road.png"),
        QStringLiteral("gravel_road.png"),
        QStringLiteral("dirt_trail.png"),
        QStringLiteral("grass_meadow.png"),
        QStringLiteral("field_crop.png"),
        QStringLiteral("forest_floor.png"),
        QStringLiteral("rock_cliff.png"),
        QStringLiteral("building_facade.png"),
        QStringLiteral("building_roof.png"),
        QStringLiteral("building_roof_slate.png"),
        QStringLiteral("water_surface.png"),
        QStringLiteral("tree_bark.png"),
        QStringLiteral("foliage_conifer.png"),
        QStringLiteral("foliage_broadleaf.png")
    };
}

QStringList allBundledNormalNames()
{
    return {
        QStringLiteral("asphalt_road_normal.png"),
        QStringLiteral("gravel_road_normal.png"),
        QStringLiteral("dirt_trail_normal.png"),
        QStringLiteral("grass_meadow_normal.png"),
        QStringLiteral("field_crop_normal.png"),
        QStringLiteral("forest_floor_normal.png"),
        QStringLiteral("rock_cliff_normal.png"),
        QStringLiteral("building_roof_normal.png"),
        QStringLiteral("building_roof_slate_normal.png"),
        QStringLiteral("tree_bark_normal.png")
    };
}

QString normalNameForAlbedo(const QString &albedoName)
{
    if (albedoName == QLatin1String("asphalt_road.png")) return QStringLiteral("asphalt_road_normal.png");
    if (albedoName == QLatin1String("gravel_road.png")) return QStringLiteral("gravel_road_normal.png");
    if (albedoName == QLatin1String("dirt_trail.png")) return QStringLiteral("dirt_trail_normal.png");
    if (albedoName == QLatin1String("grass_meadow.png")) return QStringLiteral("grass_meadow_normal.png");
    if (albedoName == QLatin1String("field_crop.png")) return QStringLiteral("field_crop_normal.png");
    if (albedoName == QLatin1String("forest_floor.png")) return QStringLiteral("forest_floor_normal.png");
    if (albedoName == QLatin1String("rock_cliff.png")) return QStringLiteral("rock_cliff_normal.png");
    if (albedoName == QLatin1String("building_roof.png")) return QStringLiteral("building_roof_normal.png");
    if (albedoName == QLatin1String("building_roof_slate.png")) return QStringLiteral("building_roof_slate_normal.png");
    if (albedoName == QLatin1String("tree_bark.png")) return QStringLiteral("tree_bark_normal.png");
    return {};
}

} // namespace

QrhiTerrainViewWidget::QrhiTerrainViewWidget(const TerrainRenderConfig &config,
                                             QWidget *parent)
    : QRhiWidget(parent),
      m_config(config)
{
    setMinimumSize(160, 120);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    // Strict concepts/3d.md Section 1.1 policy: select platform-default QRhi API
    // ONCE in constructor before entering any widget hierarchy.
#if defined(Q_OS_WIN)
    setApi(QRhiWidget::Api::Direct3D11);
#else
    setApi(QRhiWidget::Api::OpenGL);
#endif
    setColorBufferFormat(QRhiWidget::TextureFormat::RGBA8);
    setSampleCount(qBound(1, m_config.msaaSamples, 8));
    setAutoRenderTarget(true);
}

QrhiTerrainViewWidget::~QrhiTerrainViewWidget()
{
    {
        std::lock_guard<std::mutex> lock(*m_lifetimeMutex);
        m_conversionCanceled->store(true);
    }
    destroyGpuObjects();
}

void QrhiTerrainViewWidget::setTerrainChunks(
    std::shared_ptr<const QVector<TerrainMeshChunk>> chunks,
    quint64 sceneGeneration)
{
    m_sourceChunks = std::move(chunks);
    m_sceneGeneration = sceneGeneration;
    m_activeSceneGeneration->store(sceneGeneration);
    m_pendingUploads.clear();
    m_gpuChunks.clear();
    m_gpuBufferBytes = 0;
    m_cacheHits = 0;
    m_cacheMisses = 0;
    m_cacheEvictions = 0;
    if (m_sourceChunks && !m_sourceChunks->isEmpty()) {
        startBackgroundConversion(m_sourceChunks, sceneGeneration);
    }
    update();
}

void QrhiTerrainViewWidget::setTerrainMesh(std::shared_ptr<const TerrainMesh> mesh,
                                           quint64 sceneGeneration)
{
    if (!mesh || !mesh->isValid()) {
        setTerrainChunks({}, sceneGeneration);
        return;
    }
    TerrainMeshChunk single;
    single.column = 0;
    single.row = 0;
    single.worldOrigin = QVector3D();
    single.mesh = *mesh;
    auto list = std::make_shared<QVector<TerrainMeshChunk>>();
    list->append(std::move(single));
    setTerrainChunks(std::move(list), sceneGeneration);
}

void QrhiTerrainViewWidget::setRenderOptions(const SoftwareRenderOptions &options)
{
    const bool packChanged = (m_options.texturePackPath != options.texturePackPath);
    m_options = options;
    if (packChanged) {
        m_texturesReady = false;
    }
    update();
}

void QrhiTerrainViewWidget::setCameraPose(const QVector3D &camPos,
                                          const QVector3D &targetPos,
                                          const QVector3D &upVec)
{
    m_cameraPos = camPos;
    m_cameraTarget = targetPos;
    m_cameraUp = upVec.lengthSquared() > 1e-6F ? upVec.normalized() : QVector3D(0.0F, 0.0F, 1.0F);
    m_hasCamera = true;
    update();
}

void QrhiTerrainViewWidget::clearCameraPose()
{
    m_hasCamera = false;
    update();
}

void QrhiTerrainViewWidget::setConfig(const TerrainRenderConfig &config)
{
    const bool texCapChanged = (m_config.maxTextureSize != config.maxTextureSize) ||
                               (m_config.enableNormalMaps != config.enableNormalMaps) ||
                               (m_config.maxNormalTextureSize != config.maxNormalTextureSize);
    m_config = config;
    if (texCapChanged) m_texturesReady = false;
    update();
}

void QrhiTerrainViewWidget::startBackgroundConversion(
    std::shared_ptr<const QVector<TerrainMeshChunk>> chunks,
    quint64 sceneGeneration)
{
    QPointer<QrhiTerrainViewWidget> guard(this);
    auto canceled = m_conversionCanceled;
    auto activeGen = m_activeSceneGeneration;
    auto lifetimeMutex = m_lifetimeMutex;
    activeGen->store(sceneGeneration);
    // Run CPU vertex/normal/UV conversion off the GUI thread using only
    // thread-safe shared atomics; serialize the queued handoff against dtor.
    QThreadPool::globalInstance()->start(QRunnable::create(
        [guard, canceled = std::move(canceled), activeGen = std::move(activeGen),
         lifetimeMutex = std::move(lifetimeMutex),
         chunks = std::move(chunks), sceneGeneration]() mutable {
            auto stale = [&]() {
                return canceled->load() || activeGen->load() != sceneGeneration;
            };
            if (stale()) return;
            std::vector<GpuChunkPayload> payloads;
            payloads.reserve(static_cast<size_t>(chunks->size()));
            for (const TerrainMeshChunk &chunk : *chunks) {
                if (stale()) return;
                GpuChunkPayload p = TerrainMeshGpuConverter::convert(chunk);
                if (p.isValid()) payloads.push_back(std::move(p));
            }
            std::lock_guard<std::mutex> lock(*lifetimeMutex);
            if (stale()) return;
            QMetaObject::invokeMethod(guard.data(),
                [guard, payloads = std::move(payloads), sceneGeneration]() mutable {
                    if (!guard || guard->m_sceneGeneration != sceneGeneration) return;
                    guard->m_pendingUploads.insert(
                        guard->m_pendingUploads.end(),
                        std::make_move_iterator(payloads.begin()),
                        std::make_move_iterator(payloads.end()));
                    guard->update();
                }, Qt::QueuedConnection);
        }));
}

void QrhiTerrainViewWidget::triggerFallback(const QString &reason)
{
    if (m_fallbackEmitted) return;
    m_fallbackEmitted = true;
    m_diag.usingGpu = false;
    m_diag.fallbackReason = reason;
    qWarning().noquote() << QStringLiteral("[TERRAIN-GPU] Fallback to CPU requested: %1").arg(reason);
    QSettings settings;
    settings.remove(QStringLiteral("terrain3d/initPendingBackend"));
    emit fallbackRequested(reason);
}

void QrhiTerrainViewWidget::destroyGpuObjects()
{
    m_skyPipeline.reset();
    m_skySrb.reset();
    m_skyUbo.reset();
    m_terrainPipeline.reset();
    m_frameUbo.reset();
    m_materialSrbs.clear();
    m_srbIndexByTexName.clear();
    m_texturesByName.clear();
    m_normalTexturesByName.clear();
    m_whiteTexture.reset();
    m_flatNormalTexture.reset();
    m_sampler.reset();
    m_gpuChunks.clear();
    m_gpuBufferBytes = 0;
    m_gpuTextureBytes = 0;
    m_frameUboCapacityDraws = 0;
    m_texturesReady = false;
    m_pipelinesReady = false;
    m_pipelineRp = nullptr;
    m_pipelineSamples = 0;
    m_rhi = nullptr;
}

void QrhiTerrainViewWidget::releaseResources()
{
    // Re-queue currently loaded CPU chunks so Android pause/resume or surface
    // recreation transparently re-uploads without losing scene state.
    if (m_sourceChunks && !m_sourceChunks->isEmpty() && !m_fallbackEmitted) {
        m_pendingUploads.clear();
        startBackgroundConversion(m_sourceChunks, m_sceneGeneration);
    }
    destroyGpuObjects();
}

void QrhiTerrainViewWidget::initialize(QRhiCommandBuffer *cb)
{
    if (m_fallbackEmitted || !cb) return;

    QRhi *curRhi = rhi();
    if (!curRhi) {
        triggerFallback(QStringLiteral("QRhi returned null on initialization."));
        return;
    }
    const bool rhiChanged = (m_rhi != curRhi);
    if (rhiChanged) {
        destroyGpuObjects();
        m_rhi = curRhi;
        const QRhiDriverInfo info = m_rhi->driverInfo();
        m_diag.usingGpu = true;
        m_diag.backendName = QString::fromLatin1(m_rhi->backendName());
        m_diag.deviceName = QString::fromUtf8(info.deviceName);
        m_diag.vendorId = info.vendorId;
        m_diag.deviceType = deviceTypeString(info.deviceType);
        qInfo().noquote() << QStringLiteral("[TERRAIN-GPU] Initialized backend=%1 device=%2 vendor=0x%3 type=%4")
                                 .arg(m_diag.backendName, m_diag.deviceName)
                                 .arg(m_diag.vendorId, 0, 16)
                                 .arg(m_diag.deviceType);
        // Reject software-emulated GPU devices so we fall back cleanly to our
        // optimized multi-threaded CPU renderer.
        if (info.deviceType == QRhiDriverInfo::CpuDevice) {
            triggerFallback(QStringLiteral("QRhi selected a software CPU device (%1).").arg(m_diag.deviceName));
            return;
        }
        // Crash guard: cleared immediately after the first frame completes.
        QSettings settings;
        settings.setValue(QStringLiteral("terrain3d/initPendingBackend"), m_diag.backendName);
        settings.sync();

        const int align = qMax(16, m_rhi->ubufAlignment());
        m_uboStrideBytes = ((static_cast<int>(sizeof(FrameUboData)) + align - 1) / align) * align;
    }

    QRhiRenderTarget *rt = renderTarget();
    if (!rt) {
        triggerFallback(QStringLiteral("QRhiWidget render target is null."));
        return;
    }

    if (!m_texturesReady || m_loadedTexturePackPath != m_options.texturePackPath) {
        QRhiResourceUpdateBatch *updates = m_rhi->nextResourceUpdateBatch();
        QString err;
        if (!createTexturesAndSrbs(updates, &err)) {
            triggerFallback(err);
            return;
        }
        cb->resourceUpdate(updates);
        m_loadedTexturePackPath = m_options.texturePackPath;
        m_texturesReady = true;
    }

    if (!m_pipelinesReady || m_pipelineRp != rt->renderPassDescriptor() ||
        m_pipelineSamples != rt->sampleCount()) {
        QString err;
        if (!createPipelines(rt, &err)) {
            triggerFallback(err);
            return;
        }
        m_pipelineRp = rt->renderPassDescriptor();
        m_pipelineSamples = rt->sampleCount();
        m_pipelinesReady = true;
    }
}

bool QrhiTerrainViewWidget::createTexturesAndSrbs(QRhiResourceUpdateBatch *updates,
                                                  QString *error)
{
    m_texturesByName.clear();
    m_normalTexturesByName.clear();
    m_materialSrbs.clear();
    m_srbIndexByTexName.clear();
    m_gpuTextureBytes = 0;

    if (!m_sampler) {
        m_sampler.reset(m_rhi->newSampler(
            QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::Linear,
            QRhiSampler::Repeat, QRhiSampler::Repeat));
        if (!m_sampler || !m_sampler->create()) {
            if (error) *error = QStringLiteral("Failed to create QRhiSampler.");
            return false;
        }
    }

    if (!m_skyUbo) {
        m_skyUbo.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                        sizeof(SkyUboData)));
        if (!m_skyUbo || !m_skyUbo->create()) {
            if (error) *error = QStringLiteral("Failed to create sky uniform buffer.");
            return false;
        }
    }

    if (!ensureDynamicUboCapacity(qMax(1024, m_frameUboCapacityDraws))) {
        if (error) *error = QStringLiteral("Failed to create terrain dynamic uniform buffer.");
        return false;
    }

    // 1x1 white fallback texture keeps untextured/missing materials on one pipeline.
    if (!m_whiteTexture) {
        m_whiteTexture.reset(m_rhi->newTexture(QRhiTexture::RGBA8, QSize(1, 1), 1));
        if (!m_whiteTexture || !m_whiteTexture->create()) {
            if (error) *error = QStringLiteral("Failed to create fallback white texture.");
            return false;
        }
        QImage white(1, 1, QImage::Format_RGBA8888);
        white.fill(Qt::white);
        updates->uploadTexture(m_whiteTexture.get(), white);
        m_gpuTextureBytes += 4;
    }

    // 1x1 flat OpenGL tangent-space normal (0,0,1) -> (128,128,255,255).
    if (!m_flatNormalTexture) {
        m_flatNormalTexture.reset(m_rhi->newTexture(QRhiTexture::RGBA8, QSize(1, 1), 1));
        if (!m_flatNormalTexture || !m_flatNormalTexture->create()) {
            if (error) *error = QStringLiteral("Failed to create fallback flat normal texture.");
            return false;
        }
        QImage flat(1, 1, QImage::Format_RGBA8888);
        flat.fill(QColor(128, 128, 255, 255));
        updates->uploadTexture(m_flatNormalTexture.get(), flat);
        m_gpuTextureBytes += 4;
    }

    const QStringList names = allBundledTextureNames();
    for (const QString &name : names) {
        const QImage raw = loadTextureImage(m_options.texturePackPath, name);
        const QImage rgba = TerrainMeshGpuConverter::toRgba8Texture(raw, m_config.maxTextureSize);
        if (rgba.isNull()) continue;

        const bool useMips = rgba.width() >= 2 && rgba.height() >= 2;
        QRhiTexture::Flags flags = useMips
            ? (QRhiTexture::MipMapped | QRhiTexture::UsedWithGenerateMips)
            : QRhiTexture::Flags{};
        std::unique_ptr<QRhiTexture> tex(m_rhi->newTexture(QRhiTexture::RGBA8, rgba.size(), 1, flags));
        if (!tex || !tex->create()) {
            // Fallback without mipmaps if a constrained GLES driver rejects generateMips.
            tex.reset(m_rhi->newTexture(QRhiTexture::RGBA8, rgba.size(), 1));
            if (!tex || !tex->create()) continue;
            updates->uploadTexture(tex.get(), rgba);
            m_gpuTextureBytes += static_cast<qint64>(rgba.width()) * rgba.height() * 4;
        } else {
            updates->uploadTexture(tex.get(), rgba);
            if (useMips) updates->generateMips(tex.get());
            m_gpuTextureBytes += static_cast<qint64>(rgba.width()) * rgba.height() * 4 * (useMips ? 4 / 3 : 1);
        }
        m_texturesByName.insert_or_assign(name, std::move(tex));
    }

    if (m_config.enableNormalMaps) {
        const QStringList normalNames = allBundledNormalNames();
        for (const QString &name : normalNames) {
            const QImage raw = loadTextureImage(m_options.texturePackPath, name);
            const QImage rgba = TerrainMeshGpuConverter::toRgba8Texture(raw, m_config.maxNormalTextureSize);
            if (rgba.isNull()) continue;
            const bool useMips = rgba.width() >= 2 && rgba.height() >= 2;
            QRhiTexture::Flags flags = useMips
                ? (QRhiTexture::MipMapped | QRhiTexture::UsedWithGenerateMips)
                : QRhiTexture::Flags{};
            std::unique_ptr<QRhiTexture> tex(m_rhi->newTexture(QRhiTexture::RGBA8, rgba.size(), 1, flags));
            if (!tex || !tex->create()) {
                tex.reset(m_rhi->newTexture(QRhiTexture::RGBA8, rgba.size(), 1));
                if (!tex || !tex->create()) continue;
                updates->uploadTexture(tex.get(), rgba);
                m_gpuTextureBytes += static_cast<qint64>(rgba.width()) * rgba.height() * 4;
            } else {
                updates->uploadTexture(tex.get(), rgba);
                if (useMips) updates->generateMips(tex.get());
                m_gpuTextureBytes += static_cast<qint64>(rgba.width()) * rgba.height() * 4 * (useMips ? 4 / 3 : 1);
            }
            m_normalTexturesByName.insert_or_assign(name, std::move(tex));
        }
    }

    auto normalTexForAlbedo = [&](const QString &albedoName) -> QRhiTexture * {
        if (!m_config.enableNormalMaps) return m_flatNormalTexture.get();
        const QString nName = normalNameForAlbedo(albedoName);
        if (nName.isEmpty()) return m_flatNormalTexture.get();
        auto it = m_normalTexturesByName.find(nName);
        return (it != m_normalTexturesByName.end()) ? it->second.get() : m_flatNormalTexture.get();
    };

    auto makeTexSrb = [&](QRhiTexture *tex, QRhiTexture *normTex) -> std::unique_ptr<QRhiShaderResourceBindings> {
        std::unique_ptr<QRhiShaderResourceBindings> srb(m_rhi->newShaderResourceBindings());
        srb->setBindings({
            QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(
                0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage,
                m_frameUbo.get(), sizeof(FrameUboData)),
            QRhiShaderResourceBinding::sampledTexture(
                1, QRhiShaderResourceBinding::FragmentStage, tex, m_sampler.get()),
            QRhiShaderResourceBinding::sampledTexture(
                2, QRhiShaderResourceBinding::FragmentStage, normTex, m_sampler.get())
        });
        if (!srb->create()) return nullptr;
        return srb;
    };

    m_whiteSrbIndex = 0;
    auto whiteSrb = makeTexSrb(m_whiteTexture.get(), m_flatNormalTexture.get());
    if (!whiteSrb) {
        if (error) *error = QStringLiteral("Failed to create fallback material SRB.");
        return false;
    }
    m_materialSrbs.push_back(std::move(whiteSrb));

    for (auto it = m_texturesByName.cbegin(); it != m_texturesByName.cend(); ++it) {
        auto srb = makeTexSrb(it->second.get(), normalTexForAlbedo(it->first));
        if (!srb) continue;
        m_srbIndexByTexName.insert(it->first, static_cast<int>(m_materialSrbs.size()));
        m_materialSrbs.push_back(std::move(srb));
    }

    m_skySrb.reset(m_rhi->newShaderResourceBindings());
    m_skySrb->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(
            0, QRhiShaderResourceBinding::FragmentStage, m_skyUbo.get())
    });
    if (!m_skySrb->create()) {
        if (error) *error = QStringLiteral("Failed to create sky SRB.");
        return false;
    }
    return true;
}

bool QrhiTerrainViewWidget::ensureDynamicUboCapacity(int requiredDraws)
{
    if (!m_rhi) return false;
    const int capped = qBound(256, requiredDraws, 16384);
    if (m_frameUbo && m_frameUboCapacityDraws >= capped) return true;
    int newCap = qMax(1024, m_frameUboCapacityDraws);
    while (newCap < capped) newCap *= 2;
    newCap = qMin(newCap, 16384);

    std::unique_ptr<QRhiBuffer> newUbo(m_rhi->newBuffer(
        QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
        static_cast<quint32>(newCap) * static_cast<quint32>(m_uboStrideBytes)));
    if (!newUbo || !newUbo->create()) return false;
    m_frameUbo = std::move(newUbo);
    m_frameUboCapacityDraws = newCap;

    // Rebuild SRBs referencing the new UBO buffer.
    if (!m_materialSrbs.empty() && m_whiteTexture && m_flatNormalTexture && m_sampler) {
        auto rebuild = [&](int idx, QRhiTexture *tex, QRhiTexture *normTex) {
            auto srb = std::unique_ptr<QRhiShaderResourceBindings>(m_rhi->newShaderResourceBindings());
            srb->setBindings({
                QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(
                    0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage,
                    m_frameUbo.get(), sizeof(FrameUboData)),
                QRhiShaderResourceBinding::sampledTexture(
                    1, QRhiShaderResourceBinding::FragmentStage, tex, m_sampler.get()),
                QRhiShaderResourceBinding::sampledTexture(
                    2, QRhiShaderResourceBinding::FragmentStage, normTex, m_sampler.get())
            });
            if (srb->create()) m_materialSrbs[static_cast<size_t>(idx)] = std::move(srb);
        };
        rebuild(m_whiteSrbIndex, m_whiteTexture.get(), m_flatNormalTexture.get());
        for (auto it = m_srbIndexByTexName.cbegin(); it != m_srbIndexByTexName.cend(); ++it) {
            auto texIt = m_texturesByName.find(it.key());
            if (texIt == m_texturesByName.end()) continue;
            QRhiTexture *normTex = m_flatNormalTexture.get();
            if (m_config.enableNormalMaps) {
                const QString nName = normalNameForAlbedo(it.key());
                auto nIt = m_normalTexturesByName.find(nName);
                if (nIt != m_normalTexturesByName.end()) normTex = nIt->second.get();
            }
            rebuild(it.value(), texIt->second.get(), normTex);
        }
    }
    return true;
}

bool QrhiTerrainViewWidget::createPipelines(QRhiRenderTarget *rt, QString *error)
{
    const QShader skyVert = loadShader(QStringLiteral(":/shaders/sky_dome.vert.qsb"));
    const QShader skyFrag = loadShader(QStringLiteral(":/shaders/sky_dome.frag.qsb"));
    const QShader terVert = loadShader(QStringLiteral(":/shaders/terrain_basic.vert.qsb"));
    const QShader terFrag = loadShader(QStringLiteral(":/shaders/terrain_basic.frag.qsb"));
    if (!skyVert.isValid() || !skyFrag.isValid() || !terVert.isValid() || !terFrag.isValid()) {
        if (error) *error = QStringLiteral("Embedded .qsb terrain shaders are missing or invalid.");
        return false;
    }

    m_skyPipeline.reset(m_rhi->newGraphicsPipeline());
    m_skyPipeline->setShaderStages({
        {QRhiShaderStage::Vertex, skyVert},
        {QRhiShaderStage::Fragment, skyFrag}
    });
    m_skyPipeline->setDepthTest(false);
    m_skyPipeline->setDepthWrite(false);
    m_skyPipeline->setCullMode(QRhiGraphicsPipeline::None);
    m_skyPipeline->setSampleCount(rt->sampleCount());
    m_skyPipeline->setShaderResourceBindings(m_skySrb.get());
    m_skyPipeline->setRenderPassDescriptor(rt->renderPassDescriptor());
    if (!m_skyPipeline->create()) {
        if (error) *error = QStringLiteral("Failed to create sky graphics pipeline.");
        return false;
    }

    QRhiVertexInputLayout inputLayout;
    inputLayout.setBindings({{sizeof(GpuVertex)}});
    inputLayout.setAttributes({
        {0, 0, QRhiVertexInputAttribute::Float3, offsetof(GpuVertex, px)},
        {0, 1, QRhiVertexInputAttribute::Float3, offsetof(GpuVertex, nx)},
        {0, 2, QRhiVertexInputAttribute::Float2, offsetof(GpuVertex, u)}
    });

    m_terrainPipeline.reset(m_rhi->newGraphicsPipeline());
    m_terrainPipeline->setShaderStages({
        {QRhiShaderStage::Vertex, terVert},
        {QRhiShaderStage::Fragment, terFrag}
    });
    m_terrainPipeline->setVertexInputLayout(inputLayout);
    m_terrainPipeline->setDepthTest(true);
    m_terrainPipeline->setDepthWrite(true);
    m_terrainPipeline->setDepthOp(QRhiGraphicsPipeline::LessOrEqual);
    // Terrain/OSM meshes contain mixed winding from ear-clipping & road skirts.
    m_terrainPipeline->setCullMode(QRhiGraphicsPipeline::None);
    m_terrainPipeline->setSampleCount(rt->sampleCount());
    m_terrainPipeline->setShaderResourceBindings(m_materialSrbs.front().get());
    m_terrainPipeline->setRenderPassDescriptor(rt->renderPassDescriptor());
    if (!m_terrainPipeline->create()) {
        if (error) *error = QStringLiteral("Failed to create terrain graphics pipeline.");
        return false;
    }

    return true;
}

void QrhiTerrainViewWidget::evictChunkCacheIfNeeded(qsizetype incomingBytes)
{
    const qint64 limit = qMax<qint64>(16LL * 1024LL * 1024LL, m_config.gpuCacheBudgetBytes);
    while (!m_gpuChunks.empty() && m_gpuBufferBytes + incomingBytes > limit) {
        auto oldestIt = m_gpuChunks.end();
        quint64 oldestTick = std::numeric_limits<quint64>::max();
        for (auto it = m_gpuChunks.begin(); it != m_gpuChunks.end(); ++it) {
            if (it->second.lastUsedTick < oldestTick) {
                oldestTick = it->second.lastUsedTick;
                oldestIt = it;
            }
        }
        if (oldestIt == m_gpuChunks.end()) break;
        m_gpuBufferBytes = qMax<qint64>(0, m_gpuBufferBytes - oldestIt->second.byteSize);
        m_gpuChunks.erase(oldestIt);
        ++m_cacheEvictions;
    }
}

void QrhiTerrainViewWidget::processPendingUploads(QRhiResourceUpdateBatch *updates)
{
    if (m_pendingUploads.empty() || !m_rhi) return;
    // Bounded per-frame upload budget keeps frame pacing smooth on mobile/TV.
    constexpr qsizetype MaxUploadBytesPerFrame = 24LL * 1024LL * 1024LL;
    qsizetype uploaded = 0;
    size_t consumed = 0;
    while (consumed < m_pendingUploads.size()) {
        const GpuChunkPayload &payload = m_pendingUploads[consumed];
        if (uploaded > 0 && uploaded + payload.byteSize() > MaxUploadBytesPerFrame) break;
        evictChunkCacheIfNeeded(payload.byteSize());
        const QPair<qint64, qint64> key(payload.column, payload.row);
        auto vb = std::unique_ptr<QRhiBuffer>(m_rhi->newBuffer(
            QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer,
            static_cast<quint32>(payload.byteSize())));
        if (vb && vb->create()) {
            updates->uploadStaticBuffer(vb.get(), payload.interleavedVertices.constData());
            GpuChunkEntry entry;
            entry.sceneGeneration = m_sceneGeneration;
            entry.column = payload.column;
            entry.row = payload.row;
            entry.worldOrigin = payload.worldOrigin;
            entry.localMin = payload.localMin;
            entry.localMax = payload.localMax;
            entry.sourceTriangles = payload.sourceTriangles;
            entry.vertexBuffer = std::move(vb);
            entry.batches = payload.batches;
            entry.byteSize = payload.byteSize();
            entry.lastUsedTick = ++m_lruClock;
            auto existing = m_gpuChunks.find(key);
            if (existing != m_gpuChunks.end())
                m_gpuBufferBytes = qMax<qint64>(0, m_gpuBufferBytes - existing->second.byteSize);
            m_gpuBufferBytes += entry.byteSize;
            m_gpuChunks.insert_or_assign(key, std::move(entry));
            ++m_cacheMisses;
            uploaded += payload.byteSize();
        }
        ++consumed;
    }
    if (consumed > 0) {
        m_pendingUploads.erase(m_pendingUploads.begin(),
                               m_pendingUploads.begin() + static_cast<ptrdiff_t>(consumed));
    }
    if (!m_pendingUploads.empty()) update();
}

int QrhiTerrainViewWidget::srbIndexForBatch(quint8 materialKey) const
{
    if (!m_options.enableTextures) return m_whiteSrbIndex;
    const QString texName = TerrainMeshGpuConverter::textureResourceForBatch(materialKey);
    if (texName.isEmpty()) return m_whiteSrbIndex;
    return m_srbIndexByTexName.value(texName, m_whiteSrbIndex);
}

void QrhiTerrainViewWidget::render(QRhiCommandBuffer *cb)
{
    if (m_fallbackEmitted || !m_rhi || !m_pipelinesReady || !m_texturesReady) return;
    QRhiRenderTarget *rt = renderTarget();
    if (!rt) return;

    QElapsedTimer frameTimer;
    frameTimer.start();

    QRhiResourceUpdateBatch *updates = m_rhi->nextResourceUpdateBatch();
    processPendingUploads(updates);

    const QSize outSize = rt->pixelSize();
    const bool hasAtmosphere = m_options.enableAtmosphere;

    // Camera-relative view matrix centered at (0,0,0) eliminates Mali FP16/FP32 jitter.
    QVector3D forward = m_cameraTarget - m_cameraPos;
    if (!m_hasCamera || forward.lengthSquared() < 1e-6F) {
        forward = QVector3D(0.0F, 1.0F, -0.35F);
    }
    forward.normalize();
    QVector3D right = QVector3D::crossProduct(forward, m_cameraUp);
    if (right.lengthSquared() < 1e-6F) right = QVector3D(1.0F, 0.0F, 0.0F);
    right.normalize();
    const QVector3D up = QVector3D::crossProduct(right, forward).normalized();
    const double fovDeg = qBound(20.0, m_options.fieldOfViewDegrees, 100.0);
    const double aspect = static_cast<double>(qMax(1, outSize.width())) /
                          static_cast<double>(qMax(1, outSize.height()));
    const double tanY = std::tan(qDegreesToRadians(fovDeg) * 0.5);
    const double tanX = tanY * aspect;
    QVector3D lightDir = m_options.lightDirection;
    if (lightDir.lengthSquared() < 1e-8F) lightDir = QVector3D(-0.35F, -0.45F, 0.82F);
    lightDir.normalize();

    SkyUboData sky{};
    const QColor zenith = hasAtmosphere ? m_options.skyZenith : m_options.background;
    const QColor horizon = hasAtmosphere ? m_options.skyHorizon : m_options.background;
    sky.zenith[0] = static_cast<float>(zenith.redF());
    sky.zenith[1] = static_cast<float>(zenith.greenF());
    sky.zenith[2] = static_cast<float>(zenith.blueF());
    sky.zenith[3] = m_rhi->isYUpInNDC() ? 0.0F : 1.0F;
    sky.horizon[0] = static_cast<float>(horizon.redF());
    sky.horizon[1] = static_cast<float>(horizon.greenF());
    sky.horizon[2] = static_cast<float>(horizon.blueF());
    sky.horizon[3] = hasAtmosphere ? 1.0F : 0.0F;
    sky.sunDirAndGlow[0] = lightDir.x();
    sky.sunDirAndGlow[1] = lightDir.y();
    sky.sunDirAndGlow[2] = lightDir.z();
    sky.sunDirAndGlow[3] = hasAtmosphere ? 1.0F : 0.0F;
    sky.camForward[0] = forward.x();
    sky.camForward[1] = forward.y();
    sky.camForward[2] = forward.z();
    sky.camForward[3] = static_cast<float>(tanX);
    sky.camRight[0] = right.x();
    sky.camRight[1] = right.y();
    sky.camRight[2] = right.z();
    sky.camRight[3] = static_cast<float>(tanY);
    sky.camUp[0] = up.x();
    sky.camUp[1] = up.y();
    sky.camUp[2] = up.z();
    sky.camUp[3] = 0.0F;
    updates->updateDynamicBuffer(m_skyUbo.get(), 0, sizeof(SkyUboData), &sky);

    const bool hasFog = m_options.enableAtmosphere &&
        std::isfinite(m_options.fogStartMeters) && std::isfinite(m_options.fogEndMeters) &&
        m_options.fogEndMeters > m_options.fogStartMeters;
    const float invFogSpan = hasFog
        ? static_cast<float>(1.0 / (m_options.fogEndMeters - m_options.fogStartMeters)) : 0.0F;
    const double farDepth = hasFog ? (m_options.fogEndMeters + 160.0) : 4500.0;

    QMatrix4x4 proj;
    proj.perspective(static_cast<float>(fovDeg), static_cast<float>(aspect), 0.5F,
                     static_cast<float>(qMax(1200.0, farDepth)));
    QMatrix4x4 view;
    view.lookAt(QVector3D(0.0F, 0.0F, 0.0F), forward, up);
    const QMatrix4x4 corrVp = m_rhi->clipSpaceCorrMatrix() * proj * view;

    struct DrawCmd {
        const GpuChunkEntry *entry = nullptr;
        GpuMaterialBatch batch;
        int srbIndex = 0;
        quint32 dynOffset = 0;
    };
    QVector<DrawCmd> draws;
    draws.reserve(static_cast<qsizetype>(m_gpuChunks.size()) * 8);

    qint64 totalTris = 0;
    qint64 visibleTris = 0;
    int visibleChunks = 0;

    // Collect visible chunks and count total draws before filling the dynamic UBO.
    QVector<const GpuChunkEntry *> visibleEntries;
    visibleEntries.reserve(static_cast<qsizetype>(m_gpuChunks.size()));
    for (auto it = m_gpuChunks.begin(); it != m_gpuChunks.end(); ++it) {
        GpuChunkEntry &entry = it->second;
        totalTris += entry.sourceTriangles;
        const QVector3D wMin = entry.localMin + entry.worldOrigin;
        const QVector3D wMax = entry.localMax + entry.worldOrigin;
        if (!m_hasCamera || chunkInFrustum(wMin, wMax, m_cameraPos, forward, right, up, tanX, tanY, farDepth)) {
            entry.lastUsedTick = ++m_lruClock;
            ++m_cacheHits;
            ++visibleChunks;
            visibleTris += entry.sourceTriangles;
            visibleEntries.append(&entry);
        }
    }

    int neededDraws = 0;
    for (const GpuChunkEntry *e : visibleEntries) neededDraws += e->batches.size();
    if (neededDraws > m_frameUboCapacityDraws) {
        if (!ensureDynamicUboCapacity(neededDraws)) {
            cb->resourceUpdate(updates);
            ++m_consecutiveFrameErrors;
            if (m_consecutiveFrameErrors >= 3)
                triggerFallback(QStringLiteral("Failed to grow dynamic terrain uniform buffer."));
            return;
        }
    }

    const int cappedDraws = qMin(neededDraws, m_frameUboCapacityDraws);
    if (cappedDraws > 0) {
        m_frameUboStaging.resize(static_cast<qsizetype>(cappedDraws) * m_uboStrideBytes);
    }
    int drawIdx = 0;
    for (const GpuChunkEntry *entry : visibleEntries) {
        const QVector3D relOrigin = entry->worldOrigin - m_cameraPos;
        QMatrix4x4 model;
        model.translate(relOrigin);
        const QMatrix4x4 mvp = corrVp * model;
        const float *mvpData = mvp.constData();
        for (const GpuMaterialBatch &batch : entry->batches) {
            if (drawIdx >= cappedDraws) break;
            bool useTex = false;
            const QVector3D tint = TerrainMeshGpuConverter::tintForBatch(
                batch.materialKey, m_options, m_options.enableTextures, &useTex);
            FrameUboData ubo{};
            std::memcpy(ubo.mvp, mvpData, sizeof(ubo.mvp));
            ubo.lightDirAndBias[0] = lightDir.x();
            ubo.lightDirAndBias[1] = lightDir.y();
            ubo.lightDirAndBias[2] = lightDir.z();
            ubo.lightDirAndBias[3] = TerrainMeshGpuConverter::depthPullForBatch(batch.materialKey);
            ubo.tintAndTexFlag[0] = tint.x();
            ubo.tintAndTexFlag[1] = tint.y();
            ubo.tintAndTexFlag[2] = tint.z();
            ubo.tintAndTexFlag[3] = useTex ? 1.0F : 0.0F;
            ubo.fogColorAndStart[0] = static_cast<float>(m_options.fogColor.redF());
            ubo.fogColorAndStart[1] = static_cast<float>(m_options.fogColor.greenF());
            ubo.fogColorAndStart[2] = static_cast<float>(m_options.fogColor.blueF());
            ubo.fogColorAndStart[3] = static_cast<float>(m_options.fogStartMeters);
            ubo.fogParams[0] = invFogSpan;
            ubo.fogParams[1] = TerrainMeshGpuConverter::isFoliageBatch(batch.materialKey) ? 1.0F : 0.0F;
            ubo.fogParams[2] = TerrainMeshGpuConverter::isBuildingWallBatch(batch.materialKey) ? 1.0F : 0.0F;
            ubo.fogParams[3] = TerrainMeshGpuConverter::isRockBatch(batch.materialKey) ? 1.0F : 0.0F;
            float matKind = 0.0F;
            if (batch.materialKey == static_cast<quint8>(MeshMaterial::Terrain)) matKind = 1.0F;
            else if (batch.materialKey == static_cast<quint8>(MeshMaterial::Water)) matKind = 2.0F;
            else if (batch.materialKey == static_cast<quint8>(MeshMaterial::BuildingRoof) ||
                     batch.materialKey == static_cast<quint8>(MeshMaterial::BuildingRoofSlate)) matKind = 3.0F;
            else if (batch.materialKey == static_cast<quint8>(MeshMaterial::Road) ||
                     batch.materialKey == static_cast<quint8>(MeshMaterial::RoadGravel) ||
                     batch.materialKey == static_cast<quint8>(MeshMaterial::RoadDirt)) matKind = 4.0F;
            else if (batch.materialKey == static_cast<quint8>(MeshMaterial::Vegetation)) matKind = 5.0F;
            else if (batch.materialKey == static_cast<quint8>(MeshMaterial::Field)) matKind = 6.0F;
            ubo.chunkOffsetAndMeta[0] = relOrigin.x();
            ubo.chunkOffsetAndMeta[1] = relOrigin.y();
            ubo.chunkOffsetAndMeta[2] = relOrigin.z();
            ubo.chunkOffsetAndMeta[3] = matKind;
            const bool useNormal = m_config.enableNormalMaps && m_options.enableTextures;
            ubo.pbrParams[0] = useNormal ? TerrainMeshGpuConverter::normalStrengthForBatch(batch.materialKey) : 0.0F;
            ubo.pbrParams[1] = 24.0F;
            ubo.pbrParams[2] = 1.0F / 180.0F;
#if defined(KINETIQO_ANDROID_TV)
            ubo.pbrParams[3] = 0.0F; // Pure vertex-alpha feathering on budget TVs
#elif defined(Q_OS_ANDROID)
            ubo.pbrParams[3] = useNormal ? 1.0F : 0.0F; // 1-octave on phone
#else
            ubo.pbrParams[3] = useNormal ? 2.0F : 1.0F; // 2-octave on desktop Balanced/High, 1-octave on Low
#endif
            std::memcpy(m_frameUboStaging.data() + static_cast<qsizetype>(drawIdx) * m_uboStrideBytes,
                        &ubo, sizeof(ubo));
            draws.append(DrawCmd{
                entry, batch, srbIndexForBatch(batch.materialKey),
                static_cast<quint32>(drawIdx * m_uboStrideBytes)
            });
            ++drawIdx;
        }
    }
    if (drawIdx > 0) {
        updates->updateDynamicBuffer(
            m_frameUbo.get(), 0,
            static_cast<quint32>(drawIdx) * static_cast<quint32>(m_uboStrideBytes),
            m_frameUboStaging.constData());
    }

    // Strict cross-chunk pass order: opaque -> shoulder -> road -> markings/edge lines.
    std::stable_sort(draws.begin(), draws.end(), [](const DrawCmd &a, const DrawCmd &b) {
        return TerrainMeshGpuConverter::renderOrderForBatch(a.batch.materialKey) <
               TerrainMeshGpuConverter::renderOrderForBatch(b.batch.materialKey);
    });

    const QColor clearCol = m_options.enableAtmosphere ? m_options.skyHorizon : m_options.background;
    cb->beginPass(rt, clearCol, {1.0F, 0}, updates);
    cb->setViewport({0, 0, static_cast<float>(outSize.width()), static_cast<float>(outSize.height())});

    // Pass 1: sky gradient background.
    cb->setGraphicsPipeline(m_skyPipeline.get());
    cb->setShaderResources(m_skySrb.get());
    cb->draw(3);

    // Pass 2: opaque scene in strict cross-chunk order:
    //   0 base -> 1 Field -> 2 Vegetation/RoadDirt -> 3 Shoulder/Ditch -> 4 Road -> 5 Markings.
    cb->setGraphicsPipeline(m_terrainPipeline.get());
    for (const DrawCmd &cmd : std::as_const(draws)) {
        const QRhiCommandBuffer::DynamicOffset dynOff(0, cmd.dynOffset);
        cb->setShaderResources(m_materialSrbs.at(static_cast<size_t>(cmd.srbIndex)).get(), 1, &dynOff);
        const QRhiCommandBuffer::VertexInput vbufBinding(cmd.entry->vertexBuffer.get(), 0);
        cb->setVertexInput(0, 1, &vbufBinding);
        cb->draw(cmd.batch.vertexCount, 1, cmd.batch.firstVertex);
    }
    cb->endPass();

    if (!m_firstFrameSucceeded) {
        m_firstFrameSucceeded = true;
        QSettings settings;
        settings.remove(QStringLiteral("terrain3d/initPendingBackend"));
    }
    m_consecutiveFrameErrors = 0;

    const double elapsedMs = static_cast<double>(frameTimer.nsecsElapsed()) / 1e6;
    m_avgFrameMs = m_avgFrameMs <= 0.0 ? elapsedMs : (0.2 * elapsedMs + 0.8 * m_avgFrameMs);
    m_diag.frameCpuMs = elapsedMs;
    m_diag.averageFrameMs = m_avgFrameMs;
    m_diag.visibleChunks = visibleChunks;
    m_diag.totalChunks = static_cast<int>(m_gpuChunks.size());
    m_diag.visibleTriangles = visibleTris;
    m_diag.totalTriangles = totalTris;
    m_diag.drawCalls = drawIdx + 1;
    m_diag.gpuBufferBytes = m_gpuBufferBytes;
    m_diag.gpuTextureBytes = m_gpuTextureBytes;
    m_diag.cacheHits = m_cacheHits;
    m_diag.cacheMisses = m_cacheMisses;
    m_diag.cacheEvictions = m_cacheEvictions;
    m_diag.framebufferSize = outSize;
    m_diag.resolutionScale = 1.0;
    emit diagnosticsUpdated(m_diag);
}

QStringList allBundledNormalNames()
{
    return {
        QStringLiteral("asphalt_road_normal.png"),
        QStringLiteral("gravel_road_normal.png"),
        QStringLiteral("dirt_trail_normal.png"),
        QStringLiteral("grass_meadow_normal.png"),
        QStringLiteral("field_crop_normal.png"),
        QStringLiteral("forest_floor_normal.png"),
        QStringLiteral("rock_cliff_normal.png"),
        QStringLiteral("building_roof_normal.png"),
        QStringLiteral("building_roof_slate_normal.png"),
        QStringLiteral("tree_bark_normal.png")
    };
}

QString normalNameForAlbedo(const QString &albedoName)
{
    if (albedoName == QLatin1String("asphalt_road.png")) return QStringLiteral("asphalt_road_normal.png");
    if (albedoName == QLatin1String("gravel_road.png")) return QStringLiteral("gravel_road_normal.png");
    if (albedoName == QLatin1String("dirt_trail.png")) return QStringLiteral("dirt_trail_normal.png");
    if (albedoName == QLatin1String("grass_meadow.png")) return QStringLiteral("grass_meadow_normal.png");
    if (albedoName == QLatin1String("field_crop.png")) return QStringLiteral("field_crop_normal.png");
    if (albedoName == QLatin1String("forest_floor.png")) return QStringLiteral("forest_floor_normal.png");
    if (albedoName == QLatin1String("rock_cliff.png")) return QStringLiteral("rock_cliff_normal.png");
    if (albedoName == QLatin1String("building_roof.png")) return QStringLiteral("building_roof_normal.png");
    if (albedoName == QLatin1String("building_roof_slate.png")) return QStringLiteral("building_roof_slate_normal.png");
    if (albedoName == QLatin1String("tree_bark.png")) return QStringLiteral("tree_bark_normal.png");
    return {};
}

} // namespace Terrain3D
