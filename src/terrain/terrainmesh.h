#pragma once

#include "elevationraster.h"

#include <QVector>
#include <QVector3D>

struct GpxRoute;

namespace Terrain3D {

enum class MeshMaterial : quint8 {
    Terrain = 0,
    Road = 1,
    Building = 2,
    Water = 3,
    Vegetation = 4,
    Landmark = 5,
    RoadShoulder = 6,
    RoadMarking = 7,
    Field = 8,
    BuildingRoof = 9,
    RoadGravel = 10,
    RoadDirt = 11,
    RoadEdgeLine = 12,
    RoadDitch = 13,
    TreeTrunk = 14,
    TreeConifer = 15,
    TreeBroadleaf = 16,
    Bush = 17,
    Rock = 18,
    BuildingCream = 19,
    BuildingPeach = 20,
    BuildingSage = 21,
    BuildingOchre = 22,
    BuildingRoofSlate = 23
};

// Preserves the regular height-field grid topology from which terrain triangles
// were generated so spatial chunking and terrain-only LOD can simplify safely
// without attempting to reconstruct grid adjacency from arbitrary triangles.
struct TerrainSourceGridMetadata {
    bool valid = false;
    int width = 0;
    int height = 0;
    int sourceRasterWidth = 0;
    int sourceRasterHeight = 0;
    int sampleStride = 1;
    double verticalScale = 1.0;
    bool boundsDescribePixelArea = false;
    bool hasRouteFrame = false;
    ElevationRasterProjection projection = ElevationRasterProjection::Geographic;
    double westLongitude = 0.0;
    double eastLongitude = 0.0;
    double southLatitude = 0.0;
    double northLatitude = 0.0;
    double originLatitude = 0.0;
    double originLongitude = 0.0;
    double pixelSpacingXmeters = 0.0;
    double pixelSpacingYmeters = 0.0;
    QVector<int> sampleColumns;
    QVector<int> sampleRows;
    QVector<quint8> validMask;
    QVector<float> elevationsMeters;
    // Grid-ordered vertex positions in the mesh's coordinate frame (local or
    // route ENU). Invalid/NoData entries hold zeroed placeholders.
    QVector<QVector3D> gridPositions;

    bool isValid() const;
};

struct TerrainMesh {
    QVector<QVector3D> vertices;
    QVector<quint32> indices;
    QVector<quint8> triangleMaterials;
    QVector3D minimum;
    QVector3D maximum;
    TerrainSourceGridMetadata sourceGrid;

    bool isValid() const;
    int triangleCount() const { return indices.size() / 3; }

    // Samples the exact rendered terrain triangle elevation at (x, y) using
    // the same shorter-diagonal cell split and 3-valid-corner NoData rules as
    // TerrainMeshBuilder::build. Returns false if outside coverage or invalid.
    static bool sampleTerrainSurfaceZ(const TerrainMesh *renderedTerrain,
                                      double x, double y, float *zOut);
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
