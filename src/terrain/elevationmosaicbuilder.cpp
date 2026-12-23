#include "elevationmosaicbuilder.h"

#include <QMap>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Terrain3D {
namespace {

constexpr qsizetype MaximumMosaicSamples = 16LL * 1024LL * 1024LL;

QVector<int> orderedTileColumns(const QSet<int> &columns, int zoom)
{
    QVector<int> sorted;
    sorted.reserve(columns.size());
    for (int column : columns) sorted.append(column);
    std::sort(sorted.begin(), sorted.end());
    if (sorted.size() < 2) return sorted;

    const int count = 1 << zoom;
    if (sorted.constLast() - sorted.constFirst() <= count / 2) return sorted;
    int largestGap = -1;
    int gapIndex = -1;
    for (int i = 0; i < sorted.size(); ++i) {
        const int next = (i + 1 < sorted.size()) ? sorted.at(i + 1)
                                                  : sorted.constFirst() + count;
        const int gap = next - sorted.at(i);
        if (gap > largestGap) {
            largestGap = gap;
            gapIndex = i;
        }
    }

    // The complement of the largest gap is the narrowest contiguous X range.
    QVector<int> ordered;
    ordered.reserve(sorted.size());
    for (int offset = 1; offset <= sorted.size(); ++offset)
        ordered.append(sorted.at((gapIndex + offset) % sorted.size()));
    return ordered;
}

} // namespace

