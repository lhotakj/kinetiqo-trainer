#include "softwarerenderer.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <limits>
#include <iterator>
#include <mutex>
#include <QtMath>

namespace Terrain3D {
namespace {

using ProjectedVertex = SoftwareRenderScratch::ProjectedVertex;
using CameraVertex = SoftwareRenderScratch::CameraVertex;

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
                    previous.elevation + (current.elevation - previous.elevation) * t,
                    previous.u + (current.u - previous.u) * t,
                    previous.v + (current.v - previous.v) * t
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

struct TextureVertex {
    double x = 0.0;
    double y = 0.0;
    double invZ = 0.0;
    double uOverZ = 0.0;
    double vOverZ = 0.0;
};

inline QImage loadSingleTexture(const QString &overrideDir, const QString &filename)
{
    if (!overrideDir.isEmpty()) {
        const QString customPath = QDir(overrideDir).filePath(filename);
        if (QFileInfo::exists(customPath)) {
            QImage img(customPath);
            if (!img.isNull()) return img.convertToFormat(QImage::Format_ARGB32);
        }
    }
    QImage bundled(QStringLiteral(":/textures/") + filename);
    return bundled.isNull() ? QImage{} : bundled.convertToFormat(QImage::Format_ARGB32);
}

void computeWorldUv(const QVector3D &p, MeshMaterial material,
                    const QVector3D &normal, double *u, double *v)
{
    if (material == MeshMaterial::Building ||
        material == MeshMaterial::BuildingCream ||
        material == MeshMaterial::BuildingPeach ||
        material == MeshMaterial::BuildingSage ||
        material == MeshMaterial::BuildingOchre) {
        // Project along the true horizontal wall tangent so angled walls
        // keep un-squashed windows at exact architectural scale.
        const double tLen = std::hypot(normal.x(), normal.y());
        const double tx = tLen > 1e-5 ? (-normal.y() / tLen) : 1.0;
        const double ty = tLen > 1e-5 ? (normal.x() / tLen) : 0.0;
        *u = (p.x() * tx + p.y() * ty) / 10.0;
        *v = -p.z() / 6.2;
        return;
    }
    if (material == MeshMaterial::TreeTrunk) {
        const double tLen = std::hypot(normal.x(), normal.y());
        const double tx = tLen > 1e-5 ? (-normal.y() / tLen) : 1.0;
        const double ty = tLen > 1e-5 ? (normal.x() / tLen) : 0.0;
        *u = (p.x() * tx + p.y() * ty) / 2.0;
        *v = -p.z() / 3.5;
        return;
    }
    double scale = 28.0;
    switch (material) {
    case MeshMaterial::Road: scale = 6.0; break;
    case MeshMaterial::RoadGravel:
    case MeshMaterial::RoadShoulder: scale = 5.0; break;
    case MeshMaterial::RoadDirt:
    case MeshMaterial::RoadDitch: scale = 6.0; break;
    case MeshMaterial::Field: scale = 22.0; break;
    case MeshMaterial::Vegetation: scale = 18.0; break;
    case MeshMaterial::BuildingRoof:
    case MeshMaterial::BuildingRoofSlate: scale = 7.0; break;
    case MeshMaterial::Water: scale = 16.0; break;
    case MeshMaterial::Rock: scale = 10.0; break;
    case MeshMaterial::TreeConifer: scale = 4.5; break;
    case MeshMaterial::TreeBroadleaf:
    case MeshMaterial::Bush: scale = 4.2; break;
    default: scale = 28.0; break;
    }
    *u = p.x() / scale;
    *v = p.y() / scale;
}

void rasterizeTexturedTriangle(QImage *image, QVector<float> *depthBuffer,
                               const ProjectedVertex &a, const ProjectedVertex &b,
                               const ProjectedVertex &c,
                               double ua, double va, double ub, double vb, double uc, double vc,
                               const QImage &texture,
                               double shadeR, double shadeG, double shadeB,
                               double fogFactor, const QColor &fogColor,
                               bool perspectiveCorrect)
{
    const int width = image->width();
    const int height = image->height();
    if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(a.depth) ||
        !std::isfinite(b.x) || !std::isfinite(b.y) || !std::isfinite(b.depth) ||
        !std::isfinite(c.x) || !std::isfinite(c.y) || !std::isfinite(c.depth))
        return;
    const double area = edge(a.x, a.y, b.x, b.y, c.x, c.y);
    if (!std::isfinite(area) || qAbs(area) < 1e-9) return;
    const double triangleMinX = qMin(a.x, qMin(b.x, c.x));
    const double triangleMaxX = qMax(a.x, qMax(b.x, c.x));
    const double triangleMinY = qMin(a.y, qMin(b.y, c.y));
    const double triangleMaxY = qMax(a.y, qMax(b.y, c.y));
    if (triangleMaxX < 0.0 || triangleMinX > width - 1.0 ||
        triangleMaxY < 0.0 || triangleMinY > height - 1.0) return;
    const int minX = static_cast<int>(std::floor(qBound(0.0, triangleMinX, static_cast<double>(width - 1))));
    const int maxX = static_cast<int>(std::ceil(qBound(0.0, triangleMaxX, static_cast<double>(width - 1))));
    const int minY = static_cast<int>(std::floor(qBound(0.0, triangleMinY, static_cast<double>(height - 1))));
    const int maxY = static_cast<int>(std::ceil(qBound(0.0, triangleMaxY, static_cast<double>(height - 1))));
    const int tw = texture.width();
    const int th = texture.height();
    const bool pow2W = (tw & (tw - 1)) == 0;
    const bool pow2H = (th & (th - 1)) == 0;
    const int maskW = tw - 1;
    const int maskH = th - 1;
    const double fr = fogColor.red();
    const double fg = fogColor.green();
    const double fb = fogColor.blue();
    const double sR = qBound(0.22, shadeR, 1.28);
    const double sG = qBound(0.22, shadeG, 1.28);
    const double sB = qBound(0.22, shadeB, 1.28);

