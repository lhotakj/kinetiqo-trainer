#include "terrariumprovider.h"

#include <QImage>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <utility>

namespace Terrain3D {
namespace {

constexpr double WebMercatorLatitudeLimit = 85.0511287798066;
constexpr double EarthCircumferenceMeters = 40075016.68557849;
constexpr double Pi = 3.14159265358979323846;
constexpr int MaximumTilesPerQuery = 10000;

int tileXForLongitude(double longitude, int zoom)
{
    const int count = 1 << zoom;
    const double normalized = (longitude + 180.0) / 360.0;
    return qBound(0, qFloor(normalized * count), count - 1);
}

int tileYForLatitude(double latitude, int zoom)
{
    const int count = 1 << zoom;
    const double bounded = qBound(-WebMercatorLatitudeLimit,
                                  latitude, WebMercatorLatitudeLimit);
    const double radians = qDegreesToRadians(bounded);
    const double mercator = std::asinh(std::tan(radians));
    const double normalized = (1.0 - mercator / Pi) * 0.5;
    return qBound(0, qFloor(normalized * count), count - 1);
}

double longitudeForTileX(double x, int zoom)
{
    return x / static_cast<double>(1 << zoom) * 360.0 - 180.0;
}

double latitudeForTileY(double y, int zoom)
{
    const double n = Pi * (1.0 - 2.0 * y / static_cast<double>(1 << zoom));
    return qRadiansToDegrees(std::atan(std::sinh(n)));
}

bool isValidKey(const TerrainTileKey &key)
{
    if (key.zoom < 0 || key.zoom > TerrariumProvider::MaximumZoom) return false;
    const int count = 1 << key.zoom;
    return key.x >= 0 && key.x < count && key.y >= 0 && key.y < count;
}

} // namespace

TerrariumProvider::TerrariumProvider(QString baseUrl)
    : m_baseUrl(std::move(baseUrl))
{
    while (m_baseUrl.endsWith(QLatin1Char('/'))) m_baseUrl.chop(1);
}

QString TerrariumProvider::providerId() const
{
    return QStringLiteral("terrarium");
}

QString TerrariumProvider::datasetId() const
{
    return QStringLiteral("elevation-tiles-prod:terrarium");
}

QString TerrariumProvider::attribution() const
{
    return QStringLiteral("Mapzen/Tilezen Terrain Tiles (Terrarium encoding); derived from multiple open elevation datasets. See the Tilezen attribution terms.");
}

QString TerrariumProvider::licenceUrl() const
{
    return QStringLiteral("https://github.com/tilezen/joerd/blob/master/docs/attribution.md");
}

QVector<TerrainTileKey> TerrariumProvider::tilesForBounds(const GeographicBounds &bounds,
                                                           int zoom) const
{
    if (!bounds.isValid() || zoom < 0 || zoom > MaximumZoom) return {};

    const int count = 1 << zoom;
    const int xStart = tileXForLongitude(bounds.westLongitude, zoom);
    const int xEnd = tileXForLongitude(bounds.eastLongitude, zoom);
    const int yStart = tileYForLatitude(bounds.northLatitude, zoom);
    const int yEnd = tileYForLatitude(bounds.southLatitude, zoom);

    const int xCount = bounds.westLongitude <= bounds.eastLongitude
        ? xEnd - xStart + 1
        : (count - xStart) + xEnd + 1;
    const int yCount = yEnd - yStart + 1;
    if (xCount <= 0 || yCount <= 0 ||
        static_cast<qint64>(xCount) * yCount > MaximumTilesPerQuery) {
        return {};
    }

    QVector<TerrainTileKey> result;
    result.reserve(xCount * yCount);
    for (int y = yStart; y <= yEnd; ++y) {
        if (bounds.westLongitude <= bounds.eastLongitude) {
            for (int x = xStart; x <= xEnd; ++x) result.append({zoom, x, y});
        } else {
            for (int x = xStart; x < count; ++x) result.append({zoom, x, y});
            for (int x = 0; x <= xEnd; ++x) result.append({zoom, x, y});
        }
    }
    return result;
}

QUrl TerrariumProvider::tileUrl(const TerrainTileKey &key) const
{
    if (!isValidKey(key) || m_baseUrl.isEmpty()) return {};
    return QUrl(QStringLiteral("%1/%2/%3/%4.png")
                    .arg(m_baseUrl).arg(key.zoom).arg(key.x).arg(key.y));
}

bool TerrariumProvider::decodeTile(const QByteArray &bytes, const TerrainTileKey &key,
                                   ElevationRaster *raster, QString *error) const
{
    if (!raster || !isValidKey(key)) {
        if (error) *error = QStringLiteral("Terrarium tile key or output raster is invalid.");
        return false;
    }
    const QImage image = QImage::fromData(bytes);
    if (image.isNull() || image.size() != QSize(TileSizePixels, TileSizePixels)) {
        if (error) *error = QStringLiteral("Terrarium tile must decode to a 256 by 256 image.");
        return false;
    }
    if (!ElevationRaster::decodeTerrarium(image, raster, error)) return false;

    const int count = 1 << key.zoom;
    const double west = longitudeForTileX(key.x, key.zoom);
    const double east = longitudeForTileX(key.x + 1, key.zoom);
    const double north = latitudeForTileY(key.y, key.zoom);
    const double south = latitudeForTileY(key.y + 1, key.zoom);
    const double centreLatitude = (north + south) * 0.5;
    const double groundPixelSpacing = EarthCircumferenceMeters *
        std::cos(qDegreesToRadians(centreLatitude)) /
        (static_cast<double>(count) * TileSizePixels);

    raster->projection = ElevationRasterProjection::WebMercator;
    raster->projection = ElevationRasterProjection::WebMercator;
    raster->westLongitude = west;
    raster->eastLongitude = east;
    raster->northLatitude = north;
    raster->southLatitude = south;
    raster->pixelSpacingMeters = groundPixelSpacing;
    // The XYZ zoom controls display sampling, not necessarily native DEM
    // resolution. Keep nativeResolutionMeters unknown until source metadata
    // establishes it; do not infer native resolution from the tile zoom.
    raster->nativeResolutionMeters = 0.0;
    raster->providerId = providerId();
    raster->datasetId = datasetId();
    raster->verticalDatum = QStringLiteral("unknown");
    return true;
}

} // namespace Terrain3D
