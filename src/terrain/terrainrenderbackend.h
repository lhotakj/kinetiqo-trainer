#pragma once

#include <QSize>
#include <QString>
#include <QtGlobal>

namespace Terrain3D {

enum class GraphicsBackendChoice : quint8 {
    Auto = 0,
    GpuDefault = 1,
    SoftwareCpu = 2
};

struct TerrainRenderDiagnostics {
    bool usingGpu = false;
    QString backendName;
    QString deviceName;
    quint32 vendorId = 0;
    QString deviceType;
    QString fallbackReason;
    double frameCpuMs = 0.0;
    double averageFrameMs = 0.0;
    int visibleChunks = 0;
    int totalChunks = 0;
    qint64 visibleTriangles = 0;
    qint64 totalTriangles = 0;
    int drawCalls = 0;
    qint64 gpuBufferBytes = 0;
    qint64 gpuTextureBytes = 0;
    quint64 cacheHits = 0;
    quint64 cacheMisses = 0;
    quint64 cacheEvictions = 0;
    QSize framebufferSize;
    double resolutionScale = 1.0;
};

struct TerrainRenderConfig {
    GraphicsBackendChoice backend = GraphicsBackendChoice::Auto;
    int maxTextureSize = 2048;
    bool enableNormalMaps = true;
    int maxNormalTextureSize = 512;
    int anisotropy = 8;
    int msaaSamples = 4;
    qint64 gpuCacheBudgetBytes = 512LL * 1024LL * 1024LL;
};

inline TerrainRenderConfig defaultPlatformRenderConfig()
{
    TerrainRenderConfig cfg;
#if defined(KINETIQO_ANDROID_TV)
    cfg.maxTextureSize = 512;
    cfg.enableNormalMaps = false;
    cfg.maxNormalTextureSize = 128;
    cfg.anisotropy = 2;
    cfg.msaaSamples = 1;
    cfg.gpuCacheBudgetBytes = 96LL * 1024LL * 1024LL;
#elif defined(Q_OS_ANDROID) || (defined(Q_OS_LINUX) && (defined(__aarch64__) || defined(__arm__)))
    cfg.maxTextureSize = 1024;
    cfg.enableNormalMaps = true;
    cfg.maxNormalTextureSize = 256;
    cfg.anisotropy = 4;
    cfg.msaaSamples = 1;
    cfg.gpuCacheBudgetBytes = 256LL * 1024LL * 1024LL;
#else
    cfg.maxTextureSize = 2048;
    cfg.enableNormalMaps = true;
    cfg.maxNormalTextureSize = 512;
    cfg.anisotropy = 8;
    cfg.msaaSamples = 4;
    cfg.gpuCacheBudgetBytes = 512LL * 1024LL * 1024LL;
#endif
    return cfg;
}

} // namespace Terrain3D
