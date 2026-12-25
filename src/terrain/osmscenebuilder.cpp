#include "osmscenebuilder.h"

#include "../route.h"

#include <QVector2D>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <limits>

namespace Terrain3D {
double minDistanceToRouteSq(double px, double py, const QVector<QVector2D> &routePts);
namespace {
constexpr double Pi = 3.14159265358979323846;
constexpr double EarthRadiusMeters = 6371008.8;
constexpr double DegreesToRadians = 0.01745329251994329577;
constexpr qsizetype MaximumOsmSceneVertices = 3200000LL;
constexpr qsizetype MaximumOsmSceneIndices = 9600000LL;
constexpr int MaximumPolygonPoints = 512;

struct LocalPoint {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double latitude = 0.0;
    double longitude = 0.0;
};

double longitudeDelta(double longitude, double origin)
{
    double delta = longitude - origin;
    while (delta > 180.0) delta -= 360.0;
    while (delta < -180.0) delta += 360.0;
    return delta;
}

bool sampleGround(const ElevationRaster &raster, double latitude,
                  double longitude, float *elevation)
{
    if (!raster.isValid() || !elevation ||
        latitude > raster.northLatitude + 1e-8 ||
        latitude < raster.southLatitude - 1e-8) return false;
    double span = raster.eastLongitude - raster.westLongitude;
    if (span < 0.0) span += 360.0;
    if (span <= 0.0) return false;
    double adjustedLongitude = longitude;
    while (adjustedLongitude - raster.westLongitude > 180.0)
        adjustedLongitude -= 360.0;
    while (adjustedLongitude - raster.westLongitude < -180.0)
        adjustedLongitude += 360.0;
    const double longitudeOffset = adjustedLongitude - raster.westLongitude;
    if (longitudeOffset < -1e-8 || longitudeOffset > span + 1e-8) return false;
    const double sampleOffset = raster.boundsDescribePixelArea ? 0.5 : 0.0;
    const double x = raster.boundsDescribePixelArea
        ? qBound(0.0, longitudeOffset / span * raster.width - sampleOffset,
                 static_cast<double>(raster.width - 1))
        : qBound(0.0, longitudeOffset / span * (raster.width - 1),
                 static_cast<double>(raster.width - 1));
    double verticalFraction = 0.0;
    if (raster.projection == ElevationRasterProjection::WebMercator) {
        const double northMercator = std::asinh(std::tan(raster.northLatitude * DegreesToRadians));
        const double southMercator = std::asinh(std::tan(raster.southLatitude * DegreesToRadians));
        const double pointMercator = std::asinh(std::tan(latitude * DegreesToRadians));
        const double mercatorSpan = southMercator - northMercator;
        if (qAbs(mercatorSpan) < 1e-12) return false;
        verticalFraction = (pointMercator - northMercator) / mercatorSpan;
    } else {
        const double latitudeSpan = raster.northLatitude - raster.southLatitude;
        if (qAbs(latitudeSpan) < 1e-12) return false;
        verticalFraction = (raster.northLatitude - latitude) / latitudeSpan;
    }
    const double y = raster.boundsDescribePixelArea
        ? qBound(0.0, verticalFraction * raster.height - sampleOffset,
                 static_cast<double>(raster.height - 1))
        : qBound(0.0, verticalFraction * (raster.height - 1),
                 static_cast<double>(raster.height - 1));
    return raster.sampleBilinear(x, y, elevation);
}

bool sampleRenderedGrid(const TerrainMesh *renderedTerrain, double x, double y,
                        float *elevation)
{
    return TerrainMesh::sampleTerrainSurfaceZ(renderedTerrain, x, y, elevation);
}

bool sampleLocalSurfaceZ(const ElevationRaster &terrain, double originLatitude,
                         double originLongitude, const TerrainMesh *renderedTerrain,
                         double px, double py, double *zOut)
{
    if (!zOut) return false;
    float rz = 0.0F;
    if (sampleRenderedGrid(renderedTerrain, px, py, &rz)) {
        *zOut = rz;
        return true;
    }
    // If a valid rendered terrain mesh exists, clamp points slightly outside
    // its edges to the closest valid grid sample rather than jumping to the
    // raw un-rendered DEM (eliminates vertical spikes at mesh borders).
    if (renderedTerrain && renderedTerrain->sourceGrid.isValid()) {
        const TerrainSourceGridMetadata &grid = renderedTerrain->sourceGrid;
        double bestDistSq = std::numeric_limits<double>::max();
        bool found = false;
        float bestZ = 0.0F;
        // Sample border indices first for speed, falling back to full scan only if sparse.
        const int w = grid.width;
        const int h = grid.height;
        auto consider = [&](int gx, int gy) {
            const qsizetype idx = static_cast<qsizetype>(gy) * w + gx;
            if (grid.validMask.at(idx) == 0) return;
            const QVector3D &p = grid.gridPositions.at(idx);
            const double dx = px - p.x();
            const double dy = py - p.y();
            const double dSq = dx * dx + dy * dy;
            if (dSq < bestDistSq) {
                bestDistSq = dSq;
                bestZ = p.z();
                found = true;
            }
        };
        for (int gx = 0; gx < w; ++gx) {
            consider(gx, 0);
            consider(gx, h - 1);
        }
        for (int gy = 1; gy + 1 < h; ++gy) {
            consider(0, gy);
            consider(w - 1, gy);
        }
        if (found && std::isfinite(bestZ)) {
            *zOut = bestZ;
            return true;
        }
    }
    const double cosine = std::cos(originLatitude * DegreesToRadians);
    const double lat = originLatitude + py / (EarthRadiusMeters * DegreesToRadians);
    const double lon = originLongitude + px / (EarthRadiusMeters * qMax(1e-6, cosine) * DegreesToRadians);
    float gz = 0.0F;
    if (!sampleGround(terrain, lat, lon, &gz)) return false;
    *zOut = gz;
    return true;
}

bool toLocalPoint(const OsmCoordinate &coordinate, const ElevationRaster &terrain,
                  double originLatitude, double originLongitude,
                  LocalPoint *point, const TerrainMesh *renderedTerrain = nullptr,
                  bool clampToLower = false)
{
    if (!point) return false;
    float ground = 0.0F;
    if (!sampleGround(terrain, coordinate.latitude, coordinate.longitude, &ground))
        return false;
    const double cosine = std::cos(originLatitude * DegreesToRadians);
    point->x = EarthRadiusMeters * cosine *
        longitudeDelta(coordinate.longitude, originLongitude) * DegreesToRadians;
    point->y = EarthRadiusMeters *
        (coordinate.latitude - originLatitude) * DegreesToRadians;
    float renderedZ = 0.0F;
    if (sampleRenderedGrid(renderedTerrain, point->x, point->y, &renderedZ)) {
        // Water clamps to the lower of the fine DEM and rendered terrain so
        // rivers/ponds never hover above terrain; buildings/fields/streets match
        // the exact rendered terrain mesh surface so nothing dives or floats.
        point->z = clampToLower ? qMin(ground, renderedZ) : renderedZ;
    } else {
        point->z = ground;
    }
    point->latitude = coordinate.latitude;
    point->longitude = coordinate.longitude;
    return std::isfinite(point->x) && std::isfinite(point->y) &&
           std::isfinite(point->z);
}

double cross(const LocalPoint &a, const LocalPoint &b, const LocalPoint &c)
{
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

bool pointInTriangle(const LocalPoint &p, const LocalPoint &a,
                     const LocalPoint &b, const LocalPoint &c)
{
    return cross(a, b, p) >= -1e-8 &&
           cross(b, c, p) >= -1e-8 &&
           cross(c, a, p) >= -1e-8;
}

QVector<QVector<int>> triangulate(const QVector<LocalPoint> &points)
{
    QVector<QVector<int>> triangles;
    if (points.size() < 3 || points.size() > MaximumPolygonPoints) return triangles;
    double area = 0.0;
    for (int i = 0; i < points.size(); ++i) {
        const LocalPoint &a = points.at(i);
        const LocalPoint &b = points.at((i + 1) % points.size());
        area += a.x * b.y - b.x * a.y;
    }
    if (qAbs(area) < 1e-6) return triangles;
    QVector<int> remaining;
    remaining.reserve(points.size());
    for (int i = 0; i < points.size(); ++i) remaining.append(i);
    if (area < 0.0) std::reverse(remaining.begin(), remaining.end());

    int guard = points.size() * points.size();
    while (remaining.size() > 3 && guard-- > 0) {
        bool clipped = false;
        for (int i = 0; i < remaining.size(); ++i) {
            const int previous = remaining.at((i + remaining.size() - 1) % remaining.size());
            const int current = remaining.at(i);
            const int next = remaining.at((i + 1) % remaining.size());
            if (cross(points.at(previous), points.at(current), points.at(next)) <= 1e-8)
                continue;
            bool containsPoint = false;
            const auto sameXY = [](const LocalPoint &p, const LocalPoint &q) {
                return qAbs(p.x - q.x) <= 1e-9 && qAbs(p.y - q.y) <= 1e-9;
            };
            for (int candidate : remaining) {
                if (candidate == previous || candidate == current || candidate == next)
                    continue;
                const LocalPoint &candPt = points.at(candidate);
                if (sameXY(candPt, points.at(previous)) ||
                    sameXY(candPt, points.at(current)) ||
                    sameXY(candPt, points.at(next)))
                    continue;
                if (pointInTriangle(candPt, points.at(previous),
                                    points.at(current), points.at(next))) {
                    containsPoint = true;
                    break;
                }
            }
            if (containsPoint) continue;
            triangles.append({previous, current, next});
            remaining.removeAt(i);
            clipped = true;
            break;
        }
        if (!clipped) return {};
    }
    if (remaining.size() == 3)
        triangles.append({remaining.at(0), remaining.at(1), remaining.at(2)});
    return triangles;
}

quint32 appendVertex(TerrainMesh *mesh, const QVector3D &vertex)
{
    const quint32 index = static_cast<quint32>(mesh->vertices.size());
    mesh->vertices.append(vertex);
    mesh->minimum.setX(qMin(mesh->minimum.x(), vertex.x()));
    mesh->minimum.setY(qMin(mesh->minimum.y(), vertex.y()));
    mesh->minimum.setZ(qMin(mesh->minimum.z(), vertex.z()));
    mesh->maximum.setX(qMax(mesh->maximum.x(), vertex.x()));
    mesh->maximum.setY(qMax(mesh->maximum.y(), vertex.y()));
    mesh->maximum.setZ(qMax(mesh->maximum.z(), vertex.z()));
    return index;
}

void appendTriangle(TerrainMesh *mesh, quint32 a, quint32 b, quint32 c,
                    MeshMaterial material)
{
    mesh->indices << a << b << c;
    mesh->triangleMaterials.append(static_cast<quint8>(material));
}

double polygonArea(const QVector<LocalPoint> &points)
{
    double area = 0.0;
    for (int i = 0; i < points.size(); ++i) {
        const LocalPoint &a = points.at(i);
        const LocalPoint &b = points.at((i + 1) % points.size());
        area += a.x * b.y - b.x * a.y;
    }
    return area;
}

bool segmentsIntersectProperly(const LocalPoint &a, const LocalPoint &b,
                               const LocalPoint &c, const LocalPoint &d)
{
    const double d1 = cross(a, b, c);
    const double d2 = cross(a, b, d);
    const double d3 = cross(c, d, a);
    const double d4 = cross(c, d, b);
    return ((d1 > 1e-8 && d2 < -1e-8) || (d1 < -1e-8 && d2 > 1e-8)) &&
           ((d3 > 1e-8 && d4 < -1e-8) || (d3 < -1e-8 && d4 > 1e-8));
}

bool bridgeHoleIntoOuter(QVector<LocalPoint> *outer, QVector<LocalPoint> hole)
{
    if (!outer || outer->size() < 3 || hole.size() < 3) return false;
    if (polygonArea(*outer) < 0.0) std::reverse(outer->begin(), outer->end());
    if (polygonArea(hole) > 0.0) std::reverse(hole.begin(), hole.end());

    // Pick the rightmost vertex of the hole ring (guaranteed visible to +X).
    int holeIdx = 0;
    for (int i = 1; i < hole.size(); ++i) {
        if (hole.at(i).x > hole.at(holeIdx).x) holeIdx = i;
    }
    const LocalPoint &m = hole.at(holeIdx);

    // Pick the closest mutually visible vertex on the outer ring.
    int bestOuter = -1;
    double bestDistSq = std::numeric_limits<double>::max();
    for (int i = 0; i < outer->size(); ++i) {
        const LocalPoint &candidate = outer->at(i);
        const double dx = candidate.x - m.x;
        const double dy = candidate.y - m.y;
        const double distSq = dx * dx + dy * dy;
        if (distSq <= 1e-10 || distSq >= bestDistSq) continue;
        bool blocked = false;
        for (int e = 0; e < outer->size() && !blocked; ++e) {
            const int en = (e + 1) % outer->size();
            if (e == i || en == i) continue;
            if (segmentsIntersectProperly(m, candidate, outer->at(e), outer->at(en)))
                blocked = true;
        }
        for (int e = 0; e < hole.size() && !blocked; ++e) {
            const int en = (e + 1) % hole.size();
            if (e == holeIdx || en == holeIdx) continue;
            if (segmentsIntersectProperly(m, candidate, hole.at(e), hole.at(en)))
                blocked = true;
        }
        if (!blocked) {
            bestDistSq = distSq;
            bestOuter = i;
        }
    }
    if (bestOuter < 0) return false;

    QVector<LocalPoint> merged;
    merged.reserve(outer->size() + hole.size() + 2);
    for (int i = 0; i <= bestOuter; ++i) merged.append(outer->at(i));
    for (int k = 0; k < hole.size(); ++k)
        merged.append(hole.at((holeIdx + k) % hole.size()));
    merged.append(hole.at(holeIdx));
    merged.append(outer->at(bestOuter));
    for (int i = bestOuter + 1; i < outer->size(); ++i) merged.append(outer->at(i));
    if (merged.size() > MaximumPolygonPoints) return false;
    *outer = std::move(merged);
    return true;
}

bool triNearRoute(const QVector3D &a, const QVector3D &b, const QVector3D &c,
                  const QVector<QVector2D> &routeLocalPts, double padMeters)
{
    if (routeLocalPts.isEmpty()) return false;
    const double minX = qMin(a.x(), qMin(b.x(), c.x())) - padMeters;
    const double maxX = qMax(a.x(), qMax(b.x(), c.x())) + padMeters;
    const double minY = qMin(a.y(), qMin(b.y(), c.y())) - padMeters;
    const double maxY = qMax(a.y(), qMax(b.y(), c.y())) + padMeters;
    for (const QVector2D &rp : routeLocalPts) {
        if (rp.x() >= minX && rp.x() <= maxX && rp.y() >= minY && rp.y() <= maxY)
            return true;
    }
    return false;
}

double distPointToSeg2DSq(double px, double py, double ax, double ay, double bx, double by)
{
    const double dx = bx - ax;
    const double dy = by - ay;
    const double lenSq = dx * dx + dy * dy;
    const double t = lenSq > 1e-8
        ? qBound(0.0, ((px - ax) * dx + (py - ay) * dy) / lenSq, 1.0) : 0.0;
    const double cx = ax + dx * t - px;
    const double cy = ay + dy * t - py;
    return cx * cx + cy * cy;
}

bool pointInTriangle2D(double px, double py,
                       double ax, double ay, double bx, double by, double cx, double cy)
{
    const double d1 = (px - bx) * (ay - by) - (ax - bx) * (py - by);
    const double d2 = (px - cx) * (by - cy) - (bx - cx) * (py - cy);
    const double d3 = (px - ax) * (cy - ay) - (cx - ax) * (py - ay);
    const bool hasNeg = (d1 < -1e-6) || (d2 < -1e-6) || (d3 < -1e-6);
    const bool hasPos = (d1 > 1e-6) || (d2 > 1e-6) || (d3 > 1e-6);
    return !(hasNeg && hasPos);
}

bool triOverlapsRoadCorridor(const QVector3D &a, const QVector3D &b, const QVector3D &c,
                             const QVector<QVector2D> &routeLocalPts, double halfWidthMeters)
{
    if (routeLocalPts.isEmpty()) return false;
    const double rSq = halfWidthMeters * halfWidthMeters;
    const double cx = (static_cast<double>(a.x()) + b.x() + c.x()) / 3.0;
    const double cy = (static_cast<double>(a.y()) + b.y() + c.y()) / 3.0;
    const double samples[7][2] = {
        {a.x(), a.y()}, {b.x(), b.y()}, {c.x(), c.y()},
        {0.5 * (a.x() + b.x()), 0.5 * (a.y() + b.y())},
        {0.5 * (b.x() + c.x()), 0.5 * (b.y() + c.y())},
        {0.5 * (c.x() + a.x()), 0.5 * (c.y() + a.y())},
        {cx, cy}
    };
    for (const auto &s : samples) {
        if (minDistanceToRouteSq(s[0], s[1], routeLocalPts) < rSq) return true;
    }
    const double minX = qMin(a.x(), qMin(b.x(), c.x())) - halfWidthMeters;
    const double maxX = qMax(a.x(), qMax(b.x(), c.x())) + halfWidthMeters;
    const double minY = qMin(a.y(), qMin(b.y(), c.y())) - halfWidthMeters;
    const double maxY = qMax(a.y(), qMax(b.y(), c.y())) + halfWidthMeters;
    for (const QVector2D &rp : routeLocalPts) {
        const double rx = rp.x(), ry = rp.y();
        if (rx < minX || rx > maxX || ry < minY || ry > maxY) continue;
        if (pointInTriangle2D(rx, ry, a.x(), a.y(), b.x(), b.y(), c.x(), c.y())) return true;
        if (distPointToSeg2DSq(rx, ry, a.x(), a.y(), b.x(), b.y()) < rSq ||
            distPointToSeg2DSq(rx, ry, b.x(), b.y(), c.x(), c.y()) < rSq ||
            distPointToSeg2DSq(rx, ry, c.x(), c.y(), a.x(), a.y()) < rSq)
            return true;
    }
    return false;
}

void appendDrapedSubdividedTriangle(
    TerrainMesh *mesh, MeshMaterial material,
    const QVector3D &a, const QVector3D &b, const QVector3D &c,
    const ElevationRaster &terrain, double originLatitude, double originLongitude,
    const TerrainMesh *renderedTerrain, double surfaceOffset, int depth,
    const QVector<QVector2D> &routeLocalPts)
{
    const double lenAB = std::hypot(b.x() - a.x(), b.y() - a.y());
    const double lenBC = std::hypot(c.x() - b.x(), c.y() - b.y());
    const double lenCA = std::hypot(a.x() - c.x(), a.y() - c.y());
    const double maxLen = qMax(lenAB, qMax(lenBC, lenCA));
    // Guard against corrupt coordinates while subdividing large forests/fields
    // to conform to curved hillsides instead of floating above roads/valleys.
    constexpr double MaxAllowedEdgeMeters = 2500.0;
    constexpr double SubdivideThresholdMeters = 36.0;
    constexpr double NearRouteThresholdMeters = 28.0;
    constexpr double RoadCorridorSplitMeters = 14.0;
    constexpr qsizetype SubdivideSoftVertexCap = 600000;
    constexpr qsizetype SubdivideSoftIndexCap = 1800000;
    constexpr qsizetype HardSubdivideVertexCap = MaximumOsmSceneVertices - 250000;
    constexpr qsizetype HardSubdivideIndexCap = MaximumOsmSceneIndices - 750000;
    if (depth == 0 && maxLen > MaxAllowedEdgeMeters) return;

    const double cx = (static_cast<double>(a.x()) + b.x() + c.x()) / 3.0;
    const double cy = (static_cast<double>(a.y()) + b.y() + c.y()) / 3.0;
    const double avgTriZ = (static_cast<double>(a.z()) + b.z() + c.z()) / 3.0;
    double centerGroundZ = avgTriZ - surfaceOffset;
    const bool hasCenterGround = sampleLocalSurfaceZ(
        terrain, originLatitude, originLongitude, renderedTerrain, cx, cy, &centerGroundZ);
    const double centroidDeviation = hasCenterGround
        ? (avgTriZ - (centerGroundZ + surfaceOffset)) : 0.0;

    const bool nearRoute = triNearRoute(a, b, c, routeLocalPts, 65.0);
    const bool overlapsRoad = nearRoute && triOverlapsRoadCorridor(a, b, c, routeLocalPts, 3.6);
    const bool underSoftCap = mesh->vertices.size() < SubdivideSoftVertexCap &&
                              mesh->indices.size() < SubdivideSoftIndexCap;
    const bool underHardCap = mesh->vertices.size() < HardSubdivideVertexCap &&
                              mesh->indices.size() < HardSubdivideIndexCap;
    const bool needsRoadSplit = overlapsRoad && underHardCap && depth < 6 &&
        maxLen > RoadCorridorSplitMeters;
    const bool needsNearRouteSplit = nearRoute && underHardCap && depth < 4 &&
        (maxLen > NearRouteThresholdMeters || qAbs(centroidDeviation) > 0.30);
    const bool needsGeneralSplit = underSoftCap && depth < 3 &&
        (maxLen > SubdivideThresholdMeters || qAbs(centroidDeviation) > 0.45);
    if (needsRoadSplit || needsNearRouteSplit || needsGeneralSplit) {
        auto makeMid = [&](const QVector3D &p, const QVector3D &q) {
            const double mx = 0.5 * (p.x() + q.x());
            const double my = 0.5 * (p.y() + q.y());
            double mz = 0.5 * (p.z() + q.z()) - surfaceOffset;
            sampleLocalSurfaceZ(terrain, originLatitude, originLongitude,
                                renderedTerrain, mx, my, &mz);
            return QVector3D(static_cast<float>(mx), static_cast<float>(my),
                             static_cast<float>(mz + surfaceOffset));
        };
        const QVector3D mAB = makeMid(a, b);
        const QVector3D mBC = makeMid(b, c);
        const QVector3D mCA = makeMid(c, a);
        appendDrapedSubdividedTriangle(mesh, material, a, mAB, mCA, terrain, originLatitude, originLongitude, renderedTerrain, surfaceOffset, depth + 1, routeLocalPts);
        appendDrapedSubdividedTriangle(mesh, material, mAB, b, mBC, terrain, originLatitude, originLongitude, renderedTerrain, surfaceOffset, depth + 1, routeLocalPts);
        appendDrapedSubdividedTriangle(mesh, material, mCA, mBC, c, terrain, originLatitude, originLongitude, renderedTerrain, surfaceOffset, depth + 1, routeLocalPts);
        appendDrapedSubdividedTriangle(mesh, material, mAB, mBC, mCA, terrain, originLatitude, originLongitude, renderedTerrain, surfaceOffset, depth + 1, routeLocalPts);
        return;
    }
    // Safety guard: never allow any draped vegetation/field triangle to float
    // over the road or intrude across the carriageway/shoulder corridor.
    if (hasCenterGround && nearRoute && centroidDeviation > 0.45) return;
    if (nearRoute && triOverlapsRoadCorridor(a, b, c, routeLocalPts, 3.95)) return;
    const quint32 ia = appendVertex(mesh, a);
    const quint32 ib = appendVertex(mesh, b);
    const quint32 ic = appendVertex(mesh, c);
    appendTriangle(mesh, ia, ib, ic, material);
}

bool appendPolygon(const OsmFeature &feature, const ElevationRaster &terrain,
                   double originLatitude, double originLongitude,
                   TerrainMesh *mesh, MeshMaterial material,
                   double surfaceOffset, double extrusionHeight,
                   const TerrainMesh *renderedTerrain = nullptr,
                   const QVector<QVector2D> &routeLocalPts = {})
{
    if (!feature.closed || feature.points.size() < 3 ||
        feature.points.size() > MaximumPolygonPoints) return false;
    QVector<LocalPoint> outerPoints;
    outerPoints.reserve(feature.points.size());
    for (const OsmCoordinate &coordinate : feature.points) {
        LocalPoint point;
        if (!toLocalPoint(coordinate, terrain, originLatitude, originLongitude,
                          &point, renderedTerrain, false))
            return false;
        outerPoints.append(point);
    }

    QVector<QVector<LocalPoint>> holeRings;
    if (!feature.innerRings.isEmpty()) {
        holeRings.reserve(feature.innerRings.size());
        for (const auto &rawHole : feature.innerRings) {
            if (rawHole.size() < 3 || rawHole.size() > MaximumPolygonPoints) continue;
            QVector<LocalPoint> hole;
            hole.reserve(rawHole.size());
            bool ok = true;
            for (const OsmCoordinate &coord : rawHole) {
                LocalPoint hp;
                if (!toLocalPoint(coord, terrain, originLatitude, originLongitude,
                                  &hp, renderedTerrain, false)) {
                    ok = false;
                    break;
                }
                hole.append(hp);
            }
            if (ok && qAbs(polygonArea(hole)) > 1e-6) holeRings.append(std::move(hole));
        }
    }

    QVector<LocalPoint> points = outerPoints;
    if (!holeRings.isEmpty()) {
        // Process rightmost holes first so bridge visibility stays valid.
        std::sort(holeRings.begin(), holeRings.end(),
            [](const QVector<LocalPoint> &a, const QVector<LocalPoint> &b) {
                double maxA = std::numeric_limits<double>::lowest();
                double maxB = std::numeric_limits<double>::lowest();
                for (const LocalPoint &p : a) maxA = qMax(maxA, p.x);
                for (const LocalPoint &p : b) maxB = qMax(maxB, p.x);
                return maxA > maxB;
            });
        QVector<QVector<LocalPoint>> keptHoles;
        keptHoles.reserve(holeRings.size());
        for (const QVector<LocalPoint> &hole : std::as_const(holeRings)) {
            if (bridgeHoleIntoOuter(&points, hole)) {
                keptHoles.append(hole);
            }
        }
        holeRings = std::move(keptHoles);
    }

    const QVector<QVector<int>> triangles = triangulate(points);
    if (triangles.isEmpty()) return false;

    if (extrusionHeight <= 0.0) {
        // Subdivide large draped field/vegetation triangles so they conform
        // closely to curved hillsides instead of floating across valleys.
        for (const QVector<int> &tri : triangles) {
            const LocalPoint &p0 = points.at(tri.at(0));
            const LocalPoint &p1 = points.at(tri.at(1));
            const LocalPoint &p2 = points.at(tri.at(2));
            appendDrapedSubdividedTriangle(
                mesh, material,
                QVector3D(static_cast<float>(p0.x), static_cast<float>(p0.y),
                          static_cast<float>(p0.z + surfaceOffset)),
                QVector3D(static_cast<float>(p1.x), static_cast<float>(p1.y),
                          static_cast<float>(p1.z + surfaceOffset)),
                QVector3D(static_cast<float>(p2.x), static_cast<float>(p2.y),
                          static_cast<float>(p2.z + surfaceOffset)),
                terrain, originLatitude, originLongitude, renderedTerrain,
                surfaceOffset, 0, routeLocalPts);
        }
        return true;
    }

    QVector<quint32> baseIndices;
    baseIndices.reserve(points.size());
    for (const LocalPoint &point : points)
        baseIndices.append(appendVertex(mesh, QVector3D(
            static_cast<float>(point.x), static_cast<float>(point.y),
            static_cast<float>(point.z + surfaceOffset))));

    if (extrusionHeight > 0.0) {
        QVector<quint32> topIndices;
        topIndices.reserve(points.size());
        for (const LocalPoint &point : points)
            topIndices.append(appendVertex(mesh, QVector3D(
                static_cast<float>(point.x), static_cast<float>(point.y),
                static_cast<float>(point.z + extrusionHeight))));
        for (const QVector<int> &triangle : triangles)
            appendTriangle(mesh, topIndices.at(triangle.at(0)),
                           topIndices.at(triangle.at(1)),
                           topIndices.at(triangle.at(2)), material);
        auto emitWallRing = [&](const QVector<LocalPoint> &ring) {
            QVector<quint32> rBase, rTop;
            rBase.reserve(ring.size());
            rTop.reserve(ring.size());
            for (const LocalPoint &p : ring) {
                rBase.append(appendVertex(mesh, QVector3D(
                    static_cast<float>(p.x), static_cast<float>(p.y),
                    static_cast<float>(p.z + surfaceOffset))));
                rTop.append(appendVertex(mesh, QVector3D(
                    static_cast<float>(p.x), static_cast<float>(p.y),
                    static_cast<float>(p.z + extrusionHeight))));
            }
            for (int i = 0; i < ring.size(); ++i) {
                const int next = (i + 1) % ring.size();
                appendTriangle(mesh, rBase.at(i), rBase.at(next), rTop.at(next), material);
                appendTriangle(mesh, rBase.at(i), rTop.at(next), rTop.at(i), material);
            }
        };
        if (holeRings.isEmpty()) {
            for (int i = 0; i < points.size(); ++i) {
                const int next = (i + 1) % points.size();
                appendTriangle(mesh, baseIndices.at(i), baseIndices.at(next),
                               topIndices.at(next), material);
                appendTriangle(mesh, baseIndices.at(i), topIndices.at(next),
                               topIndices.at(i), material);
            }
        } else {
            emitWallRing(outerPoints);
            for (const QVector<LocalPoint> &hole : std::as_const(holeRings))
                emitWallRing(hole);
        }
    } else {
        for (const QVector<int> &triangle : triangles)
            appendTriangle(mesh, baseIndices.at(triangle.at(0)),
                           baseIndices.at(triangle.at(1)),
                           baseIndices.at(triangle.at(2)), material);
    }
    return true;
}

double lineWidth(const OsmFeature &feature, double defaultWidth)
{
    bool ok = false;
    QString width = feature.tags.value(QStringLiteral("width")).trimmed();
    width.remove(QStringLiteral("m"), Qt::CaseInsensitive);
    const double parsed = width.toDouble(&ok);
    return ok && std::isfinite(parsed) && parsed > 0.5 && parsed <= 100.0
        ? parsed : defaultWidth;
}

bool appendRibbon(const OsmFeature &feature, const ElevationRaster &terrain,
                  double originLatitude, double originLongitude,
                  TerrainMesh *mesh, MeshMaterial material,
                  double defaultWidth, double verticalOffset,
                  const TerrainMesh *renderedTerrain = nullptr)
{
    if (feature.points.size() < 2 || feature.points.size() > 10000) return false;
    const double halfWidth = lineWidth(feature, defaultWidth) * 0.5;
    constexpr double MaxSegmentLengthMeters = 10.0;
    bool added = false;
    for (int i = 0; i + 1 < feature.points.size(); ++i) {
        LocalPoint startPt, endPt;
        if (!toLocalPoint(feature.points.at(i), terrain, originLatitude,
                          originLongitude, &startPt, renderedTerrain, false) ||
            !toLocalPoint(feature.points.at(i + 1), terrain, originLatitude,
                          originLongitude, &endPt, renderedTerrain, false)) continue;
        const double totalDx = endPt.x - startPt.x;
        const double totalDy = endPt.y - startPt.y;
        const double totalLen = std::hypot(totalDx, totalDy);
        if (totalLen < 0.1) continue;
        const int steps = qBound(1, qCeil(totalLen / MaxSegmentLengthMeters), 32);
        const double px = -totalDy / totalLen * halfWidth;
        const double py = totalDx / totalLen * halfWidth;
        for (int s = 0; s < steps; ++s) {
            const double t0 = static_cast<double>(s) / steps;
            const double t1 = static_cast<double>(s + 1) / steps;
            const double ax = startPt.x + totalDx * t0, ay = startPt.y + totalDy * t0;
            const double bx = startPt.x + totalDx * t1, by = startPt.y + totalDy * t1;
            double zaL = 0.0, zaR = 0.0, zbL = 0.0, zbR = 0.0;
            if (!sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, ax + px, ay + py, &zaL) ||
                !sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, ax - px, ay - py, &zaR) ||
                !sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, bx + px, by + py, &zbL) ||
                !sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, bx - px, by - py, &zbR))
                continue;
            const double zaDeck = qMax(zaL, zaR) + verticalOffset;
            const double zbDeck = qMax(zbL, zbR) + verticalOffset;
            const quint32 aLeft = appendVertex(mesh, QVector3D(
                static_cast<float>(ax + px), static_cast<float>(ay + py), static_cast<float>(zaDeck)));
            const quint32 aRight = appendVertex(mesh, QVector3D(
                static_cast<float>(ax - px), static_cast<float>(ay - py), static_cast<float>(zaDeck)));
            const quint32 bLeft = appendVertex(mesh, QVector3D(
                static_cast<float>(bx + px), static_cast<float>(by + py), static_cast<float>(zbDeck)));
            const quint32 bRight = appendVertex(mesh, QVector3D(
                static_cast<float>(bx - px), static_cast<float>(by - py), static_cast<float>(zbDeck)));
            appendTriangle(mesh, aLeft, aRight, bLeft, material);
            appendTriangle(mesh, aRight, bRight, bLeft, material);
            // Grounded side girders/abutments descending into terrain.
            const double zaBot = qMin(zaL, zaR) - 2.0;
            const double zbBot = qMin(zbL, zbR) - 2.0;
            const quint32 aLB = appendVertex(mesh, QVector3D(static_cast<float>(ax + px), static_cast<float>(ay + py), static_cast<float>(zaBot)));
            const quint32 bLB = appendVertex(mesh, QVector3D(static_cast<float>(bx + px), static_cast<float>(by + py), static_cast<float>(zbBot)));
            const quint32 aRB = appendVertex(mesh, QVector3D(static_cast<float>(ax - px), static_cast<float>(ay - py), static_cast<float>(zaBot)));
            const quint32 bRB = appendVertex(mesh, QVector3D(static_cast<float>(bx - px), static_cast<float>(by - py), static_cast<float>(zbBot)));
            appendTriangle(mesh, aLeft, bLeft, bLB, MeshMaterial::Rock);
            appendTriangle(mesh, aLeft, bLB, aLB, MeshMaterial::Rock);
            appendTriangle(mesh, aRight, bRB, bRight, MeshMaterial::Rock);
            appendTriangle(mesh, aRight, aRB, bRB, MeshMaterial::Rock);
            added = true;
        }
    }
    return added;
}

