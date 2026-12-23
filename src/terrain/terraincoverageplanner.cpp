#include "terraincoverageplanner.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <QtMath>

namespace Terrain3D {
namespace {

constexpr double LatitudeMetersPerDegree = 111132.0;
constexpr double LongitudeMetersPerDegreeAtEquator = 111320.0;
constexpr double WebMercatorLatitudeLimit = 85.0511287798066;

double normalizeLongitude(double longitude)
{
    double normalized = std::fmod(longitude + 180.0, 360.0);
    if (normalized < 0.0) normalized += 360.0;
    return normalized - 180.0;
}

bool minimalLongitudeArc(const QVector<double> &longitudes,
                         double *west, double *east)
{
    if (longitudes.isEmpty() || !west || !east) return false;
    QVector<double> sorted;
    sorted.reserve(longitudes.size());
    for (double longitude : longitudes) {
        if (!std::isfinite(longitude) || longitude < -180.0 || longitude > 180.0)
            return false;
        double value = longitude + 180.0;
        if (value >= 360.0) value = 0.0;
        sorted.append(value);
    }
    std::sort(sorted.begin(), sorted.end());

    double largestGap = -1.0;
    int gapIndex = -1;
    for (int i = 0; i < sorted.size(); ++i) {
        const double current = sorted.at(i);
        const double next = (i + 1 < sorted.size()) ? sorted.at(i + 1)
                                                     : sorted.constFirst() + 360.0;
        const double gap = next - current;
        if (gap > largestGap) {
            largestGap = gap;
            gapIndex = i;
        }
    }

    const int startIndex = (gapIndex + 1) % sorted.size();
    *west = normalizeLongitude(sorted.at(startIndex) - 180.0);
    *east = normalizeLongitude(sorted.at(gapIndex) - 180.0);
    return true;
}

} // namespace

bool TerrainCoveragePlanner::build(const GpxRoute &route,
                                   double corridorHalfWidthMeters,
                                   int zoom, const ITerrainProvider &provider,
                                   TerrainCoveragePlan *plan, QString *error)
{
    if (!plan) {
        if (error) *error = QStringLiteral("Output terrain coverage plan is null.");
        return false;
    }
    if (!route.isValid() || !std::isfinite(corridorHalfWidthMeters) ||
        corridorHalfWidthMeters <= 0.0 || corridorHalfWidthMeters > 100000.0) {
        if (error) *error = QStringLiteral("Route or corridor width is invalid.");
        return false;
    }

    double south = 90.0;
    double north = -90.0;
    double meanLatitude = 0.0;
    QVector<double> longitudes;
    longitudes.reserve(route.points.size());
    for (const RoutePoint &point : route.points) {
        if (!std::isfinite(point.latitude) || !std::isfinite(point.longitude) ||
            point.latitude < -90.0 || point.latitude > 90.0 ||
            point.longitude < -180.0 || point.longitude > 180.0) {
            if (error) *error = QStringLiteral("Route contains invalid geographic coordinates.");
            return false;
        }
        south = qMin(south, point.latitude);
        north = qMax(north, point.latitude);
        meanLatitude += point.latitude;
        longitudes.append(point.longitude);
    }
    meanLatitude /= route.points.size();
    if (qAbs(meanLatitude) > WebMercatorLatitudeLimit) {
        if (error) *error = QStringLiteral("Route is outside the supported Web Mercator latitude range.");
        return false;
    }

    const double latitudePadding = corridorHalfWidthMeters / LatitudeMetersPerDegree;
    // Use the greatest absolute route latitude (including the corridor) so
    // longitude expansion remains conservative on routes spanning large
    // north/south ranges.
    const double maximumAbsoluteLatitude = qMin(WebMercatorLatitudeLimit,
        qMax(qAbs(south - latitudePadding), qAbs(north + latitudePadding)));
    const double cosine = qMax(0.01,
        std::cos(qDegreesToRadians(maximumAbsoluteLatitude)));
    const double longitudePadding = qMin(180.0,
        corridorHalfWidthMeters / (LongitudeMetersPerDegreeAtEquator * cosine));

    double west = 0.0;
    double east = 0.0;
    if (!minimalLongitudeArc(longitudes, &west, &east)) {
        if (error) *error = QStringLiteral("Could not calculate the route longitude extent.");
        return false;
    }
    west = normalizeLongitude(west - longitudePadding);
    east = normalizeLongitude(east + longitudePadding);

    GeographicBounds bounds;
    bounds.westLongitude = west;
    bounds.eastLongitude = east;
    bounds.southLatitude = qMax(-WebMercatorLatitudeLimit, south - latitudePadding);
    bounds.northLatitude = qMin(WebMercatorLatitudeLimit, north + latitudePadding);

    const QVector<TerrainTileKey> tiles = provider.tilesForBounds(bounds, zoom);
    if (tiles.isEmpty()) {
        if (error) *error = QStringLiteral("Provider returned no tiles for the planned route corridor.");
        return false;
    }

    TerrainCoveragePlan result;
    result.bounds = bounds;
    result.elevationTiles = tiles;
    result.corridorHalfWidthMeters = corridorHalfWidthMeters;
    result.zoom = zoom;
    *plan = std::move(result);
    if (error) error->clear();
    return true;
}

} // namespace Terrain3D
