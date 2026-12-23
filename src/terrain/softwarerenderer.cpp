#include "softwarerenderer.h"

#include <QVector>
#include <algorithm>
#include <cmath>
#include <limits>
#include <iterator>
#include <QtMath>

namespace Terrain3D {
namespace {

struct ProjectedVertex {
    double x = 0.0;
    double y = 0.0;
    double depth = 0.0;
    double elevation = 0.0;
    bool visible = true;
};

struct CameraVertex {
    double x = 0.0;
    double y = 0.0;
    double depth = 0.0;
    double elevation = 0.0;
};

QColor terrainColor(double elevation, double minElevation, double maxElevation,
                    const QColor &lowland, const QColor &highland, double illumination)
{
    const double range = qMax(1e-6, maxElevation - minElevation);
    const double t = qBound(0.0, (elevation - minElevation) / range, 1.0);
    QColor color(
        qRound(lowland.red() + (highland.red() - lowland.red()) * t),
        qRound(lowland.green() + (highland.green() - lowland.green()) * t),
        qRound(lowland.blue() + (highland.blue() - lowland.blue()) * t));
    const double shade = qBound(0.25, 0.38 + illumination * 0.72, 1.25);
    color.setRed(qBound(0, qRound(color.red() * shade), 255));
    color.setGreen(qBound(0, qRound(color.green() * shade), 255));
    color.setBlue(qBound(0, qRound(color.blue() * shade), 255));
    return color;
}

double edge(double ax, double ay, double bx, double by, double px, double py)
{
    return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
}

QVector<CameraVertex> clipAgainstNearPlane(const QVector<CameraVertex> &input,
                                            double nearPlane)
{
    QVector<CameraVertex> output;
    if (input.size() < 3) return output;
    output.reserve(input.size() + 1);
    CameraVertex previous = input.constLast();
    bool previousInside = previous.depth >= nearPlane;
    for (const CameraVertex &current : input) {
        const bool currentInside = current.depth >= nearPlane;
        if (currentInside != previousInside) {
            const double denominator = current.depth - previous.depth;
            if (qAbs(denominator) > 1e-12) {
                const double t = qBound(0.0,
                    (nearPlane - previous.depth) / denominator, 1.0);
                output.append({
                    previous.x + (current.x - previous.x) * t,
                    previous.y + (current.y - previous.y) * t,
                    nearPlane,
                    previous.elevation + (current.elevation - previous.elevation) * t
                });
            }
        }
        if (currentInside) output.append(current);
        previous = current;
        previousInside = currentInside;
    }
    return output;
}

ProjectedVertex projectCameraVertex(const CameraVertex &vertex,
                                    const QSize &size, double focalLength)
{
    const double inverseDepth = 1.0 / vertex.depth;
    return {
        size.width() * 0.5 + vertex.x * focalLength * inverseDepth,
        size.height() * 0.5 - vertex.y * focalLength * inverseDepth,
        inverseDepth,
        vertex.elevation,
        true
    };
}

void rasterizeTriangle(QImage *image, QVector<float> *depthBuffer,
                       const ProjectedVertex &a, const ProjectedVertex &b,
                       const ProjectedVertex &c, const QColor &color)
{
    const int width = image->width();
    const int height = image->height();
    const double area = edge(a.x, a.y, b.x, b.y, c.x, c.y);
    if (qAbs(area) < 1e-9) return;

    const double triangleMinX = qMin(a.x, qMin(b.x, c.x));
    const double triangleMaxX = qMax(a.x, qMax(b.x, c.x));
    const double triangleMinY = qMin(a.y, qMin(b.y, c.y));
    const double triangleMaxY = qMax(a.y, qMax(b.y, c.y));
    if (triangleMaxX < 0.0 || triangleMinX > width - 1.0 ||
        triangleMaxY < 0.0 || triangleMinY > height - 1.0) return;
    // Clamp in floating point before conversion to int. Perspective-clipped
    // triangles can project to very large screen coordinates near the eye.
    const int minX = static_cast<int>(std::floor(qBound(0.0, triangleMinX,
                                                        static_cast<double>(width - 1))));
    const int maxX = static_cast<int>(std::ceil(qBound(0.0, triangleMaxX,
                                                       static_cast<double>(width - 1))));
    const int minY = static_cast<int>(std::floor(qBound(0.0, triangleMinY,
                                                        static_cast<double>(height - 1))));
    const int maxY = static_cast<int>(std::ceil(qBound(0.0, triangleMaxY,
                                                       static_cast<double>(height - 1))));
    for (int y = minY; y <= maxY; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(image->scanLine(y));
        for (int x = minX; x <= maxX; ++x) {
            const double px = x + 0.5;
            const double py = y + 0.5;
            const double wa = edge(b.x, b.y, c.x, c.y, px, py) / area;
            const double wb = edge(c.x, c.y, a.x, a.y, px, py) / area;
            const double wc = 1.0 - wa - wb;
            if (wa < -1e-8 || wb < -1e-8 || wc < -1e-8) continue;
            const float depth = static_cast<float>(wa * a.depth + wb * b.depth + wc * c.depth);
            const int index = y * width + x;
            if (depth <= depthBuffer->at(index)) continue;
            (*depthBuffer)[index] = depth;
            line[x] = color.rgba();
        }
    }
}

} // namespace

QImage SoftwareTerrainRenderer::render(const TerrainMesh &mesh, const QSize &size,
                                       const SoftwareRenderOptions &options)
{
    constexpr qint64 MaximumFramebufferPixels = 4LL * 1024LL * 1024LL;
    if (!mesh.isValid() || size.width() < 2 || size.height() < 2 ||
        static_cast<qint64>(size.width()) * size.height() > MaximumFramebufferPixels ||
        !std::isfinite(options.verticalScale) || options.verticalScale <= 0.0) return {};
    QImage image(size, QImage::Format_ARGB32);
    image.fill(options.background);

    double minElevation = std::numeric_limits<double>::max();
    double maxElevation = std::numeric_limits<double>::lowest();
    if (mesh.triangleMaterials.isEmpty()) {
        minElevation = mesh.minimum.z();
        maxElevation = mesh.maximum.z();
    } else {
        for (qsizetype triangle = 0; triangle < mesh.triangleCount(); ++triangle) {
            if (mesh.triangleMaterials.at(triangle) !=
                static_cast<quint8>(MeshMaterial::Terrain)) continue;
            const qsizetype indexOffset = triangle * 3;
            for (qsizetype corner = 0; corner < 3; ++corner) {
                const float elevation = mesh.vertices.at(
                    mesh.indices.at(indexOffset + corner)).z();
                minElevation = qMin(minElevation, static_cast<double>(elevation));
                maxElevation = qMax(maxElevation, static_cast<double>(elevation));
            }
        }
        if (minElevation > maxElevation) {
            minElevation = mesh.minimum.z();
            maxElevation = mesh.maximum.z();
        }
    }
    QVector<ProjectedVertex> projected;
    QVector<CameraVertex> cameraSpace;
    projected.reserve(mesh.vertices.size());
    double focalLength = 0.0;
    constexpr double NearPlaneMeters = 0.1;

    if (options.usePerspectiveCamera) {
        const auto finiteVector = [](const QVector3D &v) {
            return std::isfinite(v.x()) && std::isfinite(v.y()) && std::isfinite(v.z());
        };
        if (!finiteVector(options.cameraPosition) || !finiteVector(options.cameraTarget) ||
            !finiteVector(options.cameraUp) || !std::isfinite(options.fieldOfViewDegrees) ||
            options.fieldOfViewDegrees < 20.0 || options.fieldOfViewDegrees > 100.0)
            return {};
        QVector3D forward = options.cameraTarget - options.cameraPosition;
        if (forward.lengthSquared() < 1e-8F) return {};
        forward.normalize();
        QVector3D right = QVector3D::crossProduct(forward, options.cameraUp);
        if (right.lengthSquared() < 1e-8F) return {};
        right.normalize();
        QVector3D cameraUp = QVector3D::crossProduct(right, forward);
        cameraUp.normalize();
        focalLength = 0.5 * size.height() /
            std::tan(qDegreesToRadians(options.fieldOfViewDegrees) * 0.5);
        cameraSpace.reserve(mesh.vertices.size());
        for (const QVector3D &vertex : mesh.vertices) {
            const QVector3D relative = vertex - options.cameraPosition;
            cameraSpace.append({
                QVector3D::dotProduct(relative, right),
                QVector3D::dotProduct(relative, cameraUp),
                QVector3D::dotProduct(relative, forward),
                vertex.z()
            });
        }
    } else {
        const double yaw = qDegreesToRadians(options.yawDegrees);
        const double pitch = qDegreesToRadians(qBound(5.0, options.pitchDegrees, 85.0));
        const double cy = std::cos(yaw);
        const double sy = std::sin(yaw);
        const double cp = std::cos(pitch);
        const double sp = std::sin(pitch);
        const QVector3D center = (mesh.minimum + mesh.maximum) * 0.5F;
        double minX = std::numeric_limits<double>::max();
        double maxX = std::numeric_limits<double>::lowest();
        double minY = std::numeric_limits<double>::max();
        double maxY = std::numeric_limits<double>::lowest();

        for (const QVector3D &vertex : mesh.vertices) {
            const double x = vertex.x() - center.x();
            const double y = vertex.y() - center.y();
            const double z = (vertex.z() - center.z()) * options.verticalScale;
            const double rotatedX = x * cy - y * sy;
            const double rotatedY = x * sy + y * cy;
            const double screenY = rotatedY * cp - z * sp;
            const double depth = rotatedY * sp + z * cp;
            projected.append({rotatedX, screenY, depth, vertex.z(), true});
            minX = qMin(minX, rotatedX);
            maxX = qMax(maxX, rotatedX);
            minY = qMin(minY, screenY);
            maxY = qMax(maxY, screenY);
        }

        const double rangeX = qMax(1e-6, maxX - minX);
        const double rangeY = qMax(1e-6, maxY - minY);
        const int margin = qBound(0, options.marginPixels, qMin(size.width(), size.height()) / 3);
        const double scale = qMin((size.width() - 2.0 * margin) / rangeX,
                                  (size.height() - 2.0 * margin) / rangeY);
        const double offsetX = (size.width() - rangeX * scale) * 0.5;
        const double offsetY = (size.height() - rangeY * scale) * 0.5;
        for (ProjectedVertex &vertex : projected) {
            vertex.x = offsetX + (vertex.x - minX) * scale;
            vertex.y = offsetY + (vertex.y - minY) * scale;
        }
    }

    QVector<float> depthBuffer(size.width() * size.height(),
                               -std::numeric_limits<float>::max());
    QVector3D light = options.lightDirection;
    if (light.lengthSquared() < 1e-8F) light = QVector3D(0.0F, 0.0F, 1.0F);
    light.normalize();

    for (qsizetype i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const quint32 ia = mesh.indices.at(i);
        const quint32 ib = mesh.indices.at(i + 1);
        const quint32 ic = mesh.indices.at(i + 2);
        const QVector3D va = mesh.vertices.at(ia);
        const QVector3D vb = mesh.vertices.at(ib);
        const QVector3D vc = mesh.vertices.at(ic);
        if (options.usePerspectiveCamera && options.enablePerspectiveFrustumCulling) {
            const CameraVertex &ca = cameraSpace.at(ia);
            const CameraVertex &cb = cameraSpace.at(ib);
            const CameraVertex &cc = cameraSpace.at(ic);
            const double tangent = std::tan(
                qDegreesToRadians(options.fieldOfViewDegrees) * 0.5);
            const double horizontalTangent = tangent *
                static_cast<double>(size.width()) / static_cast<double>(size.height());
            const auto allOutside = [](double a, double b, double c) {
                return a < 0.0 && b < 0.0 && c < 0.0;
            };
            if (allOutside(ca.depth - NearPlaneMeters,
                           cb.depth - NearPlaneMeters, cc.depth - NearPlaneMeters) ||
                allOutside(ca.x + ca.depth * horizontalTangent,
                           cb.x + cb.depth * horizontalTangent,
                           cc.x + cc.depth * horizontalTangent) ||
                allOutside(ca.depth * horizontalTangent - ca.x,
                           cb.depth * horizontalTangent - cb.x,
                           cc.depth * horizontalTangent - cc.x) ||
                allOutside(ca.y + ca.depth * tangent,
                           cb.y + cb.depth * tangent,
                           cc.y + cc.depth * tangent) ||
                allOutside(ca.depth * tangent - ca.y,
                           cb.depth * tangent - cb.y,
                           cc.depth * tangent - cc.y))
                continue;
        }
        QVector3D normal = QVector3D::crossProduct(vb - va, vc - va);
        if (normal.lengthSquared() < 1e-10F) continue;
        normal.normalize();
        if (normal.z() < 0.0F) normal = -normal;
        const double illumination = qMax(0.0, QVector3D::dotProduct(normal, light));
        const double averageElevation = (static_cast<double>(va.z()) +
                                         static_cast<double>(vb.z()) +
                                         static_cast<double>(vc.z())) / 3.0;
        const quint8 material = mesh.triangleMaterials.isEmpty()
            ? static_cast<quint8>(MeshMaterial::Terrain)
            : mesh.triangleMaterials.at(i / 3);
        QColor color;
        switch (static_cast<MeshMaterial>(material)) {
        case MeshMaterial::Terrain:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.lowland, options.highland, illumination);
            break;
        case MeshMaterial::Road:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.roadColor, options.roadColor, illumination);
            break;
        case MeshMaterial::Building:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.buildingLowland, options.buildingHighland, illumination);
            break;
        case MeshMaterial::Water:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.waterLowland, options.waterHighland, illumination);
            break;
        case MeshMaterial::Vegetation:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.vegetationLowland, options.vegetationHighland, illumination);
            break;
        case MeshMaterial::Landmark:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.landmarkLowland, options.landmarkHighland, illumination);
            break;
        }
        if (options.usePerspectiveCamera) {
            // Clip each triangle in camera space instead of discarding the
            // entire face when only one vertex crosses the near plane.
            const QVector<CameraVertex> clipped = clipAgainstNearPlane(
                {cameraSpace.at(ia), cameraSpace.at(ib), cameraSpace.at(ic)},
                NearPlaneMeters);
            if (clipped.size() < 3) continue;
            const ProjectedVertex first = projectCameraVertex(
                clipped.constFirst(), size, focalLength);
            for (qsizetype corner = 1; corner + 1 < clipped.size(); ++corner) {
                const ProjectedVertex second = projectCameraVertex(
                    clipped.at(corner), size, focalLength);
                const ProjectedVertex third = projectCameraVertex(
                    clipped.at(corner + 1), size, focalLength);
                rasterizeTriangle(&image, &depthBuffer, first, second, third, color);
            }
        } else {
            const ProjectedVertex &a = projected.at(ia);
            const ProjectedVertex &b = projected.at(ib);
            const ProjectedVertex &c = projected.at(ic);
            if (!a.visible || !b.visible || !c.visible) continue;
            rasterizeTriangle(&image, &depthBuffer, a, b, c, color);
        }
    }
    return image;
}

