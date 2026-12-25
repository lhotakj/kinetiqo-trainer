#pragma once

#include "elevationraster.h"
#include "../route.h"

#include <QHash>
#include <QVector>
#include <QVector3D>

namespace Terrain3D {

struct TerrainMesh;

enum class RoadSurfaceType {
    Paved,
    Gravel,
    DirtTrail,
    Unknown
};

enum class VisualElevationSource {
    Gpx,
    Dem
};

struct RoadGeometryOptions {
    double pavedWidthMeters = 3.5;
    double gravelWidthMeters = 3.0;
    double dirtTrailWidthMeters = 1.8;
    double unknownWidthMeters = 3.0;
    double widthMultiplier = 1.0;
    double roadLiftMeters = 0.05;
    double gpxDemMismatchWarningMeters = 100.0;
    bool smoothCentreline = true;
    // Optional Catmull-Rom curve subdivision for smooth road curves.
    bool subdivideCurves = false;
    double curveSampleSpacingMeters = 4.0;
    // Optional roadside shoulder/verge strips and dashed centreline markings.
    bool twoWay = false;
    bool buildShoulders = false;
    double shoulderWidthMeters = 0.9;
    bool buildEdgeLines = false;
    double edgeLineWidthMeters = 0.14;
    bool buildMarkings = false;
    double markingWidthMeters = 0.14;
    double markingDashLengthMeters = 3.0;
    double markingGapLengthMeters = 4.0;
    double markingLiftMeters = 0.02;
    bool buildDitches = false;
    double ditchWidthMeters = 1.1;
    double ditchDepthMeters = 0.55;
    bool useSurfaceMaterials = false;
    QHash<int, RoadSurfaceType> surfaceByTrackSegment;
};

struct RoadGeometry {
    QVector<QVector3D> vertices;
    QVector<quint32> indices;
    QVector<QVector3D> shoulderVertices;
    QVector<quint32> shoulderIndices;
    QVector<QVector3D> embankmentVertices;
    QVector<quint32> embankmentIndices;
    QVector<QVector3D> markingVertices;
    QVector<quint32> markingIndices;
    QVector<QVector3D> edgeLineVertices;
    QVector<quint32> edgeLineIndices;
    QVector<QVector3D> ditchVertices;
    QVector<quint32> ditchIndices;
    RoadSurfaceType dominantSurface = RoadSurfaceType::Unknown;
    bool useSurfaceMaterials = false;
    QVector<double> routeDistanceAtVertexMeters;
    QVector<VisualElevationSource> elevationSourceByPoint;
    int gpxDemMismatchCount = 0;
    double minimumRouteDistanceMeters = 0.0;
    double maximumRouteDistanceMeters = 0.0;

    bool isValid() const;
    int triangleCount() const { return static_cast<int>(indices.size() / 3); }
    int shoulderTriangleCount() const { return static_cast<int>(shoulderIndices.size() / 3); }
    int embankmentTriangleCount() const { return static_cast<int>(embankmentIndices.size() / 3); }
    int markingTriangleCount() const { return static_cast<int>(markingIndices.size() / 3); }
    int edgeLineTriangleCount() const { return static_cast<int>(edgeLineIndices.size() / 3); }
    int ditchTriangleCount() const { return static_cast<int>(ditchIndices.size() / 3); }
};

class RoadGeometryBuilder final {
public:
    // Builds only visual geometry. It never mutates the GPX route or ride
    // engine. DEM coverage is required at every route point; reliable GPX
    // elevation is preferred for road height, with DEM used for gaps.
    // Optional renderedTerrain anchors visual road vertices cleanly above the
    // rendered terrain mesh surface without mutating authoritative GPX data.
    static bool build(const GpxRoute &route, const ElevationRaster &terrain,
                      const RoadGeometryOptions &options,
                      RoadGeometry *geometry, QString *error = nullptr,
                      const TerrainMesh *renderedTerrain = nullptr);
};

} // namespace Terrain3D