void appendRailBox(TerrainMesh *mesh, const QVector3D &p0, const QVector3D &p1,
                   double halfThickness, double zBotA, double zTopA,
                   double zBotB, double zTopB, MeshMaterial mat)
{
    const double dx = p1.x() - p0.x();
    const double dy = p1.y() - p0.y();
    const double len = std::hypot(dx, dy);
    if (len < 1e-4) return;
    const float nx = static_cast<float>(-dy / len * halfThickness);
    const float ny = static_cast<float>(dx / len * halfThickness);
    const float zbA = static_cast<float>(zBotA);
    const float ztA = static_cast<float>(zTopA);
    const float zbB = static_cast<float>(zBotB);
    const float ztB = static_cast<float>(zTopB);
    const quint32 aBL = appendVertex(mesh, QVector3D(p0.x() + nx, p0.y() + ny, zbA));
    const quint32 aBR = appendVertex(mesh, QVector3D(p0.x() - nx, p0.y() - ny, zbA));
    const quint32 bBL = appendVertex(mesh, QVector3D(p1.x() + nx, p1.y() + ny, zbB));
    const quint32 bBR = appendVertex(mesh, QVector3D(p1.x() - nx, p1.y() - ny, zbB));
    const quint32 aTL = appendVertex(mesh, QVector3D(p0.x() + nx, p0.y() + ny, ztA));
    const quint32 aTR = appendVertex(mesh, QVector3D(p0.x() - nx, p0.y() - ny, ztA));
    const quint32 bTL = appendVertex(mesh, QVector3D(p1.x() + nx, p1.y() + ny, ztB));
    const quint32 bTR = appendVertex(mesh, QVector3D(p1.x() - nx, p1.y() - ny, ztB));
    // Left face, right face, top cap, and end caps (visible from every angle).
    appendTriangle(mesh, aBL, bBL, bTL, mat);
    appendTriangle(mesh, aBL, bTL, aTL, mat);
    appendTriangle(mesh, aBR, bTR, bBR, mat);
    appendTriangle(mesh, aBR, aTR, bTR, mat);
    appendTriangle(mesh, aTL, bTL, bTR, mat);
    appendTriangle(mesh, aTL, bTR, aTR, mat);
    appendTriangle(mesh, aBL, aTL, aTR, mat);
    appendTriangle(mesh, aBL, aTR, aBR, mat);
    appendTriangle(mesh, bBL, bBR, bTR, mat);
    appendTriangle(mesh, bBL, bTR, bTL, mat);
}

void appendRailPost(TerrainMesh *mesh, double cx, double cy, double zBot, double zTop,
                    double halfW, MeshMaterial mat)
{
    const float w = static_cast<float>(halfW);
    const float x = static_cast<float>(cx), y = static_cast<float>(cy);
    const float zb = static_cast<float>(zBot), zt = static_cast<float>(zTop);
    const quint32 v0 = appendVertex(mesh, QVector3D(x - w, y - w, zb));
    const quint32 v1 = appendVertex(mesh, QVector3D(x + w, y - w, zb));
    const quint32 v2 = appendVertex(mesh, QVector3D(x + w, y + w, zb));
    const quint32 v3 = appendVertex(mesh, QVector3D(x - w, y + w, zb));
    const quint32 t0 = appendVertex(mesh, QVector3D(x - w, y - w, zt));
    const quint32 t1 = appendVertex(mesh, QVector3D(x + w, y - w, zt));
    const quint32 t2 = appendVertex(mesh, QVector3D(x + w, y + w, zt));
    const quint32 t3 = appendVertex(mesh, QVector3D(x - w, y + w, zt));
    appendTriangle(mesh, v0, v1, t1, mat); appendTriangle(mesh, v0, t1, t0, mat);
    appendTriangle(mesh, v1, v2, t2, mat); appendTriangle(mesh, v1, t2, t1, mat);
    appendTriangle(mesh, v2, v3, t3, mat); appendTriangle(mesh, v2, t3, t2, mat);
    appendTriangle(mesh, v3, v0, t0, mat); appendTriangle(mesh, v3, t0, t3, mat);
    appendTriangle(mesh, t0, t1, t2, mat); appendTriangle(mesh, t0, t2, t3, mat);
}

bool projectOntoRoute(double px, double py, const QVector<QVector2D> &routePts,
                      double maxDist, double *outX, double *outY,
                      double *outTx = nullptr, double *outTy = nullptr)
{
    double bestSq = maxDist * maxDist;
    bool found = false;
    for (int i = 0; i + 1 < routePts.size(); ++i) {
        const double ax = routePts.at(i).x(), ay = routePts.at(i).y();
        const double bx = routePts.at(i + 1).x(), by = routePts.at(i + 1).y();
        const double dx = bx - ax, dy = by - ay;
        const double lenSq = dx * dx + dy * dy;
        if (lenSq < 1e-8) continue;
        const double t = qBound(0.0, ((px - ax) * dx + (py - ay) * dy) / lenSq, 1.0);
        const double cx = ax + dx * t, cy = ay + dy * t;
        const double dSq = (cx - px) * (cx - px) + (cy - py) * (cy - py);
        if (dSq < bestSq) {
            bestSq = dSq;
            *outX = cx;
            *outY = cy;
            if (outTx && outTy) {
                const double len = std::sqrt(lenSq);
                *outTx = dx / len;
                *outTy = dy / len;
            }
            found = true;
        }
    }
    return found;
}

