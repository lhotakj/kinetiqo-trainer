#pragma once

#include "terrainprovider.h"

namespace Terrain3D {

struct TerrainTileData {
    TerrainTileKey key;
    ElevationRaster raster;
};

class ElevationMosaicBuilder final {
public:
    // Builds a rectangular, same-zoom mosaic from a complete tile set.
    // Tile samples are copied without resampling; native resolution remains
    // unknown unless all source tiles provide it.
    static bool build(const QVector<TerrainTileData> &tiles,
                      ElevationRaster *mosaic, QString *error = nullptr);
};

} // namespace Terrain3D
