#include "terrainmesh.h"
#include "../route.h"

#include <QtGlobal>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Terrain3D {

bool TerrainMesh::isValid() const
{
    if (vertices.size() < 3 || indices.size() < 3 || indices.size() % 3 != 0 ||
        (!triangleMaterials.isEmpty() && triangleMaterials.size() != indices.size() / 3)) return false;
    for (const QVector3D &vertex : vertices) {
        if (!std::isfinite(vertex.x()) || !std::isfinite(vertex.y()) ||
            !std::isfinite(vertex.z())) return false;
    }
    for (quint32 index : indices) {
        if (index >= static_cast<quint32>(vertices.size())) return false;
    }
    for (quint8 material : triangleMaterials) {
        if (material > static_cast<quint8>(MeshMaterial::Landmark)) return false;
    }
    return std::isfinite(minimum.x()) && std::isfinite(minimum.y()) &&
           std::isfinite(minimum.z()) && std::isfinite(maximum.x()) &&
           std::isfinite(maximum.y()) && std::isfinite(maximum.z()) &&
           minimum.x() <= maximum.x() && minimum.y() <= maximum.y() &&
           minimum.z() <= maximum.z();
}

bool TerrainMeshBuilder::build(const ElevationRaster &raster, double verticalScale,
                               int sampleStride, TerrainMesh *mesh, QString *error)
{
    if (!mesh) {
        if (error) *error = QStringLiteral("Output terrain mesh is null.");
        return false;
    }
    if (!raster.isValid() || !std::isfinite(raster.pixelSpacingMeters) ||
        raster.pixelSpacingMeters <= 0.0) {
        if (error) *error = QStringLiteral("Elevation raster or horizontal sample spacing is invalid.");
        return false;
    }
    if (!std::isfinite(verticalScale) || verticalScale <= 0.0 ||
        sampleStride < 1 || sampleStride > qMax(raster.width, raster.height)) {
        if (error) *error = QStringLiteral("Terrain mesh scale or sample stride is invalid.");
        return false;
    }

    const double spacingX = raster.pixelSpacingXmeters > 0.0
        ? raster.pixelSpacingXmeters : raster.pixelSpacingMeters;
    const double spacingY = raster.pixelSpacingYmeters > 0.0
        ? raster.pixelSpacingYmeters : raster.pixelSpacingMeters;
    QVector<int> xSamples;
    QVector<int> ySamples;
    for (int x = 0; x < raster.width; x += sampleStride) xSamples.append(x);
    for (int y = 0; y < raster.height; y += sampleStride) ySamples.append(y);
    if (xSamples.isEmpty() || xSamples.constLast() != raster.width - 1) xSamples.append(raster.width - 1);
    if (ySamples.isEmpty() || ySamples.constLast() != raster.height - 1) ySamples.append(raster.height - 1);

    TerrainMesh built;
    const int gridWidth = static_cast<int>(xSamples.size());
    const int gridHeight = static_cast<int>(ySamples.size());
    constexpr qint64 MaximumMeshGridSamples = 4LL * 1024LL * 1024LL;
    if (static_cast<qint64>(gridWidth) * gridHeight > MaximumMeshGridSamples) {
        if (error) *error = QStringLiteral("Terrain mesh exceeds the safe vertex budget; increase sample stride.");
        return false;
    }
    QVector<int> vertexMap(gridWidth * gridHeight, -1);

    built.minimum = QVector3D(std::numeric_limits<float>::max(),
                              std::numeric_limits<float>::max(),
                              std::numeric_limits<float>::max());
    built.maximum = QVector3D(std::numeric_limits<float>::lowest(),
                              std::numeric_limits<float>::lowest(),
                              std::numeric_limits<float>::lowest());

    for (int gy = 0; gy < gridHeight; ++gy) {
        for (int gx = 0; gx < gridWidth; ++gx) {
            const int sx = xSamples.at(gx);
            const int sy = ySamples.at(gy);
            if (!raster.hasSample(sx, sy)) continue;
            const float elevation = raster.elevationsMeters.at(sy * raster.width + sx);
            const QVector3D vertex(static_cast<float>(sx * spacingX),
                                   static_cast<float>(sy * spacingY),
                                   static_cast<float>(elevation * verticalScale));
            vertexMap[gy * gridWidth + gx] = static_cast<int>(built.vertices.size());
            built.vertices.append(vertex);
            built.minimum.setX(qMin(built.minimum.x(), vertex.x()));
            built.minimum.setY(qMin(built.minimum.y(), vertex.y()));
            built.minimum.setZ(qMin(built.minimum.z(), vertex.z()));
            built.maximum.setX(qMax(built.maximum.x(), vertex.x()));
            built.maximum.setY(qMax(built.maximum.y(), vertex.y()));
            built.maximum.setZ(qMax(built.maximum.z(), vertex.z()));
        }
    }

    for (int gy = 0; gy + 1 < gridHeight; ++gy) {
        for (int gx = 0; gx + 1 < gridWidth; ++gx) {
            const int a = vertexMap[gy * gridWidth + gx];
            const int b = vertexMap[gy * gridWidth + gx + 1];
            const int c = vertexMap[(gy + 1) * gridWidth + gx];
            const int d = vertexMap[(gy + 1) * gridWidth + gx + 1];
            const int validCount = (a >= 0) + (b >= 0) + (c >= 0) + (d >= 0);
            if (validCount < 3) continue;

            // Keep a valid triangular part of a cell when exactly one sample
            // is NoData. Dropping the entire quad creates conspicuous holes
            // around isolated invalid samples and at provider tile seams.
            if (validCount == 3) {
                if (a < 0) built.indices << static_cast<quint32>(b)
                                         << static_cast<quint32>(c)
                                         << static_cast<quint32>(d);
                else if (b < 0) built.indices << static_cast<quint32>(a)
                                              << static_cast<quint32>(c)
                                              << static_cast<quint32>(d);
                else if (c < 0) built.indices << static_cast<quint32>(a)
                                              << static_cast<quint32>(d)
                                              << static_cast<quint32>(b);
                else built.indices << static_cast<quint32>(a)
                                   << static_cast<quint32>(c)
                                   << static_cast<quint32>(b);
                built.triangleMaterials << static_cast<quint8>(MeshMaterial::Terrain);
                continue;
            }

            // With four valid samples choose the shorter 3D diagonal to
            // reduce stretched triangles on steep or irregular terrain.
            const float diagonalBC = (built.vertices.at(b) - built.vertices.at(c)).lengthSquared();
            const float diagonalAD = (built.vertices.at(a) - built.vertices.at(d)).lengthSquared();
            if (diagonalBC <= diagonalAD) {
                built.indices << static_cast<quint32>(a) << static_cast<quint32>(c)
                              << static_cast<quint32>(b)
                              << static_cast<quint32>(b) << static_cast<quint32>(c)
                              << static_cast<quint32>(d);
            } else {
                built.indices << static_cast<quint32>(a) << static_cast<quint32>(c)
                              << static_cast<quint32>(d)
                              << static_cast<quint32>(a) << static_cast<quint32>(d)
                              << static_cast<quint32>(b);
            }
            built.triangleMaterials << static_cast<quint8>(MeshMaterial::Terrain)
                                    << static_cast<quint8>(MeshMaterial::Terrain);
        }
    }

    if (!built.isValid()) {
        if (error) *error = QStringLiteral("Elevation raster does not contain enough complete cells to build a terrain mesh.");
        return false;
    }

    *mesh = std::move(built);
    if (error) error->clear();
    return true;
}