bool appendBridge(const OsmFeature &feature, const ElevationRaster &terrain,
                  double originLatitude, double originLongitude,
                  TerrainMesh *mesh, double defaultWidth,
                  const TerrainMesh *renderedTerrain = nullptr,
                  const QVector<QVector2D> &routeLocalPts = {})
{
    if (feature.points.size() < 2 || feature.points.size() > 10000) return false;
    const double baseHalfWidth = lineWidth(feature, defaultWidth) * 0.5;
    // Match the adjacent road level (never elevate bridges into the sky).
    constexpr double BridgeRoadLiftMeters = 0.30;
    constexpr double CurbWidthMeters = 0.24;
    constexpr double CurbHeightMeters = 0.18;
    constexpr double RailHeightMeters = 0.98;
    constexpr double RailPostSpacingMeters = 2.2;
    constexpr double MaxSegmentLengthMeters = 8.0;
    bool added = false;
    for (int i = 0; i + 1 < feature.points.size(); ++i) {
        LocalPoint startPt, endPt;
        if (!toLocalPoint(feature.points.at(i), terrain, originLatitude,
                          originLongitude, &startPt, renderedTerrain, false) ||
            !toLocalPoint(feature.points.at(i + 1), terrain, originLatitude,
                          originLongitude, &endPt, renderedTerrain, false)) continue;
        double halfWidth = baseHalfWidth;
        // Snap bridges that carry the hero GPX route onto the exact rendered
        // road centerline and align curbs outside the ±2.50 m road edges so
        // railings never cut into the asphalt lane.
        if (routeLocalPts.size() >= 2) {
            const double rawDx = endPt.x - startPt.x;
            const double rawDy = endPt.y - startPt.y;
            const double rawLen = std::hypot(rawDx, rawDy);
            double sx = 0.0, sy = 0.0, ex = 0.0, ey = 0.0;
            double rtx = 0.0, rty = 0.0;
            if (rawLen >= 0.2 &&
                projectOntoRoute(startPt.x, startPt.y, routeLocalPts, 6.0, &sx, &sy, &rtx, &rty) &&
                projectOntoRoute(endPt.x, endPt.y, routeLocalPts, 6.0, &ex, &ey)) {
                const double dot = qAbs((rawDx / rawLen) * rtx + (rawDy / rawLen) * rty);
                if (dot >= 0.70 && std::hypot(ex - sx, ey - sy) >= 0.2) {
                    startPt.x = sx; startPt.y = sy;
                    endPt.x = ex; endPt.y = ey;
                    sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, startPt.x, startPt.y, &startPt.z);
                    sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, endPt.x, endPt.y, &endPt.z);
                    halfWidth = qMax(halfWidth, 2.5 + 0.14);
                }
            }
        }
        const double totalDx = endPt.x - startPt.x;
        const double totalDy = endPt.y - startPt.y;
        const double totalLen = std::hypot(totalDx, totalDy);
        if (totalLen < 0.2) continue;
        const double ux = totalDx / totalLen;
        const double uy = totalDy / totalLen;
        const double px = -uy * halfWidth;
        const double py = ux * halfWidth;
        const double cx = -uy * (halfWidth + CurbWidthMeters);
        const double cy = ux * (halfWidth + CurbWidthMeters);
        const double railOffX = -uy * (halfWidth + CurbWidthMeters * 0.55);
        const double railOffY = ux * (halfWidth + CurbWidthMeters * 0.55);

        // Anchor bridge endpoints strictly to abutment ground + road lift so
        // short bridges stay level across streams instead of rising or diving.
        double startL = startPt.z, startR = startPt.z;
        double endL = endPt.z, endR = endPt.z;
        sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, startPt.x + px, startPt.y + py, &startL);
        sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, startPt.x - px, startPt.y - py, &startR);
        sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, endPt.x + px, endPt.y + py, &endL);
        sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, endPt.x - px, endPt.y - py, &endR);
        const double startDeckZ = qMax(startPt.z, qMax(startL, startR)) + BridgeRoadLiftMeters;
        const double endDeckZ = qMax(endPt.z, qMax(endL, endR)) + BridgeRoadLiftMeters;

        const int steps = qBound(1, qCeil(totalLen / MaxSegmentLengthMeters), 32);
        for (int s = 0; s < steps; ++s) {
            const double t0 = static_cast<double>(s) / steps;
            const double t1 = static_cast<double>(s + 1) / steps;
            const double ax = startPt.x + totalDx * t0, ay = startPt.y + totalDy * t0;
            const double bx = startPt.x + totalDx * t1, by = startPt.y + totalDy * t1;
            const double zaDeck = startDeckZ + (endDeckZ - startDeckZ) * t0;
            const double zbDeck = startDeckZ + (endDeckZ - startDeckZ) * t1;
            double zaGround = zaDeck, zbGround = zbDeck;
            sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, ax, ay, &zaGround);
            sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, bx, by, &zbGround);
            const double zaBot = qMin(zaGround, zaDeck) - 1.8;
            const double zbBot = qMin(zbGround, zbDeck) - 1.8;

            // Level paved carriageway deck.
            const quint32 aL = appendVertex(mesh, QVector3D(static_cast<float>(ax + px), static_cast<float>(ay + py), static_cast<float>(zaDeck)));
            const quint32 aR = appendVertex(mesh, QVector3D(static_cast<float>(ax - px), static_cast<float>(ay - py), static_cast<float>(zaDeck)));
            const quint32 bL = appendVertex(mesh, QVector3D(static_cast<float>(bx + px), static_cast<float>(by + py), static_cast<float>(zbDeck)));
            const quint32 bR = appendVertex(mesh, QVector3D(static_cast<float>(bx - px), static_cast<float>(by - py), static_cast<float>(zbDeck)));
            appendTriangle(mesh, aL, aR, bL, MeshMaterial::Road);
            appendTriangle(mesh, aR, bR, bL, MeshMaterial::Road);

            // Low concrete curbs + thin fascia descending cleanly to stream bank.
            for (int side = -1; side <= 1; side += 2) {
                const double ix = side * px, iy = side * py;
                const double ox = side * cx, oy = side * cy;
                const float azTop = static_cast<float>(zaDeck + CurbHeightMeters);
                const float bzTop = static_cast<float>(zbDeck + CurbHeightMeters);
                const quint32 iA = appendVertex(mesh, QVector3D(static_cast<float>(ax + ix), static_cast<float>(ay + iy), azTop));
                const quint32 oA = appendVertex(mesh, QVector3D(static_cast<float>(ax + ox), static_cast<float>(ay + oy), azTop));
                const quint32 iB = appendVertex(mesh, QVector3D(static_cast<float>(bx + ix), static_cast<float>(by + iy), bzTop));
                const quint32 oB = appendVertex(mesh, QVector3D(static_cast<float>(bx + ox), static_cast<float>(by + oy), bzTop));
                const quint32 iADeck = appendVertex(mesh, QVector3D(static_cast<float>(ax + ix), static_cast<float>(ay + iy), static_cast<float>(zaDeck)));
                const quint32 iBDeck = appendVertex(mesh, QVector3D(static_cast<float>(bx + ix), static_cast<float>(by + iy), static_cast<float>(zbDeck)));
                const quint32 oABot = appendVertex(mesh, QVector3D(static_cast<float>(ax + ox), static_cast<float>(ay + oy), static_cast<float>(zaBot)));
                const quint32 oBBot = appendVertex(mesh, QVector3D(static_cast<float>(bx + ox), static_cast<float>(by + oy), static_cast<float>(zbBot)));
                appendTriangle(mesh, iA, oA, iB, MeshMaterial::Rock);
                appendTriangle(mesh, oA, oB, iB, MeshMaterial::Rock);
                appendTriangle(mesh, iADeck, iA, iB, MeshMaterial::Rock);
                appendTriangle(mesh, iADeck, iB, iBDeck, MeshMaterial::Rock);
                appendTriangle(mesh, oA, oABot, oBBot, MeshMaterial::Rock);
                appendTriangle(mesh, oA, oBBot, oB, MeshMaterial::Rock);
            }
            added = true;
        }

        // Open metal railings ("zábradlí") along both curbs: vertical posts +
        // mid rail + top handrail.
        const int postCount = qMax(2, qCeil(totalLen / RailPostSpacingMeters) + 1);
        for (int side = -1; side <= 1; side += 2) {
            const double rx = side * railOffX;
            const double ry = side * railOffY;
            const QVector3D rStart(static_cast<float>(startPt.x + rx), static_cast<float>(startPt.y + ry), 0.0F);
            const QVector3D rEnd(static_cast<float>(endPt.x + rx), static_cast<float>(endPt.y + ry), 0.0F);
            const double avgStart = startDeckZ + CurbHeightMeters;
            const double avgEnd = endDeckZ + CurbHeightMeters;
            // Follow exact sloped deck height from start abutment to end abutment.
            appendRailBox(mesh, rStart, rEnd, 0.032,
                          avgStart + RailHeightMeters - 0.07, avgStart + RailHeightMeters,
                          avgEnd + RailHeightMeters - 0.07, avgEnd + RailHeightMeters,
                          MeshMaterial::Rock);
            appendRailBox(mesh, rStart, rEnd, 0.025,
                          avgStart + RailHeightMeters * 0.50 - 0.03, avgStart + RailHeightMeters * 0.50 + 0.03,
                          avgEnd + RailHeightMeters * 0.50 - 0.03, avgEnd + RailHeightMeters * 0.50 + 0.03,
                          MeshMaterial::Rock);
            for (int p = 0; p < postCount; ++p) {
                const double tp = static_cast<double>(p) / (postCount - 1);
                const double pxPos = startPt.x + totalDx * tp + rx;
                const double pyPos = startPt.y + totalDy * tp + ry;
                const double baseZ = (startDeckZ + (endDeckZ - startDeckZ) * tp) + CurbHeightMeters - 0.02;
                appendRailPost(mesh, pxPos, pyPos, baseZ, baseZ + RailHeightMeters, 0.038, MeshMaterial::Rock);
            }
        }
    }
    return added;
}

bool appendLandmark(const OsmFeature &feature, const ElevationRaster &terrain,
                    double originLatitude, double originLongitude,
                    TerrainMesh *mesh, const TerrainMesh *renderedTerrain = nullptr)
{
    if (feature.points.isEmpty()) return false;
    LocalPoint point;
    if (!toLocalPoint(feature.points.constFirst(), terrain, originLatitude,
                      originLongitude, &point, renderedTerrain, false)) return false;
    constexpr int Sides = 8;
    constexpr double BaseRadius = 3.2;
    constexpr double ShaftRadius = 2.0;
    constexpr double PedestalZ = 2.8;
    constexpr double ShaftTopZ = 10.5;
    constexpr double HeightMeters = 15.5;
    const double baseZ = point.z - 4.0; // Deep foundation anchor on steep terrain.
    quint32 bot[Sides], mid[Sides], top[Sides];
    for (int i = 0; i < Sides; ++i) {
        const double ang = (2.0 * Pi * i) / Sides;
        const double ca = std::cos(ang), sa = std::sin(ang);
        bot[i] = appendVertex(mesh, QVector3D(static_cast<float>(point.x + ca * BaseRadius),
                                              static_cast<float>(point.y + sa * BaseRadius),
                                              static_cast<float>(baseZ)));
        mid[i] = appendVertex(mesh, QVector3D(static_cast<float>(point.x + ca * BaseRadius),
                                              static_cast<float>(point.y + sa * BaseRadius),
                                              static_cast<float>(point.z + PedestalZ)));
        top[i] = appendVertex(mesh, QVector3D(static_cast<float>(point.x + ca * ShaftRadius),
                                              static_cast<float>(point.y + sa * ShaftRadius),
                                              static_cast<float>(point.z + ShaftTopZ)));
    }
    const quint32 apex = appendVertex(mesh, QVector3D(
        static_cast<float>(point.x), static_cast<float>(point.y),
        static_cast<float>(point.z + HeightMeters)));
    for (int i = 0; i < Sides; ++i) {
        const int n = (i + 1) % Sides;
        appendTriangle(mesh, bot[i], bot[n], mid[n], MeshMaterial::Rock);
        appendTriangle(mesh, bot[i], mid[n], mid[i], MeshMaterial::Rock);
        appendTriangle(mesh, mid[i], mid[n], top[n], MeshMaterial::Landmark);
        appendTriangle(mesh, mid[i], top[n], top[i], MeshMaterial::Landmark);
        appendTriangle(mesh, top[i], top[n], apex, MeshMaterial::BuildingRoof);
    }
    return true;
}

} // namespace

bool appendWaterPolygon(const OsmFeature &feature, const ElevationRaster &terrain,
                        double originLatitude, double originLongitude,
                        TerrainMesh *mesh, const TerrainMesh *renderedTerrain)
{
    if (!feature.closed || feature.points.size() < 3 ||
        feature.points.size() > MaximumPolygonPoints) return false;
    QVector<LocalPoint> outerPoints;
    outerPoints.reserve(feature.points.size());
    double minBankElevation = std::numeric_limits<double>::max();
    for (const OsmCoordinate &coordinate : feature.points) {
        LocalPoint point;
        if (!toLocalPoint(coordinate, terrain, originLatitude, originLongitude,
                          &point, renderedTerrain, true))
            return false;
        minBankElevation = qMin(minBankElevation, point.z);
        outerPoints.append(point);
    }
    if (!std::isfinite(minBankElevation)) return false;
    // Level closed ponds/lakes at the lowest shoreline sample + a small
    // anti-z-fighting offset, then drop shoreline skirts below ground so no
    // viewing angle can reveal a floating edge.
    constexpr double WaterSurfaceLiftMeters = 0.04;
    constexpr double WaterSkirtDepthMeters = 1.5;
    const double waterLevel = minBankElevation + WaterSurfaceLiftMeters;
    for (LocalPoint &p : outerPoints) p.z = waterLevel;

    QVector<QVector<LocalPoint>> holeRings;
    for (const auto &rawHole : feature.innerRings) {
        if (rawHole.size() < 3 || rawHole.size() > MaximumPolygonPoints) continue;
        QVector<LocalPoint> hole;
        hole.reserve(rawHole.size());
        bool ok = true;
        for (const OsmCoordinate &coord : rawHole) {
            LocalPoint hp;
            if (!toLocalPoint(coord, terrain, originLatitude, originLongitude,
                              &hp, renderedTerrain, true)) {
                ok = false;
                break;
            }
            hp.z = waterLevel;
            hole.append(hp);
        }
        if (ok && qAbs(polygonArea(hole)) > 1e-6) holeRings.append(std::move(hole));
    }

    QVector<LocalPoint> merged = outerPoints;
    if (!holeRings.isEmpty()) {
        std::sort(holeRings.begin(), holeRings.end(),
            [](const QVector<LocalPoint> &a, const QVector<LocalPoint> &b) {
                double maxA = std::numeric_limits<double>::lowest();
                double maxB = std::numeric_limits<double>::lowest();
                for (const LocalPoint &p : a) maxA = qMax(maxA, p.x);
                for (const LocalPoint &p : b) maxB = qMax(maxB, p.x);
                return maxA > maxB;
            });
        for (const QVector<LocalPoint> &hole : std::as_const(holeRings)) {
            if (!bridgeHoleIntoOuter(&merged, hole)) return false;
        }
    }
    const QVector<QVector<int>> triangles = triangulate(merged);
    if (triangles.isEmpty()) return false;
    QVector<quint32> topIndices;
    topIndices.reserve(merged.size());
    for (const LocalPoint &p : merged) {
        topIndices.append(appendVertex(mesh, QVector3D(
            static_cast<float>(p.x), static_cast<float>(p.y),
            static_cast<float>(waterLevel))));
    }
    for (const QVector<int> &tri : triangles) {
        appendTriangle(mesh, topIndices.at(tri.at(0)),
                       topIndices.at(tri.at(1)),
                       topIndices.at(tri.at(2)), MeshMaterial::Water);
    }
    auto emitSkirt = [&](const QVector<LocalPoint> &ring) {
        for (int i = 0; i < ring.size(); ++i) {
            const LocalPoint &a = ring.at(i);
            const LocalPoint &b = ring.at((i + 1) % ring.size());
            const quint32 aTop = appendVertex(mesh, QVector3D(
                static_cast<float>(a.x), static_cast<float>(a.y), static_cast<float>(waterLevel)));
            const quint32 bTop = appendVertex(mesh, QVector3D(
                static_cast<float>(b.x), static_cast<float>(b.y), static_cast<float>(waterLevel)));
            const quint32 aBot = appendVertex(mesh, QVector3D(
                static_cast<float>(a.x), static_cast<float>(a.y),
                static_cast<float>(waterLevel - WaterSkirtDepthMeters)));
            const quint32 bBot = appendVertex(mesh, QVector3D(
                static_cast<float>(b.x), static_cast<float>(b.y),
                static_cast<float>(waterLevel - WaterSkirtDepthMeters)));
            appendTriangle(mesh, aTop, bTop, bBot, MeshMaterial::Water);
            appendTriangle(mesh, aTop, bBot, aBot, MeshMaterial::Water);
        }
    };
    emitSkirt(outerPoints);
    for (const QVector<LocalPoint> &hole : std::as_const(holeRings)) emitSkirt(hole);

    // Phase 5B: gentle pebbled shoreline bank ring around closed lakes & ponds
    // so water edges transition naturally into grass instead of a harsh seam.
    constexpr double BankWidthMeters = 1.8;
    const int outerCount = outerPoints.size();
    double sumSigned = 0.0;
    for (int i = 0; i < outerCount; ++i) {
        const LocalPoint &a = outerPoints.at(i);
        const LocalPoint &b = outerPoints.at((i + 1) % outerCount);
        sumSigned += a.x * b.y - b.x * a.y;
    }
    const double windingSign = (sumSigned >= 0.0) ? 1.0 : -1.0;
    for (int i = 0; i < outerCount; ++i) {
        const LocalPoint &a = outerPoints.at(i);
        const LocalPoint &b = outerPoints.at((i + 1) % outerCount);
        const double dx = b.x - a.x, dy = b.y - a.y;
        const double segLen = std::hypot(dx, dy);
        if (segLen < 0.25) continue;
        // Outward normal for CW/CCW polygon ring.
        const double ox = (dy / segLen) * windingSign;
        const double oy = (-dx / segLen) * windingSign;
        const double aOx = a.x + ox * BankWidthMeters, aOy = a.y + oy * BankWidthMeters;
        const double bOx = b.x + ox * BankWidthMeters, bOy = b.y + oy * BankWidthMeters;
        double aGz = waterLevel, bGz = waterLevel;
        sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, aOx, aOy, &aGz);
        sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, bOx, bOy, &bGz);
        const float aInZ = static_cast<float>(waterLevel - 0.10);
        const float bInZ = static_cast<float>(waterLevel - 0.10);
        const float aOutZ = static_cast<float>(qMax(aGz + 0.02, waterLevel + 0.08));
        const float bOutZ = static_cast<float>(qMax(bGz + 0.02, waterLevel + 0.08));
        const quint32 ai = appendVertex(mesh, QVector3D(static_cast<float>(a.x), static_cast<float>(a.y), aInZ));
        const quint32 bi = appendVertex(mesh, QVector3D(static_cast<float>(b.x), static_cast<float>(b.y), bInZ));
        const quint32 ao = appendVertex(mesh, QVector3D(static_cast<float>(aOx), static_cast<float>(aOy), aOutZ));
        const quint32 bo = appendVertex(mesh, QVector3D(static_cast<float>(bOx), static_cast<float>(bOy), bOutZ));
        appendTriangle(mesh, ai, bi, bo, MeshMaterial::RoadGravel);
        appendTriangle(mesh, ai, bo, ao, MeshMaterial::RoadGravel);
    }
    return true;
}

