#pragma once

#include "terrainmesh.h"

#include <QVector>
#include <QSize>
#include "softwarerenderer.h"

namespace Terrain3D {

// A render/cache-ready spatial partition of a route-local mesh. Vertices are
// stored relative to worldOrigin; adjacent chunks intentionally duplicate
// shared boundary vertices so each chunk can be uploaded and culled separately.
struct TerrainMeshChunk {
    qint64 column = 0;
    qint64 row = 0;
    QVector3D worldOrigin;
    TerrainMesh mesh;
};

struct TerrainChunkSelection {
    QVector<int> visibleChunkIndices;
    qsizetype totalTriangles = 0;
    qsizetype visibleTriangles = 0;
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
};

} // namespace Terrain3D
