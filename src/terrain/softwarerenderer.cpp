#include "softwarerenderer.h"

#include <QVector>
#include <algorithm>
#include <cmath>
#include <limits>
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

void rasterizeTriangle(QImage *image, QVector<float> *depthBuffer,
                       const ProjectedVertex &a, const ProjectedVertex &b,
                       const ProjectedVertex &c, const QColor &color)
{
    const int width = image->width();
    const int height = image->height();
    const double area = edge(a.x, a.y, b.x, b.y, c.x, c.y);
    if (qAbs(area) < 1e-9) return;

    const int minX = qBound(0, qFloor(qMin(a.x, qMin(b.x, c.x))), width - 1);
    const int maxX = qBound(0, qCeil(qMax(a.x, qMax(b.x, c.x))), width - 1);
    const int minY = qBound(0, qFloor(qMin(a.y, qMin(b.y, c.y))), height - 1);
    const int maxY = qBound(0, qCeil(qMax(a.y, qMax(b.y, c.y))), height - 1);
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
    projected.reserve(mesh.vertices.size());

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
        const double focalLength = 0.5 * size.height() /
            std::tan(qDegreesToRadians(options.fieldOfViewDegrees) * 0.5);
        constexpr double NearPlaneMeters = 0.1;
        for (const QVector3D &vertex : mesh.vertices) {
            const QVector3D relative = vertex - options.cameraPosition;
            const double depth = QVector3D::dotProduct(relative, forward);
            if (depth <= NearPlaneMeters) {
                projected.append({0.0, 0.0, 0.0, vertex.z(), false});
                continue;
            }
            const double cameraX = QVector3D::dotProduct(relative, right);
            const double cameraY = QVector3D::dotProduct(relative, cameraUp);
            const double inverseDepth = 1.0 / depth;
            projected.append({
                size.width() * 0.5 + cameraX * focalLength * inverseDepth,
                size.height() * 0.5 - cameraY * focalLength * inverseDepth,
                inverseDepth,
                vertex.z(),
                true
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
        const ProjectedVertex &a = projected.at(mesh.indices.at(i));
        const ProjectedVertex &b = projected.at(mesh.indices.at(i + 1));
        const ProjectedVertex &c = projected.at(mesh.indices.at(i + 2));
        if (!a.visible || !b.visible || !c.visible) continue;
        const QVector3D va = mesh.vertices.at(mesh.indices.at(i));
        const QVector3D vb = mesh.vertices.at(mesh.indices.at(i + 1));
        const QVector3D vc = mesh.vertices.at(mesh.indices.at(i + 2));
        QVector3D normal = QVector3D::crossProduct(vb - va, vc - va);
        if (normal.lengthSquared() < 1e-10F) continue;
        normal.normalize();
        if (normal.z() < 0.0F) normal = -normal;
        const double illumination = qMax(0.0, QVector3D::dotProduct(normal, light));
        const double averageElevation = (a.elevation + b.elevation + c.elevation) / 3.0;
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
                                 QColor(145, 133, 120), QColor(180, 166, 150), illumination);
            break;
        case MeshMaterial::Water:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 QColor(48, 112, 174), QColor(75, 156, 210), illumination);
            break;
        case MeshMaterial::Vegetation:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 QColor(55, 112, 63), QColor(91, 151, 83), illumination);
            break;
        case MeshMaterial::Landmark:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 QColor(184, 137, 65), QColor(226, 184, 104), illumination);
            break;
        }
        rasterizeTriangle(&image, &depthBuffer, a, b, c, color);
    }
    return image;
}

} // namespace Terrain3D