bool appendWaterRibbon(const OsmFeature &feature, const ElevationRaster &terrain,
                       double originLatitude, double originLongitude,
                       TerrainMesh *mesh, double defaultWidth,
                       const TerrainMesh *renderedTerrain)
{
    if (feature.points.size() < 2 || feature.points.size() > 10000) return false;
    const double baseHalfWidth = lineWidth(feature, defaultWidth) * 0.5;
    constexpr double MaxSegmentLengthMeters = 8.0;
    constexpr double WaterSurfaceLiftMeters = 0.08;
    constexpr double WaterSkirtDepthMeters = 2.0;
    constexpr double BankWidthMeters = 0.85;
    bool added = false;
    double accumLen = 0.0;
    for (int i = 0; i + 1 < feature.points.size(); ++i) {
        LocalPoint startPt, endPt;
        if (!toLocalPoint(feature.points.at(i), terrain, originLatitude,
                          originLongitude, &startPt, renderedTerrain, true) ||
            !toLocalPoint(feature.points.at(i + 1), terrain, originLatitude,
                          originLongitude, &endPt, renderedTerrain, true)) continue;
        const double totalDx = endPt.x - startPt.x;
        const double totalDy = endPt.y - startPt.y;
        const double totalLen = std::hypot(totalDx, totalDy);
        if (totalLen < 0.1) continue;
        const int steps = qBound(1, qCeil(totalLen / MaxSegmentLengthMeters), 64);
        const double nx = -totalDy / totalLen;
        const double ny = totalDx / totalLen;
        for (int s = 0; s < steps; ++s) {
            const double t0 = static_cast<double>(s) / steps;
            const double t1 = static_cast<double>(s + 1) / steps;
            const double ax = startPt.x + totalDx * t0, ay = startPt.y + totalDy * t0;
            const double bx = startPt.x + totalDx * t1, by = startPt.y + totalDy * t1;
            // Subtle organic width variation (±18%) mimics natural brook banks.
            const double hwA = baseHalfWidth * (1.0 + 0.18 * std::sin((accumLen + totalLen * t0) * 0.11));
            const double hwB = baseHalfWidth * (1.0 + 0.18 * std::sin((accumLen + totalLen * t1) * 0.11));
            const double pxA = nx * hwA, pyA = ny * hwA;
            const double pxB = nx * hwB, pyB = ny * hwB;
            double zaL = 0.0, zaR = 0.0, zbL = 0.0, zbR = 0.0;
            if (!sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, ax + pxA, ay + pyA, &zaL) ||
                !sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, ax - pxA, ay - pyA, &zaR) ||
                !sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, bx + pxB, by + pyB, &zbL) ||
                !sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, bx - pxB, by - pyB, &zbR))
                continue;
            const float za = static_cast<float>(qMin(zaL, zaR) + WaterSurfaceLiftMeters);
            const float zb = static_cast<float>(qMin(zbL, zbR) + WaterSurfaceLiftMeters);
            const quint32 aLeft = appendVertex(mesh, QVector3D(
                static_cast<float>(ax + pxA), static_cast<float>(ay + pyA), za));
            const quint32 aRight = appendVertex(mesh, QVector3D(
                static_cast<float>(ax - pxA), static_cast<float>(ay - pyA), za));
            const quint32 bLeft = appendVertex(mesh, QVector3D(
                static_cast<float>(bx + pxB), static_cast<float>(by + pyB), zb));
            const quint32 bRight = appendVertex(mesh, QVector3D(
                static_cast<float>(bx - pxB), static_cast<float>(by - pyB), zb));
            appendTriangle(mesh, aLeft, aRight, bLeft, MeshMaterial::Water);
            appendTriangle(mesh, aRight, bRight, bLeft, MeshMaterial::Water);
            // Grounded bank skirts on both sides eliminate visible air gaps.
            const quint32 aLeftBot = appendVertex(mesh, QVector3D(
                static_cast<float>(ax + pxA), static_cast<float>(ay + pyA),
                static_cast<float>(za - WaterSkirtDepthMeters)));
            const quint32 bLeftBot = appendVertex(mesh, QVector3D(
                static_cast<float>(bx + pxB), static_cast<float>(by + pyB),
                static_cast<float>(zb - WaterSkirtDepthMeters)));
            const quint32 aRightBot = appendVertex(mesh, QVector3D(
                static_cast<float>(ax - pxA), static_cast<float>(ay - pyA),
                static_cast<float>(za - WaterSkirtDepthMeters)));
            const quint32 bRightBot = appendVertex(mesh, QVector3D(
                static_cast<float>(bx - pxB), static_cast<float>(by - pyB),
                static_cast<float>(zb - WaterSkirtDepthMeters)));
            appendTriangle(mesh, aLeft, bLeft, bLeftBot, MeshMaterial::Water);
            appendTriangle(mesh, aLeft, bLeftBot, aLeftBot, MeshMaterial::Water);
            appendTriangle(mesh, aRight, bRightBot, bRight, MeshMaterial::Water);
            appendTriangle(mesh, aRight, aRightBot, bRightBot, MeshMaterial::Water);
            // Narrow mossy-soil riparian banks hugging stream edges.
            const double lbAX = ax + nx * (hwA + BankWidthMeters), lbAY = ay + ny * (hwA + BankWidthMeters);
            const double lbBX = bx + nx * (hwB + BankWidthMeters), lbBY = by + ny * (hwB + BankWidthMeters);
            const double rbAX = ax - nx * (hwA + BankWidthMeters), rbAY = ay - ny * (hwA + BankWidthMeters);
            const double rbBX = bx - nx * (hwB + BankWidthMeters), rbBY = by - ny * (hwB + BankWidthMeters);
            double lbAZ = zaL, lbBZ = zbL, rbAZ = zaR, rbBZ = zbR;
            sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, lbAX, lbAY, &lbAZ);
            sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, lbBX, lbBY, &lbBZ);
            sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, rbAX, rbAY, &rbAZ);
            sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, rbBX, rbBY, &rbBZ);
            const quint32 lbA = appendVertex(mesh, QVector3D(static_cast<float>(lbAX), static_cast<float>(lbAY), static_cast<float>(lbAZ + 0.03)));
            const quint32 lbB = appendVertex(mesh, QVector3D(static_cast<float>(lbBX), static_cast<float>(lbBY), static_cast<float>(lbBZ + 0.03)));
            const quint32 rbA = appendVertex(mesh, QVector3D(static_cast<float>(rbAX), static_cast<float>(rbAY), static_cast<float>(rbAZ + 0.03)));
            const quint32 rbB = appendVertex(mesh, QVector3D(static_cast<float>(rbBX), static_cast<float>(rbBY), static_cast<float>(rbBZ + 0.03)));
            appendTriangle(mesh, aLeft, lbA, lbB, MeshMaterial::RoadDirt);
            appendTriangle(mesh, aLeft, lbB, bLeft, MeshMaterial::RoadDirt);
            appendTriangle(mesh, aRight, rbB, rbA, MeshMaterial::RoadDirt);
            appendTriangle(mesh, aRight, bRight, rbB, MeshMaterial::RoadDirt);
            added = true;
        }
        accumLen += totalLen;
    }
    return added;
}

quint64 nextRng(quint64 &state)
{
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}

double rngUnit(quint64 &state)
{
    return static_cast<double>(nextRng(state) & 0xFFFFFFULL) / static_cast<double>(0x1000000ULL);
}

bool pointInPolygon2D(double px, double py, const QVector<LocalPoint> &poly)
{
    bool inside = false;
    const int n = poly.size();
    for (int i = 0, j = n - 1; i < n; j = i++) {
        const double xi = poly.at(i).x, yi = poly.at(i).y;
        const double xj = poly.at(j).x, yj = poly.at(j).y;
        const bool intersect = ((yi > py) != (yj > py)) &&
            (px < (xj - xi) * (py - yi) / ((yj - yi) + 1e-12) + xi);
        if (intersect) inside = !inside;
    }
    return inside;
}

double minDistanceToRouteSq(double px, double py, const QVector<QVector2D> &routePts)
{
    double best = std::numeric_limits<double>::max();
    for (int i = 0; i + 1 < routePts.size(); ++i) {
        const double ax = routePts.at(i).x(), ay = routePts.at(i).y();
        const double bx = routePts.at(i + 1).x(), by = routePts.at(i + 1).y();
        const double dx = bx - ax, dy = by - ay;
        const double lenSq = dx * dx + dy * dy;
        double t = 0.0;
        if (lenSq > 1e-8) t = qBound(0.0, ((px - ax) * dx + (py - ay) * dy) / lenSq, 1.0);
        const double cx = ax + dx * t - px;
        const double cy = ay + dy * t - py;
        const double dSq = cx * cx + cy * cy;
        if (dSq < best) best = dSq;
    }
    return best;
}

void appendTaperedCylinder(TerrainMesh *mesh, double cx, double cy,
                           double baseZ, double topZ,
                           double baseRadius, double topRadius,
                           double topOffsetX, double topOffsetY,
                           int sides, MeshMaterial mat)
{
    QVector<quint32> bot, top;
    bot.reserve(sides);
    top.reserve(sides);
    for (int i = 0; i < sides; ++i) {
        const double a = (2.0 * Pi * i) / sides;
        const double ca = std::cos(a), sa = std::sin(a);
        bot.append(appendVertex(mesh, QVector3D(
            static_cast<float>(cx + ca * baseRadius),
            static_cast<float>(cy + sa * baseRadius),
            static_cast<float>(baseZ))));
        top.append(appendVertex(mesh, QVector3D(
            static_cast<float>(cx + topOffsetX + ca * topRadius),
            static_cast<float>(cy + topOffsetY + sa * topRadius),
            static_cast<float>(topZ))));
    }
    for (int i = 0; i < sides; ++i) {
        const int n = (i + 1) % sides;
        appendTriangle(mesh, bot.at(i), bot.at(n), top.at(n), mat);
        appendTriangle(mesh, bot.at(i), top.at(n), top.at(i), mat);
    }
}

void appendFlutedBoughTier(TerrainMesh *mesh, double cx, double cy,
                           double baseZ, double radius, double height,
                           double phase, double droop, MeshMaterial mat)
{
    // 10-point alternating outer/inner radial lobes simulate real spruce/pine
    // boughs instead of smooth geometric cones, with closed undersides.
    constexpr int Spokes = 10;
    quint32 ring[Spokes];
    for (int i = 0; i < Spokes; ++i) {
        const double a = phase + (2.0 * Pi * i) / Spokes;
        const double lobe = (i % 2 == 0) ? 1.0 : 0.68;
        const double r = radius * lobe;
        const double z = baseZ + ((i % 2 == 0) ? -droop : droop * 0.35);
        ring[i] = appendVertex(mesh, QVector3D(
            static_cast<float>(cx + std::cos(a) * r),
            static_cast<float>(cy + std::sin(a) * r),
            static_cast<float>(z)));
    }
    const quint32 apex = appendVertex(mesh, QVector3D(
        static_cast<float>(cx), static_cast<float>(cy),
        static_cast<float>(baseZ + height)));
    const quint32 underCenter = appendVertex(mesh, QVector3D(
        static_cast<float>(cx), static_cast<float>(cy),
        static_cast<float>(baseZ + droop * 0.45)));
    for (int i = 0; i < Spokes; ++i) {
        const int n = (i + 1) % Spokes;
        appendTriangle(mesh, ring[i], ring[n], apex, mat);
        appendTriangle(mesh, ring[n], ring[i], underCenter, mat);
    }
}

void appendFoliageDome(TerrainMesh *mesh, double cx, double cy, double centerZ,
                       double rx, double ry, double rz,
                       double phase, quint64 seed, MeshMaterial mat)
{
    // Multi-ring 8-sided organic foliage lobe with gentle deterministic wobble.
    constexpr int Sides = 8;
    auto wobbleAt = [seed](int band, int i) {
        quint64 h = seed ^ (static_cast<quint64>(band * 31 + i) * 2654435761ULL);
        h ^= h >> 15;
        h *= 2246822519ULL;
        h ^= h >> 13;
        return 0.86 + 0.26 * (static_cast<double>(h & 0xFFFFULL) / 65535.0);
    };
    quint32 lower[Sides], mid[Sides], upper[Sides];
    for (int i = 0; i < Sides; ++i) {
        const double a = phase + (2.0 * Pi * i) / Sides;
        const double ca = std::cos(a), sa = std::sin(a);
        const double w0 = wobbleAt(0, i);
        const double w1 = wobbleAt(1, i);
        const double w2 = wobbleAt(2, i);
        lower[i] = appendVertex(mesh, QVector3D(
            static_cast<float>(cx + ca * rx * 0.72 * w0),
            static_cast<float>(cy + sa * ry * 0.72 * w0),
            static_cast<float>(centerZ - rz * 0.58)));
        mid[i] = appendVertex(mesh, QVector3D(
            static_cast<float>(cx + ca * rx * 1.02 * w1),
            static_cast<float>(cy + sa * ry * 1.02 * w1),
            static_cast<float>(centerZ + rz * 0.04)));
        upper[i] = appendVertex(mesh, QVector3D(
            static_cast<float>(cx + ca * rx * 0.68 * w2),
            static_cast<float>(cy + sa * ry * 0.68 * w2),
            static_cast<float>(centerZ + rz * 0.66)));
    }
    const quint32 botPole = appendVertex(mesh, QVector3D(
        static_cast<float>(cx), static_cast<float>(cy),
        static_cast<float>(centerZ - rz * 0.82)));
    const quint32 topPole = appendVertex(mesh, QVector3D(
        static_cast<float>(cx), static_cast<float>(cy),
        static_cast<float>(centerZ + rz * 1.00)));
    for (int i = 0; i < Sides; ++i) {
        const int n = (i + 1) % Sides;
        appendTriangle(mesh, lower[n], lower[i], botPole, mat);
        appendTriangle(mesh, lower[i], lower[n], mid[n], mat);
        appendTriangle(mesh, lower[i], mid[n], mid[i], mat);
        appendTriangle(mesh, mid[i], mid[n], upper[n], mat);
        appendTriangle(mesh, mid[i], upper[n], upper[i], mat);
        appendTriangle(mesh, upper[i], upper[n], topPole, mat);
    }
}

void appendConiferTree(TerrainMesh *mesh, double cx, double cy, double groundZ,
                       double height, double crownRadius, quint64 seed = 1)
{
    const double phase = static_cast<double>(seed % 360) * DegreesToRadians;
    const double leanX = std::cos(phase) * height * 0.018;
    const double leanY = std::sin(phase) * height * 0.018;
    const double trunkBaseR = qMax(0.26, crownRadius * 0.19);
    const double trunkTopR = qMax(0.10, crownRadius * 0.07);
    const double trunkTopZ = groundZ + height * 0.72;
    // Deep root flare prevents downhill gaps on steep slopes.
    appendTaperedCylinder(mesh, cx, cy, groundZ - 1.2, trunkTopZ,
                          trunkBaseR, trunkTopR, leanX, leanY, 8, MeshMaterial::TreeTrunk);
    // 5 staggered fluted bough tiers from lower skirt to pointed spruce leader.
    constexpr int Tiers = 5;
    const double startFrac[Tiers] = {0.16, 0.31, 0.46, 0.61, 0.76};
    const double heightFrac[Tiers] = {0.30, 0.28, 0.26, 0.24, 0.24};
    const double radiusFrac[Tiers] = {1.05, 0.88, 0.70, 0.50, 0.30};
    for (int t = 0; t < Tiers; ++t) {
        const double f = startFrac[t];
        const double ox = leanX * f;
        const double oy = leanY * f;
        appendFlutedBoughTier(mesh, cx + ox, cy + oy,
                              groundZ + height * f,
                              crownRadius * radiusFrac[t],
                              height * heightFrac[t],
                              phase + t * 0.63,
                              height * (0.025 - t * 0.003),
                              MeshMaterial::TreeConifer);
    }
}

void appendBroadleafTree(TerrainMesh *mesh, double cx, double cy, double groundZ,
                         double height, double crownRadius, quint64 seed = 2)
{
    const double phase = static_cast<double>(seed % 360) * DegreesToRadians;
    const double leanX = std::cos(phase) * height * 0.02;
    const double leanY = std::sin(phase) * height * 0.02;
    const double forkZ = groundZ + height * 0.38;
    const double trunkBaseR = qMax(0.32, crownRadius * 0.18);
    const double trunkTopR = qMax(0.18, crownRadius * 0.11);
    // Flared trunk anchored well below ground on slopes.
    appendTaperedCylinder(mesh, cx, cy, groundZ - 1.2, forkZ + height * 0.08,
                          trunkBaseR, trunkTopR, leanX, leanY, 8, MeshMaterial::TreeTrunk);
    // 4 angled primary branches reaching into overlapping organic canopy lobes.
    const double lobeZBase = forkZ + height * 0.22;
    for (int b = 0; b < 4; ++b) {
        const double ba = phase + b * (2.0 * Pi / 4.0) + ((b % 2) ? 0.18 : -0.14);
        const double reach = crownRadius * (0.40 + (b % 2) * 0.14);
        const double bx = std::cos(ba) * reach;
        const double by = std::sin(ba) * reach;
        const double bz = lobeZBase + height * ((b % 2 == 0) ? 0.05 : -0.03);
        appendTaperedCylinder(mesh, cx + leanX, cy + leanY, forkZ - 0.1, bz,
                              trunkTopR * 0.72, trunkTopR * 0.36, bx, by, 5, MeshMaterial::TreeTrunk);
        appendFoliageDome(mesh, cx + leanX + bx, cy + leanY + by, bz + height * 0.04,
                          crownRadius * 0.60, crownRadius * 0.56, height * 0.23,
                          ba, seed + static_cast<quint64>(b + 1) * 7919ULL,
                          MeshMaterial::TreeBroadleaf);
    }
    // Full central upper crown dome.
    appendFoliageDome(mesh, cx + leanX, cy + leanY, groundZ + height * 0.72,
                      crownRadius * 0.78, crownRadius * 0.74, height * 0.28,
                      phase, seed + 131ULL, MeshMaterial::TreeBroadleaf);
}

void appendReedCluster(TerrainMesh *mesh, double cx, double cy, double baseZ,
                       quint64 seed)
{
    quint64 rng = seed ^ 0xA0761D6478BD642FULL;
    const int blades = 4 + static_cast<int>(nextRng(rng) % 4);
    for (int i = 0; i < blades; ++i) {
        const double ang = rngUnit(rng) * 2.0 * Pi;
        const double dist = rngUnit(rng) * 0.75;
        const double bx = cx + std::cos(ang) * dist;
        const double by = cy + std::sin(ang) * dist;
        const double h = 1.05 + rngUnit(rng) * 0.95;
        const double w = 0.08 + rngUnit(rng) * 0.04;
        const double lean = 0.14 + rngUnit(rng) * 0.22;
        const double la = rngUnit(rng) * 2.0 * Pi;
        const double px = -std::sin(la) * w, py = std::cos(la) * w;
        const double tx = bx + std::cos(la) * lean, ty = by + std::sin(la) * lean;
        const quint32 v0 = appendVertex(mesh, QVector3D(static_cast<float>(bx - px), static_cast<float>(by - py), static_cast<float>(baseZ - 0.15)));
        const quint32 v1 = appendVertex(mesh, QVector3D(static_cast<float>(bx + px), static_cast<float>(by + py), static_cast<float>(baseZ - 0.15)));
        const quint32 vt = appendVertex(mesh, QVector3D(static_cast<float>(tx), static_cast<float>(ty), static_cast<float>(baseZ + h)));
        appendTriangle(mesh, v0, v1, vt, MeshMaterial::TreeBroadleaf);
    }
}

void appendGrainEarTuft(TerrainMesh *mesh, double cx, double cy, double baseZ,
                        quint64 seed)
{
    quint64 rng = seed ^ 0xE7037ED1A0B428DBULL;
    const int stalks = 3 + static_cast<int>(nextRng(rng) % 3);
    for (int i = 0; i < stalks; ++i) {
        const double ang = rngUnit(rng) * 2.0 * Pi;
        const double dist = rngUnit(rng) * 0.45;
        const double bx = cx + std::cos(ang) * dist;
        const double by = cy + std::sin(ang) * dist;
        const double h = 0.55 + rngUnit(rng) * 0.35;
        const double w = 0.065;
        const double px = -std::sin(ang) * w, py = std::cos(ang) * w;
        const double tx = bx + std::cos(ang) * 0.08, ty = by + std::sin(ang) * 0.08;
        const quint32 v0 = appendVertex(mesh, QVector3D(static_cast<float>(bx - px), static_cast<float>(by - py), static_cast<float>(baseZ - 0.05)));
        const quint32 v1 = appendVertex(mesh, QVector3D(static_cast<float>(bx + px), static_cast<float>(by + py), static_cast<float>(baseZ - 0.05)));
        const quint32 vt = appendVertex(mesh, QVector3D(static_cast<float>(tx), static_cast<float>(ty), static_cast<float>(baseZ + h)));
        appendTriangle(mesh, v0, v1, vt, MeshMaterial::Field);
    }
}

void appendBushCluster(TerrainMesh *mesh, double cx, double cy, double groundZ,
                       double radius, double height, quint64 seed = 3)
{
    const double phase = static_cast<double>(seed % 360) * DegreesToRadians;
    appendFoliageDome(mesh, cx, cy, groundZ + height * 0.36 - 0.35,
                      radius * 0.92, radius * 0.86, height * 0.68,
                      phase, seed, MeshMaterial::Bush);
    appendFoliageDome(mesh, cx + std::cos(phase) * radius * 0.52,
                      cy + std::sin(phase) * radius * 0.52,
                      groundZ + height * 0.28 - 0.42,
                      radius * 0.66, radius * 0.62, height * 0.58,
                      phase + 1.1, seed + 17ULL, MeshMaterial::Bush);
    appendFoliageDome(mesh, cx - std::cos(phase + 0.7) * radius * 0.46,
                      cy - std::sin(phase + 0.7) * radius * 0.46,
                      groundZ + height * 0.24 - 0.44,
                      radius * 0.58, radius * 0.62, height * 0.52,
                      phase + 2.3, seed + 37ULL, MeshMaterial::Bush);
}

void appendRockBoulder(TerrainMesh *mesh, double cx, double cy, double groundZ,
                       double rx, double ry, double h, double yaw)
{
    constexpr int Sides = 8;
    quint32 bot[Sides], mid[Sides];
    for (int i = 0; i < Sides; ++i) {
        const double a = yaw + (2.0 * Pi * i) / Sides;
        const double wobble = (i % 3 == 0) ? 1.04 : (i % 2 == 0) ? 0.88 : 0.78;
        bot[i] = appendVertex(mesh, QVector3D(
            static_cast<float>(cx + std::cos(a) * rx * wobble),
            static_cast<float>(cy + std::sin(a) * ry * wobble),
            static_cast<float>(groundZ - 0.80)));
        mid[i] = appendVertex(mesh, QVector3D(
            static_cast<float>(cx + std::cos(a + 0.14) * rx * wobble * 0.78),
            static_cast<float>(cy + std::sin(a + 0.14) * ry * wobble * 0.78),
            static_cast<float>(groundZ + h * ((i % 2 == 0) ? 0.62 : 0.52))));
    }
    const quint32 top = appendVertex(mesh, QVector3D(
        static_cast<float>(cx + std::cos(yaw) * rx * 0.16),
        static_cast<float>(cy + std::sin(yaw) * ry * 0.16),
        static_cast<float>(groundZ + h)));
    for (int i = 0; i < Sides; ++i) {
        const int n = (i + 1) % Sides;
        appendTriangle(mesh, bot[i], bot[n], mid[n], MeshMaterial::Rock);
        appendTriangle(mesh, bot[i], mid[n], mid[i], MeshMaterial::Rock);
        appendTriangle(mesh, mid[i], mid[n], top, MeshMaterial::Rock);
    }
}

struct StreetPolyline {
    QVector<QVector2D> points;
    double halfWidth = 2.5;
    bool isRoundabout = false;
    MeshMaterial material = MeshMaterial::Road;
};

struct BuildingFootprint {
    QVector<QVector2D> outer;
    double minX = 0.0, maxX = 0.0, minY = 0.0, maxY = 0.0;
};

