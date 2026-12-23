#pragma once

#include "terrainmesh.h"

#include <QVector>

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

class TerrainMeshChunker final {
public:
    // Assigns complete triangles by their XY centroid. Triangles are never
    // clipped, so their original topology and material assignment are kept.
    // The result is deterministic (column, then row) and bounded.
    static bool build(const TerrainMesh &source, double chunkSizeMeters,
                      QVector<TerrainMeshChunk> *chunks,
                      QString *error = nullptr);
};

} // namespace Terrain3D