bool ElevationMosaicBuilder::build(const QVector<TerrainTileData> &tiles,
                                   ElevationRaster *mosaic, QString *error)
{
    if (!mosaic) {
        if (error) *error = QStringLiteral("Output elevation mosaic is null.");
        return false;
    }
    if (tiles.isEmpty()) {
        if (error) *error = QStringLiteral("No elevation tiles were supplied.");
        return false;
    }

    const int zoom = tiles.constFirst().key.zoom;
    if (zoom < 0 || zoom > 18) {
        if (error) *error = QStringLiteral("Elevation tile zoom is invalid.");
        return false;
    }

    QSet<int> columns;
    QSet<int> rows;
    QMap<quint64, const TerrainTileData *> byCoordinate;
    double pixelSpacingSum = 0.0;
    double pixelSpacingXSum = 0.0;
    double pixelSpacingYSum = 0.0;
    int pixelSpacingCount = 0;
    double nativeResolution = 0.0;
    bool allNativeResolutionKnown = true;
    QString providerId;
    QString datasetId;
    QString verticalDatum;
    ElevationRasterProjection projection = tiles.constFirst().raster.projection;
    const bool boundsDescribePixelArea = tiles.constFirst().raster.boundsDescribePixelArea;

    for (const TerrainTileData &tile : tiles) {
        const int tileCount = 1 << zoom;
        if (tile.key.zoom != zoom || tile.key.x < 0 || tile.key.x >= tileCount ||
            tile.key.y < 0 || tile.key.y >= tileCount ||
            !tile.raster.isValid() || tile.raster.width != 256 ||
            tile.raster.height != 256 || tile.raster.projection != projection ||
            tile.raster.boundsDescribePixelArea != boundsDescribePixelArea) {
            if (error) *error = QStringLiteral("Elevation mosaic contains an invalid, mixed-zoom, or incompatible pixel-interpretation tile.");
            return false;
        }
        const quint64 coordinate = (static_cast<quint64>(static_cast<quint32>(tile.key.y)) << 32) |
                                   static_cast<quint32>(tile.key.x);
        if (byCoordinate.contains(coordinate)) {
            if (error) *error = QStringLiteral("Elevation mosaic contains a duplicate tile.");
            return false;
        }
        byCoordinate.insert(coordinate, &tile);
        columns.insert(tile.key.x);
        rows.insert(tile.key.y);
        if (std::isfinite(tile.raster.pixelSpacingMeters) &&
            tile.raster.pixelSpacingMeters > 0.0) {
            pixelSpacingSum += tile.raster.pixelSpacingMeters;
            pixelSpacingXSum += tile.raster.pixelSpacingXmeters > 0.0
                ? tile.raster.pixelSpacingXmeters : tile.raster.pixelSpacingMeters;
            pixelSpacingYSum += tile.raster.pixelSpacingYmeters > 0.0
                ? tile.raster.pixelSpacingYmeters : tile.raster.pixelSpacingMeters;
            ++pixelSpacingCount;
        }
        if (tile.raster.nativeResolutionMeters > 0.0 &&
            std::isfinite(tile.raster.nativeResolutionMeters)) {
            nativeResolution = nativeResolution > 0.0
                ? qMax(nativeResolution, tile.raster.nativeResolutionMeters)
                : tile.raster.nativeResolutionMeters;
        } else {
            allNativeResolutionKnown = false;
        }
        if (providerId.isEmpty()) providerId = tile.raster.providerId;
        else if (providerId != tile.raster.providerId) providerId = QStringLiteral("mixed");
        if (datasetId.isEmpty()) datasetId = tile.raster.datasetId;
        else if (datasetId != tile.raster.datasetId) datasetId = QStringLiteral("mixed");
        if (verticalDatum.isEmpty()) verticalDatum = tile.raster.verticalDatum;
        else if (verticalDatum != tile.raster.verticalDatum) verticalDatum = QStringLiteral("mixed");
    }

    const QVector<int> orderedColumns = orderedTileColumns(columns, zoom);
    QVector<int> orderedRows;
    orderedRows.reserve(rows.size());
    for (int row : rows) orderedRows.append(row);
    std::sort(orderedRows.begin(), orderedRows.end());
    const int tileCount = 1 << zoom;
    for (int i = 1; i < orderedColumns.size(); ++i) {
        if (orderedColumns.at(i) != (orderedColumns.at(0) + i) % tileCount) {
            if (error) *error = QStringLiteral("Elevation tile columns are not geographically contiguous.");
            return false;
        }
    }
    for (int i = 1; i < orderedRows.size(); ++i) {
        if (orderedRows.at(i) != orderedRows.at(0) + i) {
            if (error) *error = QStringLiteral("Elevation tile rows are not geographically contiguous.");
            return false;
        }
    }
    const qsizetype expectedTiles = static_cast<qsizetype>(orderedColumns.size()) *
                                    orderedRows.size();
    if (expectedTiles != tiles.size()) {
        if (error) *error = QStringLiteral("Elevation tile set is not a complete rectangle.");
        return false;
    }
    const qsizetype width = static_cast<qsizetype>(orderedColumns.size()) * 256;
    const qsizetype height = static_cast<qsizetype>(orderedRows.size()) * 256;
    if (width * height > MaximumMosaicSamples ||
        width > std::numeric_limits<int>::max() || height > std::numeric_limits<int>::max()) {
        if (error) *error = QStringLiteral("Elevation mosaic exceeds the safe sample budget.");
        return false;
    }

    ElevationRaster built;
    built.projection = projection;
    built.width = static_cast<int>(width);
    built.height = static_cast<int>(height);
    built.boundsDescribePixelArea = boundsDescribePixelArea;
    built.elevationsMeters.resize(width * height);
    built.validSamples.resize(width * height);

    for (int row = 0; row < orderedRows.size(); ++row) {
        for (int column = 0; column < orderedColumns.size(); ++column) {
            const quint64 coordinate =
                (static_cast<quint64>(static_cast<quint32>(orderedRows.at(row))) << 32) |
                static_cast<quint32>(orderedColumns.at(column));
            const TerrainTileData *tile = byCoordinate.value(coordinate, nullptr);
            if (!tile) {
                if (error) *error = QStringLiteral("Elevation tile grid contains a missing tile.");
                return false;
            }
            for (int y = 0; y < 256; ++y) {
                const qsizetype sourceOffset = static_cast<qsizetype>(y) * 256;
                const qsizetype targetOffset =
                    static_cast<qsizetype>(row * 256 + y) * built.width + column * 256;
                for (int x = 0; x < 256; ++x) {
                    built.elevationsMeters[targetOffset + x] =
                        tile->raster.elevationsMeters.at(sourceOffset + x);
                    built.validSamples[targetOffset + x] =
                        tile->raster.validSamples.at(sourceOffset + x);
                }
            }
        }
    }

    const TerrainTileData *northWest = byCoordinate.value(
        (static_cast<quint64>(static_cast<quint32>(orderedRows.constFirst())) << 32) |
            static_cast<quint32>(orderedColumns.constFirst()), nullptr);
    const TerrainTileData *southEast = byCoordinate.value(
        (static_cast<quint64>(static_cast<quint32>(orderedRows.constLast())) << 32) |
            static_cast<quint32>(orderedColumns.constLast()), nullptr);
    if (!northWest || !southEast) {
        if (error) *error = QStringLiteral("Elevation mosaic boundary metadata is missing.");
        return false;
    }

    built.westLongitude = northWest->raster.westLongitude;
    built.northLatitude = northWest->raster.northLatitude;
    built.eastLongitude = southEast->raster.eastLongitude;
    built.southLatitude = southEast->raster.southLatitude;
    built.pixelSpacingMeters = pixelSpacingCount > 0
        ? pixelSpacingSum / pixelSpacingCount : 0.0;
    built.pixelSpacingXmeters = pixelSpacingCount > 0
        ? pixelSpacingXSum / pixelSpacingCount : 0.0;
    built.pixelSpacingYmeters = pixelSpacingCount > 0
        ? pixelSpacingYSum / pixelSpacingCount : 0.0;
    built.nativeResolutionMeters = allNativeResolutionKnown ? nativeResolution : 0.0;
    built.providerId = providerId;
    built.datasetId = datasetId;
    built.verticalDatum = verticalDatum;

    if (!built.isValid() || built.northLatitude <= built.southLatitude) {
        if (error) *error = QStringLiteral("Elevation mosaic metadata failed validation.");
        return false;
    }
    *mosaic = std::move(built);
    if (error) error->clear();
    return true;
}

} // namespace Terrain3D
