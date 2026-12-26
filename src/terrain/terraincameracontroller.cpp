#include "terraincameracontroller.h"
#include "../routeanalyzer.h"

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

QVector3D localPoint(double latitude, double longitude, double elevation,
                     double originLatitude, double originLongitude)
{
    const double x = EarthRadiusMeters * std::cos(originLatitude * DegreesToRadians) *
                     longitudeDelta(longitude, originLongitude) * DegreesToRadians;
    const double y = EarthRadiusMeters * (latitude - originLatitude) * DegreesToRadians;
    return QVector3D(static_cast<float>(x), static_cast<float>(y),
                     static_cast<float>(elevation));
}

bool validSettings(const TerrainCameraSettings &s)
{
    return std::isfinite(s.lookAheadMeters) && s.lookAheadMeters >= 0.0 && s.lookAheadMeters <= 500.0 &&
           std::isfinite(s.followDistanceMeters) && s.followDistanceMeters >= 1.0 && s.followDistanceMeters <= 200.0 &&
           std::isfinite(s.baseHeightMeters) && s.baseHeightMeters >= 1.0 && s.baseHeightMeters <= 100.0 &&
           std::isfinite(s.climbPitchBoostDegrees) && s.climbPitchBoostDegrees >= 0.0 && s.climbPitchBoostDegrees <= 30.0 &&
           std::isfinite(s.descentPitchBoostDegrees) && s.descentPitchBoostDegrees >= 0.0 && s.descentPitchBoostDegrees <= 30.0 &&
           std::isfinite(s.minimumPitchDegrees) && std::isfinite(s.maximumPitchDegrees) &&
           s.minimumPitchDegrees >= 5.0 && s.maximumPitchDegrees <= 85.0 &&
           s.minimumPitchDegrees <= s.maximumPitchDegrees &&
           std::isfinite(s.smoothingSeconds) && s.smoothingSeconds > 0.0 &&
           s.smoothingSeconds <= 5.0 &&
           std::isfinite(s.turnThresholdDegrees) && s.turnThresholdDegrees >= 0.0 &&
           s.turnThresholdDegrees <= 120.0 &&
           std::isfinite(s.turnHeightBoostMeters) && s.turnHeightBoostMeters >= 0.0 &&
           s.turnHeightBoostMeters <= 20.0 &&
           std::isfinite(s.turnFollowDistanceBoostMeters) &&
           s.turnFollowDistanceBoostMeters >= 0.0 &&
           s.turnFollowDistanceBoostMeters <= 50.0;
}

double smoothAngle(double from, double to, double alpha)
{
    double delta = std::fmod(to - from + 540.0, 360.0) - 180.0;
    return from + delta * alpha;
}
}