double streetWidthForTags(const QHash<QString, QString> &tags)
{
    bool ok = false;
    QString width = tags.value(QStringLiteral("width")).trimmed();
    width.remove(QStringLiteral("m"), Qt::CaseInsensitive);
    const double parsed = width.toDouble(&ok);
    if (ok && std::isfinite(parsed) && parsed > 0.5 && parsed <= 30.0)
        return parsed;
    const QString hw = tags.value(QStringLiteral("highway"));
    if (hw == QLatin1String("motorway") || hw == QLatin1String("trunk") ||
        hw == QLatin1String("primary")) return 6.8;
    if (hw == QLatin1String("secondary")) return 6.0;
    if (hw == QLatin1String("tertiary") || hw == QLatin1String("unclassified") ||
        hw == QLatin1String("residential")) return 5.0;
    if (hw == QLatin1String("living_street")) return 4.0;
    if (hw == QLatin1String("service") || hw == QLatin1String("cycleway") ||
        hw == QLatin1String("track")) return 3.2;
    return 4.6;
}

MeshMaterial streetMaterialForTags(const QHash<QString, QString> &tags)
{
    const QString s = tags.value(QStringLiteral("surface")).toLower();
    if (s == QLatin1String("gravel") || s == QLatin1String("fine_gravel") ||
        s == QLatin1String("pebblestone") || s == QLatin1String("compacted"))
        return MeshMaterial::RoadGravel;
    if (s == QLatin1String("dirt") || s == QLatin1String("earth") ||
        s == QLatin1String("ground") || s == QLatin1String("sand") ||
        s == QLatin1String("mud") || s == QLatin1String("grass") ||
        s == QLatin1String("unpaved"))
        return MeshMaterial::RoadDirt;
    return MeshMaterial::Road;
}

QVector<QVector2D> smoothStreetPolyline(const QVector<QVector2D> &pts,
                                         bool closed, double targetSpacingMeters)
{
    const int n = pts.size();
    if (n < 3 || targetSpacingMeters <= 0.2) return pts;
    auto knot = [](double tPrev, const QVector2D &a, const QVector2D &b) {
        const double d = std::hypot(b.x() - a.x(), b.y() - a.y());
        return tPrev + std::sqrt(qMax(1e-4, d));
    };
    auto eval = [](double p0, double p1, double p2, double p3,
                   double t0, double t1, double t2, double t3, double t) {
        auto lr = [](double a, double b, double ta, double tb, double tv) {
            const double den = tb - ta;
            return std::abs(den) < 1e-8 ? a : ((tb - tv) * a + (tv - ta) * b) / den;
        };
        const double a1 = lr(p0, p1, t0, t1, t);
        const double a2 = lr(p1, p2, t1, t2, t);
        const double a3 = lr(p2, p3, t2, t3, t);
        const double b1 = lr(a1, a2, t0, t2, t);
        const double b2 = lr(a2, a3, t1, t3, t);
        return lr(b1, b2, t1, t2, t);
    };
    const int segs = closed ? n : (n - 1);
    QVector<QVector2D> out;
    out.reserve(qMin(2048, n * 6));
    for (int i = 0; i < segs && out.size() < 2048; ++i) {
        const QVector2D &p1 = pts.at(i);
        const QVector2D &p2 = pts.at((i + 1) % n);
        out.append(p1);
        const double segLen = std::hypot(p2.x() - p1.x(), p2.y() - p1.y());
        const int steps = qBound(1, qCeil(segLen / targetSpacingMeters), 24);
        if (steps <= 1) continue;
        const QVector2D p0 = closed ? pts.at((i - 1 + n) % n)
                                    : (i > 0 ? pts.at(i - 1) : (p1 * 2.0F - p2));
        const QVector2D p3 = closed ? pts.at((i + 2) % n)
                                    : (i + 2 < n ? pts.at(i + 2) : (p2 * 2.0F - p1));
        const double t0 = 0.0;
        const double t1 = knot(t0, p0, p1);
        const double t2 = knot(t1, p1, p2);
        const double t3 = knot(t2, p2, p3);
        for (int s = 1; s < steps && out.size() < 2048; ++s) {
            const double t = t1 + (t2 - t1) * (static_cast<double>(s) / steps);
            out.append(QVector2D(
                static_cast<float>(eval(p0.x(), p1.x(), p2.x(), p3.x(), t0, t1, t2, t3, t)),
                static_cast<float>(eval(p0.y(), p1.y(), p2.y(), p3.y(), t0, t1, t2, t3, t))));
        }
    }
    if (!closed && out.size() < 2048) out.append(pts.constLast());
    return out;
}

bool appendStreetOrRoundabout(const StreetPolyline &street,
                              const ElevationRaster &terrain,
                              double originLatitude, double originLongitude,
                              const TerrainMesh *renderedTerrain,
                              TerrainMesh *mesh,
                              const QVector<QVector2D> &routeLocalPts = {})
{
    if (street.points.size() < 2) return false;
    constexpr double StreetLiftMeters = 0.09;
    constexpr double HeroCorridorLiftMeters = 0.01;
    constexpr double HeroCorridorRadiusSq = 6.5 * 6.5;
    constexpr double HeroSkipRadiusSq = 2.75 * 2.75;
    const QVector<QVector2D> curvePts = smoothStreetPolyline(
        street.points, street.isRoundabout, street.isRoundabout ? 2.0 : 4.0);
    const int n = curvePts.size();
    const int segCount = street.isRoundabout ? n : (n - 1);
    if (n < 2) return false;
    bool added = false;
    double cx = 0.0, cy = 0.0;
    double minRadius = std::numeric_limits<double>::max();
    if (street.isRoundabout && n >= 3) {
        for (const QVector2D &p : curvePts) { cx += p.x(); cy += p.y(); }
        cx /= n; cy /= n;
        for (const QVector2D &p : curvePts)
            minRadius = qMin(minRadius, std::hypot(p.x() - cx, p.y() - cy));
    }
    for (int i = 0; i < segCount; ++i) {
        const QVector2D &p0 = curvePts.at(i);
        const QVector2D &p1 = curvePts.at((i + 1) % n);
        const double dx = p1.x() - p0.x();
        const double dy = p1.y() - p0.y();
        const double segLen = std::hypot(dx, dy);
        if (segLen < 0.05) continue;
        // Smooth per-vertex perpendicular miter tangent on adjacent curves.
        auto tangentAt = [&](int idx) -> QVector2D {
            const int prevIdx = street.isRoundabout ? (idx - 1 + n) % n : qMax(0, idx - 1);
            const int nextIdx = street.isRoundabout ? (idx + 1) % n : qMin(n - 1, idx + 1);
            QVector2D t = curvePts.at(nextIdx) - curvePts.at(prevIdx);
            const float len = std::hypot(t.x(), t.y());
            return len > 1e-4F ? QVector2D(t.x() / len, t.y() / len)
                               : QVector2D(static_cast<float>(dx / segLen), static_cast<float>(dy / segLen));
        };
        const QVector2D tA = tangentAt(i);
        const QVector2D tB = tangentAt((i + 1) % n);
        const double nAx = -tA.y(), nAy = tA.x();
        const double nBx = -tB.y(), nBy = tB.x();
        const double pAx = nAx * street.halfWidth, pAy = nAy * street.halfWidth;
        const double pBx = nBx * street.halfWidth, pBy = nBy * street.halfWidth;
        const double axL = p0.x() + pAx, ayL = p0.y() + pAy;
        const double axR = p0.x() - pAx, ayR = p0.y() - pAy;
        const double bxL = p1.x() + pBx, byL = p1.y() + pBy;
        const double bxR = p1.x() - pBx, byR = p1.y() - pBy;
        double zaL = 0.0, zaC = 0.0, zaR = 0.0;
        double zbL = 0.0, zbC = 0.0, zbR = 0.0;
        if (!sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, axL, ayL, &zaL) ||
            !sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, p0.x(), p0.y(), &zaC) ||
            !sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, axR, ayR, &zaR) ||
            !sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, bxL, byL, &zbL) ||
            !sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, p1.x(), p1.y(), &zbC) ||
            !sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, bxR, byR, &zbR))
            continue;
        // Strictly horizontal left-to-right cross-section deck anchored to the
        // street center and tucked cleanly below the hero GPX road wherever ANY
        // corner approaches it so side streets never swallow the lane or edge lines.
        const auto nearHero = [&](double x, double y, double rSq) {
            return !routeLocalPts.isEmpty() && minDistanceToRouteSq(x, y, routeLocalPts) < rSq;
        };
        const double midX = 0.5 * (p0.x() + p1.x());
        const double midY = 0.5 * (p0.y() + p1.y());
        if (nearHero(p0.x(), p0.y(), HeroSkipRadiusSq) &&
            nearHero(p1.x(), p1.y(), HeroSkipRadiusSq) &&
            nearHero(midX, midY, HeroSkipRadiusSq)) {
            continue;
        }
        const bool nearHeroA = nearHero(p0.x(), p0.y(), HeroCorridorRadiusSq) ||
            nearHero(axL, ayL, HeroCorridorRadiusSq) || nearHero(axR, ayR, HeroCorridorRadiusSq);
        const bool nearHeroB = nearHero(p1.x(), p1.y(), HeroCorridorRadiusSq) ||
            nearHero(bxL, byL, HeroCorridorRadiusSq) || nearHero(bxR, byR, HeroCorridorRadiusSq);
        const double liftA = nearHeroA ? HeroCorridorLiftMeters : StreetLiftMeters;
        const double liftB = nearHeroB ? HeroCorridorLiftMeters : StreetLiftMeters;
        const float fzaDeck = static_cast<float>((nearHeroA ? zaC : qMax(zaC, 0.5 * (zaL + zaR))) + liftA);
        const float fzbDeck = static_cast<float>((nearHeroB ? zbC : qMax(zbC, 0.5 * (zbL + zbR))) + liftB);
        const quint32 aL = appendVertex(mesh, QVector3D(static_cast<float>(axL), static_cast<float>(ayL), fzaDeck));
        const quint32 aR = appendVertex(mesh, QVector3D(static_cast<float>(axR), static_cast<float>(ayR), fzaDeck));
        const quint32 bL = appendVertex(mesh, QVector3D(static_cast<float>(bxL), static_cast<float>(byL), fzbDeck));
        const quint32 bR = appendVertex(mesh, QVector3D(static_cast<float>(bxR), static_cast<float>(byR), fzbDeck));
        appendTriangle(mesh, aL, aR, bL, street.material);
        appendTriangle(mesh, aR, bR, bL, street.material);
        // Suppress vertical side-batter skirts when intersecting the hero road
        // corridor so crossing/forking streets never poke brown walls into intersections.
        if (!nearHeroA && !nearHeroB) {
            const double lBatA = qBound(0.8, qMax(0.0, fzaDeck - zaL) * 1.4, 3.5);
            const double rBatA = qBound(0.8, qMax(0.0, fzaDeck - zaR) * 1.4, 3.5);
            const double lBatB = qBound(0.8, qMax(0.0, fzbDeck - zbL) * 1.4, 3.5);
            const double rBatB = qBound(0.8, qMax(0.0, fzbDeck - zbR) * 1.4, 3.5);
            const quint32 aLB = appendVertex(mesh, QVector3D(static_cast<float>(axL + nAx * lBatA), static_cast<float>(ayL + nAy * lBatA), static_cast<float>(qMin(zaL, static_cast<double>(fzaDeck)) - 2.0)));
            const quint32 bLB = appendVertex(mesh, QVector3D(static_cast<float>(bxL + nBx * lBatB), static_cast<float>(byL + nBy * lBatB), static_cast<float>(qMin(zbL, static_cast<double>(fzbDeck)) - 2.0)));
            const quint32 aRB = appendVertex(mesh, QVector3D(static_cast<float>(axR - nAx * rBatA), static_cast<float>(ayR - nAy * rBatA), static_cast<float>(qMin(zaR, static_cast<double>(fzaDeck)) - 2.0)));
            const quint32 bRB = appendVertex(mesh, QVector3D(static_cast<float>(bxR - nBx * rBatB), static_cast<float>(byR - nBy * rBatB), static_cast<float>(qMin(zbR, static_cast<double>(fzbDeck)) - 2.0)));
            appendTriangle(mesh, aL, bL, bLB, MeshMaterial::Terrain);
            appendTriangle(mesh, aL, bLB, aLB, MeshMaterial::Terrain);
            appendTriangle(mesh, aR, bRB, bR, MeshMaterial::Terrain);
            appendTriangle(mesh, aR, aRB, bRB, MeshMaterial::Terrain);
        }
        added = true;
    }
    // Raised curbed landscaped centre island + rich ornamental bush for roundabouts.
    if (added && street.isRoundabout && n >= 3 && minRadius > street.halfWidth + 1.5) {
        const double islandRadius = qBound(1.2, (minRadius - street.halfWidth) * 0.85, minRadius * 0.52);
        double cz = 0.0;
        if (sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, cx, cy, &cz)) {
            constexpr int Sides = 32;
            const quint32 centerV = appendVertex(mesh, QVector3D(
                static_cast<float>(cx), static_cast<float>(cy), static_cast<float>(cz + 0.50)));
            quint32 ringTop[Sides], ringBot[Sides];
            for (int k = 0; k < Sides; ++k) {
                const double ang = (2.0 * Pi * k) / Sides;
                const double rx = cx + std::cos(ang) * islandRadius;
                const double ry = cy + std::sin(ang) * islandRadius;
                double rz = cz;
                sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, rx, ry, &rz);
                ringTop[k] = appendVertex(mesh, QVector3D(
                    static_cast<float>(rx), static_cast<float>(ry), static_cast<float>(qMax(cz, rz) + 0.30)));
                ringBot[k] = appendVertex(mesh, QVector3D(
                    static_cast<float>(rx), static_cast<float>(ry), static_cast<float>(qMin(cz, rz) - 1.5)));
            }
            for (int k = 0; k < Sides; ++k) {
                const int kn = (k + 1) % Sides;
                appendTriangle(mesh, centerV, ringTop[k], ringTop[kn], MeshMaterial::Vegetation);
                appendTriangle(mesh, ringTop[k], ringBot[k], ringBot[kn], MeshMaterial::Rock);
                appendTriangle(mesh, ringTop[k], ringBot[kn], ringTop[kn], MeshMaterial::Rock);
            }
            appendBushCluster(mesh, cx, cy, cz + 0.42,
                              qBound(0.9, islandRadius * 0.34, 2.6),
                              qBound(1.0, islandRadius * 0.40, 2.8),
                              static_cast<quint64>(qAbs(qRound(cx * 10.0 + cy * 7.0))) + 41ULL);
        }
    }
    return added;
}

bool appendIntersectionApron(double cx, double cy, double radius,
                             MeshMaterial material,
                             const ElevationRaster &terrain,
                             double originLatitude, double originLongitude,
                             const TerrainMesh *renderedTerrain,
                             TerrainMesh *mesh,
                             const QVector<QVector2D> &routeLocalPts = {})
{
    constexpr int Sides = 16;
    double maxZ = -1e9;
    double minZ = 1e9;
    bool any = false;
    double cz = 0.0;
    if (sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, cx, cy, &cz)) {
        maxZ = qMax(maxZ, cz);
        minZ = qMin(minZ, cz);
        any = true;
    }
    for (int k = 0; k < Sides; ++k) {
        const double ang = (2.0 * Pi * k) / Sides;
        double rz = 0.0;
        if (sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain,
                                cx + std::cos(ang) * radius, cy + std::sin(ang) * radius, &rz)) {
            maxZ = qMax(maxZ, rz);
            minZ = qMin(minZ, rz);
            any = true;
        }
    }
    if (!any) return false;
    // Skip circular aprons centered directly on the hero GPX route (the hero
    // road deck itself owns that surface), and tuck any nearby rim vertices
    // cleanly down to ground + 0.01 m so nothing can swallow the left edge line.
    constexpr double ApronLiftMeters = 0.09;
    constexpr double HeroApronLiftMeters = 0.01;
    if (!routeLocalPts.isEmpty() && minDistanceToRouteSq(cx, cy, routeLocalPts) < 5.5 * 5.5)
        return false;
    const bool centerNearHero = !routeLocalPts.isEmpty() &&
        minDistanceToRouteSq(cx, cy, routeLocalPts) < 8.5 * 8.5;
    const double baseCenterZ = cz;
    const float centerZ = static_cast<float>(baseCenterZ + (centerNearHero ? HeroApronLiftMeters : ApronLiftMeters));
    const float footZ = static_cast<float>(minZ - 1.2);
    const quint32 centerV = appendVertex(mesh, QVector3D(static_cast<float>(cx), static_cast<float>(cy), centerZ));
    quint32 rim[Sides], bot[Sides];
    for (int k = 0; k < Sides; ++k) {
        const double ang = (2.0 * Pi * k) / Sides;
        const float px = static_cast<float>(cx + std::cos(ang) * radius);
        const float py = static_cast<float>(cy + std::sin(ang) * radius);
        double rz = baseCenterZ;
        sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, px, py, &rz);
        const bool rimNearHero = !routeLocalPts.isEmpty() &&
            minDistanceToRouteSq(px, py, routeLocalPts) < 8.5 * 8.5;
        const double rimLift = rimNearHero ? HeroApronLiftMeters : ApronLiftMeters;
        const float rimZ = static_cast<float>((rimNearHero ? rz : qBound(baseCenterZ - 0.5, rz, baseCenterZ + 0.5)) + rimLift);
        rim[k] = appendVertex(mesh, QVector3D(px, py, rimZ));
        bot[k] = appendVertex(mesh, QVector3D(px + static_cast<float>(std::cos(ang) * 0.9),
                                              py + static_cast<float>(std::sin(ang) * 0.9), footZ));
    }
    for (int k = 0; k < Sides; ++k) {
        const int kn = (k + 1) % Sides;
        appendTriangle(mesh, centerV, rim[k], rim[kn], material);
        appendTriangle(mesh, rim[k], bot[k], bot[kn], MeshMaterial::Terrain);
        appendTriangle(mesh, rim[k], bot[kn], rim[kn], MeshMaterial::Terrain);
    }
    return true;
}

bool pointInLocal2DRing(double px, double py, const QVector<QVector2D> &ring)
{
    bool inside = false;
    const int n = ring.size();
    for (int i = 0, j = n - 1; i < n; j = i++) {
        const double xi = ring.at(i).x(), yi = ring.at(i).y();
        const double xj = ring.at(j).x(), yj = ring.at(j).y();
        if (((yi > py) != (yj > py)) &&
            (px < (xj - xi) * (py - yi) / ((yj - yi) + 1e-12) + xi))
            inside = !inside;
    }
    return inside;
}

double minDistanceToPolylineSq(double px, double py, const QVector<QVector2D> &pts, bool closed = false)
{
    double best = std::numeric_limits<double>::max();
    const int n = pts.size();
    if (n < 2) return best;
    const int segs = closed ? n : (n - 1);
    for (int i = 0; i < segs; ++i) {
        const double ax = pts.at(i).x(), ay = pts.at(i).y();
        const double bx = pts.at((i + 1) % n).x(), by = pts.at((i + 1) % n).y();
        const double dx = bx - ax, dy = by - ay;
        const double lenSq = dx * dx + dy * dy;
        double t = 0.0;
        if (lenSq > 1e-8) t = qBound(0.0, ((px - ax) * dx + (py - ay) * dy) / lenSq, 1.0);
        const double cx = ax + dx * t - px;
        const double cy = ay + dy * t - py;
        const double dSq = cx * cx + cy * cy;
        if (dSq < best) best = dSq;
    }
    return best;
}

bool buildingCollidesWithRoads(const QVector<LocalPoint> &outerPoints,
                               const QVector<QVector<LocalPoint>> &holeRings,
                               const QVector<QVector2D> &routePts,
                               const QVector<StreetPolyline> &streets)
{
    // Clear the actual paved road half-width (~2.5 m) plus a tight curb margin
    // so narrow European town streets keep their flanking townhouses while never
    // letting the asphalt carriageway cut into a building wall.
    constexpr double HeroRouteClearance = 2.85;
    const double heroClearSq = HeroRouteClearance * HeroRouteClearance;
    // Check outer corners and edge midpoints against hero GPX route & adjacent streets.
    for (int i = 0; i < outerPoints.size(); ++i) {
        const LocalPoint &p = outerPoints.at(i);
        const LocalPoint &q = outerPoints.at((i + 1) % outerPoints.size());
        const double mx = 0.5 * (p.x + q.x);
        const double my = 0.5 * (p.y + q.y);
        if (minDistanceToPolylineSq(p.x, p.y, routePts) < heroClearSq ||
            minDistanceToPolylineSq(mx, my, routePts) < heroClearSq)
            return true;
        for (const StreetPolyline &st : streets) {
            const double clr = st.halfWidth + 1.0;
            const double clrSq = clr * clr;
            if (minDistanceToPolylineSq(p.x, p.y, st.points, st.isRoundabout) < clrSq ||
                minDistanceToPolylineSq(mx, my, st.points, st.isRoundabout) < clrSq)
                return true;
        }
    }
    // Also reject if any road/street vertex sits strictly inside the solid building
    // footprint (ignoring open courtyard inner hole rings).
    auto insideSolid = [&](double x, double y) {
        if (!pointInPolygon2D(x, y, outerPoints)) return false;
        for (const auto &h : holeRings)
            if (pointInPolygon2D(x, y, h)) return false;
        return true;
    };
    for (const QVector2D &rp : routePts)
        if (insideSolid(rp.x(), rp.y())) return true;
    for (const StreetPolyline &st : streets)
        for (const QVector2D &sp : st.points)
            if (insideSolid(sp.x(), sp.y())) return true;
    return false;
}

