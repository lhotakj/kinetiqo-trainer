#pragma once

#include "elevationmosaicbuilder.h"
#include "roadgeometrybuilder.h"
#include "terrainmesh.h"

namespace Terrain3D {

struct TerrainRouteBuildOptions {
    double verticalScale = 1.0;
    int terrainSampleStride = 8;
    RoadGeometryOptions road;
};

struct TerrainRouteBuildResult {
    ElevationRaster elevationMosaic;
    TerrainMesh terrainMesh;
    RoadGeometry roadGeometry;
    TerrainMesh sceneMesh;
    int gpxDemMismatchCount = 0;
};

class TerrainRouteProcessor final {
public:
    // Pure local processing stage: no network or disk access. It requires a
    // complete elevation tile rectangle that covers every GPX route point.
    static bool build(const GpxRoute &route,
                      const QVector<TerrainTileData> &tiles,
                      const TerrainRouteBuildOptions &options,
                      TerrainRouteBuildResult *result,
                      QString *error = nullptr);
    // Processes a single native geographic raster (e.g. one Copernicus
    // one-degree COG) without forcing it through the 256px XYZ tile mosaic.
    static bool buildFromRaster(const GpxRoute &route,
                                const ElevationRaster &raster,
                                const TerrainRouteBuildOptions &options,
                                TerrainRouteBuildResult *result,
                                QString *error = nullptr);
};

} // namespace Terrain3D
