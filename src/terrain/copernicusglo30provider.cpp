#include "copernicusglo30provider.h"

#include "copernicusglo30cogadapter.h"

#include <QtMath>
#include <algorithm>
#include <cmath>
#include <utility>

namespace Terrain3D {
namespace {
constexpr int MaximumCellsPerRequest = 10000;

int longitudeCell(double longitude)
{
    // +180 belongs to the final geocell rather than a nonexistent 180..181 cell.
    return qBound(0, static_cast<int>(std::floor(std::min(longitude, 179.999999999) + 180.0)), 359);
}

int latitudeCell(double latitude)
{
    // Tile keys encode the integer south edge of a one-degree cell.
    return qBound(-90, static_cast<int>(std::floor(std::min(latitude, 89.999999999))), 89);
}

QString latitudeToken(int south)
{
    const QChar hemisphere = south < 0 ? QLatin1Char('S') : QLatin1Char('N');
    return QStringLiteral("%1%2_00")
        .arg(hemisphere)
        .arg(qAbs(south), 2, 10, QLatin1Char('0'));
}

QString longitudeToken(int west)
{
    const QChar hemisphere = west < 0 ? QLatin1Char('W') : QLatin1Char('E');
    return QStringLiteral("%1%2_00")
        .arg(hemisphere)
        .arg(qAbs(west), 3, 10, QLatin1Char('0'));
}
} // namespace

CopernicusGlo30Provider::CopernicusGlo30Provider(QString baseUrl)
    : m_baseUrl(std::move(baseUrl))
{
    while (m_baseUrl.endsWith(QLatin1Char('/'))) m_baseUrl.chop(1);
}

QString CopernicusGlo30Provider::providerId() const
{
    return QStringLiteral("copernicus-glo30");
}

QString CopernicusGlo30Provider::datasetId() const
{
    return QStringLiteral("COP-DEM_GLO-30-DGED");
}

QString CopernicusGlo30Provider::attribution() const
{
    return CopernicusGlo30CogAdapter::attribution();
}

QString CopernicusGlo30Provider::licenceUrl() const
{
    return CopernicusGlo30CogAdapter::licenceUrl();
}

bool CopernicusGlo30Provider::isValidKey(const TerrainTileKey &key)
{
    return key.zoom == 0 && key.x >= 0 && key.x <= 359 &&
           key.y >= 0 && key.y <= 179;
}

QString CopernicusGlo30Provider::tileName(const TerrainTileKey &key)
{
    if (!isValidKey(key)) return {};
    const int westLongitude = key.x - 180;
    const int southLatitude = 89 - key.y;
    return QStringLiteral("Copernicus_DSM_COG_10_%1_%2_DEM")
        .arg(latitudeToken(southLatitude), longitudeToken(westLongitude));
}

QVector<TerrainTileKey> CopernicusGlo30Provider::tilesForBounds(
    const GeographicBounds &bounds, int zoom) const
{
    if (!bounds.isValid() || zoom != 0 ||
        bounds.southLatitude < -90.0 || bounds.northLatitude > 90.0)
        return {};

    const int south = latitudeCell(bounds.southLatitude);
    const int north = latitudeCell(bounds.northLatitude);
    const int west = longitudeCell(bounds.westLongitude);
    const int east = longitudeCell(bounds.eastLongitude);
    QVector<int> longitudeCells;
    if (bounds.westLongitude <= bounds.eastLongitude) {
        for (int x = west; x <= east; ++x) longitudeCells.append(x);
    } else {
        for (int x = west; x < 360; ++x) longitudeCells.append(x);
        for (int x = 0; x <= east; ++x) longitudeCells.append(x);
    }
    const qint64 count = static_cast<qint64>(longitudeCells.size()) *
                         (north - south + 1);
    if (count <= 0 || count > MaximumCellsPerRequest) return {};

    QVector<TerrainTileKey> result;
    result.reserve(static_cast<qsizetype>(count));
    for (int latitude = south; latitude <= north; ++latitude) {
        const int row = 89 - latitude;
        for (int column : longitudeCells)
            result.append({0, column, row});
    }
    return result;
}

QUrl CopernicusGlo30Provider::tileUrl(const TerrainTileKey &key) const
{
    const QString name = tileName(key);
    if (name.isEmpty() || m_baseUrl.isEmpty()) return {};
    const QString path = QStringLiteral("%1/%2/%2.tif").arg(m_baseUrl, name);
    const QUrl url(path);
    if (!url.isValid() || url.scheme() != QLatin1String("https") ||
        url.host().isEmpty()) return {};
    return url;
}

bool CopernicusGlo30Provider::decodeTile(const QByteArray &bytes,
                                         const TerrainTileKey &key,
                                         ElevationRaster *raster,
                                         QString *error) const
{
    if (!raster || !isValidKey(key)) {
        if (error) *error = QStringLiteral("Copernicus GLO-30 tile key or output raster is invalid.");
        return false;
    }
    ElevationRaster decoded;
    if (!CopernicusGlo30CogAdapter::decodeCog(bytes, &decoded, error))
        return false;

    const double west = static_cast<double>(key.x - 180);
    const double south = static_cast<double>(89 - key.y);
    const double east = west + 1.0;
    const double north = south + 1.0;
    constexpr double CoordinateTolerance = 0.02;
    if (decoded.providerId != providerId() || decoded.datasetId != datasetId() ||
        decoded.horizontalCrsCode != 4326 ||
        decoded.verticalDatum != QLatin1String("EGM2008") ||
        decoded.westLongitude < west - CoordinateTolerance ||
        decoded.eastLongitude > east + CoordinateTolerance ||
        decoded.southLatitude < south - CoordinateTolerance ||
        decoded.northLatitude > north + CoordinateTolerance) {
        if (error) *error = QStringLiteral(
            "Downloaded GeoTIFF provenance or georeferenced extent does not match the requested GLO-30 geocell.");
        return false;
    }
    *raster = std::move(decoded);
    if (error) error->clear();
    return true;
}

qint64 CopernicusGlo30Provider::maximumDownloadBytes() const
{
    return MaximumCogBytes;
}

} // namespace Terrain3D
