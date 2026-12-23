#pragma once

#include "terrainprovider.h"

namespace Terrain3D {

struct ElevationSourceSelection {
    const ElevationRaster *raster = nullptr;
    QString sourceId;
    QString fallbackReason;
};

// Decodes Copernicus GLO-30 DGED GeoTIFF/COG payloads into the normalized
// elevation raster used by the renderer. The caller owns acquisition and
// checksum validation; this adapter never performs network I/O.
class CopernicusGlo30CogAdapter final {
public:
    static constexpr qsizetype MaximumCogBytes = 128LL * 1024LL * 1024LL;
    static constexpr qsizetype MaximumDecodedSamples = 32LL * 1024LL * 1024LL;

    static void registerTiffExtensions();
    static bool decodeCog(const QByteArray &bytes, ElevationRaster *raster,
                          QString *error = nullptr);

    static QString attribution();
    static QString licenceUrl();
};

// Selects one complete source for a requested corridor. It deliberately does
// not blend Copernicus EGM2008 elevations with Terrarium's unknown datum.
class ElevationSourceResolver final {
public:
    static bool select(const ElevationRaster *copernicus,
                       const ElevationRaster *terrarium,
                       const GeographicBounds &requiredBounds,
                       ElevationSourceSelection *selection,
                       QString *error = nullptr);
};

} // namespace Terrain3D