bool appendBuilding(const OsmFeature &feature, const ElevationRaster &terrain,
                    double originLatitude, double originLongitude,
                    TerrainMesh *mesh, const TerrainMesh *renderedTerrain,
                    double wallHeight,
                    const QVector<QVector2D> &routePts,
                    const QVector<StreetPolyline> &streets,
                    QVector<BuildingFootprint> *acceptedFootprints,
                    bool *rejectedForRoadCollision)
{
    if (rejectedForRoadCollision) *rejectedForRoadCollision = false;
    if (!feature.closed || feature.points.size() < 3 ||
        feature.points.size() > MaximumPolygonPoints) return false;
    QVector<LocalPoint> outerPoints;
    outerPoints.reserve(feature.points.size());
    double minGroundZ = std::numeric_limits<double>::max();
    double maxGroundZ = std::numeric_limits<double>::lowest();
    double cx = 0.0, cy = 0.0;
    double minX = std::numeric_limits<double>::max(), maxX = std::numeric_limits<double>::lowest();
    double minY = std::numeric_limits<double>::max(), maxY = std::numeric_limits<double>::lowest();
    for (const OsmCoordinate &coordinate : feature.points) {
        LocalPoint point;
        if (!toLocalPoint(coordinate, terrain, originLatitude, originLongitude,
                          &point, renderedTerrain, false))
            return false;
        minGroundZ = qMin(minGroundZ, point.z);
        maxGroundZ = qMax(maxGroundZ, point.z);
        cx += point.x; cy += point.y;
        minX = qMin(minX, point.x); maxX = qMax(maxX, point.x);
        minY = qMin(minY, point.y); maxY = qMax(maxY, point.y);
        outerPoints.append(point);
    }
    cx /= outerPoints.size();
    cy /= outerPoints.size();
    // Sample edge midpoints and center so hills bulging under a wide building
    // footprint are captured accurately.
    for (int i = 0; i < outerPoints.size(); ++i) {
        const LocalPoint &p = outerPoints.at(i);
        const LocalPoint &q = outerPoints.at((i + 1) % outerPoints.size());
        double mz = 0.0;
        if (sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain,
                                0.5 * (p.x + q.x), 0.5 * (p.y + q.y), &mz)) {
            minGroundZ = qMin(minGroundZ, mz);
            maxGroundZ = qMax(maxGroundZ, mz);
        }
    }
    double centerZ = 0.0;
    if (sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, cx, cy, &centerZ)) {
        minGroundZ = qMin(minGroundZ, centerZ);
        maxGroundZ = qMax(maxGroundZ, centerZ);
    }

    QVector<QVector<LocalPoint>> holeRings;
    for (const auto &rawHole : feature.innerRings) {
        if (rawHole.size() < 3 || rawHole.size() > MaximumPolygonPoints) continue;
        QVector<LocalPoint> hole;
        hole.reserve(rawHole.size());
        bool ok = true;
        for (const OsmCoordinate &coord : rawHole) {
            LocalPoint hp;
            if (!toLocalPoint(coord, terrain, originLatitude, originLongitude,
                              &hp, renderedTerrain, false)) {
                ok = false;
                break;
            }
            minGroundZ = qMin(minGroundZ, hp.z);
            maxGroundZ = qMax(maxGroundZ, hp.z);
            hole.append(hp);
        }
        if (ok && qAbs(polygonArea(hole)) > 1e-6) holeRings.append(std::move(hole));
    }

    if (buildingCollidesWithRoads(outerPoints, holeRings, routePts, streets)) {
        if (rejectedForRoadCollision) *rejectedForRoadCollision = true;
        return false;
    }

    QVector<LocalPoint> merged = outerPoints;
    if (!holeRings.isEmpty()) {
        std::sort(holeRings.begin(), holeRings.end(),
            [](const QVector<LocalPoint> &a, const QVector<LocalPoint> &b) {
                double maxA = std::numeric_limits<double>::lowest();
                double maxB = std::numeric_limits<double>::lowest();
                for (const LocalPoint &p : a) maxA = qMax(maxA, p.x);
                for (const LocalPoint &p : b) maxB = qMax(maxB, p.x);
                return maxA > maxB;
            });
        for (const QVector<LocalPoint> &hole : std::as_const(holeRings)) {
            if (!bridgeHoleIntoOuter(&merged, hole)) return false;
        }
    }
    const QVector<QVector<int>> roofTris = triangulate(merged);
    if (roofTris.isEmpty()) return false;

    // Architectural grounded building with varied European styles & colors:
    // - Deterministic pastel facade color & terracotta/slate roof material.
    // - Stone foundation plinth (Rock) from minGroundZ - 6.0 m to baseZ.
    // - Optional mid-floor horizontal stringcourse cornice band on taller houses.
    constexpr MeshMaterial FacadePalette[5] = {
        MeshMaterial::Building,
        MeshMaterial::BuildingCream,
        MeshMaterial::BuildingPeach,
        MeshMaterial::BuildingSage,
        MeshMaterial::BuildingOchre
    };
    const quint64 styleHash = static_cast<quint64>(qAbs(feature.osmId)) * 2654435761ULL;
    const MeshMaterial wallMaterial = FacadePalette[styleHash % 5];
    const MeshMaterial roofMaterial = ((styleHash >> 4) % 4 == 0)
        ? MeshMaterial::BuildingRoofSlate : MeshMaterial::BuildingRoof;
    const double foundationZ = minGroundZ - 6.0;
    const double baseZ = maxGroundZ + 0.12;
    const double eaveZ = baseZ + wallHeight;

    auto emitWallRing = [&](const QVector<LocalPoint> &ring) {
        QVector<quint32> rFoot, rPlinth, rTop;
        rFoot.reserve(ring.size());
        rPlinth.reserve(ring.size());
        rTop.reserve(ring.size());
        for (const LocalPoint &p : ring) {
            rFoot.append(appendVertex(mesh, QVector3D(
                static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(foundationZ))));
            rPlinth.append(appendVertex(mesh, QVector3D(
                static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(baseZ))));
            rTop.append(appendVertex(mesh, QVector3D(
                static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(eaveZ))));
        }
        for (int i = 0; i < ring.size(); ++i) {
            const int next = (i + 1) % ring.size();
            appendTriangle(mesh, rFoot.at(i), rFoot.at(next), rPlinth.at(next), MeshMaterial::Rock);
            appendTriangle(mesh, rFoot.at(i), rPlinth.at(next), rPlinth.at(i), MeshMaterial::Rock);
            appendTriangle(mesh, rPlinth.at(i), rPlinth.at(next), rTop.at(next), wallMaterial);
            appendTriangle(mesh, rPlinth.at(i), rTop.at(next), rTop.at(i), wallMaterial);
        }
    };
    emitWallRing(outerPoints);
    for (const QVector<LocalPoint> &hole : std::as_const(holeRings))
        emitWallRing(hole);

    if (acceptedFootprints) {
        BuildingFootprint fp;
        fp.minX = minX; fp.maxX = maxX; fp.minY = minY; fp.maxY = maxY;
        fp.outer.reserve(outerPoints.size());
        for (const LocalPoint &p : outerPoints)
            fp.outer.append(QVector2D(static_cast<float>(p.x), static_cast<float>(p.y)));
        acceptedFootprints->append(std::move(fp));
    }

    auto expandRing = [&](const QVector<LocalPoint> &ring, double overhang) -> QVector<QVector3D> {
        QVector<QVector3D> out;
        out.reserve(ring.size());
        double rcx = 0.0, rcy = 0.0;
        for (const LocalPoint &p : ring) { rcx += p.x; rcy += p.y; }
        rcx /= ring.size(); rcy /= ring.size();
        for (const LocalPoint &p : ring) {
            const double dx = p.x - rcx, dy = p.y - rcy;
            const double len = std::hypot(dx, dy);
            const double ox = len > 1e-4 ? (dx / len) * overhang : 0.0;
            const double oy = len > 1e-4 ? (dy / len) * overhang : 0.0;
            out.append(QVector3D(static_cast<float>(p.x + ox),
                                 static_cast<float>(p.y + oy),
                                 static_cast<float>(eaveZ - 0.12)));
        }
        return out;
    };

    // Subtle projecting horizontal stringcourse belt between ground and upper stories.
    if (wallHeight >= 5.5 && outerPoints.size() <= 16) {
        const double beltZ = baseZ + 3.1;
        const QVector<QVector3D> beltOuter = expandRing(outerPoints, 0.16);
        QVector<quint32> bLo, bHi;
        bLo.reserve(outerPoints.size());
        bHi.reserve(outerPoints.size());
        for (const QVector3D &bp : beltOuter) {
            bLo.append(appendVertex(mesh, QVector3D(bp.x(), bp.y(), static_cast<float>(beltZ - 0.14))));
            bHi.append(appendVertex(mesh, QVector3D(bp.x(), bp.y(), static_cast<float>(beltZ + 0.14))));
        }
        for (int i = 0; i < outerPoints.size(); ++i) {
            const int kn = (i + 1) % outerPoints.size();
            appendTriangle(mesh, bLo.at(i), bLo.at(kn), bHi.at(kn), MeshMaterial::Rock);
            appendTriangle(mesh, bLo.at(i), bHi.at(kn), bHi.at(i), MeshMaterial::Rock);
        }
    }

    // Pitched gabled or hipped roof with overhanging eaves and chimney on clean 4-corner buildings.
    if (outerPoints.size() == 4 && holeRings.isEmpty()) {
        const auto &p0 = outerPoints.at(0), &p1 = outerPoints.at(1);
        const auto &p2 = outerPoints.at(2), &p3 = outerPoints.at(3);
        const double len01 = std::hypot(p1.x - p0.x, p1.y - p0.y);
        const double len12 = std::hypot(p2.x - p1.x, p2.y - p1.y);
        const double shortSpan = qMin(len01, len12);
        const double longSpan = qMax(len01, len12);
        const double ridgeLift = qBound(1.1, shortSpan * 0.28, 3.6);
        const bool ridgeAlong01 = len01 >= len12;
        const bool hipped = ((qAbs(feature.osmId) % 3) == 0) && (longSpan > shortSpan * 1.12);
        const QVector<QVector3D> eaves = expandRing(outerPoints, qBound(0.25, shortSpan * 0.06, 0.55));
        const QVector3D w0(static_cast<float>(p0.x), static_cast<float>(p0.y), static_cast<float>(eaveZ));
        const QVector3D w1(static_cast<float>(p1.x), static_cast<float>(p1.y), static_cast<float>(eaveZ));
        const QVector3D w2(static_cast<float>(p2.x), static_cast<float>(p2.y), static_cast<float>(eaveZ));
        const QVector3D w3(static_cast<float>(p3.x), static_cast<float>(p3.y), static_cast<float>(eaveZ));
        const quint32 e0 = appendVertex(mesh, eaves.at(0));
        const quint32 e1 = appendVertex(mesh, eaves.at(1));
        const quint32 e2 = appendVertex(mesh, eaves.at(2));
        const quint32 e3 = appendVertex(mesh, eaves.at(3));
        const QVector3D endA = ridgeAlong01 ? (w0 + w3) * 0.5F : (w0 + w1) * 0.5F;
        const QVector3D endB = ridgeAlong01 ? (w1 + w2) * 0.5F : (w2 + w3) * 0.5F;
        const QVector3D eEndA = ridgeAlong01 ? (eaves.at(0) + eaves.at(3)) * 0.5F : (eaves.at(0) + eaves.at(1)) * 0.5F;
        const QVector3D eEndB = ridgeAlong01 ? (eaves.at(1) + eaves.at(2)) * 0.5F : (eaves.at(2) + eaves.at(3)) * 0.5F;
        QVector3D ridgeA = (hipped ? endA * 0.72F + endB * 0.28F : eEndA) + QVector3D(0, 0, static_cast<float>(ridgeLift));
        QVector3D ridgeB = (hipped ? endB * 0.72F + endA * 0.28F : eEndB) + QVector3D(0, 0, static_cast<float>(ridgeLift));
        const quint32 rA = appendVertex(mesh, ridgeA);
        const quint32 rB = appendVertex(mesh, ridgeB);
        if (ridgeAlong01) {
            appendTriangle(mesh, e0, e1, rB, roofMaterial);
            appendTriangle(mesh, e0, rB, rA, roofMaterial);
            appendTriangle(mesh, e2, e3, rA, roofMaterial);
            appendTriangle(mesh, e2, rA, rB, roofMaterial);
            if (hipped) {
                appendTriangle(mesh, e3, e0, rA, roofMaterial);
                appendTriangle(mesh, e1, e2, rB, roofMaterial);
            } else {
                const quint32 gw0 = appendVertex(mesh, w0), gw1 = appendVertex(mesh, w1);
                const quint32 gw2 = appendVertex(mesh, w2), gw3 = appendVertex(mesh, w3);
                const quint32 grA = appendVertex(mesh, endA + QVector3D(0, 0, static_cast<float>(ridgeLift)));
                const quint32 grB = appendVertex(mesh, endB + QVector3D(0, 0, static_cast<float>(ridgeLift)));
                appendTriangle(mesh, gw3, gw0, grA, wallMaterial);
                appendTriangle(mesh, gw1, gw2, grB, wallMaterial);
            }
        } else {
            appendTriangle(mesh, e1, e2, rB, roofMaterial);
            appendTriangle(mesh, e1, rB, rA, roofMaterial);
            appendTriangle(mesh, e3, e0, rA, roofMaterial);
            appendTriangle(mesh, e3, rA, rB, roofMaterial);
            if (hipped) {
                appendTriangle(mesh, e0, e1, rA, roofMaterial);
                appendTriangle(mesh, e2, e3, rB, roofMaterial);
            } else {
                const quint32 gw0 = appendVertex(mesh, w0), gw1 = appendVertex(mesh, w1);
                const quint32 gw2 = appendVertex(mesh, w2), gw3 = appendVertex(mesh, w3);
                const quint32 grA = appendVertex(mesh, endA + QVector3D(0, 0, static_cast<float>(ridgeLift)));
                const quint32 grB = appendVertex(mesh, endB + QVector3D(0, 0, static_cast<float>(ridgeLift)));
                appendTriangle(mesh, gw0, gw1, grA, wallMaterial);
                appendTriangle(mesh, gw2, gw3, grB, wallMaterial);
            }
        }
        // Subtle brick/stone chimney stack on larger houses.
        if (shortSpan >= 5.5 && longSpan >= 7.0) {
            const QVector3D chBase = ridgeA * 0.65F + ridgeB * 0.35F + QVector3D(0, 0, -static_cast<float>(ridgeLift * 0.45));
            const float chHalf = 0.42F;
            const float chTop = static_cast<float>(eaveZ + ridgeLift + 0.85);
            quint32 cb[4], ct[4];
            const float ox[4] = {-chHalf, chHalf, chHalf, -chHalf};
            const float oy[4] = {-chHalf, -chHalf, chHalf, chHalf};
            for (int k = 0; k < 4; ++k) {
                cb[k] = appendVertex(mesh, QVector3D(chBase.x() + ox[k], chBase.y() + oy[k], chBase.z()));
                ct[k] = appendVertex(mesh, QVector3D(chBase.x() + ox[k], chBase.y() + oy[k], chTop));
            }
            for (int k = 0; k < 4; ++k) {
                const int kn = (k + 1) % 4;
                appendTriangle(mesh, cb[k], cb[kn], ct[kn], MeshMaterial::Rock);
                appendTriangle(mesh, cb[k], ct[kn], ct[k], MeshMaterial::Rock);
            }
            appendTriangle(mesh, ct[0], ct[1], ct[2], MeshMaterial::Rock);
            appendTriangle(mesh, ct[0], ct[2], ct[3], MeshMaterial::Rock);
        }
        return true;
    }

    // Complex / multi-corner buildings (typical European row-houses):
    // Keep rooflines strictly horizontal (never skewed/angled tent peaks) with
    // a projecting horizontal cornice overhang and raised stone parapet rim.
    QVector<quint32> topIndices;
    topIndices.reserve(merged.size());
    for (const LocalPoint &p : merged) {
        topIndices.append(appendVertex(mesh, QVector3D(
            static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(eaveZ))));
    }
    for (const QVector<int> &tri : roofTris)
        appendTriangle(mesh, topIndices.at(tri.at(0)),
                       topIndices.at(tri.at(1)),
                       topIndices.at(tri.at(2)), roofMaterial);
    const QVector<QVector3D> corniceOuter = expandRing(outerPoints, 0.30);
    constexpr double ParapetHeight = 0.42;
    QVector<quint32> cBot, cTop;
    cBot.reserve(outerPoints.size());
    cTop.reserve(outerPoints.size());
    for (int i = 0; i < outerPoints.size(); ++i) {
        const QVector3D &co = corniceOuter.at(i);
        cBot.append(appendVertex(mesh, QVector3D(co.x(), co.y(), static_cast<float>(eaveZ - 0.14))));
        cTop.append(appendVertex(mesh, QVector3D(co.x(), co.y(), static_cast<float>(eaveZ + ParapetHeight))));
    }
    for (int i = 0; i < outerPoints.size(); ++i) {
        const int next = (i + 1) % outerPoints.size();
        appendTriangle(mesh, cBot.at(i), cBot.at(next), cTop.at(next), MeshMaterial::Rock);
        appendTriangle(mesh, cBot.at(i), cTop.at(next), cTop.at(i), MeshMaterial::Rock);
    }
    return true;
}

struct WaterExclusionPoly {
    QVector<QVector2D> outer;
    QVector<QVector<QVector2D>> holes;
    double minX = 0.0, maxX = 0.0, minY = 0.0, maxY = 0.0;
};

struct WaterExclusionRibbon {
    QVector<QVector2D> points;
    double halfWidth = 1.5;
    double minX = 0.0, maxX = 0.0, minY = 0.0, maxY = 0.0;
};

bool isPointInOrNearWater(double px, double py,
                          const QVector<WaterExclusionPoly> &waterPolys,
                          const QVector<WaterExclusionRibbon> &waterRibbons,
                          double padMeters)
{
    for (const WaterExclusionPoly &wp : waterPolys) {
        if (px < wp.minX - padMeters || px > wp.maxX + padMeters ||
            py < wp.minY - padMeters || py > wp.maxY + padMeters) continue;
        // Allow trees on mapped islands inside lake/reservoir inner hole rings.
        bool onIsland = false;
        for (const auto &hole : wp.holes) {
            if (pointInLocal2DRing(px, py, hole)) {
                onIsland = true;
                break;
            }
        }
        if (onIsland) continue;
        if (pointInLocal2DRing(px, py, wp.outer) ||
            (padMeters > 0.0 && minDistanceToPolylineSq(px, py, wp.outer, true) < padMeters * padMeters))
            return true;
    }
    for (const WaterExclusionRibbon &wr : waterRibbons) {
        const double clr = wr.halfWidth + padMeters;
        if (px < wr.minX - clr || px > wr.maxX + clr ||
            py < wr.minY - clr || py > wr.maxY + clr) continue;
        if (minDistanceToPolylineSq(px, py, wr.points, false) < clr * clr)
            return true;
    }
    return false;
}

