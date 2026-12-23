#include "terrainrouteprocessor.h"

#include "terrainscenebuilder.h"

#include <cmath>
#include <utility>
#include <cmath>

namespace Terrain3D {

bool TerrainRouteProcessor::build(const GpxRoute &route,
                                  const QVector<TerrainTileData> &tiles,
                                  const TerrainRouteBuildOptions &options,
                                  TerrainRouteBuildResult *result,
                                  QString *error)
{
    if (!result) {
        if (error) *error = QStringLiteral("Output terrain route build result is null.");
        return false;
    }
    if (!route.isValid() || !std::isfinite(options.verticalScale) ||
        options.verticalScale <= 0.0 || options.terrainSampleStride < 1) {
        if (error) *error = QStringLiteral("Route processing inputs are invalid.");
        return false;
    }

    TerrainRouteBuildResult built;
    if (!ElevationMosaicBuilder::build(tiles, &built.elevationMosaic, error))
        return false;
    if (!TerrainMeshBuilder::buildInRouteFrame(
            built.elevationMosaic, route, options.verticalScale,
            options.terrainSampleStride, &built.terrainMesh, error))
        return false;
    if (!RoadGeometryBuilder::build(
            route, built.elevationMosaic, options.road,
            &built.roadGeometry, error))
        return false;
    if (!TerrainSceneBuilder::combine(
            built.terrainMesh, built.roadGeometry, &built.sceneMesh, error))
        return false;

    built.gpxDemMismatchCount = built.roadGeometry.gpxDemMismatchCount;
    *result = std::move(built);
    if (error) error->clear();
    return true;
}

} // namespace Terrain3D
