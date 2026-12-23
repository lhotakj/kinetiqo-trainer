#include "terrainmesh.h"

#include <QtGlobal>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Terrain3D {

bool TerrainMesh::isValid() const
{
    if (vertices.size() < 4 || indices.size() < 6 || indices.size() % 3 != 0 ||
        (!triangleMaterials.isEmpty() && triangleMaterials.size() != indices.size() / 3)) return false;
    for (const QVector3D &vertex : vertices) {
        if (!std::isfinite(vertex.x()) || !std::isfinite(vertex.y()) ||
            !std::isfinite(vertex.z())) return false;
    }
    for (quint32 index : indices) {
        if (index >= static_cast<quint32>(vertices.size())) return false;
    }
    for (quint8 material : triangleMaterials) {
        if (material > static_cast<quint8>(MeshMaterial::Road)) return false;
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
            const QVector3D vertex(static_cast<float>(sx * raster.pixelSpacingMeters),
                                   static_cast<float>(sy * raster.pixelSpacingMeters),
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
            if (a < 0 || b < 0 || c < 0 || d < 0) continue;
            built.indices << static_cast<quint32>(a) << static_cast<quint32>(c) << static_cast<quint32>(b)
                          << static_cast<quint32>(b) << static_cast<quint32>(c) << static_cast<quint32>(d);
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

} // namespace Terrain3D
