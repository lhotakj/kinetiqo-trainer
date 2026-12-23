#include "roadgeometrybuilder.h"

#include <QtMath>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Terrain3D {
namespace {

constexpr double EarthRadiusMeters = 6371008.8;
constexpr double DegreesToRadians = 0.01745329251994329577;

double normalizedLongitudeDelta(double longitude, double origin)
{
    double delta = longitude - origin;
    while (delta > 180.0) delta -= 360.0;
    while (delta < -180.0) delta += 360.0;
    return delta;
}

bool sampleDemAt(const ElevationRaster &raster, double latitude,
                 double longitude, float *elevation)
{
    if (!raster.isValid() || !elevation ||
        raster.northLatitude <= raster.southLatitude) return false;

    double longitudeSpan = raster.eastLongitude - raster.westLongitude;
    if (longitudeSpan < 0.0) longitudeSpan += 360.0;
    if (longitudeSpan <= 0.0 || longitudeSpan > 360.0 + 1e-8) return false;

    // Normalize the point into the raster's eastward longitude interval.
    // Do not fold a full-world raster at the 180-degree midpoint: doing so
    // maps valid positive longitudes back outside a [-180, 180] mosaic.
    const double rawLongitudeOffset = longitude - raster.westLongitude;
    double longitudeOffset = std::fmod(rawLongitudeOffset, 360.0);
    if (longitudeOffset < 0.0) longitudeOffset += 360.0;
    if (longitudeSpan >= 360.0 - 1e-8 &&
        rawLongitudeOffset >= -1e-8 && rawLongitudeOffset <= 360.0 + 1e-8) {
        longitudeOffset = qBound(0.0, rawLongitudeOffset, 360.0);
    }
    if (longitudeOffset < -1e-8 || longitudeOffset > longitudeSpan + 1e-8 ||
        latitude > raster.northLatitude + 1e-8 ||
        latitude < raster.southLatitude - 1e-8) return false;

    // GeoTIFF PixelIsArea bounds describe outer cell edges. Samples are
    // half a pixel inside those edges; other providers expose sample centres.
    const double sampleOffset = raster.boundsDescribePixelArea ? 0.5 : 0.0;
    const double x = qBound(0.0,
        longitudeOffset / longitudeSpan * raster.width - sampleOffset,
        static_cast<double>(raster.width - 1));
    double verticalFraction = 0.0;
    if (raster.projection == ElevationRasterProjection::WebMercator) {
        const double northMercator = std::asinh(std::tan(raster.northLatitude * DegreesToRadians));
        const double southMercator = std::asinh(std::tan(raster.southLatitude * DegreesToRadians));
        const double pointMercator = std::asinh(std::tan(latitude * DegreesToRadians));
        const double span = southMercator - northMercator;
        if (std::abs(span) < 1e-12) return false;
        verticalFraction = (pointMercator - northMercator) / span;
    } else {
        verticalFraction = (raster.northLatitude - latitude) /
                           (raster.northLatitude - raster.southLatitude);
    }
    const double ySampleOffset = raster.boundsDescribePixelArea ? 0.5 : 0.0;
    const double y = qBound(0.0,
        verticalFraction * raster.height - ySampleOffset,
        static_cast<double>(raster.height - 1));
    return raster.sampleBilinear(x, y, elevation);
}

double widthForSurface(RoadSurfaceType surface, const RoadGeometryOptions &options)
{
    switch (surface) {
    case RoadSurfaceType::Paved: return options.pavedWidthMeters;
    case RoadSurfaceType::Gravel: return options.gravelWidthMeters;
    case RoadSurfaceType::DirtTrail: return options.dirtTrailWidthMeters;
    case RoadSurfaceType::Unknown: return options.unknownWidthMeters;
    }
    return options.unknownWidthMeters;
}

struct CentrelinePoint {
    double x = 0.0;
    double y = 0.0;
    double elevation = 0.0;
    double distance = 0.0;
    int trackSegment = 0;
    bool segmentBreak = false;
};

} // namespace

