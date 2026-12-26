#include "roadgeometrybuilder.h"
#include "terrainmesh.h"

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
    VisualElevationSource elevationSource = VisualElevationSource::Dem;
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
    if (!shoulderVertices.isEmpty() || !shoulderIndices.isEmpty()) {
        if (shoulderIndices.size() % 3 != 0) return false;
        for (const QVector3D &v : shoulderVertices)
            if (!std::isfinite(v.x()) || !std::isfinite(v.y()) || !std::isfinite(v.z())) return false;
        for (quint32 idx : shoulderIndices)
            if (idx >= static_cast<quint32>(shoulderVertices.size())) return false;
    }
    if (!embankmentVertices.isEmpty() || !embankmentIndices.isEmpty()) {
        if (embankmentIndices.size() % 3 != 0) return false;
        for (const QVector3D &v : embankmentVertices)
            if (!std::isfinite(v.x()) || !std::isfinite(v.y()) || !std::isfinite(v.z())) return false;
        for (quint32 idx : embankmentIndices)
            if (idx >= static_cast<quint32>(embankmentVertices.size())) return false;
    }
    if (!markingVertices.isEmpty() || !markingIndices.isEmpty()) {
        if (markingIndices.size() % 3 != 0) return false;
        for (const QVector3D &v : markingVertices)
            if (!std::isfinite(v.x()) || !std::isfinite(v.y()) || !std::isfinite(v.z())) return false;
        for (quint32 idx : markingIndices)
            if (idx >= static_cast<quint32>(markingVertices.size())) return false;
    }
    if (!edgeLineVertices.isEmpty() || !edgeLineIndices.isEmpty()) {
        if (edgeLineIndices.size() % 3 != 0) return false;
        for (const QVector3D &v : edgeLineVertices)
            if (!std::isfinite(v.x()) || !std::isfinite(v.y()) || !std::isfinite(v.z())) return false;
        for (quint32 idx : edgeLineIndices)
            if (idx >= static_cast<quint32>(edgeLineVertices.size())) return false;
    }
    if (!ditchVertices.isEmpty() || !ditchIndices.isEmpty()) {
        if (ditchIndices.size() % 3 != 0) return false;
        for (const QVector3D &v : ditchVertices)
            if (!std::isfinite(v.x()) || !std::isfinite(v.y()) || !std::isfinite(v.z())) return false;
        for (quint32 idx : ditchIndices)
            if (idx >= static_cast<quint32>(ditchVertices.size())) return false;
    }
    return std::isfinite(minimumRouteDistanceMeters) &&
           std::isfinite(maximumRouteDistanceMeters) &&
           maximumRouteDistanceMeters >= minimumRouteDistanceMeters;
}

bool sampleRenderedTerrainZ(const TerrainMesh *renderedTerrain, double x, double y,
                            float *zOut)
{
    return TerrainMesh::sampleTerrainSurfaceZ(renderedTerrain, x, y, zOut);
}

double centripetalKnot(double tPrev, double x0, double y0, double x1, double y1)
{
    // alpha = 0.5 (centripetal Catmull-Rom) eliminates cusps and overshoot loops
    // on sharp hairpins and unevenly spaced GPX points.
    const double d = std::hypot(x1 - x0, y1 - y0);
    return tPrev + std::sqrt(qMax(1e-4, d));
}

double centripetalEval(double p0, double p1, double p2, double p3,
                       double t0, double t1, double t2, double t3, double t)
{
    const auto lerpRatio = [](double a, double b, double ta, double tb, double tv) {
        const double denom = tb - ta;
        if (std::abs(denom) < 1e-8) return a;
        return ((tb - tv) * a + (tv - ta) * b) / denom;
    };
    const double a1 = lerpRatio(p0, p1, t0, t1, t);
    const double a2 = lerpRatio(p1, p2, t1, t2, t);
    const double a3 = lerpRatio(p2, p3, t2, t3, t);
    const double b1 = lerpRatio(a1, a2, t0, t2, t);
    const double b2 = lerpRatio(a2, a3, t1, t3, t);
    return lerpRatio(b1, b2, t1, t2, t);
}

