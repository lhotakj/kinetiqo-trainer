#pragma once

#include "elevationraster.h"
#include "../route.h"

#include <QHash>
#include <QVector>
#include <QVector3D>

namespace Terrain3D {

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
    QHash<int, RoadSurfaceType> surfaceByTrackSegment;
};

struct RoadGeometry {
    QVector<QVector3D> vertices;
    QVector<quint32> indices;
    QVector<double> routeDistanceAtVertexMeters;
    QVector<VisualElevationSource> elevationSourceByPoint;
    int gpxDemMismatchCount = 0;
    double minimumRouteDistanceMeters = 0.0;
    double maximumRouteDistanceMeters = 0.0;

    bool isValid() const;
    int triangleCount() const { return static_cast<int>(indices.size() / 3); }
};

class RoadGeometryBuilder final {
public:
    // Builds only visual geometry. It never mutates the GPX route or ride
    // engine. DEM coverage is required at every route point; reliable GPX
    // elevation is preferred for road height, with DEM used for gaps.
    static bool build(const GpxRoute &route, const ElevationRaster &terrain,
                      const RoadGeometryOptions &options,
                      RoadGeometry *geometry, QString *error = nullptr);
};

} // namespace Terrain3D
