#pragma once

#include "elevationmosaicbuilder.h"

namespace Terrain3D {

struct GeographicElevationMosaicDiagnostics {
    int sourceCount = 0;
    int mixedResolutionSourceCount = 0;
    int reconciledOverlapSamples = 0;
    double finestNativeResolutionMeters = 0.0;
    double coarsestNativeResolutionMeters = 0.0;
};

// Builds a route-corridor raster from native WGS84 geographic rasters. All
// inputs must share one known vertical datum. The finest source grid defines
// the output spacing; coarser sources are bilinearly sampled and overlap
// samples from the same dataset are deterministically reconciled.
class GeographicElevationMosaicBuilder final {
public:
    static bool build(const QVector<TerrainTileData> &rasters,
                      const GeographicBounds &requestedBounds,
                      ElevationRaster *mosaic,
                      GeographicElevationMosaicDiagnostics *diagnostics = nullptr,
                      QString *error = nullptr);
};

} // namespace Terrain3D
