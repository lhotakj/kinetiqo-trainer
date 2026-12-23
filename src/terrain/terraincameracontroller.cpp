#include "terraincameracontroller.h"

#include <QtMath>
#include <cmath>

namespace Terrain3D {
namespace {
constexpr double EarthRadiusMeters = 6371008.8;
constexpr double DegreesToRadians = 0.01745329251994329577;

double longitudeDelta(double longitude, double origin)
{
    double delta = longitude - origin;
    if (delta > 180.0) delta -= 360.0;
    if (delta < -180.0) delta += 360.0;
    return delta;
}

QVector3D localPoint(const RoutePoint &point, double originLatitude, double originLongitude)
{
    const double x = EarthRadiusMeters * std::cos(originLatitude * DegreesToRadians) * longitudeDelta(point.longitude, originLongitude) * DegreesToRadians;
    const double y = EarthRadiusMeters * (point.latitude - originLatitude) * DegreesToRadians;
    const double z = point.hasElevation && std::isfinite(point.filteredElevationMeters) ? point.filteredElevationMeters : 0.0;
    return QVector3D(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z));
}

bool validSettings(const TerrainCameraSettings &s)
{
    return std::isfinite(s.lookAheadMeters) && s.lookAheadMeters >= 0.0 && s.lookAheadMeters <= 500.0 &&
           std::isfinite(s.followDistanceMeters) && s.followDistanceMeters >= 1.0 && s.followDistanceMeters <= 200.0 &&
           std::isfinite(s.baseHeightMeters) && s.baseHeightMeters >= 1.0 && s.baseHeightMeters <= 100.0 &&
           std::isfinite(s.climbPitchBoostDegrees) && s.climbPitchBoostDegrees >= 0.0 && s.climbPitchBoostDegrees <= 30.0 &&
           std::isfinite(s.descentPitchBoostDegrees) && s.descentPitchBoostDegrees >= 0.0 && s.descentPitchBoostDegrees <= 30.0 &&
           std::isfinite(s.minimumPitchDegrees) && std::isfinite(s.maximumPitchDegrees) &&
           s.minimumPitchDegrees >= 5.0 && s.maximumPitchDegrees <= 85.0 && s.minimumPitchDegrees <= s.maximumPitchDegrees;
}
}

bool TerrainCameraController::poseForRoute(const GpxRoute &route, double routeDistanceMeters,
                                            const TerrainCameraSettings &settings,
                                            TerrainCameraPose *pose, QString *error)
{
    if (!pose) { if (error) *error = QStringLiteral("Output terrain camera pose is null."); return false; }
    if (!route.isValid() || !std::isfinite(routeDistanceMeters) || !validSettings(settings)) {
        if (error) *error = QStringLiteral("Route, camera distance or camera settings are invalid.");
        return false;
    }
    const QList<RoutePoint> &points = route.points;
    const double distance = qBound(points.constFirst().distanceMeters, routeDistanceMeters, points.constLast().distanceMeters);
    int segment = 0;
    while (segment + 1 < points.size() - 1 && points.at(segment + 1).distanceMeters < distance) ++segment;
    const RoutePoint &a = points.at(segment), &b = points.at(segment + 1);
    const double span = b.distanceMeters - a.distanceMeters;
    const double t = span > 1e-6 ? qBound(0.0, (distance - a.distanceMeters) / span, 1.0) : 0.0;
    const double originLat = points.constFirst().latitude, originLon = points.constFirst().longitude;
    const QVector3D current = localPoint(a, originLat, originLon) * static_cast<float>(1.0-t) + localPoint(b, originLat, originLon) * static_cast<float>(t);

    const double lookDistance = qMin(points.constLast().distanceMeters, distance + settings.lookAheadMeters);
    int lookSegment = segment;
    while (lookSegment + 1 < points.size() - 1 && points.at(lookSegment + 1).distanceMeters < lookDistance) ++lookSegment;
    const RoutePoint &la = points.at(lookSegment), &lb = points.at(lookSegment + 1);
    const double lookSpan = lb.distanceMeters - la.distanceMeters;
    const double lookT = lookSpan > 1e-6 ? qBound(0.0, (lookDistance-la.distanceMeters)/lookSpan, 1.0) : 0.0;
    const QVector3D look = localPoint(la, originLat, originLon) * static_cast<float>(1.0-lookT) + localPoint(lb, originLat, originLon) * static_cast<float>(lookT);
    QVector3D direction = look - current;
    direction.setZ(0.0F);
    if (direction.lengthSquared() < 1e-8F) {
        direction = localPoint(b, originLat, originLon) - localPoint(a, originLat, originLon);
        direction.setZ(0.0F);
    }
    if (direction.lengthSquared() < 1e-8F) { if (error) *error = QStringLiteral("Route has no usable horizontal direction for camera following."); return false; }
    direction.normalize();
    const double grade = b.hasGrade && std::isfinite(b.gradePercent) ? b.gradePercent :
        (span > 1e-6 ? ((b.filteredElevationMeters-a.filteredElevationMeters)/span)*100.0 : 0.0);
    const double climb = qBound(-1.0, grade/12.0, 1.0) * settings.climbPitchBoostDegrees;
    const double descent = qBound(-1.0, -grade/12.0, 1.0) * settings.descentPitchBoostDegrees;
    TerrainCameraPose result;
    result.target = look;
    result.position = current - direction * static_cast<float>(settings.followDistanceMeters);
    result.position.setZ(current.z() + static_cast<float>(settings.baseHeightMeters));
    result.yawDegrees = qRadiansToDegrees(std::atan2(direction.x(), direction.y()));
    result.pitchDegrees = qBound(settings.minimumPitchDegrees, 42.0 + climb + descent, settings.maximumPitchDegrees);
    result.routeDistanceMeters = distance;
    result.gradePercent = grade;
    result.valid = true;
    *pose = result;
    if (error) error->clear();
    return true;
}

} // namespace Terrain3D
