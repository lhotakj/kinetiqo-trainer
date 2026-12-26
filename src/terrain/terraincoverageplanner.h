#pragma once

#include "terrainprovider.h"
#include "../route.h"

namespace Terrain3D {

struct TerrainCoveragePlan {
    GeographicBounds bounds;
    QVector<TerrainTileKey> elevationTiles;
    double corridorHalfWidthMeters = 0.0;
    int zoom = 0;

    bool isValid() const
    {
        return bounds.isValid() && !elevationTiles.isEmpty() &&
               corridorHalfWidthMeters > 0.0;
    }
};

class TerrainCoveragePlanner final {
public:
    // The returned rectangle conservatively encloses the route corridor. It
    // may include extra corner tiles; a later polygon/tile intersection stage
    // can reduce over-fetch without changing provider contracts.
    static bool build(const GpxRoute &route, double corridorHalfWidthMeters,
                      int zoom, const ITerrainProvider &provider,
                      TerrainCoveragePlan *plan, QString *error = nullptr);
};

} // namespace Terrain3D