bool TerrainCameraController::poseForRoute(const GpxRoute &route, double routeDistanceMeters,
                                            const TerrainCameraSettings &settings,
                                            TerrainCameraPose *pose, QString *error)
{
    if (!pose) {
        if (error) *error = QStringLiteral("Output terrain camera pose is null.");
        return false;
    }
    if (!route.isValid() || !std::isfinite(routeDistanceMeters) || !validSettings(settings)) {
        if (error) *error = QStringLiteral("Route, camera distance or camera settings are invalid.");
        return false;
    }

    const RoutePosition currentPosition = RouteAnalyzer::positionAtDistance(route, routeDistanceMeters);
    if (!currentPosition.hasPosition || currentPosition.pointIndex < 0) {
        if (error) *error = QStringLiteral("Route has no valid current geographic position.");
        return false;
    }
    const double distance = currentPosition.distanceMeters;
    const double originLatitude = route.points.constFirst().latitude;
    const double originLongitude = route.points.constFirst().longitude;
    const double currentElevation = currentPosition.hasElevation
        ? currentPosition.elevationMeters : 0.0;
    const QVector3D current = localPoint(currentPosition.latitude,
                                         currentPosition.longitude,
                                         currentElevation,
                                         originLatitude, originLongitude);

    const double lookDistance = settings.reverseDirection
        ? qMax(0.0, distance - settings.lookAheadMeters)
        : qMin(route.distanceMeters, distance + settings.lookAheadMeters);
    const RoutePosition lookPosition = RouteAnalyzer::positionAtDistance(route, lookDistance);
    if (!lookPosition.hasPosition) {
        if (error) *error = QStringLiteral("Route has no valid look-ahead position.");
        return false;
    }
    const double lookElevation = lookPosition.hasElevation ? lookPosition.elevationMeters : currentElevation;
    const QVector3D look = localPoint(lookPosition.latitude, lookPosition.longitude,
                                      lookElevation, originLatitude, originLongitude);

    QVector3D direction = look - current;
    direction.setZ(0.0F);
    if (direction.lengthSquared() < 1e-8F) {
        const int pointIndex = qBound(0, currentPosition.pointIndex, route.points.size() - 1);
        const RoutePoint &point = route.points.at(pointIndex);
        int adjacent = settings.reverseDirection ? pointIndex - 1 : pointIndex + 1;
        if (adjacent < 0 || adjacent >= route.points.size() ||
            route.points.at(adjacent).trackSegment != point.trackSegment ||
            route.points.at(adjacent).segmentBreak) {
            adjacent = settings.reverseDirection ? pointIndex + 1 : pointIndex - 1;
        }
        if (adjacent >= 0 && adjacent < route.points.size() &&
            route.points.at(adjacent).trackSegment == point.trackSegment) {
            const RoutePoint &other = route.points.at(adjacent);
            const QVector3D otherLocal = localPoint(
                other.latitude, other.longitude,
                other.hasElevation ? other.filteredElevationMeters : currentElevation,
                originLatitude, originLongitude);
            direction = adjacent > pointIndex ? otherLocal - current : current - otherLocal;
            direction.setZ(0.0F);
        }
    }
    if (direction.lengthSquared() < 1e-8F) {
        if (error) *error = QStringLiteral("Route has no usable horizontal direction for camera following.");
        return false;
    }
    direction.normalize();

    const double grade = (currentPosition.hasGrade ? currentPosition.gradePercent : 0.0) *
                         (settings.reverseDirection ? -1.0 : 1.0);
    const double climb = qBound(0.0, grade / 12.0, 1.0) * settings.climbPitchBoostDegrees;
    const double descent = qBound(0.0, -grade / 12.0, 1.0) * settings.descentPitchBoostDegrees;

    double turnAngleDegrees = 0.0;
    const double behindDistance = settings.reverseDirection
        ? qMin(route.distanceMeters, distance + settings.lookAheadMeters)
        : qMax(0.0, distance - settings.lookAheadMeters);
    if (behindDistance < distance && lookDistance > distance) {
        const RoutePosition behindPosition = RouteAnalyzer::positionAtDistance(route, behindDistance);
        if (behindPosition.hasPosition) {
            const QVector3D behind = localPoint(
                behindPosition.latitude, behindPosition.longitude,
                behindPosition.hasElevation ? behindPosition.elevationMeters : currentElevation,
                originLatitude, originLongitude);
            QVector3D incoming = current - behind;
            incoming.setZ(0.0F);
            if (incoming.lengthSquared() > 1e-8F) {
                incoming.normalize();
                const double dot = qBound(-1.0,
                    static_cast<double>(QVector3D::dotProduct(incoming, direction)), 1.0);
                turnAngleDegrees = qRadiansToDegrees(std::acos(dot));
            }
        }
    }
    const double turnFactor = qBound(0.0,
        (turnAngleDegrees - settings.turnThresholdDegrees) / 60.0, 1.0);

    const double followDist = settings.followDistanceMeters +
                              turnFactor * settings.turnFollowDistanceBoostMeters;
    const double backDistance = settings.reverseDirection
        ? qMin(route.distanceMeters, distance + followDist)
        : qMax(0.0, distance - followDist);
    // Walk along the actual route polyline behind the rider so curved bends
    // and hairpins never throw the camera off the road over embankments.
    const double traveledBack = qAbs(distance - backDistance);
    QVector3D camPos;
    if (traveledBack > 0.25) {
        const RoutePosition backPosition = RouteAnalyzer::positionAtDistance(route, backDistance);
        if (backPosition.hasPosition) {
            const double backElevation = backPosition.hasElevation
                ? backPosition.elevationMeters : currentElevation;
            camPos = localPoint(backPosition.latitude, backPosition.longitude,
                                backElevation, originLatitude, originLongitude);
            const double remainingBack = followDist - traveledBack;
            if (remainingBack > 0.1) {
                QVector3D backDir = current - camPos;
                backDir.setZ(0.0F);
                if (backDir.lengthSquared() > 1e-6F) backDir.normalize();
                else backDir = direction;
                camPos -= backDir * static_cast<float>(remainingBack);
            }
        } else {
            camPos = current - direction * static_cast<float>(followDist);
        }
    } else {
        camPos = current - direction * static_cast<float>(followDist);
    }

    TerrainCameraPose result;
    result.target = look;
    result.position = camPos;
    result.position.setZ(current.z() + static_cast<float>(
        settings.baseHeightMeters + turnFactor * settings.turnHeightBoostMeters));
    QVector3D viewDir = look - result.position;
    viewDir.setZ(0.0F);
    if (viewDir.lengthSquared() > 1e-6F) direction = viewDir.normalized();
    result.yawDegrees = qRadiansToDegrees(std::atan2(direction.x(), direction.y()));
    result.pitchDegrees = qBound(settings.minimumPitchDegrees,
                                  42.0 + climb + descent,
                                  settings.maximumPitchDegrees);
    result.routeDistanceMeters = distance;
    result.gradePercent = grade;
    result.turnAngleDegrees = turnAngleDegrees;
    result.valid = true;
    *pose = result;
    if (error) error->clear();
    return true;
}