void populateVegetationStand(const OsmFeature &feature, const ElevationRaster &terrain,
                             double originLatitude, double originLongitude,
                             const TerrainMesh *renderedTerrain,
                             const QVector<QVector2D> &routeLocalPts,
                             const QVector<StreetPolyline> &streets,
                             const QVector<BuildingFootprint> &buildings,
                             const QVector<WaterExclusionPoly> &waterPolys,
                             const QVector<WaterExclusionRibbon> &waterRibbons,
                             bool isForest, bool isParkOrOrchard, bool isScrub,
                             TerrainMesh *mesh,
                             OsmSceneBuildDiagnostics *diag,
                             int maxTreesPerPolygon, int maxTotalTrees,
                             int maxTotalBushes, int maxTotalRocks)
{
    if (!feature.closed || feature.points.size() < 3) return;
    QVector<LocalPoint> poly;
    poly.reserve(feature.points.size());
    double minX = std::numeric_limits<double>::max(), maxX = std::numeric_limits<double>::lowest();
    double minY = std::numeric_limits<double>::max(), maxY = std::numeric_limits<double>::lowest();
    for (const OsmCoordinate &c : feature.points) {
        LocalPoint lp;
        if (!toLocalPoint(c, terrain, originLatitude, originLongitude, &lp, renderedTerrain, false))
            return;
        minX = qMin(minX, lp.x); maxX = qMax(maxX, lp.x);
        minY = qMin(minY, lp.y); maxY = qMax(maxY, lp.y);
        poly.append(lp);
    }
    QVector<QVector<LocalPoint>> holes;
    for (const auto &rawHole : feature.innerRings) {
        QVector<LocalPoint> hp;
        bool ok = true;
        for (const OsmCoordinate &c : rawHole) {
            LocalPoint lp;
            if (!toLocalPoint(c, terrain, originLatitude, originLongitude, &lp, renderedTerrain, false)) {
                ok = false; break;
            }
            hp.append(lp);
        }
        if (ok && hp.size() >= 3) holes.append(std::move(hp));
    }

    auto insideStand = [&](double px, double py) {
        if (!pointInPolygon2D(px, py, poly)) return false;
        for (const auto &h : holes)
            if (pointInPolygon2D(px, py, h)) return false;
        return true;
    };
    auto clearOfBuildingsAndStreets = [&](double px, double py, double minStreetPad, double bldgPad) {
        for (const StreetPolyline &st : streets) {
            const double clr = qMax(minStreetPad, st.halfWidth + 2.0);
            if (minDistanceToPolylineSq(px, py, st.points, st.isRoundabout) < clr * clr)
                return false;
        }
        for (const BuildingFootprint &bf : buildings) {
            if (px < bf.minX - bldgPad || px > bf.maxX + bldgPad ||
                py < bf.minY - bldgPad || py > bf.maxY + bldgPad) continue;
            if (pointInLocal2DRing(px, py, bf.outer) ||
                minDistanceToPolylineSq(px, py, bf.outer, true) < bldgPad * bldgPad)
                return false;
        }
        return true;
    };

    quint64 rng = static_cast<quint64>(feature.osmId) ^ 0x9E3779B97F4A7C15ULL;
    if (rng == 0) rng = 0xD1B54A32D192ED03ULL;
    const bool hasTrees = isForest || isParkOrOrchard;
    const double spacing = isForest ? 6.5 : (isParkOrOrchard ? 11.0 : 8.5);
    struct StandCandidate {
        double px = 0.0;
        double py = 0.0;
        double routeDistSq = 0.0;
        quint64 seed = 0;
        double speciesRoll = 0.0;
        double r1 = 0.0;
        double r2 = 0.0;
        double r3 = 0.0;
    };
    QVector<StandCandidate> candidates;
    candidates.reserve(4096);
    constexpr int MaxCandidatesPerPoly = 8000;
    for (double y = minY + spacing * 0.5; y < maxY && candidates.size() < MaxCandidatesPerPoly; y += spacing) {
        for (double x = minX + spacing * 0.5; x < maxX && candidates.size() < MaxCandidatesPerPoly; x += spacing) {
            // Organic multi-frequency clustering instead of rigid checkerboard rows.
            const double swirlX = std::sin(y * 0.041 + x * 0.017) * spacing * 0.25;
            const double swirlY = std::cos(x * 0.037 - y * 0.023) * spacing * 0.25;
            const double px = x + swirlX + (rngUnit(rng) - 0.5) * spacing * 0.85;
            const double py = y + swirlY + (rngUnit(rng) - 0.5) * spacing * 0.85;
            if (!insideStand(px, py)) continue;
            if (isPointInOrNearWater(px, py, waterPolys, waterRibbons, hasTrees ? 3.5 : 2.0))
                continue;
            const double dSq = minDistanceToRouteSq(px, py, routeLocalPts);
            if (hasTrees && dSq < 7.5 * 7.5) continue;
            if (!hasTrees && isScrub && dSq < 5.0 * 5.0) continue;
            if (!clearOfBuildingsAndStreets(px, py, hasTrees ? 4.5 : 3.5, hasTrees ? 3.5 : 2.5))
                continue;
            StandCandidate cand;
            cand.px = px;
            cand.py = py;
            cand.routeDistSq = dSq;
            cand.seed = nextRng(rng);
            cand.speciesRoll = rngUnit(rng);
            cand.r1 = rngUnit(rng);
            cand.r2 = rngUnit(rng);
            cand.r3 = rngUnit(rng);
            candidates.append(cand);
        }
    }
    // Prioritize candidates closest to the route so large forests always line
    // the visible roadside instead of spending their cap hundreds of meters away.
    std::sort(candidates.begin(), candidates.end(),
              [](const StandCandidate &a, const StandCandidate &b) {
                  return a.routeDistSq < b.routeDistSq;
              });
    int placedInPoly = 0;
    for (const StandCandidate &c : std::as_const(candidates)) {
        if (hasTrees && (placedInPoly >= maxTreesPerPolygon || diag->forestTrees >= maxTotalTrees))
            return;
        if (!hasTrees && isScrub && diag->bushes >= maxTotalBushes) return;
        double gz = 0.0;
        if (!sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, c.px, c.py, &gz))
            continue;
        if (isForest) {
            if (c.speciesRoll < 0.55) {
                const double h = 10.5 + c.r1 * 9.5;
                const double r = 2.6 + c.r2 * 1.5;
                appendConiferTree(mesh, c.px, c.py, gz, h, r, c.seed);
                ++diag->forestTrees;
            } else if (c.speciesRoll < 0.88) {
                const double h = 9.0 + c.r1 * 7.0;
                const double r = 3.0 + c.r2 * 1.8;
                appendBroadleafTree(mesh, c.px, c.py, gz, h, r, c.seed);
                ++diag->forestTrees;
            } else if (diag->bushes < maxTotalBushes) {
                appendBushCluster(mesh, c.px, c.py, gz, 1.4 + c.r1 * 0.9, 1.5 + c.r2 * 1.0, c.seed);
                ++diag->bushes;
            }
            if (diag->rocks < maxTotalRocks && c.r3 < 0.05) {
                appendRockBoulder(mesh, c.px + 2.2, c.py - 1.5, gz,
                                  0.9 + c.r1 * 1.2, 0.8 + c.r2 * 1.1,
                                  0.7 + c.r1 * 0.9, c.r3 * 125.6);
                ++diag->rocks;
            }
            ++placedInPoly;
        } else if (isParkOrOrchard) {
            if (c.speciesRoll < 0.25) {
                appendConiferTree(mesh, c.px, c.py, gz, 9.5 + c.r1 * 7.5, 2.4 + c.r2 * 1.3, c.seed);
                ++diag->forestTrees;
            } else if (c.speciesRoll < 0.72) {
                appendBroadleafTree(mesh, c.px, c.py, gz, 8.5 + c.r1 * 6.0, 2.8 + c.r2 * 1.6, c.seed);
                ++diag->forestTrees;
            } else if (diag->bushes < maxTotalBushes) {
                appendBushCluster(mesh, c.px, c.py, gz, 1.3 + c.r1 * 0.8, 1.4 + c.r2 * 0.9, c.seed);
                ++diag->bushes;
            }
            ++placedInPoly;
        } else if (isScrub && diag->bushes < maxTotalBushes) {
            appendBushCluster(mesh, c.px, c.py, gz, 1.2 + c.r1 * 0.9, 1.3 + c.r2 * 1.0, c.seed);
            ++diag->bushes;
        }
    }
}

