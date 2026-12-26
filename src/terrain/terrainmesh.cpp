#include "terrainmesh.h"
#include "../route.h"

#include <QtGlobal>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Terrain3D {
namespace {

bool barycentricZOnTriangle(double px, double py,
                            const QVector3D &a, const QVector3D &b,
                            const QVector3D &c, float *zOut)
{
    const double v0x = static_cast<double>(b.x()) - a.x();
    const double v0y = static_cast<double>(b.y()) - a.y();
    const double v1x = static_cast<double>(c.x()) - a.x();
    const double v1y = static_cast<double>(c.y()) - a.y();
    const double denom = v0x * v1y - v1x * v0y;
    if (std::abs(denom) < 1e-10) return false;
    const double dx = px - a.x();
    const double dy = py - a.y();
    const double u = (dx * v1y - v1x * dy) / denom;
    const double v = (v0x * dy - dx * v0y) / denom;
    const double w = 1.0 - u - v;
    constexpr double Eps = 1e-5;
    if (u < -Eps || v < -Eps || w < -Eps) return false;
    const double cu = qBound(0.0, u, 1.0);
    const double cv = qBound(0.0, v, 1.0);
    const double cw = qMax(0.0, 1.0 - cu - cv);
    const double sum = cu + cv + cw;
    if (sum <= 1e-12) return false;
    const double z = (cw * a.z() + cu * b.z() + cv * c.z()) / sum;
    if (!std::isfinite(z)) return false;
    *zOut = static_cast<float>(z);
    return true;
}

template <typename CoordFn>
int findAxisInterval(double value, int count, bool descending,
                     const CoordFn &coordAt)
{
    if (count < 2) return 0;
    int lo = 0;
    int hi = count - 2;
    while (lo < hi) {
        const int mid = lo + (hi - lo + 1) / 2;
        const double c = coordAt(mid);
        if (descending ? (value <= c) : (value >= c))
            lo = mid;
        else
            hi = mid - 1;
    }
    return qBound(0, lo, count - 2);
}

bool sampleCellTriangleZ(const TerrainSourceGridMetadata &grid,
                         int gx, int gy, double x, double y, float *zOut)
{
    const int w = grid.width;
    const qsizetype iA = static_cast<qsizetype>(gy) * w + gx;
    const qsizetype iB = iA + 1;
    const qsizetype iC = iA + w;
    const qsizetype iD = iC + 1;
    const bool vA = grid.validMask.at(iA) != 0;
    const bool vB = grid.validMask.at(iB) != 0;
    const bool vC = grid.validMask.at(iC) != 0;
    const bool vD = grid.validMask.at(iD) != 0;
    const int validCount = (vA ? 1 : 0) + (vB ? 1 : 0) + (vC ? 1 : 0) + (vD ? 1 : 0);
    if (validCount < 3) return false;

    const QVector3D &pA = grid.gridPositions.at(iA);
    const QVector3D &pB = grid.gridPositions.at(iB);
    const QVector3D &pC = grid.gridPositions.at(iC);
    const QVector3D &pD = grid.gridPositions.at(iD);

    if (validCount == 3) {
        if (!vA) return barycentricZOnTriangle(x, y, pB, pC, pD, zOut);
        if (!vB) return barycentricZOnTriangle(x, y, pA, pC, pD, zOut);
        if (!vC) return barycentricZOnTriangle(x, y, pA, pD, pB, zOut);
        return barycentricZOnTriangle(x, y, pA, pC, pB, zOut);
    }

    // Match TerrainMeshBuilder::build exact shorter 3D diagonal split!
    const float diagBC = (pB - pC).lengthSquared();
    const float diagAD = (pA - pD).lengthSquared();
    if (diagBC <= diagAD) {
        return barycentricZOnTriangle(x, y, pA, pC, pB, zOut) ||
               barycentricZOnTriangle(x, y, pB, pC, pD, zOut);
    }
    return barycentricZOnTriangle(x, y, pA, pC, pD, zOut) ||
           barycentricZOnTriangle(x, y, pA, pD, pB, zOut);
}

} // namespace

