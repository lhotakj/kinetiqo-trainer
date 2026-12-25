#pragma once

#include "softwarerenderer.h"
#include "terrainmeshchunker.h"

#include <QByteArray>
#include <QImage>
#include <QVector>
#include <QVector3D>
#include <QtGlobal>

namespace Terrain3D {

// 32 bytes/vertex interleaved layout compatible with D3D11, OpenGL 3.3,
// OpenGL ES 3.0, Vulkan, and Metal.
struct GpuVertex {
    float px = 0.0F;
    float py = 0.0F;
    float pz = 0.0F;
    float nx = 0.0F;
    float ny = 0.0F;
    float nz = 1.0F;
    float u = 0.0F;
    float v = 0.0F;
};
static_assert(sizeof(GpuVertex) == 32, "GpuVertex must stay tightly packed at 32 bytes");

struct GpuMaterialBatch {
    quint8 materialKey = 0; // MeshMaterial 0..23, or 255 = steep Terrain rock
    quint32 firstVertex = 0;
    quint32 vertexCount = 0;
};

struct GpuChunkPayload {
    qint64 column = 0;
    qint64 row = 0;
    QVector3D worldOrigin;
    QVector3D localMin;
    QVector3D localMax;
    qint64 sourceTriangles = 0;
    QByteArray interleavedVertices;
    QVector<GpuMaterialBatch> batches;

    bool isValid() const
    {
        return !interleavedVertices.isEmpty() && !batches.isEmpty() &&
               (interleavedVertices.size() % static_cast<qsizetype>(sizeof(GpuVertex)) == 0);
    }
    qsizetype byteSize() const { return interleavedVertices.size(); }
};

class TerrainMeshGpuConverter final {
public:
    static constexpr quint8 SteepRockBatchKey = 255;

    static GpuChunkPayload convert(const TerrainMeshChunk &chunk);
    static QImage toRgba8Texture(const QImage &src, int maxTextureSize);
    static QString textureResourceForBatch(quint8 materialKey);
    static QString normalResourceForBatch(quint8 materialKey);
    static float normalStrengthForBatch(quint8 materialKey);
    static QVector3D tintForBatch(quint8 materialKey, const SoftwareRenderOptions &options,
                                  bool texturesEnabled, bool *useTexture);
    static float depthPullForBatch(quint8 materialKey);
    static int renderOrderForBatch(quint8 materialKey);
    static bool isFoliageBatch(quint8 materialKey);
    static bool isBuildingWallBatch(quint8 materialKey);
    static bool isRockBatch(quint8 materialKey);
    static bool isBlendedGroundBatch(quint8 materialKey);
};

} // namespace Terrain3D
