#pragma once

#include "../route.h"

#include <QVector3D>

namespace Terrain3D {

struct TerrainCameraSettings {
    double lookAheadMeters = 35.0;
    double followDistanceMeters = 18.0;
    double baseHeightMeters = 7.0;
    double climbPitchBoostDegrees = 8.0;
    double descentPitchBoostDegrees = 5.0;
    double minimumPitchDegrees = 28.0;
    double maximumPitchDegrees = 62.0;
    double smoothingSeconds = 0.35;
    double turnThresholdDegrees = 30.0;
    double turnHeightBoostMeters = 1.5;
    double turnFollowDistanceBoostMeters = 3.0;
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
