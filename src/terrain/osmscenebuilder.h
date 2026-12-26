#pragma once

#include "osmfeatureparser.h"
#include "terrainmesh.h"

namespace Terrain3D {

struct OsmSceneBuildDiagnostics {
    int parsedFeatures = 0;
    int buildings = 0;
    int waterFeatures = 0;
    int vegetationAreas = 0;
    int fields = 0;
    int forestTrees = 0;
    int mappedTrees = 0;
    int dsmInferredTrees = 0;
    int bushes = 0;
    int rocks = 0;
    int landmarks = 0;
    int bridges = 0;
    int adjacentStreets = 0;
    int roundabouts = 0;
    int intersections = 0;
    int skippedRoadCollidingBuildings = 0;
    int estimatedBuildingHeights = 0;
    int skippedFeatures = 0;
};

class OsmSceneBuilder final {
public:
    // Optional renderedTerrain lets water and scenery anchor directly to the
    // rendered terrain mesh surface (avoiding floating rivers/ponds when the
    // rendered terrain uses a coarser sample stride than the source DEM).
    static bool build(const OsmFeatureSet &features,
                      const ElevationRaster &terrain,
                      const GpxRoute &route,
                      TerrainMesh *scene,
                      OsmSceneBuildDiagnostics *diagnostics = nullptr,
                      QString *error = nullptr,
                      const TerrainMesh *renderedTerrain = nullptr);
};

} // namespace Terrain3D
