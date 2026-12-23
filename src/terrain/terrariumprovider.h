#pragma once

#include "terrainprovider.h"

namespace Terrain3D {

class TerrariumProvider final : public ITerrainProvider {
public:
    explicit TerrariumProvider(QString baseUrl =
        QStringLiteral("https://s3.amazonaws.com/elevation-tiles-prod/terrarium"));

    QString providerId() const override;
    QString datasetId() const override;
    QString attribution() const override;
    QString licenceUrl() const override;

    QVector<TerrainTileKey> tilesForBounds(const GeographicBounds &bounds,
                                           int zoom) const override;
    QUrl tileUrl(const TerrainTileKey &key) const override;
    bool decodeTile(const QByteArray &bytes, const TerrainTileKey &key,
                    ElevationRaster *raster, QString *error = nullptr) const override;

    static constexpr int TileSizePixels = 256;
    static constexpr int MaximumZoom = 18;

private:
    QString m_baseUrl;
};

} // namespace Terrain3D