bool AdaptiveRenderQualityController::observeFrame(qint64 renderTimeMs)
{
    if (renderTimeMs <= 0) return false;

    constexpr double EmaAlpha = 0.25;
    constexpr double SlowFrameThresholdMs = 50.0; // 20 FPS floor
    constexpr double FastFrameThresholdMs = 32.0; // headroom before restoring quality
    constexpr int SlowFramesBeforeDegrade = 2;
    constexpr int FastFramesBeforeUpgrade = 12;
    constexpr double ResolutionLevels[] = {1.0, 0.85, 0.70, 0.55};

    if (m_sampleCount == 0) {
        m_averageRenderTimeMs = static_cast<double>(renderTimeMs);
    } else {
        m_averageRenderTimeMs = EmaAlpha * static_cast<double>(renderTimeMs) +
            (1.0 - EmaAlpha) * m_averageRenderTimeMs;
    }
    ++m_sampleCount;

    if (m_averageRenderTimeMs > SlowFrameThresholdMs) {
        ++m_slowFrameCount;
        m_fastFrameCount = 0;
        if (m_slowFrameCount < SlowFramesBeforeDegrade) return false;
        m_slowFrameCount = 0;
        for (int i = 0; i + 1 < static_cast<int>(std::size(ResolutionLevels)); ++i) {
            if (qAbs(m_resolutionScale - ResolutionLevels[i]) < 1e-6) {
                m_resolutionScale = ResolutionLevels[i + 1];
                return true;
            }
        }
        return false;
    }

    if (m_averageRenderTimeMs < FastFrameThresholdMs) {
        ++m_fastFrameCount;
        m_slowFrameCount = 0;
        if (m_fastFrameCount < FastFramesBeforeUpgrade) return false;
        m_fastFrameCount = 0;
        for (int i = 1; i < static_cast<int>(std::size(ResolutionLevels)); ++i) {
            if (qAbs(m_resolutionScale - ResolutionLevels[i]) < 1e-6) {
                m_resolutionScale = ResolutionLevels[i - 1];
                return true;
            }
        }
        return false;
    }

    m_slowFrameCount = 0;
    m_fastFrameCount = 0;
    return false;
}

void AdaptiveRenderQualityController::reset()
{
    m_resolutionScale = 1.0;
    m_averageRenderTimeMs = 0.0;
    m_sampleCount = 0;
    m_slowFrameCount = 0;
    m_fastFrameCount = 0;
}

} // namespace Terrain3D
