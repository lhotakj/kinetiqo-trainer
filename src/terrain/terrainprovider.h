#pragma once

#include "elevationraster.h"

#include <QUrl>
#include <QVector>

namespace Terrain3D {

struct GeographicBounds {
    double westLongitude = -180.0;
    double southLatitude = -85.05112878;
    double eastLongitude = 180.0;
    double northLatitude = 85.05112878;

    bool isValid() const;
};

struct TerrainTileKey {
    int zoom = 0;
    int x = 0;
    int y = 0;

    bool operator==(const TerrainTileKey &other) const
    {
        return zoom == other.zoom && x == other.x && y == other.y;
    }
};

class ITerrainProvider {
public:
    virtual ~ITerrainProvider() = default;
    virtual QString providerId() const = 0;
    virtual QString datasetId() const = 0;
    virtual QString attribution() const = 0;
    virtual QString licenceUrl() const = 0;
    virtual QVector<TerrainTileKey> tilesForBounds(const GeographicBounds &bounds,
                                                   int zoom) const = 0;
    virtual QUrl tileUrl(const TerrainTileKey &key) const = 0;
    virtual bool decodeTile(const QByteArray &bytes, const TerrainTileKey &key,
                            ElevationRaster *raster, QString *error = nullptr) const = 0;
    // Providers may opt into larger bounded objects (e.g. GeoTIFF/COG). The
    // downloader enforces this limit before decoding or writing cache files.
    virtual qint64 maximumDownloadBytes() const { return 8LL * 1024LL * 1024LL; }
};

} // namespace Terrain3D