    const double uza = perspectiveCorrect ? ua * a.depth : ua;
    const double vza = perspectiveCorrect ? va * a.depth : va;
    const double uzb = perspectiveCorrect ? ub * b.depth : ub;
    const double vzb = perspectiveCorrect ? vb * b.depth : vb;
    const double uzc = perspectiveCorrect ? uc * c.depth : uc;
    const double vzc = perspectiveCorrect ? vc * c.depth : vc;
    const double invArea = 1.0 / area;

    for (int y = minY; y <= maxY; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(image->scanLine(y));
        const double py = y + 0.5;
        for (int x = minX; x <= maxX; ++x) {
            const double px = x + 0.5;
            const double wa = edge(b.x, b.y, c.x, c.y, px, py) * invArea;
            const double wb = edge(c.x, c.y, a.x, a.y, px, py) * invArea;
            const double wc = 1.0 - wa - wb;
            if (wa < -1e-8 || wb < -1e-8 || wc < -1e-8) continue;
            const float depth = static_cast<float>(wa * a.depth + wb * b.depth + wc * c.depth);
            const int index = y * width + x;
            if (depth <= depthBuffer->at(index)) continue;
            (*depthBuffer)[index] = depth;
            double u = wa * uza + wb * uzb + wc * uzc;
            double v = wa * vza + wb * vzb + wc * vzc;
            if (perspectiveCorrect && depth > 1e-8F) {
                u /= depth;
                v /= depth;
            }
            u -= std::floor(u);
            v -= std::floor(v);
            // Bilinear texture filtering for smooth close-up asphalt, facades and grass.
            const double fx = u * tw - 0.5;
            const double fy = v * th - 0.5;
            const int ix = static_cast<int>(std::floor(fx));
            const int iy = static_cast<int>(std::floor(fy));
            const double tx = fx - ix;
            const double ty = fy - iy;
            const int x0 = pow2W ? (ix & maskW) : ((ix % tw + tw) % tw);
            const int x1 = pow2W ? ((ix + 1) & maskW) : ((x0 + 1) % tw);
            const int y0 = pow2H ? (iy & maskH) : ((iy % th + th) % th);
            const int y1 = pow2H ? ((iy + 1) & maskH) : ((y0 + 1) % th);
            const QRgb *row0 = reinterpret_cast<const QRgb *>(texture.constScanLine(y0));
            const QRgb *row1 = reinterpret_cast<const QRgb *>(texture.constScanLine(y1));
            const QRgb c00 = row0[x0], c10 = row0[x1], c01 = row1[x0], c11 = row1[x1];
            const double w00 = (1.0 - tx) * (1.0 - ty);
            const double w10 = tx * (1.0 - ty);
            const double w01 = (1.0 - tx) * ty;
            const double w11 = tx * ty;
            double r = (qRed(c00) * w00 + qRed(c10) * w10 + qRed(c01) * w01 + qRed(c11) * w11) * sR;
            double g = (qGreen(c00) * w00 + qGreen(c10) * w10 + qGreen(c01) * w01 + qGreen(c11) * w11) * sG;
            double bl = (qBlue(c00) * w00 + qBlue(c10) * w10 + qBlue(c01) * w01 + qBlue(c11) * w11) * sB;
            if (fogFactor > 0.0) {
                r += (fr - r) * fogFactor;
                g += (fg - g) * fogFactor;
                bl += (fb - bl) * fogFactor;
            }
            line[x] = qRgba(qBound(0, qRound(r), 255),
                            qBound(0, qRound(g), 255),
                            qBound(0, qRound(bl), 255), 255);
        }
    }
}

void rasterizeTriangle(QImage *image, QVector<float> *depthBuffer,
                       const ProjectedVertex &a, const ProjectedVertex &b,
                       const ProjectedVertex &c, const QColor &color)
{
    const int width = image->width();
    const int height = image->height();
    if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(a.depth) ||
        !std::isfinite(b.x) || !std::isfinite(b.y) || !std::isfinite(b.depth) ||
        !std::isfinite(c.x) || !std::isfinite(c.y) || !std::isfinite(c.depth))
        return;
    const double area = edge(a.x, a.y, b.x, b.y, c.x, c.y);
    if (!std::isfinite(area) || qAbs(area) < 1e-9) return;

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

void TerrainTextureAtlas::ensureLoaded(const QString &overrideDirectory)
{
    if (initialized && loadedOverridePath == overrideDirectory) return;
    asphalt = loadSingleTexture(overrideDirectory, QStringLiteral("asphalt_road.png"));
    gravel = loadSingleTexture(overrideDirectory, QStringLiteral("gravel_road.png"));
    dirt = loadSingleTexture(overrideDirectory, QStringLiteral("dirt_trail.png"));
    grass = loadSingleTexture(overrideDirectory, QStringLiteral("grass_meadow.png"));
    field = loadSingleTexture(overrideDirectory, QStringLiteral("field_crop.png"));
    forestFloor = loadSingleTexture(overrideDirectory, QStringLiteral("forest_floor.png"));
    rock = loadSingleTexture(overrideDirectory, QStringLiteral("rock_cliff.png"));
    buildingFacade = loadSingleTexture(overrideDirectory, QStringLiteral("building_facade.png"));
    buildingRoof = loadSingleTexture(overrideDirectory, QStringLiteral("building_roof.png"));
    water = loadSingleTexture(overrideDirectory, QStringLiteral("water_surface.png"));
    treeBark = loadSingleTexture(overrideDirectory, QStringLiteral("tree_bark.png"));
    foliageConifer = loadSingleTexture(overrideDirectory, QStringLiteral("foliage_conifer.png"));
    foliageBroadleaf = loadSingleTexture(overrideDirectory, QStringLiteral("foliage_broadleaf.png"));
    loadedOverridePath = overrideDirectory;
    initialized = true;
}

int TerrainTextureAtlas::loadedCount() const
{
    int count = 0;
    for (const QImage *img : {&asphalt, &gravel, &dirt, &grass, &field,
                              &forestFloor, &rock, &buildingFacade, &buildingRoof, &water,
                              &treeBark, &foliageConifer, &foliageBroadleaf}) {
        if (!img->isNull()) ++count;
    }
    return count;
}

const QImage *TerrainTextureAtlas::forMaterial(MeshMaterial material, bool steepRock) const
{
    switch (material) {
    case MeshMaterial::Terrain: return steepRock ? (rock.isNull() ? nullptr : &rock) : (grass.isNull() ? nullptr : &grass);
    case MeshMaterial::Road: return asphalt.isNull() ? nullptr : &asphalt;
    case MeshMaterial::RoadGravel:
    case MeshMaterial::RoadShoulder: return gravel.isNull() ? nullptr : &gravel;
    case MeshMaterial::RoadDirt:
    case MeshMaterial::RoadDitch: return dirt.isNull() ? nullptr : &dirt;
    case MeshMaterial::Field: return field.isNull() ? nullptr : &field;
    case MeshMaterial::Vegetation: return forestFloor.isNull() ? nullptr : &forestFloor;
    case MeshMaterial::Building:
    case MeshMaterial::BuildingCream:
    case MeshMaterial::BuildingPeach:
    case MeshMaterial::BuildingSage:
    case MeshMaterial::BuildingOchre: return buildingFacade.isNull() ? nullptr : &buildingFacade;
    case MeshMaterial::BuildingRoof:
    case MeshMaterial::BuildingRoofSlate: return buildingRoof.isNull() ? nullptr : &buildingRoof;
    case MeshMaterial::Water: return water.isNull() ? nullptr : &water;
    case MeshMaterial::Rock: return rock.isNull() ? nullptr : &rock;
    case MeshMaterial::TreeTrunk: return treeBark.isNull() ? nullptr : &treeBark;
    case MeshMaterial::TreeConifer: return foliageConifer.isNull() ? nullptr : &foliageConifer;
    case MeshMaterial::TreeBroadleaf:
    case MeshMaterial::Bush: return foliageBroadleaf.isNull() ? nullptr : &foliageBroadleaf;
    default: return nullptr;
    }
}

QImage SoftwareTerrainRenderer::render(const TerrainMesh &mesh, const QSize &size,
                                       const SoftwareRenderOptions &options,
                                       SoftwareRenderScratch *scratch,
                                       SoftwareRenderStats *stats)
{
    if (stats) *stats = {};
    QElapsedTimer frameTimer;
    if (stats) frameTimer.start();
    constexpr qint64 MaximumFramebufferPixels = 4LL * 1024LL * 1024LL;
    if (!mesh.isValid() || size.width() < 2 || size.height() < 2 ||
        static_cast<qint64>(size.width()) * size.height() > MaximumFramebufferPixels ||
        !std::isfinite(options.verticalScale) || options.verticalScale <= 0.0) return {};
    QImage image(size, QImage::Format_ARGB32);
    if (options.enableAtmosphere && options.usePerspectiveCamera) {
        const int h = size.height();
        for (int y = 0; y < h; ++y) {
            const double t = h > 1 ? static_cast<double>(y) / (h - 1) : 0.0;
            const double blend = qBound(0.0, t * 1.4, 1.0);
            const QRgb rowColor = qRgb(
                qRound(options.skyZenith.red() + (options.skyHorizon.red() - options.skyZenith.red()) * blend),
                qRound(options.skyZenith.green() + (options.skyHorizon.green() - options.skyZenith.green()) * blend),
                qRound(options.skyZenith.blue() + (options.skyHorizon.blue() - options.skyZenith.blue()) * blend));
            QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            std::fill(line, line + size.width(), rowColor);
        }
    } else {
        image.fill(options.background);
    }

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
    SoftwareRenderScratch localScratch;
    SoftwareRenderScratch &buf = scratch ? *scratch : localScratch;
    QVector<ProjectedVertex> &projected = buf.projected;
    QVector<CameraVertex> &cameraSpace = buf.cameraSpace;
    projected.clear();
    cameraSpace.clear();
    if (projected.capacity() < mesh.vertices.size()) projected.reserve(mesh.vertices.size());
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
        if (cameraSpace.capacity() < mesh.vertices.size()) cameraSpace.reserve(mesh.vertices.size());
        for (const QVector3D &vertex : mesh.vertices) {
            const QVector3D relative = vertex - options.cameraPosition;
            cameraSpace.append({
                QVector3D::dotProduct(relative, right),
                QVector3D::dotProduct(relative, cameraUp),
                QVector3D::dotProduct(relative, forward),
                vertex.z(),
                0.0,
                0.0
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

    const qsizetype pixelCount = static_cast<qsizetype>(size.width()) * size.height();
    QVector<float> &depthBuffer = buf.depthBuffer;
    if (depthBuffer.size() != pixelCount) depthBuffer.resize(pixelCount);
    std::fill(depthBuffer.begin(), depthBuffer.end(), -std::numeric_limits<float>::max());
    static TerrainTextureAtlas sharedAtlas;
    static std::mutex atlasMutex;
    if (options.enableTextures) {
        std::lock_guard<std::mutex> lock(atlasMutex);
        sharedAtlas.ensureLoaded(options.texturePackPath);
    }
    QVector3D light = options.lightDirection;
    if (light.lengthSquared() < 1e-8F) light = QVector3D(0.0F, 0.0F, 1.0F);
    light.normalize();
    if (stats) stats->totalTriangles = mesh.triangleCount();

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
                           cc.depth * tangent - cc.y)) {
                if (stats) ++stats->frustumCulledTriangles;
                continue;
            }
        }
        QVector3D normal = QVector3D::crossProduct(vb - va, vc - va);
        if (normal.lengthSquared() < 1e-10F) {
            if (stats) ++stats->degenerateSkippedTriangles;
            continue;
        }
        normal.normalize();
        if (normal.z() < 0.0F) normal = -normal;
        const double illumination = qMax(0.0, QVector3D::dotProduct(normal, light));
        // Warm directional sun key + cool sky hemisphere fill + subtle slope AO.
        const quint8 material = mesh.triangleMaterials.isEmpty()
            ? static_cast<quint8>(MeshMaterial::Terrain)
            : mesh.triangleMaterials.at(i / 3);
        const MeshMaterial matEnum = static_cast<MeshMaterial>(material);
        const double skyFactor = qBound(0.0, static_cast<double>(normal.z()), 1.0);
        const double slopeAo = 0.86 + 0.14 * skyFactor;
        const bool isFoliage = (matEnum == MeshMaterial::TreeConifer ||
                                matEnum == MeshMaterial::TreeBroadleaf ||
                                matEnum == MeshMaterial::Bush);
        const bool isBuildingWall = (matEnum == MeshMaterial::Building ||
                                     matEnum == MeshMaterial::BuildingCream ||
                                     matEnum == MeshMaterial::BuildingPeach ||
                                     matEnum == MeshMaterial::BuildingSage ||
                                     matEnum == MeshMaterial::BuildingOchre);
        const bool isRock = (matEnum == MeshMaterial::Rock);
        const double sunKey = illumination * (isFoliage ? 0.68 : 0.74);
        const double hemiAmb = (isBuildingWall ? 0.50 : isRock ? 0.42 : isFoliage ? 0.38 : 0.28) + 0.22 * skyFactor;
        double tintR = 1.0, tintG = 1.0, tintB = 1.0;
        if (matEnum == MeshMaterial::BuildingCream) { tintR = 1.06; tintG = 1.04; tintB = 0.98; }
        else if (matEnum == MeshMaterial::BuildingPeach) { tintR = 1.12; tintG = 0.88; tintB = 0.76; }
        else if (matEnum == MeshMaterial::BuildingSage) { tintR = 0.86; tintG = 1.00; tintB = 0.90; }
        else if (matEnum == MeshMaterial::BuildingOchre) { tintR = 1.10; tintG = 0.98; tintB = 0.70; }
        else if (matEnum == MeshMaterial::BuildingRoofSlate) { tintR = 0.42; tintG = 0.56; tintB = 0.76; }
        else if (isRock) { tintR = 1.16; tintG = 1.12; tintB = 1.04; }
        const double shadeR = (hemiAmb * (isBuildingWall ? 0.98 : 0.88) + sunKey * 1.06) * slopeAo * tintR;
        const double shadeG = (hemiAmb * (isBuildingWall ? 0.98 : 0.94) + sunKey * 1.02) * slopeAo * tintG;
        const double shadeB = (hemiAmb * (isBuildingWall ? 1.00 : 1.06) + sunKey * 0.96) * slopeAo * tintB;
        const bool steepRock = (normal.z() < 0.45F);
        const double averageElevation = (static_cast<double>(va.z()) +
                                         static_cast<double>(vb.z()) +
                                         static_cast<double>(vc.z())) / 3.0;
        QColor color;
        switch (matEnum) {
        case MeshMaterial::Terrain:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 steepRock ? options.rockColor : options.lowland,
                                 steepRock ? options.rockColor.lighter(115) : options.highland,
                                 illumination);
            break;
        case MeshMaterial::Road:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.roadColor, options.roadColor, illumination);
            break;
        case MeshMaterial::Building:
        case MeshMaterial::BuildingCream:
        case MeshMaterial::BuildingPeach:
        case MeshMaterial::BuildingSage:
        case MeshMaterial::BuildingOchre:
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
        case MeshMaterial::RoadShoulder:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.roadShoulderColor, options.roadShoulderColor, illumination);
            break;
        case MeshMaterial::RoadMarking:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.roadMarkingColor, options.roadMarkingColor, qMax(0.75, illumination));
            break;
        case MeshMaterial::Field:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.fieldLowland, options.fieldHighland, illumination);
            break;
        case MeshMaterial::BuildingRoof:
        case MeshMaterial::BuildingRoofSlate:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 matEnum == MeshMaterial::BuildingRoofSlate
                                     ? QColor(72, 78, 86) : options.buildingRoofColor,
                                 matEnum == MeshMaterial::BuildingRoofSlate
                                     ? QColor(88, 94, 104) : options.buildingRoofColor,
                                 illumination);
            break;
        case MeshMaterial::RoadGravel:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.roadGravelColor, options.roadGravelColor, illumination);
            break;
        case MeshMaterial::RoadDirt:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.roadDirtColor, options.roadDirtColor, illumination);
            break;
        case MeshMaterial::RoadEdgeLine:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.roadEdgeLineColor, options.roadEdgeLineColor, qMax(0.8, illumination));
            break;
        case MeshMaterial::RoadDitch:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.roadDitchColor, options.roadDitchColor, illumination);
            break;
        case MeshMaterial::TreeTrunk:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.treeTrunkColor, options.treeTrunkColor, illumination);
            break;
        case MeshMaterial::TreeConifer:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.treeConiferColor, options.treeConiferColor.lighter(118), illumination);
            break;
        case MeshMaterial::TreeBroadleaf:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.treeBroadleafColor, options.treeBroadleafColor.lighter(118), illumination);
            break;
        case MeshMaterial::Bush:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.bushColor, options.bushColor.lighter(115), illumination);
            break;
        case MeshMaterial::Rock:
            color = terrainColor(averageElevation, minElevation, maxElevation,
                                 options.rockColor, options.rockColor.lighter(118), illumination);
            break;
        }
        const QImage *tex = nullptr;
        if (options.enableTextures) {
            std::lock_guard<std::mutex> lock(atlasMutex);
            tex = sharedAtlas.forMaterial(matEnum, steepRock);
        }
        if (options.usePerspectiveCamera) {
            const CameraVertex &ca = cameraSpace.at(ia);
            const CameraVertex &cb = cameraSpace.at(ib);
            const CameraVertex &cc = cameraSpace.at(ic);
            double fogFactor = 0.0;
            if (options.enableAtmosphere &&
                std::isfinite(options.fogStartMeters) && std::isfinite(options.fogEndMeters) &&
                options.fogEndMeters > options.fogStartMeters) {
                const double avgDepth = (ca.depth + cb.depth + cc.depth) / 3.0;
                fogFactor = qBound(
                    0.0, (avgDepth - options.fogStartMeters) /
                             (options.fogEndMeters - options.fogStartMeters), 1.0);
                if (fogFactor > 0.0 && !tex) {
                    color.setRed(qRound(color.red() + (options.fogColor.red() - color.red()) * fogFactor));
                    color.setGreen(qRound(color.green() + (options.fogColor.green() - color.green()) * fogFactor));
                    color.setBlue(qRound(color.blue() + (options.fogColor.blue() - color.blue()) * fogFactor));
                }
            }
            const bool crossesNear = ca.depth < NearPlaneMeters ||
                cb.depth < NearPlaneMeters || cc.depth < NearPlaneMeters;
            if (!crossesNear) {
                const ProjectedVertex pa = projectCameraVertex(ca, size, focalLength);
                const ProjectedVertex pb = projectCameraVertex(cb, size, focalLength);
                const ProjectedVertex pc = projectCameraVertex(cc, size, focalLength);
                if (tex) {
                    double ua = 0.0, vaU = 0.0, ub = 0.0, vbU = 0.0, uc = 0.0, vcU = 0.0;
                    computeWorldUv(va, matEnum, normal, &ua, &vaU);
                    computeWorldUv(vb, matEnum, normal, &ub, &vbU);
                    computeWorldUv(vc, matEnum, normal, &uc, &vcU);
                    rasterizeTexturedTriangle(&image, &depthBuffer, pa, pb, pc,
                                              ua, vaU, ub, vbU, uc, vcU,
                                              *tex, shadeR, shadeG, shadeB,
                                              fogFactor, options.fogColor, true);
                } else {
                    rasterizeTriangle(&image, &depthBuffer, pa, pb, pc, color);
                }
                if (stats) ++stats->rasterizedTriangles;
                continue;
            }
            // Clip each triangle in camera space with linearly interpolated UVs
            // so near-plane triangles remain fully textured (never flat solid walls/slabs).
            if (stats) ++stats->nearPlaneClips;
            CameraVertex caUv = ca, cbUv = cb, ccUv = cc;
            if (tex) {
                computeWorldUv(va, matEnum, normal, &caUv.u, &caUv.v);
                computeWorldUv(vb, matEnum, normal, &cbUv.u, &cbUv.v);
                computeWorldUv(vc, matEnum, normal, &ccUv.u, &ccUv.v);
            }
            const QVector<CameraVertex> clipped = clipAgainstNearPlane(
                {caUv, cbUv, ccUv}, NearPlaneMeters);
            if (clipped.size() < 3) continue;
            // Recompute fog from the clipped vertices so triangles extending
            // behind the camera never snap to an artificially close fog band.
            double clippedFogFactor = 0.0;
            if (options.enableAtmosphere &&
                std::isfinite(options.fogStartMeters) && std::isfinite(options.fogEndMeters) &&
                options.fogEndMeters > options.fogStartMeters) {
                double sumDepth = 0.0;
                for (const CameraVertex &cv : clipped) sumDepth += cv.depth;
                const double clippedAvgDepth = sumDepth / static_cast<double>(clipped.size());
                clippedFogFactor = qBound(
                    0.0, (clippedAvgDepth - options.fogStartMeters) /
                             (options.fogEndMeters - options.fogStartMeters), 1.0);
            }
            const CameraVertex &c0 = clipped.constFirst();
            const ProjectedVertex first = projectCameraVertex(c0, size, focalLength);
            for (qsizetype corner = 1; corner + 1 < clipped.size(); ++corner) {
                const CameraVertex &c1 = clipped.at(corner);
                const CameraVertex &c2 = clipped.at(corner + 1);
                const ProjectedVertex second = projectCameraVertex(c1, size, focalLength);
                const ProjectedVertex third = projectCameraVertex(c2, size, focalLength);
                if (tex) {
                    rasterizeTexturedTriangle(&image, &depthBuffer, first, second, third,
                                              c0.u, c0.v, c1.u, c1.v, c2.u, c2.v,
                                              *tex, shadeR, shadeG, shadeB,
                                              clippedFogFactor, options.fogColor, true);
                } else {
                    rasterizeTriangle(&image, &depthBuffer, first, second, third, color);
                }
                if (stats) ++stats->rasterizedTriangles;
            }
        } else {
            const ProjectedVertex &a = projected.at(ia);
            const ProjectedVertex &b = projected.at(ib);
            const ProjectedVertex &c = projected.at(ic);
            if (!a.visible || !b.visible || !c.visible) continue;
            if (tex) {
                double ua = 0.0, vaU = 0.0, ub = 0.0, vbU = 0.0, uc = 0.0, vcU = 0.0;
                computeWorldUv(va, matEnum, normal, &ua, &vaU);
                computeWorldUv(vb, matEnum, normal, &ub, &vbU);
                computeWorldUv(vc, matEnum, normal, &uc, &vcU);
                rasterizeTexturedTriangle(&image, &depthBuffer, a, b, c,
                                          ua, vaU, ub, vbU, uc, vcU,
                                          *tex, shadeR, shadeG, shadeB,
                                          0.0, options.fogColor, false);
            } else {
                rasterizeTriangle(&image, &depthBuffer, a, b, c, color);
            }
            if (stats) ++stats->rasterizedTriangles;
        }
    }
    if (stats) stats->renderTimeMs = frameTimer.elapsed();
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