bool RoadGeometry::isValid() const
{
    if (vertices.size() < 4 || indices.size() < 6 || indices.size() % 3 != 0 ||
        routeDistanceAtVertexMeters.size() != vertices.size() ||
        elevationSourceByPoint.size() * 2 != vertices.size()) return false;
    for (const QVector3D &vertex : vertices) {
        if (!std::isfinite(vertex.x()) || !std::isfinite(vertex.y()) ||
            !std::isfinite(vertex.z())) return false;
    }
    for (quint32 index : indices) {
        if (index >= static_cast<quint32>(vertices.size())) return false;
    }
    return std::isfinite(minimumRouteDistanceMeters) &&
           std::isfinite(maximumRouteDistanceMeters) &&
           maximumRouteDistanceMeters >= minimumRouteDistanceMeters;
}

bool RoadGeometryBuilder::build(const GpxRoute &route, const ElevationRaster &terrain,
                                const RoadGeometryOptions &options,
                                RoadGeometry *geometry, QString *error)
{
    if (!geometry) {
        if (error) *error = QStringLiteral("Output road geometry is null.");
        return false;
    }
    if (!route.isValid() || !terrain.isValid()) {
        if (error) *error = QStringLiteral("GPX route or elevation raster is invalid.");
        return false;
    }
    const double widths[] = {options.pavedWidthMeters, options.gravelWidthMeters,
                             options.dirtTrailWidthMeters, options.unknownWidthMeters};
    for (double width : widths) {
        if (!std::isfinite(width) || width <= 0.0 || width > 30.0) {
            if (error) *error = QStringLiteral("Road width settings are invalid.");
            return false;
        }
    }
    if (!std::isfinite(options.widthMultiplier) || options.widthMultiplier <= 0.0 ||
        options.widthMultiplier > 5.0 || !std::isfinite(options.roadLiftMeters) ||
        options.roadLiftMeters < 0.0 || options.roadLiftMeters > 5.0 ||
        !std::isfinite(options.gpxDemMismatchWarningMeters) ||
        options.gpxDemMismatchWarningMeters < 0.0) {
        if (error) *error = QStringLiteral("Road geometry options are invalid.");
        return false;
    }

    const double originLatitude = route.points.constFirst().latitude;
    const double originLongitude = route.points.constFirst().longitude;
    const double originCosine = std::cos(originLatitude * DegreesToRadians);
    QVector<CentrelinePoint> centreline;
    QVector<VisualElevationSource> elevationSources;
    centreline.reserve(route.points.size());
    elevationSources.reserve(route.points.size());
    int mismatchCount = 0;

    for (int i = 0; i < route.points.size(); ++i) {
        const RoutePoint &point = route.points.at(i);
        if (!std::isfinite(point.latitude) || !std::isfinite(point.longitude) ||
            point.latitude < -90.0 || point.latitude > 90.0 ||
            point.longitude < -180.0 || point.longitude > 180.0 ||
            !std::isfinite(point.distanceMeters) ||
            (i > 0 && point.distanceMeters + 1e-6 < route.points.at(i - 1).distanceMeters)) {
            if (error) *error = QStringLiteral("GPX route contains invalid coordinates or non-monotonic distance.");
            return false;
        }

        float demElevation = 0.0F;
        if (!sampleDemAt(terrain, point.latitude, point.longitude, &demElevation)) {
            if (error) *error = QStringLiteral("Elevation raster does not cover route point %1.").arg(i);
            return false;
        }

        const bool reliableGpxElevation = point.hasElevation &&
            !point.elevationInterpolated && std::isfinite(point.filteredElevationMeters);
        double visualElevation = demElevation;
        VisualElevationSource source = VisualElevationSource::Dem;
        if (reliableGpxElevation) {
            visualElevation = point.filteredElevationMeters;
            source = VisualElevationSource::Gpx;
            if (qAbs(visualElevation - demElevation) > options.gpxDemMismatchWarningMeters)
                ++mismatchCount;
        }
        const double deltaLongitude = normalizedLongitudeDelta(point.longitude, originLongitude);
        const double x = EarthRadiusMeters * originCosine *
                         deltaLongitude * DegreesToRadians;
        const double y = EarthRadiusMeters *
                         (point.latitude - originLatitude) * DegreesToRadians;
        centreline.append({x, y, visualElevation, point.distanceMeters,
                           point.trackSegment, point.segmentBreak});
        elevationSources.append(source);
    }

    if (options.smoothCentreline && centreline.size() >= 3) {
        QVector<CentrelinePoint> smoothed = centreline;
        for (int i = 1; i + 1 < centreline.size(); ++i) {
            const CentrelinePoint &previous = centreline.at(i - 1);
            const CentrelinePoint &current = centreline.at(i);
            const CentrelinePoint &next = centreline.at(i + 1);
            if (current.segmentBreak || next.segmentBreak ||
                previous.trackSegment != current.trackSegment ||
                current.trackSegment != next.trackSegment) continue;
            smoothed[i].x = previous.x * 0.25 + current.x * 0.5 + next.x * 0.25;
            smoothed[i].y = previous.y * 0.25 + current.y * 0.5 + next.y * 0.25;
        }
        centreline = std::move(smoothed);
    }

    RoadGeometry built;
    built.elevationSourceByPoint = elevationSources;
    built.gpxDemMismatchCount = mismatchCount;
    built.minimumRouteDistanceMeters = centreline.constFirst().distance;
    built.maximumRouteDistanceMeters = centreline.constLast().distance;
    const int pointCount = static_cast<int>(centreline.size());
    built.vertices.reserve(pointCount * 2);
    built.routeDistanceAtVertexMeters.reserve(pointCount * 2);
    built.indices.reserve(qMax(0, pointCount - 1) * 6);

    for (int i = 0; i < pointCount; ++i) {
        const CentrelinePoint &point = centreline.at(i);
        int previousIndex = i - 1;
        int nextIndex = i + 1;
        if (previousIndex < 0 || centreline.at(previousIndex).segmentBreak ||
            centreline.at(previousIndex).trackSegment != point.trackSegment) previousIndex = i;
        if (nextIndex >= centreline.size() || centreline.at(nextIndex).segmentBreak ||
            centreline.at(nextIndex).trackSegment != point.trackSegment) nextIndex = i;

        double tangentX = centreline.at(nextIndex).x - centreline.at(previousIndex).x;
        double tangentY = centreline.at(nextIndex).y - centreline.at(previousIndex).y;
        double tangentLength = std::hypot(tangentX, tangentY);
        if (tangentLength < 1e-6) {
            if (error) *error = QStringLiteral("Route contains a degenerate visual road segment at point %1.").arg(i);
            return false;
        }
        tangentX /= tangentLength;
        tangentY /= tangentLength;

        const auto surfaceIt = options.surfaceByTrackSegment.constFind(point.trackSegment);
        const RoadSurfaceType surface = surfaceIt == options.surfaceByTrackSegment.cend()
            ? RoadSurfaceType::Unknown : surfaceIt.value();
        const double halfWidth = widthForSurface(surface, options) *
                                 options.widthMultiplier * 0.5;
        const double perpendicularX = -tangentY;
        const double perpendicularY = tangentX;
        const float roadElevation = static_cast<float>(point.elevation + options.roadLiftMeters);
        const QVector3D left(static_cast<float>(point.x + perpendicularX * halfWidth),
                             static_cast<float>(point.y + perpendicularY * halfWidth),
                             roadElevation);
        const QVector3D right(static_cast<float>(point.x - perpendicularX * halfWidth),
                              static_cast<float>(point.y - perpendicularY * halfWidth),
                              roadElevation);
        built.vertices.append(left);
        built.vertices.append(right);
        built.routeDistanceAtVertexMeters.append(point.distance);
        built.routeDistanceAtVertexMeters.append(point.distance);
    }

    for (int i = 0; i + 1 < pointCount; ++i) {
        const CentrelinePoint &next = centreline.at(i + 1);
        if (next.segmentBreak || next.trackSegment != centreline.at(i).trackSegment) continue;
        const quint32 leftA = static_cast<quint32>(i * 2);
        const quint32 rightA = leftA + 1;
        const quint32 leftB = leftA + 2;
        const quint32 rightB = leftA + 3;
        built.indices << leftA << rightA << leftB
                      << rightA << rightB << leftB;
    }

    if (!built.isValid()) {
        if (error) *error = QStringLiteral("GPX route did not produce a valid continuous road mesh.");
        return false;
    }
    *geometry = std::move(built);
    if (error) error->clear();
    return true;
}

} // namespace Terrain3D
