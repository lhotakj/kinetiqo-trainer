#pragma once

#include "terrainmesh.h"

#include <QByteArray>

namespace Terrain3D {

class TerrainMeshSerializer final {
public:
    static bool serialize(const TerrainMesh &mesh, QByteArray *bytes,
                          QString *error = nullptr);
    static bool deserialize(const QByteArray &bytes, TerrainMesh *mesh,
                            QString *error = nullptr);
};

} // namespace Terrain3D
