#pragma once

#include "../route.h"

#include <QVector3D>

namespace Terrain3D {

struct TerrainCameraSettings {
    double lookAheadMeters = 18.0;
    double followDistanceMeters = 10.5;
    double baseHeightMeters = 4.2;
    double climbPitchBoostDegrees = 8.0;
    double descentPitchBoostDegrees = 5.0;
    double minimumPitchDegrees = 20.0;
    double maximumPitchDegrees = 62.0;
    double smoothingSeconds = 0.25;
    double turnThresholdDegrees = 30.0;
    double turnHeightBoostMeters = 1.0;
    double turnFollowDistanceBoostMeters = 0.5;
    bool reverseDirection = false;
};

struct TerrainCameraPose {
    QVector3D target;
    QVector3D position;
    double yawDegrees = 0.0;
    double pitchDegrees = 42.0;
    double routeDistanceMeters = 0.0;
    double gradePercent = 0.0;
    double turnAngleDegrees = 0.0;
    bool valid = false;
};

class TerrainCameraController final {
public:
    // Coordinates use the same route-local ENU frame as RoadGeometryBuilder:
    // X east, Y north, Z elevation, with the first GPX point as origin.
    bool updateForRoute(const GpxRoute &route, double routeDistanceMeters,
                        double deltaSeconds, const TerrainCameraSettings &settings,
                        TerrainCameraPose *pose, QString *error = nullptr);
    void reset();

    static bool poseForRoute(const GpxRoute &route, double routeDistanceMeters,
                             const TerrainCameraSettings &settings,
                             TerrainCameraPose *pose, QString *error = nullptr);
private:
    TerrainCameraPose m_currentPose;
    bool m_hasCurrentPose = false;
};

} // namespace Terrain3D