QVector<CentrelinePoint> catmullRomSubdivide(const QVector<CentrelinePoint> &input,
                                              double targetSpacingMeters)
{
    if (input.size() < 3 || targetSpacingMeters <= 0.2) return input;
    constexpr int MaxSubdividedPoints = 64000;
    QVector<CentrelinePoint> out;
    out.reserve(qMin(MaxSubdividedPoints, input.size() * 8));
    for (int i = 0; i + 1 < input.size() && out.size() < MaxSubdividedPoints; ++i) {
        const CentrelinePoint &p1 = input.at(i);
        const CentrelinePoint &p2 = input.at(i + 1);
        out.append(p1);
        if (p2.segmentBreak || p2.trackSegment != p1.trackSegment) continue;
        const double segLen = std::hypot(p2.x - p1.x, p2.y - p1.y);
        const int steps = qBound(1, qCeil(segLen / targetSpacingMeters), 64);
        if (steps <= 1) continue;
        const bool hasPrev = (i > 0 && !p1.segmentBreak &&
                              input.at(i - 1).trackSegment == p1.trackSegment);
        const bool hasNext = (i + 2 < input.size() && !input.at(i + 2).segmentBreak &&
                              input.at(i + 2).trackSegment == p2.trackSegment);
        // Mirror endpoints when missing so boundary tangents remain smooth and finite.
        CentrelinePoint p0 = hasPrev ? input.at(i - 1) : CentrelinePoint{
            2.0 * p1.x - p2.x, 2.0 * p1.y - p2.y, 2.0 * p1.elevation - p2.elevation,
            p1.distance, p1.trackSegment, false, p1.elevationSource};
        CentrelinePoint p3 = hasNext ? input.at(i + 2) : CentrelinePoint{
            2.0 * p2.x - p1.x, 2.0 * p2.y - p1.y, 2.0 * p2.elevation - p1.elevation,
            p2.distance, p2.trackSegment, false, p2.elevationSource};
        const double t0 = 0.0;
        const double t1 = centripetalKnot(t0, p0.x, p0.y, p1.x, p1.y);
        const double t2 = centripetalKnot(t1, p1.x, p1.y, p2.x, p2.y);
        const double t3 = centripetalKnot(t2, p2.x, p2.y, p3.x, p3.y);
        for (int s = 1; s < steps && out.size() < MaxSubdividedPoints; ++s) {
            const double frac = static_cast<double>(s) / steps;
            const double t = t1 + (t2 - t1) * frac;
            CentrelinePoint sub;
            sub.x = centripetalEval(p0.x, p1.x, p2.x, p3.x, t0, t1, t2, t3, t);
            sub.y = centripetalEval(p0.y, p1.y, p2.y, p3.y, t0, t1, t2, t3, t);
            sub.elevation = centripetalEval(p0.elevation, p1.elevation, p2.elevation, p3.elevation,
                                            t0, t1, t2, t3, t);
            sub.distance = p1.distance + (p2.distance - p1.distance) * frac;
            sub.trackSegment = p1.trackSegment;
            sub.segmentBreak = false;
            sub.elevationSource = p1.elevationSource;
            out.append(sub);
        }
    }
    if (!input.isEmpty() && out.size() < MaxSubdividedPoints) out.append(input.constLast());
    return out;
}