bool OsmSceneBuilder::build(const OsmFeatureSet &features,
                            const ElevationRaster &terrain,
                            const GpxRoute &route,
                            TerrainMesh *scene,
                            OsmSceneBuildDiagnostics *diagnostics,
                            QString *error,
                            const TerrainMesh *renderedTerrain)
{
    if (!scene || !features.parsedSuccessfully || !terrain.isValid() ||
        !route.isValid()) {
        if (error) *error = QStringLiteral("OSM features, terrain raster, route or output mesh is invalid.");
        return false;
    }
    TerrainMesh built;
    built.minimum = QVector3D(std::numeric_limits<float>::max(),
                              std::numeric_limits<float>::max(),
                              std::numeric_limits<float>::max());
    built.maximum = QVector3D(std::numeric_limits<float>::lowest(),
                              std::numeric_limits<float>::lowest(),
                              std::numeric_limits<float>::lowest());
    OsmSceneBuildDiagnostics result;
    result.parsedFeatures = features.features.size();
    const double originLatitude = route.points.constFirst().latitude;
    const double originLongitude = route.points.constFirst().longitude;
    const double originCosine = std::cos(originLatitude * DegreesToRadians);
    QVector<QVector2D> routeRawPts;
    routeRawPts.reserve(route.points.size());
    for (const RoutePoint &rp : route.points) {
        const double rx = EarthRadiusMeters * originCosine *
            longitudeDelta(rp.longitude, originLongitude) * DegreesToRadians;
        const double ry = EarthRadiusMeters * (rp.latitude - originLatitude) * DegreesToRadians;
        routeRawPts.append(QVector2D(static_cast<float>(rx), static_cast<float>(ry)));
    }
    // Use the same smooth curve approximation for road-vs-building clearance so
    // curved bends between sparse GPX points never intersect houses.
    const QVector<QVector2D> routeLocalPts = smoothStreetPolyline(routeRawPts, false, 3.0);
    constexpr int MaxTreesPerPolygon = 900;
    constexpr int MaxTotalTrees = 6000;
    constexpr int MaxTotalBushes = 2000;
    constexpr int MaxTotalRocks = 400;
    // Soft headroom threshold so dense cities gracefully stop adding optional
    // scenery instead of failing the entire route preparation.
    constexpr qsizetype SoftVertexBudget = MaximumOsmSceneVertices - 250000;
    constexpr qsizetype SoftIndexBudget = MaximumOsmSceneIndices - 750000;

    // Pass 1: collect and render adjacent OSM streets and roundabouts so both
    // buildings and trees know the complete road network before placement.
    QVector<StreetPolyline> streets;
    struct JunctionStat {
        double sumX = 0.0;
        double sumY = 0.0;
        int hits = 0;
        double maxHalfWidth = 0.0;
        MeshMaterial material = MeshMaterial::Road;
    };
    QHash<QPair<int, int>, JunctionStat> junctions;
    for (const OsmFeature &feature : features.features) {
        if (feature.type != OsmFeatureType::RoadMetadata || feature.points.size() < 2)
            continue;
        StreetPolyline st;
        st.isRoundabout = feature.closed &&
            feature.tags.value(QStringLiteral("junction")) == QLatin1String("roundabout");
        st.halfWidth = streetWidthForTags(feature.tags) * 0.5;
        st.material = streetMaterialForTags(feature.tags);
        st.points.reserve(feature.points.size());
        for (const OsmCoordinate &c : feature.points) {
            const double sx = EarthRadiusMeters * originCosine *
                longitudeDelta(c.longitude, originLongitude) * DegreesToRadians;
            const double sy = EarthRadiusMeters * (c.latitude - originLatitude) * DegreesToRadians;
            st.points.append(QVector2D(static_cast<float>(sx), static_cast<float>(sy)));
            const QPair<int, int> jKey(qRound(sx), qRound(sy));
            auto &j = junctions[jKey];
            j.sumX += sx;
            j.sumY += sy;
            j.hits += 1;
            j.maxHalfWidth = qMax(j.maxHalfWidth, st.halfWidth);
            if (st.material == MeshMaterial::Road) j.material = MeshMaterial::Road;
        }
        if (appendStreetOrRoundabout(st, terrain, originLatitude, originLongitude,
                                     renderedTerrain, &built, routeLocalPts)) {
            if (st.isRoundabout) ++result.roundabouts;
            else ++result.adjacentStreets;
            streets.append(std::move(st));
        }
        if (built.vertices.size() >= SoftVertexBudget ||
            built.indices.size() >= SoftIndexBudget) {
            break;
        }
    }
    // Render smooth rounded paved aprons at multi-way street intersections & crossings.
    for (auto it = junctions.cbegin(); it != junctions.cend(); ++it) {
        if (built.vertices.size() >= SoftVertexBudget ||
            built.indices.size() >= SoftIndexBudget) break;
        const JunctionStat &j = it.value();
        if (j.hits < 2) continue;
        const double jx = j.sumX / j.hits;
        const double jy = j.sumY / j.hits;
        if (appendIntersectionApron(jx, jy, j.maxHalfWidth * 1.25 + 0.6, j.material,
                                    terrain, originLatitude, originLongitude,
                                    renderedTerrain, &built, routeLocalPts)) {
            ++result.intersections;
        }
    }

    QVector<WaterExclusionPoly> waterPolys;
    QVector<WaterExclusionRibbon> waterRibbons;
    // Pre-collect all water polygons & ribbons before Pass 2 so even mapped
    // tree nodes/tree_rows appearing earlier in the JSON stay out of water.
    for (const OsmFeature &feature : features.features) {
        if (feature.type != OsmFeatureType::Water) continue;
        if (feature.closed && feature.points.size() >= 3) {
            WaterExclusionPoly wp;
            wp.minX = wp.minY = std::numeric_limits<double>::max();
            wp.maxX = wp.maxY = std::numeric_limits<double>::lowest();
            wp.outer.reserve(feature.points.size());
            for (const OsmCoordinate &c : feature.points) {
                const double wx = EarthRadiusMeters * originCosine *
                    longitudeDelta(c.longitude, originLongitude) * DegreesToRadians;
                const double wy = EarthRadiusMeters * (c.latitude - originLatitude) * DegreesToRadians;
                wp.minX = qMin(wp.minX, wx); wp.maxX = qMax(wp.maxX, wx);
                wp.minY = qMin(wp.minY, wy); wp.maxY = qMax(wp.maxY, wy);
                wp.outer.append(QVector2D(static_cast<float>(wx), static_cast<float>(wy)));
            }
            for (const auto &rawHole : feature.innerRings) {
                QVector<QVector2D> h;
                h.reserve(rawHole.size());
                for (const OsmCoordinate &c : rawHole) {
                    const double hx = EarthRadiusMeters * originCosine *
                        longitudeDelta(c.longitude, originLongitude) * DegreesToRadians;
                    const double hy = EarthRadiusMeters * (c.latitude - originLatitude) * DegreesToRadians;
                    h.append(QVector2D(static_cast<float>(hx), static_cast<float>(hy)));
                }
                if (h.size() >= 3) wp.holes.append(std::move(h));
            }
            waterPolys.append(std::move(wp));
        } else if (!feature.closed && feature.points.size() >= 2) {
            const QString waterway = feature.tags.value(QStringLiteral("waterway"));
            const double width = (waterway == QLatin1String("stream") ||
                                  waterway == QLatin1String("ditch") ||
                                  waterway == QLatin1String("drain")) ? 3.0 : 12.0;
            WaterExclusionRibbon wr;
            wr.halfWidth = lineWidth(feature, width) * 0.5;
            wr.minX = wr.minY = std::numeric_limits<double>::max();
            wr.maxX = wr.maxY = std::numeric_limits<double>::lowest();
            wr.points.reserve(feature.points.size());
            for (const OsmCoordinate &c : feature.points) {
                const double wx = EarthRadiusMeters * originCosine *
                    longitudeDelta(c.longitude, originLongitude) * DegreesToRadians;
                const double wy = EarthRadiusMeters * (c.latitude - originLatitude) * DegreesToRadians;
                wr.minX = qMin(wr.minX, wx); wr.maxX = qMax(wr.maxX, wx);
                wr.minY = qMin(wr.minY, wy); wr.maxY = qMax(wr.maxY, wy);
                wr.points.append(QVector2D(static_cast<float>(wx), static_cast<float>(wy)));
            }
            waterRibbons.append(std::move(wr));
        }
    }

    // Pass 2: buildings (with road-collision avoidance & foundation skirts),
    // water, fields, landmarks, bridges.
    QVector<BuildingFootprint> acceptedBuildings;
    QVector<const OsmFeature *> pendingForests;
    QVector<const OsmFeature *> pendingParks;
    QVector<const OsmFeature *> pendingScrubs;
    QVector<const OsmFeature *> pendingStreams;
    QVector<const OsmFeature *> pendingFarmlands;
    for (const OsmFeature &feature : features.features) {
        if (built.vertices.size() >= SoftVertexBudget ||
            built.indices.size() >= SoftIndexBudget) {
            ++result.skippedFeatures;
            continue;
        }
        bool added = false;
        bool rejectedForRoad = false;
        switch (feature.type) {
        case OsmFeatureType::Building:
            added = appendBuilding(feature, terrain, originLatitude, originLongitude,
                                   &built, renderedTerrain,
                                   qBound(3.0, feature.heightMeters, 500.0),
                                   routeLocalPts, streets, &acceptedBuildings,
                                   &rejectedForRoad);
            if (added) {
                ++result.buildings;
                if (feature.estimatedHeight) ++result.estimatedBuildingHeights;
            } else if (rejectedForRoad) {
                ++result.skippedRoadCollidingBuildings;
            }
            break;
        case OsmFeatureType::Water:
            if (feature.closed) {
                added = appendWaterPolygon(feature, terrain, originLatitude, originLongitude,
                                           &built, renderedTerrain);
            } else {
                const QString waterway = feature.tags.value(QStringLiteral("waterway"));
                const double width = (waterway == QLatin1String("stream") ||
                                      waterway == QLatin1String("ditch") ||
                                      waterway == QLatin1String("drain")) ? 3.0 : 12.0;
                added = appendWaterRibbon(feature, terrain, originLatitude, originLongitude,
                                          &built, width, renderedTerrain);
                if (waterway == QLatin1String("stream") || waterway == QLatin1String("river"))
                    pendingStreams.append(&feature);
            }
            if (added) ++result.waterFeatures;
            break;
        case OsmFeatureType::Vegetation: {
            const QString landuse = feature.tags.value(QStringLiteral("landuse"));
            const QString natural = feature.tags.value(QStringLiteral("natural"));
            const QString leisure = feature.tags.value(QStringLiteral("leisure"));
            // Mapped individual OSM tree node or tree_row polyline.
            if (natural == QLatin1String("tree") && feature.points.size() == 1) {
                LocalPoint tp;
                if (toLocalPoint(feature.points.constFirst(), terrain, originLatitude,
                                 originLongitude, &tp, renderedTerrain, false) &&
                    minDistanceToRouteSq(tp.x, tp.y, routeLocalPts) >= 4.5 * 4.5 &&
                    !isPointInOrNearWater(tp.x, tp.y, waterPolys, waterRibbons, 2.0)) {
                    const quint64 seed = static_cast<quint64>(qAbs(feature.osmId)) ^ 0x517CC1B727220A95ULL;
                    if ((seed & 3ULL) == 0ULL)
                        appendConiferTree(&built, tp.x, tp.y, tp.z, 11.0 + (seed % 6), 2.8, seed);
                    else
                        appendBroadleafTree(&built, tp.x, tp.y, tp.z, 9.5 + (seed % 5), 3.1, seed);
                    ++result.mappedTrees;
                    ++result.forestTrees;
                    added = true;
                }
                break;
            }
            if (natural == QLatin1String("tree_row") && feature.points.size() >= 2) {
                for (int i = 0; i + 1 < feature.points.size(); ++i) {
                    LocalPoint a, b;
                    if (!toLocalPoint(feature.points.at(i), terrain, originLatitude, originLongitude, &a, renderedTerrain, false) ||
                        !toLocalPoint(feature.points.at(i + 1), terrain, originLatitude, originLongitude, &b, renderedTerrain, false))
                        continue;
                    const double len = std::hypot(b.x - a.x, b.y - a.y);
                    const int count = qBound(1, qRound(len / 9.0), 30);
                    for (int k = 0; k < count; ++k) {
                        if (built.vertices.size() >= SoftVertexBudget || built.indices.size() >= SoftIndexBudget) break;
                        const double t = static_cast<double>(k) / count;
                        const double px = a.x + (b.x - a.x) * t;
                        const double py = a.y + (b.y - a.y) * t;
                        if (minDistanceToRouteSq(px, py, routeLocalPts) < 5.0 * 5.0) continue;
                        if (isPointInOrNearWater(px, py, waterPolys, waterRibbons, 2.0)) continue;
                        double gz = 0.0;
                        if (!sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, px, py, &gz)) continue;
                        const quint64 seed = static_cast<quint64>(qAbs(feature.osmId)) * 31ULL + static_cast<quint64>(i * 97 + k);
                        appendBroadleafTree(&built, px, py, gz, 9.0 + (seed % 5), 2.9, seed);
                        ++result.mappedTrees;
                        ++result.forestTrees;
                        added = true;
                    }
                }
                break;
            }
            const bool isField = (landuse == QLatin1String("farmland") ||
                                  landuse == QLatin1String("farm") ||
                                  landuse == QLatin1String("meadow") ||
                                  landuse == QLatin1String("grass") ||
                                  landuse == QLatin1String("orchard") ||
                                  landuse == QLatin1String("vineyard") ||
                                  landuse == QLatin1String("cropland") ||
                                  landuse == QLatin1String("recreation_ground") ||
                                  landuse == QLatin1String("village_green") ||
                                  landuse == QLatin1String("allotments") ||
                                  natural == QLatin1String("grassland") ||
                                  leisure == QLatin1String("park") ||
                                  leisure == QLatin1String("garden"));
            const bool isForest = (landuse == QLatin1String("forest") ||
                                   natural == QLatin1String("wood"));
            const bool isParkOrOrchard = !isForest && (leisure == QLatin1String("park") ||
                                                       landuse == QLatin1String("orchard"));
            const bool isScrub = !isForest && !isParkOrOrchard &&
                                 (natural == QLatin1String("scrub") ||
                                  natural == QLatin1String("heath"));
            const MeshMaterial vegMat = isField ? MeshMaterial::Field : MeshMaterial::Vegetation;
            // Lift forest floor/copses slightly above surrounding farmland/meadows
            // so copses always remain visible on top in both CPU and GPU renderers.
            const double vegOffset = isField ? 0.04 : 0.09;
            added = appendPolygon(feature, terrain, originLatitude, originLongitude,
                                  &built, vegMat, vegOffset, 0.0, renderedTerrain, routeLocalPts);
            if (added) {
                ++result.vegetationAreas;
                if (isField) ++result.fields;
                if (isForest) pendingForests.append(&feature);
                else if (isParkOrOrchard) pendingParks.append(&feature);
                else if (isScrub) pendingScrubs.append(&feature);
                else if (landuse == QLatin1String("farmland") || landuse == QLatin1String("cropland"))
                    pendingFarmlands.append(&feature);
            }
            break;
        }
        case OsmFeatureType::Landmark:
            if (feature.closed && feature.points.size() >= 3) {
                added = appendPolygon(feature, terrain, originLatitude, originLongitude,
                                      &built, MeshMaterial::Landmark, 0.0,
                                      feature.heightMeters > 0.0
                                          ? feature.heightMeters : 10.0,
                                      renderedTerrain);
            } else {
                added = appendLandmark(feature, terrain, originLatitude,
                                       originLongitude, &built, renderedTerrain);
            }
            if (added) ++result.landmarks;
            break;
        case OsmFeatureType::BridgeOrTunnel:
            if (feature.tags.value(QStringLiteral("bridge")) != QLatin1String("no") &&
                feature.tags.contains(QStringLiteral("bridge"))) {
                added = appendBridge(feature, terrain, originLatitude, originLongitude,
                                     &built, 5.0, renderedTerrain, routeLocalPts);
                if (added) ++result.bridges;
            }
            break;
        case OsmFeatureType::RoadMetadata:
            break;
        }
        if (!added && !rejectedForRoad && feature.type != OsmFeatureType::RoadMetadata &&
            !(feature.type == OsmFeatureType::BridgeOrTunnel &&
              feature.tags.contains(QStringLiteral("tunnel"))))
            ++result.skippedFeatures;
        if (built.vertices.size() >= SoftVertexBudget ||
            built.indices.size() >= SoftIndexBudget) {
            break;
        }
    }

    // Pass 3: sort forests & scrubs by proximity to the GPX route so roadside
    // parks and woods (never arbitrary distant polygons) receive lush trees first.
    auto distFeatureToRouteSq = [&](const OsmFeature *f) -> double {
        double best = std::numeric_limits<double>::max();
        for (const OsmCoordinate &c : f->points) {
            const double fx = EarthRadiusMeters * originCosine *
                longitudeDelta(c.longitude, originLongitude) * DegreesToRadians;
            const double fy = EarthRadiusMeters * (c.latitude - originLatitude) * DegreesToRadians;
            const double d = minDistanceToRouteSq(fx, fy, routeLocalPts);
            if (d < best) best = d;
        }
        return best;
    };
    std::sort(pendingForests.begin(), pendingForests.end(),
              [&](const OsmFeature *a, const OsmFeature *b) {
                  return distFeatureToRouteSq(a) < distFeatureToRouteSq(b);
              });
    std::sort(pendingParks.begin(), pendingParks.end(),
              [&](const OsmFeature *a, const OsmFeature *b) {
                  return distFeatureToRouteSq(a) < distFeatureToRouteSq(b);
              });
    std::sort(pendingScrubs.begin(), pendingScrubs.end(),
              [&](const OsmFeature *a, const OsmFeature *b) {
                  return distFeatureToRouteSq(a) < distFeatureToRouteSq(b);
              });
    for (const OsmFeature *forest : std::as_const(pendingForests)) {
        if (built.vertices.size() >= SoftVertexBudget ||
            built.indices.size() >= SoftIndexBudget)
            break;
        populateVegetationStand(*forest, terrain, originLatitude, originLongitude,
                                renderedTerrain, routeLocalPts, streets, acceptedBuildings,
                                waterPolys, waterRibbons,
                                true, false, false, &built, &result,
                                MaxTreesPerPolygon, MaxTotalTrees,
                                MaxTotalBushes, MaxTotalRocks);
    }
    for (const OsmFeature *park : std::as_const(pendingParks)) {
        if (built.vertices.size() >= SoftVertexBudget ||
            built.indices.size() >= SoftIndexBudget)
            break;
        populateVegetationStand(*park, terrain, originLatitude, originLongitude,
                                renderedTerrain, routeLocalPts, streets, acceptedBuildings,
                                waterPolys, waterRibbons,
                                false, true, false, &built, &result,
                                qMin(300, MaxTreesPerPolygon), MaxTotalTrees,
                                MaxTotalBushes, MaxTotalRocks);
    }
    for (const OsmFeature *scrub : std::as_const(pendingScrubs)) {
        if (built.vertices.size() >= SoftVertexBudget ||
            built.indices.size() >= SoftIndexBudget)
            break;
        populateVegetationStand(*scrub, terrain, originLatitude, originLongitude,
                                renderedTerrain, routeLocalPts, streets, acceptedBuildings,
                                waterPolys, waterRibbons,
                                false, false, true, &built, &result,
                                MaxTreesPerPolygon, MaxTotalTrees,
                                MaxTotalBushes, MaxTotalRocks);
    }

    // Pass 3b: riparian tree corridors along streams/rivers (unmapped creekside
    // woods like Bílý Halštrov beside the Vernéřov bridge).
    if (!pendingStreams.isEmpty() && result.forestTrees < MaxTotalTrees &&
        built.vertices.size() < SoftVertexBudget &&
        built.indices.size() < SoftIndexBudget) {
        std::sort(pendingStreams.begin(), pendingStreams.end(),
                  [&](const OsmFeature *a, const OsmFeature *b) {
                      return distFeatureToRouteSq(a) < distFeatureToRouteSq(b);
                  });
        constexpr int MaxRiparianTrees = 280;
        int riparianPlaced = 0;
        quint64 ripRng = 0x94D049BB133111EBULL;
        for (const OsmFeature *stream : std::as_const(pendingStreams)) {
            if (riparianPlaced >= MaxRiparianTrees || result.forestTrees >= MaxTotalTrees ||
                built.vertices.size() >= SoftVertexBudget || built.indices.size() >= SoftIndexBudget)
                break;
            for (int i = 0; i + 1 < stream->points.size() && riparianPlaced < MaxRiparianTrees; ++i) {
                LocalPoint a, b;
                if (!toLocalPoint(stream->points.at(i), terrain, originLatitude, originLongitude, &a, renderedTerrain, true) ||
                    !toLocalPoint(stream->points.at(i + 1), terrain, originLatitude, originLongitude, &b, renderedTerrain, true))
                    continue;
                const double dx = b.x - a.x, dy = b.y - a.y;
                const double segLen = std::hypot(dx, dy);
                if (segLen < 4.0) continue;
                const double nx = -dy / segLen, ny = dx / segLen;
                const int steps = qBound(1, qRound(segLen / 16.0), 12);
                for (int s = 0; s < steps && riparianPlaced < MaxRiparianTrees; ++s) {
                    if (built.vertices.size() >= SoftVertexBudget || built.indices.size() >= SoftIndexBudget)
                        break;
                    const double t = (static_cast<double>(s) + 0.5) / steps;
                    const double mx = a.x + dx * t, my = a.y + dy * t;
                    if (minDistanceToRouteSq(mx, my, routeLocalPts) > 220.0 * 220.0) continue;
                    for (int bank = -1; bank <= 1; bank += 2) {
                        const double offset = 5.5 + rngUnit(ripRng) * 9.5;
                        const double px = mx + nx * bank * offset;
                        const double py = my + ny * bank * offset;
                        if (minDistanceToRouteSq(px, py, routeLocalPts) < 7.5 * 7.5) continue;
                        if (isPointInOrNearWater(px, py, waterPolys, waterRibbons, 2.8)) continue;
                        bool blocked = false;
                        for (const StreetPolyline &st : std::as_const(streets)) {
                            const double clr = st.halfWidth + 4.5;
                            if (minDistanceToPolylineSq(px, py, st.points, st.isRoundabout) < clr * clr) {
                                blocked = true; break;
                            }
                        }
                        if (blocked) continue;
                        for (const BuildingFootprint &bf : std::as_const(acceptedBuildings)) {
                            if (px < bf.minX - 5.0 || px > bf.maxX + 5.0 ||
                                py < bf.minY - 5.0 || py > bf.maxY + 5.0) continue;
                            if (pointInLocal2DRing(px, py, bf.outer) ||
                                minDistanceToPolylineSq(px, py, bf.outer, true) < 5.0 * 5.0) {
                                blocked = true; break;
                            }
                        }
                        if (blocked) continue;
                        double gz = 0.0;
                        if (!sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, px, py, &gz))
                            continue;
                        const quint64 seed = nextRng(ripRng);
                        if (rngUnit(ripRng) < 0.25)
                            appendConiferTree(&built, px, py, gz, 10.0 + rngUnit(ripRng) * 8.0, 2.5 + rngUnit(ripRng) * 1.3, seed);
                        else
                            appendBroadleafTree(&built, px, py, gz, 9.0 + rngUnit(ripRng) * 7.5, 2.9 + rngUnit(ripRng) * 1.7, seed);
                        ++riparianPlaced;
                        ++result.forestTrees;
                        if (riparianPlaced >= MaxRiparianTrees || result.forestTrees >= MaxTotalTrees)
                            break;
                    }
                }
            }
        }
    }

    // Pass 3c: deterministic reed clusters along closed pond/lake shorelines.
    if (!waterPolys.isEmpty() &&
        built.vertices.size() < SoftVertexBudget &&
        built.indices.size() < SoftIndexBudget) {
        constexpr int MaxReedClusters = 360;
        int reedsPlaced = 0;
        quint64 reedRng = 0xD6E8FEB86659FD93ULL;
        for (const WaterExclusionPoly &wp : std::as_const(waterPolys)) {
            if (reedsPlaced >= MaxReedClusters ||
                built.vertices.size() >= SoftVertexBudget || built.indices.size() >= SoftIndexBudget)
                break;
            const int n = wp.outer.size();
            if (n < 3) continue;
            for (int i = 0; i < n && reedsPlaced < MaxReedClusters; ++i) {
                const QVector2D &a = wp.outer.at(i);
                const QVector2D &b = wp.outer.at((i + 1) % n);
                const double dx = b.x() - a.x(), dy = b.y() - a.y();
                const double segLen = std::hypot(dx, dy);
                if (segLen < 2.0) continue;
                const int steps = qBound(1, static_cast<int>(segLen / 5.5), 16);
                for (int s = 0; s < steps && reedsPlaced < MaxReedClusters; ++s) {
                    if (rngUnit(reedRng) > 0.55) continue;
                    const double t = (static_cast<double>(s) + rngUnit(reedRng)) / steps;
                    const double px = a.x() + dx * t;
                    const double py = a.y() + dy * t;
                    if (minDistanceToRouteSq(px, py, routeLocalPts) > 220.0 * 220.0) continue;
                    if (minDistanceToRouteSq(px, py, routeLocalPts) < 5.5 * 5.5) continue;
                    bool blocked = false;
                    for (const StreetPolyline &st : std::as_const(streets)) {
                        const double clr = st.halfWidth + 2.5;
                        if (minDistanceToPolylineSq(px, py, st.points, st.isRoundabout) < clr * clr) {
                            blocked = true; break;
                        }
                    }
                    if (blocked) continue;
                    double gz = 0.0;
                    if (!sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, px, py, &gz))
                        continue;
                    appendReedCluster(&built, px, py, gz - 0.08, nextRng(reedRng));
                    ++reedsPlaced;
                }
            }
        }
    }

    // Pass 3d: lightweight golden-grain ear tufts along explicit farmland margins
    // within 55 m of the route (never on mown parks, lawns, or roads).
    if (!pendingFarmlands.isEmpty() &&
        built.vertices.size() < SoftVertexBudget &&
        built.indices.size() < SoftIndexBudget) {
        constexpr int MaxGrainTufts = 420;
        int grainPlaced = 0;
        quint64 grainRng = 0x9E3779B97F4A7C15ULL;
        for (const OsmFeature *field : std::as_const(pendingFarmlands)) {
            if (grainPlaced >= MaxGrainTufts ||
                built.vertices.size() >= SoftVertexBudget || built.indices.size() >= SoftIndexBudget)
                break;
            const int n = field->points.size();
            if (n < 3) continue;
            for (int i = 0; i < n && grainPlaced < MaxGrainTufts; ++i) {
                LocalPoint a, b;
                if (!toLocalPoint(field->points.at(i), terrain, originLatitude, originLongitude, &a, renderedTerrain, false) ||
                    !toLocalPoint(field->points.at((i + 1) % n), terrain, originLatitude, originLongitude, &b, renderedTerrain, false))
                    continue;
                const double dx = b.x - a.x, dy = b.y - a.y;
                const double segLen = std::hypot(dx, dy);
                if (segLen < 2.0) continue;
                const int steps = qBound(1, static_cast<int>(segLen / 4.0), 18);
                for (int s = 0; s < steps && grainPlaced < MaxGrainTufts; ++s) {
                    if (rngUnit(grainRng) > 0.65) continue;
                    const double t = (static_cast<double>(s) + rngUnit(grainRng)) / steps;
                    const double px = a.x + dx * t;
                    const double py = a.y + dy * t;
                    const double d2 = minDistanceToRouteSq(px, py, routeLocalPts);
                    if (d2 > 55.0 * 55.0 || d2 < 4.5 * 4.5) continue;
                    if (isPointInOrNearWater(px, py, waterPolys, waterRibbons, 2.0)) continue;
                    double gz = 0.0;
                    if (!sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, px, py, &gz))
                        continue;
                    appendGrainEarTuft(&built, px, py, gz + 0.03, nextRng(grainRng));
                    ++grainPlaced;
                }
            }
        }
    }

    // Pass 4: Copernicus DSM canopy heuristic — compare each cell against its
    // opposing cardinal neighbor pairs (local plane prominence) so uniform
    // hillsides never trigger false positives, while unmapped tree stands and
    // windbreaks rising 2.2+ m above the local terrain plane receive trees.
    if (terrain.width >= 6 && terrain.height >= 6 &&
        result.forestTrees < MaxTotalTrees &&
        built.vertices.size() < SoftVertexBudget &&
        built.indices.size() < SoftIndexBudget) {
        constexpr int MaxDsmInferredTrees = 500;
        constexpr double DsmCanopyMinMeters = 3.5;
        constexpr double DsmCanopyMaxMeters = 28.0;
        constexpr double DsmProminenceMinMeters = 2.2;
        const int step = qMax(2, qMin(terrain.width, terrain.height) / 72);
        quint64 dsmRng = 0x243F6A8885A308D3ULL;
        const double lonSpan = (terrain.eastLongitude >= terrain.westLongitude)
            ? (terrain.eastLongitude - terrain.westLongitude)
            : (terrain.eastLongitude - terrain.westLongitude + 360.0);
        const double latSpan = terrain.northLatitude - terrain.southLatitude;
        if (lonSpan > 1e-5 && latSpan > 1e-5) {
            for (int ry = 2; ry + 2 < terrain.height && result.dsmInferredTrees < MaxDsmInferredTrees; ry += step) {
                for (int rx = 2; rx + 2 < terrain.width && result.dsmInferredTrees < MaxDsmInferredTrees; rx += step) {
                    if (built.vertices.size() >= SoftVertexBudget || built.indices.size() >= SoftIndexBudget)
                        break;
                    if (!terrain.hasSample(rx, ry)) continue;
                    const float z = terrain.elevationsMeters.at(ry * terrain.width + rx);
                    float localMin = z;
                    for (int dy = -2; dy <= 2; ++dy) {
                        for (int dx = -2; dx <= 2; ++dx) {
                            if (terrain.hasSample(rx + dx, ry + dy))
                                localMin = qMin(localMin, terrain.elevationsMeters.at((ry + dy) * terrain.width + (rx + dx)));
                        }
                    }
                    const double spike = z - localMin;
                    if (spike < DsmCanopyMinMeters || spike > DsmCanopyMaxMeters) continue;
                    if (!terrain.hasSample(rx - 2, ry) || !terrain.hasSample(rx + 2, ry) ||
                        !terrain.hasSample(rx, ry - 2) || !terrain.hasSample(rx, ry + 2))
                        continue;
                    const float zW = terrain.elevationsMeters.at(ry * terrain.width + (rx - 2));
                    const float zE = terrain.elevationsMeters.at(ry * terrain.width + (rx + 2));
                    const float zN = terrain.elevationsMeters.at((ry - 2) * terrain.width + rx);
                    const float zS = terrain.elevationsMeters.at((ry + 2) * terrain.width + rx);
                    const double planeZ = 0.25 * (static_cast<double>(zW) + zE + zN + zS);
                    const double prominence = static_cast<double>(z) - planeZ;
                    int lowerCount = 0;
                    if (z - zW >= 1.5F) ++lowerCount;
                    if (z - zE >= 1.5F) ++lowerCount;
                    if (z - zN >= 1.5F) ++lowerCount;
                    if (z - zS >= 1.5F) ++lowerCount;
                    if (prominence < DsmProminenceMinMeters || lowerCount < 2) continue;
                    const double fx = terrain.boundsDescribePixelArea
                        ? (rx + 0.5) / terrain.width : static_cast<double>(rx) / (terrain.width - 1);
                    const double fy = terrain.boundsDescribePixelArea
                        ? (ry + 0.5) / terrain.height : static_cast<double>(ry) / (terrain.height - 1);
                    const double lon = terrain.westLongitude + fx * lonSpan;
                    const double lat = terrain.northLatitude - fy * latSpan;
                    const double px = EarthRadiusMeters * originCosine * longitudeDelta(lon, originLongitude) * DegreesToRadians;
                    const double py = EarthRadiusMeters * (lat - originLatitude) * DegreesToRadians;
                    if (minDistanceToRouteSq(px, py, routeLocalPts) < 11.0 * 11.0) continue;
                    if (isPointInOrNearWater(px, py, waterPolys, waterRibbons, 5.0)) continue;
                    bool blocked = false;
                    for (const StreetPolyline &st : std::as_const(streets)) {
                        const double clr = st.halfWidth + 5.5;
                        if (minDistanceToPolylineSq(px, py, st.points, st.isRoundabout) < clr * clr) {
                            blocked = true; break;
                        }
                    }
                    if (blocked) continue;
                    for (const BuildingFootprint &bf : std::as_const(acceptedBuildings)) {
                        if (px < bf.minX - 6.0 || px > bf.maxX + 6.0 ||
                            py < bf.minY - 6.0 || py > bf.maxY + 6.0) continue;
                        if (pointInLocal2DRing(px, py, bf.outer) ||
                            minDistanceToPolylineSq(px, py, bf.outer, true) < 6.0 * 6.0) {
                            blocked = true; break;
                        }
                    }
                    if (blocked) continue;
                    double gz = 0.0;
                    if (!sampleLocalSurfaceZ(terrain, originLatitude, originLongitude, renderedTerrain, px, py, &gz))
                        continue;
                    const quint64 seed = nextRng(dsmRng);
                    if (rngUnit(dsmRng) < 0.6)
                        appendConiferTree(&built, px, py, gz, 10.0 + qMin(spike * 0.6, 10.0), 2.8, seed);
                    else
                        appendBroadleafTree(&built, px, py, gz, 8.5 + qMin(spike * 0.5, 8.0), 3.1, seed);
                    ++result.dsmInferredTrees;
                    ++result.forestTrees;
                }
            }
        }
    }

    if (!built.vertices.isEmpty() && !built.isValid()) {
        if (error) *error = QStringLiteral("OSM scenery mesh failed geometry validation.");
        return false;
    }
    if (built.vertices.isEmpty()) {
        built.minimum = QVector3D();
        built.maximum = QVector3D();
    }
    *scene = std::move(built);
    if (diagnostics) *diagnostics = result;
    if (error) error->clear();
    return true;
}

} // namespace Terrain3D
