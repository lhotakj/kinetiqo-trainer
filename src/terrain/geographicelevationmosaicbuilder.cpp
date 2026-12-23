#include "geographicelevationmosaicbuilder.h"

#include <QtMath>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <limits>

namespace Terrain3D {
namespace {

constexpr qsizetype MaximumGeographicMosaicSamples = 16LL * 1024LL * 1024LL;
constexpr int MaximumGeographicSources = 64;
constexpr double CoordinateEpsilon = 1e-8;

struct SourceRaster {
    const TerrainTileData *tile = nullptr;
    double longitudeOffset = 0.0;
    double west = 0.0;
    double east = 0.0;
    double north = 0.0;
    double south = 0.0;
    double pixelX = 0.0;
    double pixelY = 0.0;
    double resolutionMeters = 0.0;
    QString identity;
};

struct SampleCandidate {
    float elevation = 0.0F;
    double resolutionMeters = 0.0;
    QString identity;
    QString providerId;
    QString datasetId;
    int tileX = 0;
    int tileY = 0;
};

double longitudeOffsetFor(double longitude, double reference)
{
    double adjusted = longitude;
    while (adjusted - reference > 180.0) adjusted -= 360.0;
    while (adjusted - reference < -180.0) adjusted += 360.0;
    return adjusted - longitude;
}

bool sampleSource(const SourceRaster &source, double longitude,
                  double latitude, float *elevation)
{
    if (!source.tile || !elevation) return false;
    const ElevationRaster &raster = source.tile->raster;
    const double localLongitude = longitude - source.longitudeOffset;
    const double x = (localLongitude - raster.westLongitude) / source.pixelX;
    const double y = (raster.northLatitude - latitude) / source.pixelY;
    if (!std::isfinite(x) || !std::isfinite(y) ||
        x < -CoordinateEpsilon || y < -CoordinateEpsilon ||
        x > raster.width - 1.0 + CoordinateEpsilon ||
        y > raster.height - 1.0 + CoordinateEpsilon) return false;

    const double clampedX = qBound(0.0, x, static_cast<double>(raster.width - 1));
    const double clampedY = qBound(0.0, y, static_cast<double>(raster.height - 1));
    const int x0 = qFloor(clampedX);
    const int y0 = qFloor(clampedY);
    const int x1 = qMin(x0 + 1, raster.width - 1);
    const int y1 = qMin(y0 + 1, raster.height - 1);
    const double tx = clampedX - x0;
    const double ty = clampedY - y0;
    const int xs[4] = {x0, x1, x0, x1};
    const int ys[4] = {y0, y0, y1, y1};
    const double weights[4] = {
        (1.0 - tx) * (1.0 - ty), tx * (1.0 - ty),
        (1.0 - tx) * ty, tx * ty
    };
    double sum = 0.0;
    double weightSum = 0.0;
    for (int i = 0; i < 4; ++i) {
        if (weights[i] <= 1e-12) continue;
        const qsizetype index = static_cast<qsizetype>(ys[i]) * raster.width + xs[i];
        if (index < 0 || index >= raster.elevationsMeters.size() ||
            index >= raster.validSamples.size() || !raster.validSamples.at(index) ||
            !std::isfinite(raster.elevationsMeters.at(index))) return false;
        sum += weights[i] * raster.elevationsMeters.at(index);
        weightSum += weights[i];
    }
    if (weightSum < 1.0 - 1e-9) return false;
    *elevation = static_cast<float>(sum / weightSum);
    return std::isfinite(*elevation);
}

double metresPerDegreeLongitude(double latitude)
{
    const double radians = qDegreesToRadians(latitude);
    return 111412.84 * std::cos(radians)
         - 93.5 * std::cos(3.0 * radians)
         + 0.118 * std::cos(5.0 * radians);
}

double metresPerDegreeLatitude(double latitude)
{
    const double radians = qDegreesToRadians(latitude);
    return 111132.92
         - 559.82 * std::cos(2.0 * radians)
         + 1.175 * std::cos(4.0 * radians)
         - 0.0023 * std::cos(6.0 * radians);
}

} // namespace

bool GeographicElevationMosaicBuilder::build(
    const QVector<TerrainTileData> &rasters,
    const GeographicBounds &requestedBounds,
    ElevationRaster *mosaic,
    GeographicElevationMosaicDiagnostics *diagnostics,
    QString *error)
{
    // Diagnostics are output parameters: never leave stale success data behind
    // when a caller reuses the structure for a later failed build.
    if (diagnostics) *diagnostics = {};
    if (!mosaic || rasters.isEmpty() || !requestedBounds.isValid() ||
        rasters.size() > MaximumGeographicSources) {
        if (error) *error = QStringLiteral("Geographic mosaic inputs are empty, invalid, or exceed the source limit.");
        return false;
    }

    const double requestWest = requestedBounds.westLongitude;
    double requestEast = requestedBounds.eastLongitude;
    if (requestEast < requestWest) requestEast += 360.0;
    if (requestEast - requestWest > 180.0 + CoordinateEpsilon) {
        if (error) *error = QStringLiteral("Geographic mosaic longitude corridor is not the minimal antimeridian arc.");
        return false;
    }

    QVector<SourceRaster> sources;
    sources.reserve(rasters.size());
    QSet<QString> sourceKeys;
    QString verticalDatum;
    QString providerId;
    QString datasetId;
    double minimumWest = std::numeric_limits<double>::max();
    double maximumEast = std::numeric_limits<double>::lowest();
    double minimumSouth = std::numeric_limits<double>::max();
    double maximumNorth = std::numeric_limits<double>::lowest();
    double finestPixelX = std::numeric_limits<double>::max();
    double finestPixelY = std::numeric_limits<double>::max();
    double finestResolution = std::numeric_limits<double>::max();
    double coarsestResolution = 0.0;

    for (const TerrainTileData &tile : rasters) {
        const ElevationRaster &raster = tile.raster;
        const QString tileIdentity = QStringLiteral("%1/%2/%3")
            .arg(tile.key.zoom).arg(tile.key.x).arg(tile.key.y);
        if (sourceKeys.contains(tileIdentity) || !raster.isValid() ||
            raster.projection != ElevationRasterProjection::Geographic ||
            !raster.hasGeoTransform || raster.horizontalCrsCode != 4326 ||
            raster.providerId.trimmed().isEmpty() || raster.datasetId.trimmed().isEmpty() ||
            raster.horizontalCrs != QLatin1String("EPSG:4326") ||
            raster.horizontalUnits != QLatin1String("degree") ||
            raster.verticalDatum.trimmed().isEmpty() ||
            qAbs(raster.geoTransform[2]) > 1e-12 ||
            qAbs(raster.geoTransform[4]) > 1e-12 ||
            raster.geoTransform[1] <= 0.0 || raster.geoTransform[5] >= 0.0) {
            if (error) *error = QStringLiteral("Geographic mosaic contains a duplicate, invalid, or unsupported raster.");
            return false;
        }
        sourceKeys.insert(tileIdentity);
        if (verticalDatum.isEmpty()) verticalDatum = raster.verticalDatum;
        else if (verticalDatum != raster.verticalDatum) {
            if (error) *error = QStringLiteral("Geographic mosaic refuses to mix vertical datums (%1 and %2).")
                                    .arg(verticalDatum, raster.verticalDatum);
            return false;
        }
        if (providerId.isEmpty()) providerId = raster.providerId;
        else if (providerId != raster.providerId) providerId = QStringLiteral("mixed");
        if (datasetId.isEmpty()) datasetId = raster.datasetId;
        else if (datasetId != raster.datasetId) datasetId = QStringLiteral("mixed");

        const double pixelX = raster.geoTransform[1];
        const double pixelY = -raster.geoTransform[5];
        const double areaOffset = raster.pixelIsArea ? 0.5 : 0.0;
        const double expectedWest = raster.geoTransform[0] + areaOffset * pixelX;
        const double expectedNorth = raster.geoTransform[3] - areaOffset * pixelY;
        const double expectedEast = expectedWest + (raster.width - 1) * pixelX;
        const double expectedSouth = expectedNorth - (raster.height - 1) * pixelY;
        if (qAbs(expectedWest - raster.westLongitude) > pixelX * 0.02 + 1e-9 ||
            qAbs(expectedNorth - raster.northLatitude) > pixelY * 0.02 + 1e-9 ||
            qAbs(expectedEast - raster.eastLongitude) > pixelX * 0.02 + 1e-9 ||
            qAbs(expectedSouth - raster.southLatitude) > pixelY * 0.02 + 1e-9) {
            if (error) *error = QStringLiteral("Geographic raster affine transform disagrees with its sample-centre bounds.");
            return false;
        }

        const double offset = longitudeOffsetFor(raster.westLongitude, requestWest);
        SourceRaster source;
        source.tile = &tile;
        source.longitudeOffset = offset;
        source.west = raster.westLongitude + offset;
        source.east = source.west + (raster.width - 1) * pixelX;
        source.north = raster.northLatitude;
        source.south = source.north - (raster.height - 1) * pixelY;
        source.pixelX = pixelX;
        source.pixelY = pixelY;
        if (raster.nativeResolutionMeters > 0.0) {
            source.resolutionMeters = raster.nativeResolutionMeters;
        } else if (raster.pixelSpacingXmeters > 0.0 &&
                   raster.pixelSpacingYmeters > 0.0) {
            source.resolutionMeters = std::sqrt(
                raster.pixelSpacingXmeters * raster.pixelSpacingYmeters);
        } else {
            if (error) *error = QStringLiteral("Geographic raster has no native resolution or axis spacing.");
            return false;
        }
        source.identity = raster.providerId + QLatin1Char('/') + raster.datasetId;
        if (!std::isfinite(source.resolutionMeters) || source.resolutionMeters <= 0.0) {
            if (error) *error = QStringLiteral("Geographic raster has no valid native resolution metadata.");
            return false;
        }

        minimumWest = qMin(minimumWest, source.west);
        maximumEast = qMax(maximumEast, source.east);
        minimumSouth = qMin(minimumSouth, source.south);
        maximumNorth = qMax(maximumNorth, source.north);
        if (pixelX < finestPixelX) finestPixelX = pixelX;
        if (pixelY < finestPixelY) finestPixelY = pixelY;
        finestResolution = qMin(finestResolution, source.resolutionMeters);
        coarsestResolution = qMax(coarsestResolution, source.resolutionMeters);
        sources.append(source);
    }

    // Download completion order is nondeterministic. Sort sources before
    // selecting grid anchors so equivalent inputs always produce identical grids.
    std::sort(sources.begin(), sources.end(),
        [](const SourceRaster &left, const SourceRaster &right) {
            if (left.tile->key.zoom != right.tile->key.zoom)
                return left.tile->key.zoom < right.tile->key.zoom;
            if (left.tile->key.y != right.tile->key.y)
                return left.tile->key.y < right.tile->key.y;
            return left.tile->key.x < right.tile->key.x;
        });

    // Use the globally anchored sample grid of the finest input spacing on
    // each axis. Coarser or differently aligned sources are bilinearly sampled.
    const SourceRaster *xAnchor = nullptr;
    const SourceRaster *yAnchor = nullptr;
    for (const SourceRaster &source : sources) {
        if (!xAnchor || source.pixelX < xAnchor->pixelX) xAnchor = &source;
        if (!yAnchor || source.pixelY < yAnchor->pixelY) yAnchor = &source;
    }
    if (!xAnchor || !yAnchor) {
        if (error) *error = QStringLiteral("Geographic mosaic could not select a native grid.");
        return false;
    }

    const double clipWest = qMax(requestWest, minimumWest);
    const double clipEast = qMin(requestEast, maximumEast);
    const double clipSouth = qMax(requestedBounds.southLatitude, minimumSouth);
    const double clipNorth = qMin(requestedBounds.northLatitude, maximumNorth);
    if (clipEast <= clipWest || clipNorth <= clipSouth) {
        if (error) *error = QStringLiteral("Copernicus rasters do not intersect the requested geographic corridor.");
        return false;
    }

    const double anchorX = xAnchor->west -
        std::floor(xAnchor->west / finestPixelX) * finestPixelX;
    const double anchorY = yAnchor->north -
        std::floor(yAnchor->north / finestPixelY) * finestPixelY;
    const double gridWest = anchorX +
        std::ceil((clipWest - anchorX) / finestPixelX - 1e-8) * finestPixelX;
    const double gridEast = anchorX +
        std::floor((clipEast - anchorX) / finestPixelX + 1e-8) * finestPixelX;
    const double gridNorth = anchorY +
        std::floor((clipNorth - anchorY) / finestPixelY + 1e-8) * finestPixelY;
    const double gridSouth = anchorY +
        std::ceil((clipSouth - anchorY) / finestPixelY - 1e-8) * finestPixelY;
    if (gridEast <= gridWest || gridNorth <= gridSouth ||
        gridWest - requestWest > finestPixelX * 1.05 ||
        requestEast - gridEast > finestPixelX * 1.05 ||
        requestedBounds.northLatitude - gridNorth > finestPixelY * 1.05 ||
        gridSouth - requestedBounds.southLatitude > finestPixelY * 1.05) {
        if (error) *error = QStringLiteral("Copernicus mosaic does not provide complete sample coverage for the requested corridor.");
        return false;
    }

    const qint64 width64 = static_cast<qint64>(
        std::floor((gridEast - gridWest) / finestPixelX + 1e-8)) + 1;
    const qint64 height64 = static_cast<qint64>(
        std::floor((gridNorth - gridSouth) / finestPixelY + 1e-8)) + 1;
    if (width64 < 2 || height64 < 2 ||
        width64 > std::numeric_limits<int>::max() ||
        height64 > std::numeric_limits<int>::max() ||
        width64 * height64 > MaximumGeographicMosaicSamples) {
        if (error) *error = QStringLiteral("Geographic mosaic exceeds the safe output sample budget.");
        return false;
    }

    ElevationRaster built;
    built.width = static_cast<int>(width64);
    built.height = static_cast<int>(height64);
    built.projection = ElevationRasterProjection::Geographic;
    built.elevationsMeters.resize(static_cast<qsizetype>(width64 * height64));
    built.validSamples.fill(0, static_cast<qsizetype>(width64 * height64));
    built.westLongitude = gridWest;
    built.eastLongitude = gridWest + (width64 - 1) * finestPixelX;
    built.northLatitude = gridNorth;
    built.southLatitude = gridNorth - (height64 - 1) * finestPixelY;
    built.pixelIsArea = false;
    built.hasGeoTransform = true;
    built.geoTransform = {built.westLongitude, finestPixelX, 0.0,
                          built.northLatitude, 0.0, -finestPixelY};
    built.horizontalCrs = QStringLiteral("EPSG:4326");
    built.horizontalCrsCode = 4326;
    built.horizontalUnits = QStringLiteral("degree");
    built.verticalDatum = verticalDatum;
    built.providerId = providerId;
    built.datasetId = datasetId;
    const double centreLatitude = (built.northLatitude + built.southLatitude) * 0.5;
    built.pixelSpacingXmeters = finestPixelX * metresPerDegreeLongitude(centreLatitude);
    built.pixelSpacingYmeters = finestPixelY * metresPerDegreeLatitude(centreLatitude);
    built.pixelSpacingMeters = std::sqrt(
        built.pixelSpacingXmeters * built.pixelSpacingYmeters);
    // This raster can contain samples resampled from coarser inputs. Report the
    // coarsest contributing native source resolution conservatively so callers
    // never mistake the fine output grid spacing for uniformly native detail.
    built.nativeResolutionMeters = coarsestResolution;
    built.sampleScale = 1.0;
    built.sampleOffset = 0.0;

    int reconciledSamples = 0;
    for (int y = 0; y < built.height; ++y) {
        const double latitude = built.northLatitude - y * finestPixelY;
        for (int x = 0; x < built.width; ++x) {
            const double longitude = built.westLongitude + x * finestPixelX;
            QVector<SampleCandidate> candidates;
            candidates.reserve(sources.size());
            for (const SourceRaster &source : sources) {
                float value = 0.0F;
                if (!sampleSource(source, longitude, latitude, &value)) continue;
                const ElevationRaster &raster = source.tile->raster;
                candidates.append({value, source.resolutionMeters, source.identity,
                                   raster.providerId, raster.datasetId,
                                   source.tile->key.x, source.tile->key.y});
            }
            if (candidates.isEmpty()) {
                if (error) *error = QStringLiteral("Geographic mosaic contains an uncovered or NoData sample at (%1, %2).")
                                        .arg(longitude, 0, 'f', 8)
                                        .arg(latitude, 0, 'f', 8);
                return false;
            }
            std::sort(candidates.begin(), candidates.end(),
                [](const SampleCandidate &left, const SampleCandidate &right) {
                    if (left.resolutionMeters != right.resolutionMeters)
                        return left.resolutionMeters < right.resolutionMeters;
                    if (left.identity != right.identity) return left.identity < right.identity;
                    if (left.tileY != right.tileY) return left.tileY < right.tileY;
                    return left.tileX < right.tileX;
                });

            const double bestResolution = candidates.constFirst().resolutionMeters;
            const QString bestIdentity = candidates.constFirst().identity;
            double sum = candidates.constFirst().elevation;
            int sameSourceOverlaps = 1;
            double minimumValue = candidates.constFirst().elevation;
            double maximumValue = candidates.constFirst().elevation;
            for (int i = 1; i < candidates.size(); ++i) {
                const SampleCandidate &candidate = candidates.at(i);
                if (qAbs(candidate.resolutionMeters - bestResolution) > 1e-6 ||
                    candidate.identity != bestIdentity) break;
                sum += candidate.elevation;
                minimumValue = qMin(minimumValue, static_cast<double>(candidate.elevation));
                maximumValue = qMax(maximumValue, static_cast<double>(candidate.elevation));
                ++sameSourceOverlaps;
            }
            if (sameSourceOverlaps > 1) {
                if (maximumValue - minimumValue > 8.0) {
                    if (error) *error = QStringLiteral("Copernicus overlap seam differs by %1 m at (%2, %3), exceeding the 8 m reconciliation tolerance.")
                                            .arg(maximumValue - minimumValue, 0, 'f', 2)
                                            .arg(longitude, 0, 'f', 8)
                                            .arg(latitude, 0, 'f', 8);
                    return false;
                }
                sum = 0.0;
                for (int i = 0; i < sameSourceOverlaps; ++i)
                    sum += candidates.at(i).elevation;
                ++reconciledSamples;
            }
            const qsizetype index = static_cast<qsizetype>(y) * built.width + x;
            built.elevationsMeters[index] = static_cast<float>(sum / sameSourceOverlaps);
            built.validSamples[index] = 1;
        }
    }

    if (!built.isValid()) {
        if (error) *error = QStringLiteral("Geographic elevation mosaic failed normalized raster validation.");
        return false;
    }
    if (diagnostics) {
        diagnostics->sourceCount = sources.size();
        diagnostics->mixedResolutionSourceCount = 0;
        for (const SourceRaster &source : sources) {
            if (source.resolutionMeters > finestResolution * 1.001)
                ++diagnostics->mixedResolutionSourceCount;
        }
        diagnostics->reconciledOverlapSamples = reconciledSamples;
        diagnostics->finestNativeResolutionMeters = finestResolution;
        diagnostics->coarsestNativeResolutionMeters = coarsestResolution;
    }
    *mosaic = std::move(built);
    if (error) error->clear();
    return true;
}

} // namespace Terrain3D
