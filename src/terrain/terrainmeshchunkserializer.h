#pragma once

#include "terrainmeshchunker.h"

#include <QByteArray>

namespace Terrain3D {

// Versioned, independently addressable chunk payload. The mesh remains in
// chunk-local coordinates; the integer grid key and floating origin are
// persisted alongside it so cached chunks can be culled and reconstructed
// without decoding or depending on neighbouring chunks.
class TerrainMeshChunkSerializer final {
public:
    static bool serialize(const TerrainMeshChunk &chunk, QByteArray *bytes,
                          QString *error = nullptr);
    static bool deserialize(const QByteArray &bytes, TerrainMeshChunk *chunk,
                            QString *error = nullptr);
};

} // namespace Terrain3D