bool TerrainCameraController::updateForRoute(const GpxRoute &route,
                                              double routeDistanceMeters,
                                              double deltaSeconds,
                                              const TerrainCameraSettings &settings,
                                              TerrainCameraPose *pose,
                                              QString *error)
{
    if (!std::isfinite(deltaSeconds) || deltaSeconds < 0.0 || deltaSeconds > 10.0) {
        if (error) *error = QStringLiteral("Camera update delta time is invalid.");
        return false;
    }
    double smoothedDistance = routeDistanceMeters;
    if (m_hasCurrentPose && deltaSeconds > 0.0) {
        // Smooth progress ALONG the route polyline instead of straight-line
        // lerping position across sharp crossings (which cuts corners off-road).
        const double alpha = 1.0 - std::exp(-deltaSeconds / settings.smoothingSeconds);
        smoothedDistance = m_currentPose.routeDistanceMeters +
            (routeDistanceMeters - m_currentPose.routeDistanceMeters) * alpha;
    }
    TerrainCameraPose target;
    if (!poseForRoute(route, smoothedDistance, settings, &target, error)) return false;
    if (!m_hasCurrentPose || deltaSeconds <= 0.0) {
        m_currentPose = target;
        m_hasCurrentPose = true;
    } else {
        const double alpha = 1.0 - std::exp(-deltaSeconds / settings.smoothingSeconds);
        // Keep camera position strictly locked to the route polyline!
        m_currentPose.position = target.position;
        m_currentPose.target = m_currentPose.target * static_cast<float>(1.0 - alpha) +
                               target.target * static_cast<float>(alpha);
        m_currentPose.yawDegrees = smoothAngle(m_currentPose.yawDegrees,
                                               target.yawDegrees, alpha);
        m_currentPose.pitchDegrees += (target.pitchDegrees - m_currentPose.pitchDegrees) * alpha;
        m_currentPose.routeDistanceMeters = target.routeDistanceMeters;
        m_currentPose.gradePercent = target.gradePercent;
        m_currentPose.turnAngleDegrees = target.turnAngleDegrees;
        m_currentPose.valid = target.valid;
    }
    *pose = m_currentPose;
    if (error) error->clear();
    return true;
}

void TerrainCameraController::reset()
{
    m_currentPose = {};
    m_hasCurrentPose = false;
}

} // namespace Terrain3D
