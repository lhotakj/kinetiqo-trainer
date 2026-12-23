#pragma once

#include "elevationraster.h"

#include <QVector>
#include <QVector3D>

struct GpxRoute;

namespace Terrain3D {

enum class MeshMaterial : quint8 { Terrain = 0, Road = 1, Building = 2, Water = 3, Vegetation = 4, Landmark = 5 };

struct TerrainMesh {
    QVector<QVector3D> vertices;
    QVector<quint32> indices;
    QVector<quint8> triangleMaterials;
    QVector3D minimum;
    QVector3D maximum;

    bool isValid() const;
    int triangleCount() const { return indices.size() / 3; }
};

class TerrainMeshBuilder final {
public:
    // Builds a route-local height-field mesh. Missing-data cells are omitted;
    // callers must validate corridor coverage before declaring a route ready.
    static bool build(const ElevationRaster &raster, double verticalScale,
                      int sampleStride, TerrainMesh *mesh, QString *error = nullptr);
    static bool buildInRouteFrame(const ElevationRaster &raster, const GpxRoute &route,
                                  double verticalScale, int sampleStride,
                                  TerrainMesh *mesh, QString *error = nullptr);
};

} // namespace Terrain3D
