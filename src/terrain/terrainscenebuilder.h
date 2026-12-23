#pragma once

#include "roadgeometrybuilder.h"
#include "terrainmesh.h"

namespace Terrain3D {

class TerrainSceneBuilder final {
public:
    // Combines immutable terrain and GPX road geometry into one indexed mesh
    // consumed by the CPU renderer. Terrain and road retain distinct material
    // IDs so shading can keep the road legible over the height field.
    static bool combine(const TerrainMesh &terrain, const RoadGeometry &road,
                        TerrainMesh *scene, QString *error = nullptr);
    static bool append(const TerrainMesh &base, const TerrainMesh &overlay,
                       TerrainMesh *scene, QString *error = nullptr);
};

} // namespace Terrain3D