bool TerrainMeshBuilder::buildInRouteFrame(const ElevationRaster &raster,
                                            const GpxRoute &route,
                                            double verticalScale, int sampleStride,
                                            TerrainMesh *mesh, QString *error)
{
    if (!route.isValid() ||
        !std::isfinite(route.points.constFirst().latitude) ||
        !std::isfinite(route.points.constFirst().longitude) ||
        qAbs(route.points.constFirst().latitude) > 90.0 ||
        qAbs(route.points.constFirst().longitude) > 180.0 ||
        !std::isfinite(raster.westLongitude) ||
        !std::isfinite(raster.eastLongitude) ||
        !std::isfinite(raster.northLatitude) ||
        !std::isfinite(raster.southLatitude) ||
        raster.northLatitude <= raster.southLatitude) {
        if (error) *error = QStringLiteral("Route or geographic elevation bounds are invalid.");
        return false;
    }

    TerrainMesh built;
    if (!build(raster, verticalScale, sampleStride, &built, error)) return false;

    constexpr double EarthRadiusMeters = 6371008.8;
    constexpr double DegreesToRadians = 0.01745329251994329577;
    const double originLatitude = route.points.constFirst().latitude;
    const double originLongitude = route.points.constFirst().longitude;
    const double originCosine = std::cos(originLatitude * DegreesToRadians);
    double longitudeSpan = raster.eastLongitude - raster.westLongitude;
    if (longitudeSpan < 0.0) longitudeSpan += 360.0;
    if (longitudeSpan <= 0.0 || longitudeSpan > 360.0) {
        if (error) *error = QStringLiteral("Elevation raster longitude bounds are invalid.");
        return false;
    }

    built.minimum = QVector3D(std::numeric_limits<float>::max(),
                              std::numeric_limits<float>::max(),
                              std::numeric_limits<float>::max());
    built.maximum = QVector3D(std::numeric_limits<float>::lowest(),
                              std::numeric_limits<float>::lowest(),
                              std::numeric_limits<float>::lowest());
    const double spacingX = raster.pixelSpacingXmeters > 0.0
        ? raster.pixelSpacingXmeters : raster.pixelSpacingMeters;
    const double spacingY = raster.pixelSpacingYmeters > 0.0
        ? raster.pixelSpacingYmeters : raster.pixelSpacingMeters;
    for (QVector3D &vertex : built.vertices) {
        const int sampleX = qBound(0, qRound(vertex.x() / spacingX),
                                   raster.width - 1);
        const int sampleY = qBound(0, qRound(vertex.y() / spacingY),
                                   raster.height - 1);
        double longitude = raster.westLongitude +
            static_cast<double>(sampleX) / (raster.width - 1) * longitudeSpan;
        while (longitude > 180.0) longitude -= 360.0;
        while (longitude < -180.0) longitude += 360.0;
        double deltaLongitude = longitude - originLongitude;
        while (deltaLongitude > 180.0) deltaLongitude -= 360.0;
        while (deltaLongitude < -180.0) deltaLongitude += 360.0;
        double latitude = 0.0;
        const double verticalFraction = static_cast<double>(sampleY) /
                                        (raster.height - 1);
        if (raster.projection == ElevationRasterProjection::WebMercator) {
            const double northMercator = std::asinh(std::tan(raster.northLatitude *
                                                              DegreesToRadians));
            const double southMercator = std::asinh(std::tan(raster.southLatitude *
                                                              DegreesToRadians));
            const double mercatorY = northMercator +
                                     verticalFraction * (southMercator - northMercator);
            latitude = qRadiansToDegrees(std::atan(std::sinh(mercatorY)));
        } else {
            latitude = raster.northLatitude - verticalFraction *
                       (raster.northLatitude - raster.southLatitude);
        }
        // Raster bounds and sample positions are distinct for PixelIsArea
        // GeoTIFFs. The row/column coordinates above are sample indices;
        // convert those indices to their geographic pixel-centre locations
        // before transforming to the route-local ENU frame.
        if (raster.boundsDescribePixelArea) {
            const double sampleXLongitude =
                raster.westLongitude +
                (static_cast<double>(sampleX) + 0.5) /
                    raster.width * longitudeSpan;
            double normalizedLongitude = sampleXLongitude;
            while (normalizedLongitude > 180.0) normalizedLongitude -= 360.0;
            while (normalizedLongitude < -180.0) normalizedLongitude += 360.0;
            deltaLongitude = normalizedLongitude - originLongitude;
            while (deltaLongitude > 180.0) deltaLongitude -= 360.0;
            while (deltaLongitude < -180.0) deltaLongitude += 360.0;
            const double sampleYFraction =
                (static_cast<double>(sampleY) + 0.5) / raster.height;
            if (raster.projection == ElevationRasterProjection::WebMercator) {
                const double northMercator = std::asinh(std::tan(
                    raster.northLatitude * DegreesToRadians));
                const double southMercator = std::asinh(std::tan(
                    raster.southLatitude * DegreesToRadians));
                latitude = qRadiansToDegrees(std::atan(std::sinh(
                    northMercator + sampleYFraction *
                    (southMercator - northMercator))));
            } else {
                latitude = raster.northLatitude -
                    sampleYFraction *
                    (raster.northLatitude - raster.southLatitude);
            }
        }
        const float east = static_cast<float>(
            EarthRadiusMeters * originCosine * deltaLongitude * DegreesToRadians);
        const float north = static_cast<float>(
            EarthRadiusMeters * (latitude - originLatitude) * DegreesToRadians);
        vertex.setX(east);
        vertex.setY(north);
        built.minimum.setX(qMin(built.minimum.x(), east));
        built.minimum.setY(qMin(built.minimum.y(), north));
        built.minimum.setZ(qMin(built.minimum.z(), vertex.z()));
        built.maximum.setX(qMax(built.maximum.x(), east));
        built.maximum.setY(qMax(built.maximum.y(), north));
        built.maximum.setZ(qMax(built.maximum.z(), vertex.z()));
    }

    if (!built.isValid()) {
        if (error) *error = QStringLiteral("Route-local terrain mesh failed validation.");
        return false;
    }
    *mesh = std::move(built);
    if (error) error->clear();
    return true;
}


} // namespace Terrain3D