bool RoadGeometryBuilder::build(const GpxRoute &route, const ElevationRaster &terrain,
                                const RoadGeometryOptions &options,
                                RoadGeometry *geometry, QString *error,
                                const TerrainMesh *renderedTerrain)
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
        !std::isfinite(options.shoulderWidthMeters) || options.shoulderWidthMeters < 0.0 ||
        options.shoulderWidthMeters > 5.0 ||
        !std::isfinite(options.markingWidthMeters) || options.markingWidthMeters <= 0.0 ||
        options.markingWidthMeters > 1.0 ||
        !std::isfinite(options.markingDashLengthMeters) || options.markingDashLengthMeters <= 0.0 ||
        !std::isfinite(options.markingGapLengthMeters) || options.markingGapLengthMeters < 0.0 ||
        !std::isfinite(options.markingLiftMeters) || options.markingLiftMeters < 0.0 ||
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
                           point.trackSegment, point.segmentBreak, source});
        elevationSources.append(source);
    }

    // Collapse consecutive duplicate/near-zero-length points inside the same
    // track segment (common in real-world GPX exports) so spline subdivision
    // and tangent calculation never encounter zero-length segments.
    {
        QVector<CentrelinePoint> filtered;
        QVector<VisualElevationSource> filteredSources;
        filtered.reserve(centreline.size());
        filteredSources.reserve(elevationSources.size());
        for (int i = 0; i < centreline.size(); ++i) {
            const CentrelinePoint &pt = centreline.at(i);
            if (!filtered.isEmpty() && !pt.segmentBreak &&
                pt.trackSegment == filtered.constLast().trackSegment) {
                const double step = std::hypot(pt.x - filtered.constLast().x,
                                               pt.y - filtered.constLast().y);
                if (step < 0.05) continue;
            }
            filtered.append(pt);
            filteredSources.append(elevationSources.at(i));
        }
        if (filtered.size() < 2) {
            if (error) *error = QStringLiteral("GPX route contains fewer than 2 distinct points for road geometry.");
            return false;
        }
        centreline = std::move(filtered);
        elevationSources = std::move(filteredSources);
    }

    if (options.subdivideCurves && centreline.size() >= 3) {
        // Gently ease raw sharp GPS corners (e.g. 60-85 deg bends) before spline
        // subdivision so curves stay smooth without kinking or folding the inner edge.
        if (options.smoothCentreline) {
            QVector<CentrelinePoint> preSmoothed = centreline;
            for (int pass = 0; pass < 2; ++pass) {
                for (int i = 1; i + 1 < centreline.size(); ++i) {
                    const CentrelinePoint &prev = centreline.at(i - 1);
                    const CentrelinePoint &curr = centreline.at(i);
                    const CentrelinePoint &next = centreline.at(i + 1);
                    if (curr.segmentBreak || next.segmentBreak ||
                        prev.trackSegment != curr.trackSegment ||
                        curr.trackSegment != next.trackSegment) continue;
                    const double targetX = prev.x * 0.22 + curr.x * 0.56 + next.x * 0.22;
                    const double targetY = prev.y * 0.22 + curr.y * 0.56 + next.y * 0.22;
                    const double dx = targetX - curr.x, dy = targetY - curr.y;
                    const double disp = std::hypot(dx, dy);
                    constexpr double MaxDispMeters = 1.8;
                    const double scale = disp > MaxDispMeters ? (MaxDispMeters / disp) : 1.0;
                    preSmoothed[i].x = curr.x + dx * scale;
                    preSmoothed[i].y = curr.y + dy * scale;
                }
                centreline = preSmoothed;
            }
        }
        centreline = catmullRomSubdivide(
            centreline, qMax(1.0, options.curveSampleSpacingMeters));
        // Gentle post-subdivision easing smooths tight S-curve transitions and
        // eliminates stair-like horizontal notches along sharp bends.
        if (options.smoothCentreline && centreline.size() >= 3) {
            QVector<CentrelinePoint> postSmoothed = centreline;
            for (int pass = 0; pass < 3; ++pass) {
                for (int i = 1; i + 1 < centreline.size(); ++i) {
                    const CentrelinePoint &prev = centreline.at(i - 1);
                    const CentrelinePoint &curr = centreline.at(i);
                    const CentrelinePoint &next = centreline.at(i + 1);
                    if (curr.segmentBreak || next.segmentBreak ||
                        prev.trackSegment != curr.trackSegment ||
                        curr.trackSegment != next.trackSegment) continue;
                    postSmoothed[i].x = prev.x * 0.25 + curr.x * 0.50 + next.x * 0.25;
                    postSmoothed[i].y = prev.y * 0.25 + curr.y * 0.50 + next.y * 0.25;
                }
                centreline = postSmoothed;
            }
        }
        // Keep elevationSourceByPoint aligned 1:1 with the subdivided centreline
        // so RoadGeometry::isValid() holds while preserving original source provenance.
        elevationSources.clear();
        elevationSources.reserve(centreline.size());
        for (const CentrelinePoint &pt : std::as_const(centreline))
            elevationSources.append(pt.elevationSource);
    } else if (options.smoothCentreline && centreline.size() >= 3) {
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

    // Anchor road centreline points to the exact rendered terrain surface so
    // curves never dive below or float above interpolated terrain triangles.
    if (renderedTerrain && renderedTerrain->sourceGrid.isValid()) {
        for (CentrelinePoint &pt : centreline) {
            float rz = 0.0F;
            if (sampleRenderedTerrainZ(renderedTerrain, pt.x, pt.y, &rz))
                pt.elevation = rz;
        }
    }

    RoadGeometry built;
    built.elevationSourceByPoint = elevationSources;
    built.gpxDemMismatchCount = mismatchCount;
    built.minimumRouteDistanceMeters = centreline.constFirst().distance;
    built.maximumRouteDistanceMeters = centreline.constLast().distance;
    built.useSurfaceMaterials = options.useSurfaceMaterials;
    int pavedCount = 0, gravelCount = 0, dirtCount = 0;
    for (const auto &pt : centreline) {
        const auto s = options.surfaceByTrackSegment.value(pt.trackSegment, RoadSurfaceType::Unknown);
        if (s == RoadSurfaceType::Gravel) ++gravelCount;
        else if (s == RoadSurfaceType::DirtTrail) ++dirtCount;
        else ++pavedCount;
    }
    if (gravelCount > pavedCount && gravelCount >= dirtCount) built.dominantSurface = RoadSurfaceType::Gravel;
    else if (dirtCount > pavedCount && dirtCount > gravelCount) built.dominantSurface = RoadSurfaceType::DirtTrail;
    else built.dominantSurface = RoadSurfaceType::Paved;
    const bool unpavedRoad = (built.dominantSurface == RoadSurfaceType::Gravel ||
                              built.dominantSurface == RoadSurfaceType::DirtTrail);
    const bool emitEdgeLines = options.buildEdgeLines && !unpavedRoad;
    const bool emitMarkings = options.buildMarkings && !unpavedRoad;
    const int pointCount = static_cast<int>(centreline.size());
    built.vertices.reserve(pointCount * 2);
    built.routeDistanceAtVertexMeters.reserve(pointCount * 2);
    built.indices.reserve(qMax(0, pointCount - 1) * 6);

    const bool hasRenderedTerrain = renderedTerrain && renderedTerrain->sourceGrid.isValid();
    auto groundZAt = [&](double gx, double gy, double fallbackZ) -> double {
        if (!hasRenderedTerrain) return fallbackZ;
        float rz = 0.0F;
        return sampleRenderedTerrainZ(renderedTerrain, gx, gy, &rz) ? static_cast<double>(rz) : fallbackZ;
    };

    // Pre-compute unit tangents, miter-clamped half-widths, and cross-section
    // ground heights in a first pass so we can smoothly filter deck elevation
    // longitudinally across curves (eliminating stair-stepping and ensuring
    // asphalt, shoulders, edge lines, and center dashes all share one surface).
    struct RoadFrame {
        double px = 0.0, py = 1.0;
        double halfWidth = 2.5;
        double miterScale = 1.0;
        double leftGroundZ = 0.0, rightGroundZ = 0.0, centerGroundZ = 0.0;
        double deckGroundZ = 0.0;
    };
    QVector<RoadFrame> frames(pointCount);
    double lastTangentX = 1.0;
    double lastTangentY = 0.0;
    bool hasLastTangent = false;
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
        // Handle out-and-back 180-degree folds where next == prev by trying
        // one-sided chords and finally reusing the last valid unit tangent.
        if (tangentLength < 1e-6 && nextIndex != i) {
            tangentX = centreline.at(nextIndex).x - point.x;
            tangentY = centreline.at(nextIndex).y - point.y;
            tangentLength = std::hypot(tangentX, tangentY);
        }
        if (tangentLength < 1e-6 && previousIndex != i) {
            tangentX = point.x - centreline.at(previousIndex).x;
            tangentY = point.y - centreline.at(previousIndex).y;
            tangentLength = std::hypot(tangentX, tangentY);
        }
        if (tangentLength < 1e-6 && hasLastTangent) {
            tangentX = lastTangentX;
            tangentY = lastTangentY;
            tangentLength = 1.0;
        }
        if (tangentLength < 1e-6) {
            if (error) *error = QStringLiteral("Route contains a degenerate visual road segment at point %1.").arg(i);
            return false;
        }
        tangentX /= tangentLength;
        tangentY /= tangentLength;
        lastTangentX = tangentX;
        lastTangentY = tangentY;
        hasLastTangent = true;

        const auto surfaceIt = options.surfaceByTrackSegment.constFind(point.trackSegment);
        const RoadSurfaceType surface = surfaceIt == options.surfaceByTrackSegment.cend()
            ? RoadSurfaceType::Unknown : surfaceIt.value();
        double baseWidth = widthForSurface(surface, options) * options.widthMultiplier;
        if (options.twoWay && surface != RoadSurfaceType::DirtTrail)
            baseWidth = qMax(baseWidth, 5.0 * options.widthMultiplier);
        const double halfWidth = baseWidth * 0.5;
        const double perpendicularX = -tangentY;
        const double perpendicularY = tangentX;
        // Clamp sharp-turn miter tightly on dense curves so edges never spike or stair-step.
        double miterScale = 1.0;
        if (previousIndex != i && nextIndex != i) {
            double inX = point.x - centreline.at(previousIndex).x;
            double inY = point.y - centreline.at(previousIndex).y;
            double outX = centreline.at(nextIndex).x - point.x;
            double outY = centreline.at(nextIndex).y - point.y;
            const double inLen = std::hypot(inX, inY);
            const double outLen = std::hypot(outX, outY);
            if (inLen > 1e-6 && outLen > 1e-6) {
                inX /= inLen; inY /= inLen;
                outX /= outLen; outY /= outLen;
                const double cosTurn = qBound(-1.0, inX * outX + inY * outY, 1.0);
                const double halfCos = std::sqrt(qMax(0.25, (1.0 + cosTurn) * 0.5));
                miterScale = qMin(1.12, 1.0 / halfCos);
            }
        }
        const double effHalfWidth = halfWidth * miterScale;
        const double leftX = point.x + perpendicularX * effHalfWidth;
        const double leftY = point.y + perpendicularY * effHalfWidth;
        const double rightX = point.x - perpendicularX * effHalfWidth;
        const double rightY = point.y - perpendicularY * effHalfWidth;
        const double leftGroundZ = groundZAt(leftX, leftY, point.elevation);
        const double rightGroundZ = groundZAt(rightX, rightY, point.elevation);
        const double centerGroundZ = groundZAt(point.x, point.y, point.elevation);
        const double balancedZ = 0.50 * centerGroundZ + 0.25 * (leftGroundZ + rightGroundZ);
        RoadFrame &fr = frames[i];
        fr.px = perpendicularX;
        fr.py = perpendicularY;
        fr.halfWidth = halfWidth;
        fr.miterScale = miterScale;
        fr.leftGroundZ = leftGroundZ;
        fr.rightGroundZ = rightGroundZ;
        fr.centerGroundZ = centerGroundZ;
        fr.deckGroundZ = qMax(centerGroundZ, balancedZ);
    }

    // Smooth unit perpendiculars slightly so tight turns never produce jagged edge jumps.
    QVector<QVector2D> smoothPerp(pointCount);
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < pointCount; ++i) {
            const CentrelinePoint &pt = centreline.at(i);
            const bool hasPrev = i > 0 && !pt.segmentBreak &&
                centreline.at(i - 1).trackSegment == pt.trackSegment;
            const bool hasNext = i + 1 < pointCount && !centreline.at(i + 1).segmentBreak &&
                centreline.at(i + 1).trackSegment == pt.trackSegment;
            double nx = frames.at(i).px, ny = frames.at(i).py;
            if (hasPrev && hasNext) {
                nx = 0.25 * frames.at(i - 1).px + 0.50 * frames.at(i).px + 0.25 * frames.at(i + 1).px;
                ny = 0.25 * frames.at(i - 1).py + 0.50 * frames.at(i).py + 0.25 * frames.at(i + 1).py;
            }
            const double len = std::hypot(nx, ny);
            smoothPerp[i] = len > 1e-6 ? QVector2D(static_cast<float>(nx / len), static_cast<float>(ny / len))
                                       : QVector2D(static_cast<float>(frames.at(i).px), static_cast<float>(frames.at(i).py));
        }
        for (int i = 0; i < pointCount; ++i) {
            frames[i].px = smoothPerp.at(i).x();
            frames[i].py = smoothPerp.at(i).y();
        }
    }

    // 8-pass Gaussian longitudinal smoothing eliminates curve elevation stairs
    // without distorting segment endpoints or jumps across segment breaks.
    QVector<double> smoothDeck(pointCount);
    for (int pass = 0; pass < 8; ++pass) {
        for (int i = 0; i < pointCount; ++i) {
            const CentrelinePoint &pt = centreline.at(i);
            const bool hasPrev = i > 0 && !pt.segmentBreak &&
                centreline.at(i - 1).trackSegment == pt.trackSegment;
            const bool hasNext = i + 1 < pointCount && !centreline.at(i + 1).segmentBreak &&
                centreline.at(i + 1).trackSegment == pt.trackSegment;
            if (hasPrev && hasNext) {
                smoothDeck[i] = 0.25 * frames.at(i - 1).deckGroundZ +
                                0.50 * frames.at(i).deckGroundZ +
                                0.25 * frames.at(i + 1).deckGroundZ;
            } else {
                smoothDeck[i] = frames.at(i).deckGroundZ;
            }
        }
        for (int i = 0; i < pointCount; ++i)
            frames[i].deckGroundZ = qMax(smoothDeck.at(i), frames.at(i).centerGroundZ - 0.04);
    }

    for (int i = 0; i < pointCount; ++i) {
        const CentrelinePoint &point = centreline.at(i);
        const RoadFrame &fr = frames.at(i);
        const double perpendicularX = fr.px;
        const double perpendicularY = fr.py;
        const double halfWidth = fr.halfWidth;
        const double miterScale = fr.miterScale;
        const double effHalfWidth = halfWidth * miterScale;
        double leftX = point.x + perpendicularX * effHalfWidth;
        double leftY = point.y + perpendicularY * effHalfWidth;
        double rightX = point.x - perpendicularX * effHalfWidth;
        double rightY = point.y - perpendicularY * effHalfWidth;
        const double leftGroundZ = fr.leftGroundZ;
        const double rightGroundZ = fr.rightGroundZ;
        const double deckGroundZ = fr.deckGroundZ;
        bool foldedLeft = false;
        bool foldedRight = false;
        if (i > 0 && !point.segmentBreak &&
            centreline.at(i - 1).trackSegment == point.trackSegment) {
            // Prevent inner-edge self-intersections/folds on hairpin bends (which
            // produce dark diagonal triangle cracks across the asphalt).
            const QVector3D &prevL = built.vertices.at((i - 1) * 2);
            const QVector3D &prevR = built.vertices.at((i - 1) * 2 + 1);
            const double tx = point.x - centreline.at(i - 1).x;
            const double ty = point.y - centreline.at(i - 1).y;
            if ((leftX - prevL.x()) * tx + (leftY - prevL.y()) * ty < 0.0) {
                leftX = prevL.x();
                leftY = prevL.y();
                foldedLeft = true;
            }
            if ((rightX - prevR.x()) * tx + (rightY - prevR.y()) * ty < 0.0) {
                rightX = prevR.x();
                rightY = prevR.y();
                foldedRight = true;
            }
        }
        const float roadDeckZ = static_cast<float>(deckGroundZ + options.roadLiftMeters);
        built.vertices.append(QVector3D(static_cast<float>(leftX), static_cast<float>(leftY), roadDeckZ));
        built.vertices.append(QVector3D(static_cast<float>(rightX), static_cast<float>(rightY), roadDeckZ));
        built.routeDistanceAtVertexMeters.append(point.distance);
        built.routeDistanceAtVertexMeters.append(point.distance);
        if (options.buildShoulders && options.shoulderWidthMeters > 0.0) {
            const double outerHalfWidth = (halfWidth + options.shoulderWidthMeters) * miterScale;
            const double lOutX = foldedLeft ? leftX + perpendicularX * options.shoulderWidthMeters : point.x + perpendicularX * outerHalfWidth;
            const double lOutY = foldedLeft ? leftY + perpendicularY * options.shoulderWidthMeters : point.y + perpendicularY * outerHalfWidth;
            const double rOutX = foldedRight ? rightX - perpendicularX * options.shoulderWidthMeters : point.x - perpendicularX * outerHalfWidth;
            const double rOutY = foldedRight ? rightY - perpendicularY * options.shoulderWidthMeters : point.y - perpendicularY * outerHalfWidth;
            const double lOutGround = groundZAt(lOutX, lOutY, leftGroundZ);
            const double rOutGround = groundZAt(rOutX, rOutY, rightGroundZ);
            // Keep shoulder strictly below roadDeckZ so gravel never pokes through
            // asphalt on curves or slopes.
            const float shoulderInnerZ = static_cast<float>(roadDeckZ - 0.015F);
            const float shoulderTopZ = static_cast<float>(
                qMin(static_cast<double>(roadDeckZ) - 0.030,
                     deckGroundZ + qMax(0.0, options.roadLiftMeters * 0.55)));
            built.shoulderVertices << QVector3D(static_cast<float>(lOutX), static_cast<float>(lOutY), shoulderTopZ)
                                   << QVector3D(static_cast<float>(leftX), static_cast<float>(leftY), shoulderInnerZ)
                                   << QVector3D(static_cast<float>(rightX), static_cast<float>(rightY), shoulderInnerZ)
                                   << QVector3D(static_cast<float>(rOutX), static_cast<float>(rOutY), shoulderTopZ);
            // When ditches/verges are enabled, start the grass embankment strictly
            // at the ditch outer edge so shoulder, verge, and embankment never
            // overlap or create alternating sawtooth z-fighting triangles.
            const bool hasDitch = options.buildDitches && options.ditchWidthMeters > 0.0 && options.ditchDepthMeters > 0.0;
            const double lEmbX = hasDitch ? (lOutX + perpendicularX * options.ditchWidthMeters) : lOutX;
            const double lEmbY = hasDitch ? (lOutY + perpendicularY * options.ditchWidthMeters) : lOutY;
            const double rEmbX = hasDitch ? (rOutX - perpendicularX * options.ditchWidthMeters) : rOutX;
            const double rEmbY = hasDitch ? (rOutY - perpendicularY * options.ditchWidthMeters) : rOutY;
            const double lEmbGround = hasDitch ? groundZAt(lEmbX, lEmbY, lOutGround) : lOutGround;
            const double rEmbGround = hasDitch ? groundZAt(rEmbX, rEmbY, rOutGround) : rOutGround;
            const float lEmbTopZ = hasDitch ? static_cast<float>(lEmbGround + 0.010) : shoulderTopZ;
            const float rEmbTopZ = hasDitch ? static_cast<float>(rEmbGround + 0.010) : shoulderTopZ;
            const double lDrop = qMax(0.0, lEmbTopZ - lEmbGround);
            const double rDrop = qMax(0.0, rEmbTopZ - rEmbGround);
            const double lBatter = qBound(2.0, lDrop * 3.8, 12.0);
            const double rBatter = qBound(2.0, rDrop * 3.8, 12.0);
            const float lFootZ = static_cast<float>(qMin(lEmbGround, static_cast<double>(lEmbTopZ)) - 0.5);
            const float rFootZ = static_cast<float>(qMin(rEmbGround, static_cast<double>(rEmbTopZ)) - 0.5);
            built.embankmentVertices << QVector3D(static_cast<float>(lEmbX), static_cast<float>(lEmbY), lEmbTopZ)
                                     << QVector3D(static_cast<float>(lEmbX + perpendicularX * lBatter),
                                                  static_cast<float>(lEmbY + perpendicularY * lBatter), lFootZ)
                                     << QVector3D(static_cast<float>(rEmbX), static_cast<float>(rEmbY), rEmbTopZ)
                                     << QVector3D(static_cast<float>(rEmbX - perpendicularX * rBatter),
                                                  static_cast<float>(rEmbY - perpendicularY * rBatter), rFootZ);
        }
        if (emitEdgeLines && options.edgeLineWidthMeters > 0.0) {
            const double lineW = qMax(0.05, options.edgeLineWidthMeters);
            const double innerEdge = qMax(0.1, effHalfWidth - lineW - 0.10);
            const double outerEdge = qMax(innerEdge + 0.05, effHalfWidth - 0.10);
            const float markZ = static_cast<float>(roadDeckZ + options.markingLiftMeters);
            const double lOutEx = foldedLeft ? leftX - perpendicularX * 0.10 : point.x + perpendicularX * outerEdge;
            const double lOutEy = foldedLeft ? leftY - perpendicularY * 0.10 : point.y + perpendicularY * outerEdge;
            const double lInEx = foldedLeft ? leftX - perpendicularX * (0.10 + lineW) : point.x + perpendicularX * innerEdge;
            const double lInEy = foldedLeft ? leftY - perpendicularY * (0.10 + lineW) : point.y + perpendicularY * innerEdge;
            const double rInEx = foldedRight ? rightX + perpendicularX * (0.10 + lineW) : point.x - perpendicularX * innerEdge;
            const double rInEy = foldedRight ? rightY + perpendicularY * (0.10 + lineW) : point.y - perpendicularY * innerEdge;
            const double rOutEx = foldedRight ? rightX + perpendicularX * 0.10 : point.x - perpendicularX * outerEdge;
            const double rOutEy = foldedRight ? rightY + perpendicularY * 0.10 : point.y - perpendicularY * outerEdge;
            built.edgeLineVertices << QVector3D(static_cast<float>(lOutEx), static_cast<float>(lOutEy), markZ)
                                   << QVector3D(static_cast<float>(lInEx), static_cast<float>(lInEy), markZ)
                                   << QVector3D(static_cast<float>(rInEx), static_cast<float>(rInEy), markZ)
                                   << QVector3D(static_cast<float>(rOutEx), static_cast<float>(rOutEy), markZ);
        }
        if (options.buildDitches && options.ditchWidthMeters > 0.0 && options.ditchDepthMeters > 0.0) {
            const double startOff = (halfWidth + (options.buildShoulders ? options.shoulderWidthMeters : 0.0)) * miterScale;
            const double midOff = startOff + options.ditchWidthMeters * 0.5;
            const double endOff = startOff + options.ditchWidthMeters;
            const double lStartX = point.x + perpendicularX * startOff, lStartY = point.y + perpendicularY * startOff;
            const double lMidX = point.x + perpendicularX * midOff, lMidY = point.y + perpendicularY * midOff;
            const double lEndX = point.x + perpendicularX * endOff, lEndY = point.y + perpendicularY * endOff;
            const double rStartX = point.x - perpendicularX * startOff, rStartY = point.y - perpendicularY * startOff;
            const double rMidX = point.x - perpendicularX * midOff, rMidY = point.y - perpendicularY * midOff;
            const double rEndX = point.x - perpendicularX * endOff, rEndY = point.y - perpendicularY * endOff;
            // Hug exact terrain slightly above ground (+0.07 -> +0.02 m) so the
            // dark roadside verge/drainage strip never vanishes sporadically below terrain.
            const float lStartZ = static_cast<float>(groundZAt(lStartX, lStartY, leftGroundZ) + 0.04);
            const float lMidZ = static_cast<float>(groundZAt(lMidX, lMidY, leftGroundZ) + 0.02);
            const float lEndZ = static_cast<float>(groundZAt(lEndX, lEndY, leftGroundZ) + 0.01);
            const float rStartZ = static_cast<float>(groundZAt(rStartX, rStartY, rightGroundZ) + 0.04);
            const float rMidZ = static_cast<float>(groundZAt(rMidX, rMidY, rightGroundZ) + 0.02);
            const float rEndZ = static_cast<float>(groundZAt(rEndX, rEndY, rightGroundZ) + 0.01);
            constexpr float VergeSkirt = 0.6F;
            built.ditchVertices << QVector3D(static_cast<float>(lStartX), static_cast<float>(lStartY), lStartZ)
                                << QVector3D(static_cast<float>(lMidX), static_cast<float>(lMidY), lMidZ)
                                << QVector3D(static_cast<float>(lEndX), static_cast<float>(lEndY), lEndZ)
                                << QVector3D(static_cast<float>(rStartX), static_cast<float>(rStartY), rStartZ)
                                << QVector3D(static_cast<float>(rMidX), static_cast<float>(rMidY), rMidZ)
                                << QVector3D(static_cast<float>(rEndX), static_cast<float>(rEndY), rEndZ)
                                << QVector3D(static_cast<float>(lEndX), static_cast<float>(lEndY), lEndZ - VergeSkirt)
                                << QVector3D(static_cast<float>(rEndX), static_cast<float>(rEndY), rEndZ - VergeSkirt);
        }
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
        if (options.buildShoulders && options.shoulderWidthMeters > 0.0) {
            const quint32 sBaseA = static_cast<quint32>(i * 4);
            const quint32 sBaseB = static_cast<quint32>((i + 1) * 4);
            // Left and right flat gravel shoulder top strips
            built.shoulderIndices << sBaseA << sBaseA + 1 << sBaseB
                                  << sBaseA + 1 << sBaseB + 1 << sBaseB
                                  << sBaseA + 2 << sBaseA + 3 << sBaseB + 2
                                  << sBaseA + 3 << sBaseB + 3 << sBaseB + 2;
            const quint32 eBaseA = static_cast<quint32>(i * 4);
            const quint32 eBaseB = static_cast<quint32>((i + 1) * 4);
            // Left and right grassy embankment slopes blending smoothly into lawn
            built.embankmentIndices << eBaseA << eBaseB << eBaseB + 1
                                    << eBaseA << eBaseB + 1 << eBaseA + 1
                                    << eBaseA + 2 << eBaseA + 3 << eBaseB + 3
                                    << eBaseA + 2 << eBaseB + 3 << eBaseB + 2;
        }
        if (emitEdgeLines && options.edgeLineWidthMeters > 0.0) {
            const quint32 eA = static_cast<quint32>(i * 4);
            const quint32 eB = static_cast<quint32>((i + 1) * 4);
            built.edgeLineIndices << eA << eA + 1 << eB
                                  << eA + 1 << eB + 1 << eB
                                  << eA + 2 << eA + 3 << eB + 2
                                  << eA + 3 << eB + 3 << eB + 2;
        }
        if (options.buildDitches && options.ditchWidthMeters > 0.0 && options.ditchDepthMeters > 0.0) {
            const quint32 dA = static_cast<quint32>(i * 8);
            const quint32 dB = static_cast<quint32>((i + 1) * 8);
            // Left verge strip (2 quads) + outer skirt
            built.ditchIndices << dA << dA + 1 << dB << dA + 1 << dB + 1 << dB
                               << dA + 1 << dA + 2 << dB + 1 << dA + 2 << dB + 2 << dB + 1
                               << dA + 2 << dB + 2 << dB + 6 << dA + 2 << dB + 6 << dA + 6
            // Right verge strip (2 quads) + outer skirt
                               << dA + 3 << dA + 4 << dB + 3 << dA + 4 << dB + 4 << dB + 3
                               << dA + 4 << dA + 5 << dB + 4 << dA + 5 << dB + 5 << dB + 4
                               << dA + 5 << dA + 7 << dB + 7 << dA + 5 << dB + 7 << dB + 5;
        }
    }

    if (emitMarkings) {
        const double halfMark = options.markingWidthMeters * 0.5;
        const double dashLen = options.markingDashLengthMeters;
        const double period = dashLen + options.markingGapLengthMeters;
        double segmentDistance = 0.0;
        for (int i = 0; i + 1 < pointCount; ++i) {
            const CentrelinePoint &a = centreline.at(i);
            const CentrelinePoint &b = centreline.at(i + 1);
            if (b.segmentBreak || b.trackSegment != a.trackSegment) {
                segmentDistance = 0.0;
                continue;
            }
            const double dx = b.x - a.x;
            const double dy = b.y - a.y;
            const double segLen = std::hypot(dx, dy);
            if (segLen < 1e-6) continue;
            const double ux = dx / segLen;
            const double uy = dy / segLen;
            const double px = -uy * halfMark;
            const double py = ux * halfMark;
            double cursor = 0.0;
            while (cursor < segLen - 1e-6) {
                const double cyclePos = std::fmod(segmentDistance + cursor, period);
                if (cyclePos < dashLen) {
                    const double take = qMin(segLen - cursor, dashLen - cyclePos);
                    if (take > 0.05) {
                        const double t0 = cursor / segLen;
                        const double t1 = (cursor + take) / segLen;
                        const double ax = a.x + dx * t0, ay = a.y + dy * t0;
                        const double bx = a.x + dx * t1, by = a.y + dy * t1;
                        // Match the exact smoothed horizontal road deck height at each dash endpoint.
                        const double zaBase = frames.at(i).deckGroundZ +
                            (frames.at(i + 1).deckGroundZ - frames.at(i).deckGroundZ) * t0;
                        const double zbBase = frames.at(i).deckGroundZ +
                            (frames.at(i + 1).deckGroundZ - frames.at(i).deckGroundZ) * t1;
                        const float az = static_cast<float>(
                            zaBase + options.roadLiftMeters + options.markingLiftMeters);
                        const float bz = static_cast<float>(
                            zbBase + options.roadLiftMeters + options.markingLiftMeters);
                        const quint32 base = static_cast<quint32>(built.markingVertices.size());
                        if (base + 4 > 500000U) break;
                        built.markingVertices << QVector3D(static_cast<float>(ax + px), static_cast<float>(ay + py), az)
                                              << QVector3D(static_cast<float>(ax - px), static_cast<float>(ay - py), az)
                                              << QVector3D(static_cast<float>(bx + px), static_cast<float>(by + py), bz)
                                              << QVector3D(static_cast<float>(bx - px), static_cast<float>(by - py), bz);
                        built.markingIndices << base << base + 1 << base + 2
                                             << base + 1 << base + 3 << base + 2;
                    }
                    cursor += take;
                } else {
                    cursor += qMin(segLen - cursor, period - cyclePos);
                }
            }
            segmentDistance += segLen;
        }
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