bool TerrainMesh::sampleTerrainSurfaceZ(const TerrainMesh *renderedTerrain,
                                        double x, double y, float *zOut)
{
    if (!renderedTerrain || !zOut || !renderedTerrain->sourceGrid.isValid() ||
        !std::isfinite(x) || !std::isfinite(y))
        return false;
    const TerrainSourceGridMetadata &grid = renderedTerrain->sourceGrid;
    const int w = grid.width;
    const int h = grid.height;
    if (w < 2 || h < 2) return false;

    // Pick a valid representative column & row for axis ordering (handles
    // corner NoData gracefully).
    auto colX = [&](int gx) -> double {
        for (int r = 0; r < h; ++r) {
            const qsizetype idx = static_cast<qsizetype>(r) * w + gx;
            if (grid.validMask.at(idx) != 0) return grid.gridPositions.at(idx).x();
        }
        return grid.gridPositions.at(gx).x();
    };
    auto rowY = [&](int gy) -> double {
        for (int c = 0; c < w; ++c) {
            const qsizetype idx = static_cast<qsizetype>(gy) * w + c;
            if (grid.validMask.at(idx) != 0) return grid.gridPositions.at(idx).y();
        }
        return grid.gridPositions.at(static_cast<qsizetype>(gy) * w).y();
    };

    const double xStart = colX(0);
    const double xEnd = colX(w - 1);
    const double yStart = rowY(0);
    const double yEnd = rowY(h - 1);
    const bool eastDown = xStart > xEnd;
    const bool northDown = yStart > yEnd;
    const double minX = eastDown ? xEnd : xStart;
    const double maxX = eastDown ? xStart : xEnd;
    const double minY = northDown ? yEnd : yStart;
    const double maxY = northDown ? yStart : yEnd;
    if (maxX - minX <= 1e-4 || maxY - minY <= 1e-4) return false;
    if (x < minX - 1.0 || x > maxX + 1.0 || y < minY - 1.0 || y > maxY + 1.0)
        return false;

    const double cx = qBound(minX, x, maxX);
    const double cy = qBound(minY, y, maxY);
    const int gx0 = findAxisInterval(cx, w, eastDown, colX);
    const int gy0 = findAxisInterval(cy, h, northDown, rowY);

    if (sampleCellTriangleZ(grid, gx0, gy0, cx, cy, zOut)) return true;
    // Check immediate neighboring cells in case of slight curvature or cell-edge rounding.
    for (int dy = -1; dy <= 1; ++dy) {
        const int gy = gy0 + dy;
        if (gy < 0 || gy >= h - 1) continue;
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const int gx = gx0 + dx;
            if (gx < 0 || gx >= w - 1) continue;
            if (sampleCellTriangleZ(grid, gx, gy, cx, cy, zOut)) return true;
        }
    }
    return false;
}

