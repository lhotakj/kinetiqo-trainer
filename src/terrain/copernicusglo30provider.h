#pragma once

#include "terrainprovider.h"
#include "copernicusglo30cogadapter.h"

namespace Terrain3D {

// Public, unauthenticated AWS Open Data distribution of Copernicus GLO-30
// DGED Cloud-Optimized GeoTIFFs. The provider returns one-degree geocells;
// decoding and the later geographic mosaic stage remain separate concerns.
class CopernicusGlo30Provider final : public ITerrainProvider {
public:
    explicit CopernicusGlo30Provider(QString baseUrl =
        QStringLiteral("https://copernicus-dem-30m.s3.eu-central-1.amazonaws.com"));

    QString providerId() const override;
    QString datasetId() const override;
    QString attribution() const override;
    QString licenceUrl() const override;

    QVector<TerrainTileKey> tilesForBounds(const GeographicBounds &bounds,
                                           int zoom) const override;
    QUrl tileUrl(const TerrainTileKey &key) const override;
    bool decodeTile(const QByteArray &bytes, const TerrainTileKey &key,
                    ElevationRaster *raster, QString *error = nullptr) const override;
    qint64 maximumDownloadBytes() const override;

    static constexpr qint64 MaximumCogBytes =
        CopernicusGlo30CogAdapter::MaximumCogBytes;

private:
    static bool isValidKey(const TerrainTileKey &key);
    static QString tileName(const TerrainTileKey &key);
    QString m_baseUrl;
};

} // namespace Terrain3D
