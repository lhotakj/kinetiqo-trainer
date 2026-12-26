#pragma once

#include "terrainmesh.h"

#include <QHash>
#include <QPair>
#include <QSet>
#include <QVector>
#include <QSize>
#include "softwarerenderer.h"

namespace Terrain3D {

// Source height-grid sub-patch preserved alongside a chunk mesh so terrain-only
// LOD can simplify interior samples while keeping boundary edges exact and all
// non-terrain overlays (roads, buildings, water, vegetation, landmarks) intact.
struct TerrainChunkGridMetadata {
    static constexpr quint8 EdgeWest = 1 << 0;
    static constexpr quint8 EdgeEast = 1 << 1;
    static constexpr quint8 EdgeSouth = 1 << 2;
    static constexpr quint8 EdgeNorth = 1 << 3;

    bool valid = false;
    int startColumn = 0;
    int startRow = 0;
    int width = 0;
    int height = 0;
    int parentGridWidth = 0;
    int parentGridHeight = 0;
    double verticalScale = 1.0;
    quint8 boundaryFlags = 0;
    QVector<quint8> validMask;
    // Chunk-local sample positions (relative to TerrainMeshChunk::worldOrigin).
    QVector<QVector3D> localPositions;

    bool isValid() const;
};

struct TerrainLodEdgePinning {
    bool pinWest = false;
    bool pinEast = false;
    bool pinSouth = false;
    bool pinNorth = false;
};

// A render/cache-ready spatial partition of a route-local mesh. Vertices are
// stored relative to worldOrigin; adjacent chunks intentionally duplicate
// shared boundary vertices so each chunk can be uploaded and culled separately.
struct TerrainMeshChunk {
    qint64 column = 0;
    qint64 row = 0;
    QVector3D worldOrigin;
    TerrainMesh mesh;
    TerrainChunkGridMetadata gridMetadata;
};

struct TerrainChunkSelection {
    QVector<int> visibleChunkIndices;
    qsizetype totalTriangles = 0;
    qsizetype visibleTriangles = 0;
};

struct TerrainLodPolicy {
    int maxLodLevel = 3;
    int maxNeighborDelta = 1;
    double maxPixelError = 3.0;
    double hysteresisRatio = 0.2;
    double baseGeometricErrorMeters = 1.5;
};

struct TerrainChunkLodDecision {
    int lodLevel = 0;
    TerrainLodEdgePinning pinning;

    quint8 pinningBits() const
    {
        return static_cast<quint8>((pinning.pinWest ? 1 : 0) |
                                   (pinning.pinEast ? 2 : 0) |
                                   (pinning.pinSouth ? 4 : 0) |
                                   (pinning.pinNorth ? 8 : 0));
    }
};

using TerrainChunkLodMap = QHash<QPair<qint64, qint64>, int>;

class TerrainLodSelector final {
public:
    // Selects per-chunk terrain LOD levels from projected screen-space error
    // with hysteresis and a bounded neighbor delta. Invalid camera/viewport
    // inputs conservatively force all visible chunks to LOD 0.
    static QHash<int, TerrainChunkLodDecision> select(
        const QVector<TerrainMeshChunk> &chunks,
        const QVector<int> &visibleChunkIndices,
        const QSize &viewport,
        const SoftwareRenderOptions &options,
        const TerrainChunkLodMap &previousLodLevels,
        const TerrainLodPolicy &policy = {},
        TerrainChunkLodMap *updatedLodLevels = nullptr);
};

// Phase 4 step 6: camera-driven local chunk streaming planner with forward
// prefetch bias, unload hysteresis, and hard loaded/in-flight budgets.
struct TerrainChunkDescriptor {
    qint64 column = 0;
    qint64 row = 0;
    QVector3D worldOrigin;
    QVector3D minimum;
    QVector3D maximum;
    QString sha256;
};

struct TerrainChunkStreamPolicy {
    double loadRadiusMeters = 1800.0;
    double unloadRadiusMeters = 2400.0;
    double prefetchDistanceMeters = 700.0;
    int maxLoadedChunks = 64;
    int maxInFlightLoads = 4;
};

struct TerrainChunkStreamPlan {
    QVector<int> loadOrder;    // Descriptor indices ordered by priority (closest/ahead first).
    QVector<int> unloadList;   // Descriptor indices currently loaded that may be evicted.
};

class TerrainChunkStreamer final {
public:
    static TerrainChunkStreamPlan plan(
        const QVector<TerrainChunkDescriptor> &descriptors,
        const QSet<QPair<qint64, qint64>> &loadedKeys,
        const QSet<QPair<qint64, qint64>> &inFlightKeys,
        const QVector3D &cameraPosition,
        const QVector3D &cameraForward,
        const TerrainChunkStreamPolicy &policy = {});
};

class TerrainMeshChunker final {
public:
    // Assigns complete triangles by their XY centroid. Triangles are never
    // clipped, so their original topology and material assignment are kept.
    // The result is deterministic (column, then row) and bounded.
    static TerrainChunkSelection selectVisible(const QVector<TerrainMeshChunk> &chunks, const QSize &viewport, const SoftwareRenderOptions &options);
    static bool assemble(const QVector<TerrainMeshChunk> &chunks, const QVector<int> &chunkIndices, TerrainMesh *mesh, QString *error = nullptr);
    static bool build(const TerrainMesh &source, double chunkSizeMeters,
                      QVector<TerrainMeshChunk> *chunks,
                      QString *error = nullptr);
    // Builds a terrain-only LOD mesh from chunk.gridMetadata at stride (1 << lodLevel).
    // Pinned edges retain every original boundary sample so neighboring chunks at
    // different LOD levels share exact edges with no T-junctions. All non-Terrain
    // triangles (roads and OSM overlays) are preserved verbatim at full detail.
    static bool buildTerrainLod(const TerrainMeshChunk &chunk, int lodLevel,
                                const TerrainLodEdgePinning &pinning,
                                TerrainMesh *output, QString *error = nullptr);
};

} // namespace Terrain3D
