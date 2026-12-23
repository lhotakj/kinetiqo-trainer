#pragma once

#include "osmfeatureparser.h"
#include "terrainmesh.h"

namespace Terrain3D {

struct OsmSceneBuildDiagnostics {
    int parsedFeatures = 0;
    int buildings = 0;
    int waterFeatures = 0;
    int vegetationAreas = 0;
    int landmarks = 0;
    int bridges = 0;
    int estimatedBuildingHeights = 0;
    int skippedFeatures = 0;
};

class OsmSceneBuilder final {
public:
    static bool build(const OsmFeatureSet &features,
                      const ElevationRaster &terrain,
                      const GpxRoute &route,
                      TerrainMesh *scene,
                      OsmSceneBuildDiagnostics *diagnostics = nullptr,
                      QString *error = nullptr);
};

} // namespace Terrain3D