bool TerrainSourceGridMetadata::isValid() const
{
    if (!valid || width < 2 || height < 2 ||
        sourceRasterWidth < width || sourceRasterHeight < height ||
        sampleStride < 1 || !std::isfinite(verticalScale) || verticalScale <= 0.0 ||
        !std::isfinite(pixelSpacingXmeters) || pixelSpacingXmeters < 0.0 ||
        !std::isfinite(pixelSpacingYmeters) || pixelSpacingYmeters < 0.0 ||
        !std::isfinite(westLongitude) || !std::isfinite(eastLongitude) ||
        !std::isfinite(southLatitude) || !std::isfinite(northLatitude) ||
        !std::isfinite(originLatitude) || !std::isfinite(originLongitude)) {
        return false;
    }
    const qsizetype expectedCount = static_cast<qsizetype>(width) * height;
    constexpr qsizetype MaximumGridSamples = 4LL * 1024LL * 1024LL;
    if (expectedCount > MaximumGridSamples ||
        sampleColumns.size() != width || sampleRows.size() != height ||
        validMask.size() != expectedCount ||
        elevationsMeters.size() != expectedCount ||
        gridPositions.size() != expectedCount) {
        return false;
    }
    for (int i = 0; i < width; ++i) {
        if (sampleColumns.at(i) < 0 || sampleColumns.at(i) >= sourceRasterWidth ||
            (i > 0 && sampleColumns.at(i) <= sampleColumns.at(i - 1))) return false;
    }
    for (int i = 0; i < height; ++i) {
        if (sampleRows.at(i) < 0 || sampleRows.at(i) >= sourceRasterHeight ||
            (i > 0 && sampleRows.at(i) <= sampleRows.at(i - 1))) return false;
    }
    for (qsizetype i = 0; i < expectedCount; ++i) {
        if (validMask.at(i) > 1) return false;
        if (validMask.at(i) != 0) {
            if (!std::isfinite(elevationsMeters.at(i))) return false;
            const QVector3D &p = gridPositions.at(i);
            if (!std::isfinite(p.x()) || !std::isfinite(p.y()) || !std::isfinite(p.z()))
                return false;
        }
    }
    return true;
}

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
        if (material > static_cast<quint8>(MeshMaterial::BuildingRoofSlate)) return false;
    }
    if (sourceGrid.valid && !sourceGrid.isValid()) return false;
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
    TerrainSourceGridMetadata grid;
    grid.valid = true;
    grid.width = gridWidth;
    grid.height = gridHeight;
    grid.sourceRasterWidth = raster.width;
    grid.sourceRasterHeight = raster.height;
    grid.sampleStride = sampleStride;
    grid.verticalScale = verticalScale;
    grid.boundsDescribePixelArea = raster.boundsDescribePixelArea;
    grid.hasRouteFrame = false;
    grid.projection = raster.projection;
    grid.westLongitude = raster.westLongitude;
    grid.eastLongitude = raster.eastLongitude;
    grid.southLatitude = raster.southLatitude;
    grid.northLatitude = raster.northLatitude;
    grid.pixelSpacingXmeters = spacingX;
    grid.pixelSpacingYmeters = spacingY;
    grid.sampleColumns = xSamples;
    grid.sampleRows = ySamples;
    grid.validMask.fill(0, static_cast<qsizetype>(gridWidth) * gridHeight);
    grid.elevationsMeters.fill(0.0F, static_cast<qsizetype>(gridWidth) * gridHeight);
    grid.gridPositions.fill(QVector3D(), static_cast<qsizetype>(gridWidth) * gridHeight);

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
            const qsizetype cellIndex = static_cast<qsizetype>(gy) * gridWidth + gx;
            vertexMap[cellIndex] = static_cast<int>(built.vertices.size());
            grid.validMask[cellIndex] = 1;
            grid.elevationsMeters[cellIndex] = elevation;
            grid.gridPositions[cellIndex] = vertex;
            built.vertices.append(vertex);
            built.minimum.setX(qMin(built.minimum.x(), vertex.x()));
            built.minimum.setY(qMin(built.minimum.y(), vertex.y()));
            built.minimum.setZ(qMin(built.minimum.z(), vertex.z()));
            built.maximum.setX(qMax(built.maximum.x(), vertex.x()));
            built.maximum.setY(qMax(built.maximum.y(), vertex.y()));
            built.maximum.setZ(qMax(built.maximum.z(), vertex.z()));
        }
    }
    built.sourceGrid = std::move(grid);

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
    auto projectSampleToEnu = [&](int sampleX, int sampleY, float *eastOut, float *northOut) {
        // Raster bounds and sample positions are distinct for PixelIsArea
        // GeoTIFFs. Convert sample indices to geographic pixel-centre
        // locations before transforming to the route-local ENU frame.
        const double horizontalFraction = raster.boundsDescribePixelArea
            ? (static_cast<double>(sampleX) + 0.5) / raster.width
            : static_cast<double>(sampleX) / (raster.width - 1);
        double longitude = raster.westLongitude + horizontalFraction * longitudeSpan;
        while (longitude > 180.0) longitude -= 360.0;
        while (longitude < -180.0) longitude += 360.0;
        double deltaLongitude = longitude - originLongitude;
        while (deltaLongitude > 180.0) deltaLongitude -= 360.0;
        while (deltaLongitude < -180.0) deltaLongitude += 360.0;
        const double verticalFraction = raster.boundsDescribePixelArea
            ? (static_cast<double>(sampleY) + 0.5) / raster.height
            : static_cast<double>(sampleY) / (raster.height - 1);
        double latitude = 0.0;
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
        *eastOut = static_cast<float>(
            EarthRadiusMeters * originCosine * deltaLongitude * DegreesToRadians);
        *northOut = static_cast<float>(
            EarthRadiusMeters * (latitude - originLatitude) * DegreesToRadians);
    };

    for (QVector3D &vertex : built.vertices) {
        const int sampleX = qBound(0, qRound(vertex.x() / spacingX),
                                   raster.width - 1);
        const int sampleY = qBound(0, qRound(vertex.y() / spacingY),
                                   raster.height - 1);
        float east = 0.0F;
        float north = 0.0F;
        projectSampleToEnu(sampleX, sampleY, &east, &north);
        vertex.setX(east);
        vertex.setY(north);
        built.minimum.setX(qMin(built.minimum.x(), east));
        built.minimum.setY(qMin(built.minimum.y(), north));
        built.minimum.setZ(qMin(built.minimum.z(), vertex.z()));
        built.maximum.setX(qMax(built.maximum.x(), east));
        built.maximum.setY(qMax(built.maximum.y(), north));
        built.maximum.setZ(qMax(built.maximum.z(), vertex.z()));
    }

    if (built.sourceGrid.isValid()) {
        built.sourceGrid.hasRouteFrame = true;
        built.sourceGrid.originLatitude = originLatitude;
        built.sourceGrid.originLongitude = originLongitude;
        for (int gy = 0; gy < built.sourceGrid.height; ++gy) {
            const int sampleY = built.sourceGrid.sampleRows.at(gy);
            for (int gx = 0; gx < built.sourceGrid.width; ++gx) {
                const qsizetype cellIndex = static_cast<qsizetype>(gy) * built.sourceGrid.width + gx;
                if (built.sourceGrid.validMask.at(cellIndex) == 0) continue;
                float east = 0.0F;
                float north = 0.0F;
                projectSampleToEnu(built.sourceGrid.sampleColumns.at(gx), sampleY, &east, &north);
                built.sourceGrid.gridPositions[cellIndex] = QVector3D(
                    east, north,
                    static_cast<float>(built.sourceGrid.elevationsMeters.at(cellIndex) * verticalScale));
            }
        }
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
