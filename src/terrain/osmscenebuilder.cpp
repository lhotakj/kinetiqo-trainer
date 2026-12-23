#include "osmscenebuilder.h"

#include "../route.h"

#include <QtMath>
#include <algorithm>
#include <cmath>
#include <limits>

namespace Terrain3D {
namespace {
constexpr double EarthRadiusMeters = 6371008.8;
constexpr double DegreesToRadians = 0.01745329251994329577;
constexpr qsizetype MaximumOsmSceneVertices = 2LL * 1024LL * 1024LL;
constexpr qsizetype MaximumOsmSceneIndices = 6LL * 1024LL * 1024LL;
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

bool toLocalPoint(const OsmCoordinate &coordinate, const ElevationRaster &terrain,
                  double originLatitude, double originLongitude,
                  LocalPoint *point)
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
    point->z = ground;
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
            for (int candidate : remaining) {
                if (candidate == previous || candidate == current || candidate == next)
                    continue;
                if (pointInTriangle(points.at(candidate), points.at(previous),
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

bool appendPolygon(const OsmFeature &feature, const ElevationRaster &terrain,
                   double originLatitude, double originLongitude,
                   TerrainMesh *mesh, MeshMaterial material,
                   double surfaceOffset, double extrusionHeight)
{
    if (!feature.closed || feature.points.size() < 3 ||
        feature.points.size() > MaximumPolygonPoints) return false;
    QVector<LocalPoint> points;
    points.reserve(feature.points.size());
    for (const OsmCoordinate &coordinate : feature.points) {
        LocalPoint point;
        if (!toLocalPoint(coordinate, terrain, originLatitude, originLongitude, &point))
            return false;
        points.append(point);
    }
    const QVector<QVector<int>> triangles = triangulate(points);
    if (triangles.isEmpty()) return false;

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
        for (int i = 0; i < points.size(); ++i) {
            const int next = (i + 1) % points.size();
            appendTriangle(mesh, baseIndices.at(i), baseIndices.at(next),
                           topIndices.at(next), material);
            appendTriangle(mesh, baseIndices.at(i), topIndices.at(next),
                           topIndices.at(i), material);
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
                  double defaultWidth, double verticalOffset)
{
    if (feature.points.size() < 2 || feature.points.size() > 10000) return false;
    const double halfWidth = lineWidth(feature, defaultWidth) * 0.5;
    bool added = false;
    for (int i = 0; i + 1 < feature.points.size(); ++i) {
        LocalPoint a, b;
        if (!toLocalPoint(feature.points.at(i), terrain, originLatitude,
                          originLongitude, &a) ||
            !toLocalPoint(feature.points.at(i + 1), terrain, originLatitude,
                          originLongitude, &b)) continue;
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const double length = std::hypot(dx, dy);
        if (length < 0.1) continue;
        const double px = -dy / length * halfWidth;
        const double py = dx / length * halfWidth;
        const quint32 aLeft = appendVertex(mesh, QVector3D(
            static_cast<float>(a.x + px), static_cast<float>(a.y + py),
            static_cast<float>(a.z + verticalOffset)));
        const quint32 aRight = appendVertex(mesh, QVector3D(
            static_cast<float>(a.x - px), static_cast<float>(a.y - py),
            static_cast<float>(a.z + verticalOffset)));
        const quint32 bLeft = appendVertex(mesh, QVector3D(
            static_cast<float>(b.x + px), static_cast<float>(b.y + py),
            static_cast<float>(b.z + verticalOffset)));
        const quint32 bRight = appendVertex(mesh, QVector3D(
            static_cast<float>(b.x - px), static_cast<float>(b.y - py),
            static_cast<float>(b.z + verticalOffset)));
        appendTriangle(mesh, aLeft, aRight, bLeft, material);
        appendTriangle(mesh, aRight, bRight, bLeft, material);
        added = true;
    }
    return added;
}

bool appendLandmark(const OsmFeature &feature, const ElevationRaster &terrain,
                    double originLatitude, double originLongitude,
                    TerrainMesh *mesh)
{
    if (feature.points.isEmpty()) return false;
    LocalPoint point;
    if (!toLocalPoint(feature.points.constFirst(), terrain, originLatitude,
                      originLongitude, &point)) return false;
    constexpr double RadiusMeters = 3.5;
    constexpr double HeightMeters = 14.0;
    const quint32 a = appendVertex(mesh, QVector3D(
        static_cast<float>(point.x - RadiusMeters),
        static_cast<float>(point.y - RadiusMeters), static_cast<float>(point.z)));
    const quint32 b = appendVertex(mesh, QVector3D(
        static_cast<float>(point.x + RadiusMeters),
        static_cast<float>(point.y - RadiusMeters), static_cast<float>(point.z)));
    const quint32 c = appendVertex(mesh, QVector3D(
        static_cast<float>(point.x + RadiusMeters),
        static_cast<float>(point.y + RadiusMeters), static_cast<float>(point.z)));
    const quint32 d = appendVertex(mesh, QVector3D(
        static_cast<float>(point.x - RadiusMeters),
        static_cast<float>(point.y + RadiusMeters), static_cast<float>(point.z)));
    const quint32 apex = appendVertex(mesh, QVector3D(
        static_cast<float>(point.x), static_cast<float>(point.y),
        static_cast<float>(point.z + HeightMeters)));
    appendTriangle(mesh, a, b, apex, MeshMaterial::Landmark);
    appendTriangle(mesh, b, c, apex, MeshMaterial::Landmark);
    appendTriangle(mesh, c, d, apex, MeshMaterial::Landmark);
    appendTriangle(mesh, d, a, apex, MeshMaterial::Landmark);
    return true;
}

} // namespace

bool OsmSceneBuilder::build(const OsmFeatureSet &features,
                            const ElevationRaster &terrain,
                            const GpxRoute &route,
                            TerrainMesh *scene,
                            OsmSceneBuildDiagnostics *diagnostics,
                            QString *error)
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

    for (const OsmFeature &feature : features.features) {
        bool added = false;
        switch (feature.type) {
        case OsmFeatureType::Building:
            added = appendPolygon(feature, terrain, originLatitude, originLongitude,
                                  &built, MeshMaterial::Building, 0.0,
                                  qBound(3.0, feature.heightMeters, 500.0));
            if (added) {
                ++result.buildings;
                if (feature.estimatedHeight) ++result.estimatedBuildingHeights;
            }
            break;
        case OsmFeatureType::Water:
            if (feature.closed) {
                added = appendPolygon(feature, terrain, originLatitude, originLongitude,
                                      &built, MeshMaterial::Water, 0.25, 0.0);
            } else {
                const double width = feature.tags.value(QStringLiteral("waterway")) ==
                    QLatin1String("stream") ? 3.0 : 12.0;
                added = appendRibbon(feature, terrain, originLatitude, originLongitude,
                                     &built, MeshMaterial::Water, width, 0.25);
            }
            if (added) ++result.waterFeatures;
            break;
        case OsmFeatureType::Vegetation:
            added = appendPolygon(feature, terrain, originLatitude, originLongitude,
                                  &built, MeshMaterial::Vegetation, 0.12, 0.0);
            if (added) ++result.vegetationAreas;
            break;
        case OsmFeatureType::Landmark:
            if (feature.closed && feature.points.size() >= 3) {
                added = appendPolygon(feature, terrain, originLatitude, originLongitude,
                                      &built, MeshMaterial::Landmark, 0.0,
                                      feature.heightMeters > 0.0
                                          ? feature.heightMeters : 10.0);
            } else {
                added = appendLandmark(feature, terrain, originLatitude,
                                       originLongitude, &built);
            }
            if (added) ++result.landmarks;
            break;
        case OsmFeatureType::BridgeOrTunnel:
            if (feature.tags.value(QStringLiteral("bridge")) != QLatin1String("no") &&
                feature.tags.contains(QStringLiteral("bridge"))) {
                added = appendRibbon(feature, terrain, originLatitude, originLongitude,
                                     &built, MeshMaterial::Road, 5.0, 2.5);
                if (added) ++result.bridges;
            }
            break;
        case OsmFeatureType::RoadMetadata:
            break;
        }
        if (!added && feature.type != OsmFeatureType::RoadMetadata &&
            !(feature.type == OsmFeatureType::BridgeOrTunnel &&
              feature.tags.contains(QStringLiteral("tunnel"))))
            ++result.skippedFeatures;
        if (built.vertices.size() > MaximumOsmSceneVertices ||
            built.indices.size() > MaximumOsmSceneIndices) {
            if (error) *error = QStringLiteral("OSM scenery exceeds the safe scene geometry budget.");
            return false;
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
