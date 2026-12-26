#include "softwarerenderer.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QThread>
#include <QVector>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <iterator>
#include <mutex>
#include <thread>
#include <vector>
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

int clipAgainstNearPlaneStack(const CameraVertex input[3], double nearPlane,
                              CameraVertex output[6])
{
    int outCount = 0;
    CameraVertex previous = input[2];
    bool previousInside = previous.depth >= nearPlane;
    for (int i = 0; i < 3; ++i) {
        const CameraVertex &current = input[i];
        const bool currentInside = current.depth >= nearPlane;
        if (currentInside != previousInside) {
            const double denominator = current.depth - previous.depth;
            if (qAbs(denominator) > 1e-12 && outCount < 6) {
                const double t = qBound(0.0, (nearPlane - previous.depth) / denominator, 1.0);
                output[outCount++] = {
                    previous.x + (current.x - previous.x) * t,
                    previous.y + (current.y - previous.y) * t,
                    nearPlane,
                    previous.elevation + (current.elevation - previous.elevation) * t,
                    previous.u + (current.u - previous.u) * t,
                    previous.v + (current.v - previous.v) * t
                };
            }
        }
        if (currentInside && outCount < 6) output[outCount++] = current;
        previous = current;
        previousInside = currentInside;
    }
    return outCount;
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

struct PreparedTri {
    int minX = 0, maxX = 0, minY = 0, maxY = 0;
    float za = 0.0F, zb = 0.0F, zc = 0.0F;
    float dwaDx = 0.0F, dwaDy = 0.0F, dwbDx = 0.0F, dwbDy = 0.0F;
    float wa0 = 0.0F, wb0 = 0.0F;
    float uza = 0.0F, vza = 0.0F, uzb = 0.0F, vzb = 0.0F, uzc = 0.0F, vzc = 0.0F;
    const uchar *texBits = nullptr;
    qsizetype texStride = 0;
    int tw = 0, th = 0;
    bool pow2W = false, pow2H = false;
    bool perspectiveCorrect = false;
    bool useBilinear = false;
    float depthBias = 1.0F;
    float sR = 1.0F, sG = 1.0F, sB = 1.0F;
    float fFog = 0.0F, invFog = 1.0F, fogR = 0.0F, fogG = 0.0F, fogB = 0.0F;
    QRgb packedColor = 0;
};

bool prepareTriangle(int width, int height,
                     const ProjectedVertex &a, const ProjectedVertex &b,
                     const ProjectedVertex &c,
                     double ua, double va, double ub, double vb, double uc, double vc,
                     const QImage *texture, const uchar *texBits, qsizetype texStride,
                     double shadeR, double shadeG, double shadeB,
                     double fogFactor, const QColor &fogColor,
                     QRgb packedColor, bool perspectiveCorrect,
                     double minPixelExtent, float depthBias, PreparedTri *out)
{
    if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(a.depth) ||
        !std::isfinite(b.x) || !std::isfinite(b.y) || !std::isfinite(b.depth) ||
        !std::isfinite(c.x) || !std::isfinite(c.y) || !std::isfinite(c.depth))
        return false;
    const double area = edge(a.x, a.y, b.x, b.y, c.x, c.y);
    if (!std::isfinite(area) || qAbs(area) < 1e-9) return false;
    const double triMinX = qMin(a.x, qMin(b.x, c.x));
    const double triMaxX = qMax(a.x, qMax(b.x, c.x));
    const double triMinY = qMin(a.y, qMin(b.y, c.y));
    const double triMaxY = qMax(a.y, qMax(b.y, c.y));
    if (triMaxX < 0.0 || triMinX > width - 1.0 ||
        triMaxY < 0.0 || triMinY > height - 1.0) return false;
    // Sub-pixel culling skips invisible distant speckles cleanly.
    if ((triMaxX - triMinX) < minPixelExtent && (triMaxY - triMinY) < minPixelExtent)
        return false;

    PreparedTri t;
    t.minX = static_cast<int>(std::floor(qBound(0.0, triMinX, static_cast<double>(width - 1))));
    t.maxX = static_cast<int>(std::ceil(qBound(0.0, triMaxX, static_cast<double>(width - 1))));
    t.minY = static_cast<int>(std::floor(qBound(0.0, triMinY, static_cast<double>(height - 1))));
    t.maxY = static_cast<int>(std::ceil(qBound(0.0, triMaxY, static_cast<double>(height - 1))));
    t.za = static_cast<float>(a.depth);
    t.zb = static_cast<float>(b.depth);
    t.zc = static_cast<float>(c.depth);
    const double invArea = 1.0 / area;
    t.dwaDx = static_cast<float>((c.y - b.y) * invArea);
    t.dwaDy = static_cast<float>((b.x - c.x) * invArea);
    t.dwbDx = static_cast<float>((a.y - c.y) * invArea);
    t.dwbDy = static_cast<float>((c.x - a.x) * invArea);
    const double startPx = t.minX + 0.5;
    const double startPy = t.minY + 0.5;
    t.wa0 = static_cast<float>(edge(b.x, b.y, c.x, c.y, startPx, startPy) * invArea);
    t.wb0 = static_cast<float>(edge(c.x, c.y, a.x, a.y, startPx, startPy) * invArea);
    t.perspectiveCorrect = perspectiveCorrect;
    t.depthBias = depthBias;
    if (texture && texBits) {
        t.texBits = texBits;
        t.texStride = texStride;
        t.tw = texture->width();
        t.th = texture->height();
        t.pow2W = (t.tw & (t.tw - 1)) == 0;
        t.pow2H = (t.th & (t.th - 1)) == 0;
        t.uza = static_cast<float>(perspectiveCorrect ? ua * a.depth : ua);
        t.vza = static_cast<float>(perspectiveCorrect ? va * a.depth : va);
        t.uzb = static_cast<float>(perspectiveCorrect ? ub * b.depth : ub);
        t.vzb = static_cast<float>(perspectiveCorrect ? vb * b.depth : vb);
        t.uzc = static_cast<float>(perspectiveCorrect ? uc * c.depth : uc);
        t.vzc = static_cast<float>(perspectiveCorrect ? vc * c.depth : vc);
        t.sR = static_cast<float>(qBound(0.22, shadeR, 1.28));
        t.sG = static_cast<float>(qBound(0.22, shadeG, 1.28));
        t.sB = static_cast<float>(qBound(0.22, shadeB, 1.28));
        t.fFog = static_cast<float>(fogFactor);
        t.invFog = 1.0F - t.fFog;
        t.fogR = static_cast<float>(fogColor.red()) * t.fFog;
        t.fogG = static_cast<float>(fogColor.green()) * t.fFog;
        t.fogB = static_cast<float>(fogColor.blue()) * t.fFog;
        const float maxDepthTri = qMax(t.za, qMax(t.zb, t.zc));
        t.useBilinear = !perspectiveCorrect || (maxDepthTri > 0.0055F);
    } else {
        t.packedColor = packedColor;
    }
    *out = t;
    return true;
}

void rasterizePreparedBand(const std::vector<PreparedTri> &tris,
                           const std::vector<quint32> &bandIndices,
                           uchar *fbBits, qsizetype fbStride, int width,
                           float *depthPtr, int bandY0, int bandY1)
{
    for (quint32 ti : bandIndices) {
        const PreparedTri &t = tris[ti];
        const int yStart = qMax(t.minY, bandY0);
        const int yEnd = qMin(t.maxY, bandY1);
        const int dyOffset = yStart - t.minY;
        float waRow = t.wa0 + t.dwaDy * static_cast<float>(dyOffset);
        float wbRow = t.wb0 + t.dwbDy * static_cast<float>(dyOffset);
        if (t.texBits) {
            const int tw = t.tw, th = t.th;
            const int maskW = tw - 1, maskH = th - 1;
            const float fTw = static_cast<float>(tw), fTh = static_cast<float>(th);
            for (int y = yStart; y <= yEnd; ++y, waRow += t.dwaDy, wbRow += t.dwbDy) {
                QRgb *line = reinterpret_cast<QRgb *>(fbBits + static_cast<qsizetype>(y) * fbStride);
                float *zRow = depthPtr + static_cast<qsizetype>(y) * width;
                float wa = waRow;
                float wb = wbRow;
                for (int x = t.minX; x <= t.maxX; ++x, wa += t.dwaDx, wb += t.dwbDx) {
                    const float wc = 1.0F - wa - wb;
                    if (wa < -1e-5F || wb < -1e-5F || wc < -1e-5F) continue;
                    const float depth = wa * t.za + wb * t.zb + wc * t.zc;
                    const float testDepth = depth * t.depthBias;
                    if (testDepth <= zRow[x]) continue;
                    zRow[x] = testDepth;
                    float u = wa * t.uza + wb * t.uzb + wc * t.uzc;
                    float v = wa * t.vza + wb * t.vzb + wc * t.vzc;
                    if (t.perspectiveCorrect && depth > 1e-8F) {
                        const float invD = 1.0F / depth;
                        u *= invD;
                        v *= invD;
                    }
                    // Fast branchless fractional wrap avoids std::floor per pixel.
                    int ui = static_cast<int>(u);
                    if (u < 0.0F && static_cast<float>(ui) != u) --ui;
                    u -= static_cast<float>(ui);
                    int vi = static_cast<int>(v);
                    if (v < 0.0F && static_cast<float>(vi) != v) --vi;
                    v -= static_cast<float>(vi);
                    float r, g, bl;
                    if (t.useBilinear) {
                        const float fx = u * fTw - 0.5F;
                        const float fy = v * fTh - 0.5F;
                        int ix = static_cast<int>(fx);
                        if (fx < 0.0F && static_cast<float>(ix) != fx) --ix;
                        int iy = static_cast<int>(fy);
                        if (fy < 0.0F && static_cast<float>(iy) != fy) --iy;
                        const float tx = fx - static_cast<float>(ix);
                        const float ty = fy - static_cast<float>(iy);
                        const int x0 = t.pow2W ? (ix & maskW) : ((ix % tw + tw) % tw);
                        const int x1 = t.pow2W ? ((ix + 1) & maskW) : ((x0 + 1) % tw);
                        const int y0 = t.pow2H ? (iy & maskH) : ((iy % th + th) % th);
                        const int y1 = t.pow2H ? ((iy + 1) & maskH) : ((y0 + 1) % th);
                        const QRgb *row0 = reinterpret_cast<const QRgb *>(t.texBits + static_cast<qsizetype>(y0) * t.texStride);
                        const QRgb *row1 = reinterpret_cast<const QRgb *>(t.texBits + static_cast<qsizetype>(y1) * t.texStride);
                        const QRgb c00 = row0[x0], c10 = row0[x1], c01 = row1[x0], c11 = row1[x1];
                        const float w00 = (1.0F - tx) * (1.0F - ty);
                        const float w10 = tx * (1.0F - ty);
                        const float w01 = (1.0F - tx) * ty;
                        const float w11 = tx * ty;
                        r = (qRed(c00) * w00 + qRed(c10) * w10 + qRed(c01) * w01 + qRed(c11) * w11) * t.sR;
                        g = (qGreen(c00) * w00 + qGreen(c10) * w10 + qGreen(c01) * w01 + qGreen(c11) * w11) * t.sG;
                        bl = (qBlue(c00) * w00 + qBlue(c10) * w10 + qBlue(c01) * w01 + qBlue(c11) * w11) * t.sB;
                    } else {
                        const int ix = static_cast<int>(u * fTw);
                        const int iy = static_cast<int>(v * fTh);
                        const int txIdx = t.pow2W ? (ix & maskW) : ((ix % tw + tw) % tw);
                        const int tyIdx = t.pow2H ? (iy & maskH) : ((iy % th + th) % th);
                        const QRgb texel = reinterpret_cast<const QRgb *>(t.texBits + static_cast<qsizetype>(tyIdx) * t.texStride)[txIdx];
                        r = qRed(texel) * t.sR;
                        g = qGreen(texel) * t.sG;
                        bl = qBlue(texel) * t.sB;
                    }
                    if (t.fFog > 0.0F) {
                        r = r * t.invFog + t.fogR;
                        g = g * t.invFog + t.fogG;
                        bl = bl * t.invFog + t.fogB;
                    }
                    const int ir = r <= 0.0F ? 0 : (r >= 255.0F ? 255 : static_cast<int>(r + 0.5F));
                    const int ig = g <= 0.0F ? 0 : (g >= 255.0F ? 255 : static_cast<int>(g + 0.5F));
                    const int ib = bl <= 0.0F ? 0 : (bl >= 255.0F ? 255 : static_cast<int>(bl + 0.5F));
                    line[x] = 0xFF000000U | (static_cast<QRgb>(ir) << 16) | (static_cast<QRgb>(ig) << 8) | static_cast<QRgb>(ib);
                }
            }
        } else {
            for (int y = yStart; y <= yEnd; ++y, waRow += t.dwaDy, wbRow += t.dwbDy) {
                QRgb *line = reinterpret_cast<QRgb *>(fbBits + static_cast<qsizetype>(y) * fbStride);
                float *zRow = depthPtr + static_cast<qsizetype>(y) * width;
                float wa = waRow;
                float wb = wbRow;
                for (int x = t.minX; x <= t.maxX; ++x, wa += t.dwaDx, wb += t.dwbDx) {
                    const float wc = 1.0F - wa - wb;
                    if (wa < -1e-5F || wb < -1e-5F || wc < -1e-5F) continue;
                    const float depth = wa * t.za + wb * t.zb + wc * t.zc;
                    const float testDepth = depth * t.depthBias;
                    if (testDepth <= zRow[x]) continue;
                    zRow[x] = testDepth;
                    line[x] = t.packedColor;
                }
            }
        }
    }
}

void smoothEdgesBand(const uchar *srcBits, uchar *dstBits, qsizetype stride,
                     int width, int height, int y0, int y1)
{
    auto luma = [](QRgb c) {
        return (qRed(c) * 3 + qGreen(c) * 6 + qBlue(c));
    };
    const int ys = qMax(1, y0);
    const int ye = qMin(height - 2, y1);
    for (int y = ys; y <= ye; ++y) {
        const QRgb *prev = reinterpret_cast<const QRgb *>(srcBits + static_cast<qsizetype>(y - 1) * stride);
        const QRgb *curr = reinterpret_cast<const QRgb *>(srcBits + static_cast<qsizetype>(y) * stride);
        const QRgb *next = reinterpret_cast<const QRgb *>(srcBits + static_cast<qsizetype>(y + 1) * stride);
        QRgb *out = reinterpret_cast<QRgb *>(dstBits + static_cast<qsizetype>(y) * stride);
        out[0] = curr[0];
        out[width - 1] = curr[width - 1];
        for (int x = 1; x < width - 1; ++x) {
            const QRgb c = curr[x];
            const QRgb l = curr[x - 1], r = curr[x + 1];
            const QRgb u = prev[x], d = next[x];
            const int lc = luma(c);
            const int ll = luma(l), lr = luma(r);
            const int lu = luma(u), ld = luma(d);
            const int dx = qAbs(lr - ll);
            const int dy = qAbs(ld - lu);
            // Smooth only high-contrast diagonal/edge pixels (curves, road edge
            // lines, railings, rooflines) while keeping flat textures razor sharp.
            if (dx < 260 && dy < 260 &&
                qAbs(lc - (ll + lr + lu + ld) / 4) < 180) {
                out[x] = c;
                continue;
            }
            const QRgb n1 = (dx > dy) ? l : u;
            const QRgb n2 = (dx > dy) ? r : d;
            const int rr = (qRed(c) * 6 + qRed(n1) + qRed(n2)) >> 3;
            const int gg = (qGreen(c) * 6 + qGreen(n1) + qGreen(n2)) >> 3;
            const int bb = (qBlue(c) * 6 + qBlue(n1) + qBlue(n2)) >> 3;
            out[x] = 0xFF000000U | (static_cast<QRgb>(rr) << 16) | (static_cast<QRgb>(gg) << 8) | static_cast<QRgb>(bb);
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

    const double minElevation = mesh.minimum.z();
    const double maxElevation = mesh.maximum.z();
    SoftwareRenderScratch localScratch;
    SoftwareRenderScratch &buf = scratch ? *scratch : localScratch;
    QVector<ProjectedVertex> &projected = buf.projected;
    QVector<CameraVertex> &cameraSpace = buf.cameraSpace;
    projected.clear();
    cameraSpace.clear();
    if (projected.capacity() < mesh.vertices.size()) projected.reserve(mesh.vertices.size());
    double focalLength = 0.0;
    constexpr double NearPlaneMeters = 0.1;

    const int workerThreads = qBound(1, QThread::idealThreadCount(), 8);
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
        const qsizetype vCount = mesh.vertices.size();
        cameraSpace.resize(vCount);
        const QVector3D *const vSrc = mesh.vertices.constData();
        CameraVertex *const cDst = cameraSpace.data();
        const QVector3D camPos = options.cameraPosition;
        auto transformSlice = [vSrc, cDst, camPos, right, cameraUp, forward](qsizetype begin, qsizetype end) {
            for (qsizetype vi = begin; vi < end; ++vi) {
                const QVector3D rel = vSrc[vi] - camPos;
                cDst[vi] = {
                    static_cast<double>(QVector3D::dotProduct(rel, right)),
                    static_cast<double>(QVector3D::dotProduct(rel, cameraUp)),
                    static_cast<double>(QVector3D::dotProduct(rel, forward)),
                    static_cast<double>(vSrc[vi].z()),
                    0.0,
                    0.0
                };
            }
        };
        if (workerThreads > 1 && vCount >= 16384) {
            std::vector<std::thread> pool;
            pool.reserve(workerThreads - 1);
            const qsizetype chunk = (vCount + workerThreads - 1) / workerThreads;
            for (int t = 1; t < workerThreads; ++t) {
                const qsizetype b = t * chunk;
                if (b < vCount) pool.emplace_back(transformSlice, b, qMin(vCount, b + chunk));
            }
            transformSlice(0, qMin(vCount, chunk));
            for (auto &th : pool) th.join();
        } else {
            transformSlice(0, vCount);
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
    uchar *const fbBits = image.bits();
    const qsizetype fbStride = image.bytesPerLine();
    const int fbWidth = size.width();
    const int fbHeight = size.height();
    float *const depthPtr = depthBuffer.data();

    // Lock the texture atlas ONCE per frame instead of 500,000+ times inside
    // the triangle loop, caching raw image pointers and byte strides per material.
    static TerrainTextureAtlas sharedAtlas;
    static std::mutex atlasMutex;
    const QImage *texByMat[24] = {};
    const uchar *texBitsByMat[24] = {};
    qsizetype texStrideByMat[24] = {};
    const QImage *steepRockTex = nullptr;
    const uchar *steepRockBits = nullptr;
    qsizetype steepRockStride = 0;
    if (options.enableTextures) {
        std::lock_guard<std::mutex> lock(atlasMutex);
        sharedAtlas.ensureLoaded(options.texturePackPath);
        for (int m = 0; m < 24; ++m) {
            const QImage *t = sharedAtlas.forMaterial(static_cast<MeshMaterial>(m), false);
            texByMat[m] = t;
            if (t) {
                texBitsByMat[m] = t->constBits();
                texStrideByMat[m] = t->bytesPerLine();
            }
        }
        steepRockTex = sharedAtlas.forMaterial(MeshMaterial::Terrain, true);
        if (steepRockTex) {
            steepRockBits = steepRockTex->constBits();
            steepRockStride = steepRockTex->bytesPerLine();
        }
    }
    const double perspTanY = options.usePerspectiveCamera
        ? std::tan(qDegreesToRadians(options.fieldOfViewDegrees) * 0.5) : 0.0;
    const double perspTanX = perspTanY * static_cast<double>(fbWidth) / static_cast<double>(fbHeight);
    const bool hasAtmosphereFog = options.enableAtmosphere &&
        std::isfinite(options.fogStartMeters) && std::isfinite(options.fogEndMeters) &&
        options.fogEndMeters > options.fogStartMeters;
    const double invFogSpan = hasAtmosphereFog
        ? 1.0 / (options.fogEndMeters - options.fogStartMeters) : 0.0;
    const double farCullDepth = hasAtmosphereFog ? (options.fogEndMeters + 120.0) : 1e30;
    QVector3D light = options.lightDirection;
    if (light.lengthSquared() < 1e-8F) light = QVector3D(0.0F, 0.0F, 1.0F);
    light.normalize();
    if (stats) stats->totalTriangles = mesh.triangleCount();

    const QVector3D *const verts = mesh.vertices.constData();
    const quint32 *const idxs = mesh.indices.constData();
    const quint8 *const mats = mesh.triangleMaterials.isEmpty() ? nullptr : mesh.triangleMaterials.constData();
    const CameraVertex *const camVerts = cameraSpace.constData();
    const ProjectedVertex *const projVerts = projected.constData();
    const qsizetype indexCount = mesh.indices.size();

    // Pre-cull and pack visible triangles into a reusable compact vector, then
    // rasterize disjoint horizontal screen bands in parallel across CPU cores.
    thread_local std::vector<PreparedTri> preparedTris;
    preparedTris.clear();
    if (preparedTris.capacity() < static_cast<size_t>(qMin<qsizetype>(indexCount / 3, 65536)))
        preparedTris.reserve(static_cast<size_t>(qMin<qsizetype>(indexCount / 3, 65536)));

    for (qsizetype i = 0; i + 2 < indexCount; i += 3) {
        const quint32 ia = idxs[i];
        const quint32 ib = idxs[i + 1];
        const quint32 ic = idxs[i + 2];
        const quint8 material = mats ? mats[i / 3] : static_cast<quint8>(MeshMaterial::Terrain);
        const MeshMaterial matEnum = static_cast<MeshMaterial>(material);
        if (options.usePerspectiveCamera) {
            const CameraVertex &ca = camVerts[ia];
            const CameraVertex &cb = camVerts[ib];
            const CameraVertex &cc = camVerts[ic];
            if (options.enablePerspectiveFrustumCulling) {
                if ((ca.depth < NearPlaneMeters && cb.depth < NearPlaneMeters && cc.depth < NearPlaneMeters) ||
                    (ca.depth > farCullDepth && cb.depth > farCullDepth && cc.depth > farCullDepth) ||
                    (ca.x + ca.depth * perspTanX < 0.0 && cb.x + cb.depth * perspTanX < 0.0 && cc.x + cc.depth * perspTanX < 0.0) ||
                    (ca.depth * perspTanX - ca.x < 0.0 && cb.depth * perspTanX - cb.x < 0.0 && cc.depth * perspTanX - cc.x < 0.0) ||
                    (ca.y + ca.depth * perspTanY < 0.0 && cb.y + cb.depth * perspTanY < 0.0 && cc.y + cc.depth * perspTanY < 0.0) ||
                    (ca.depth * perspTanY - ca.y < 0.0 && cb.depth * perspTanY - cb.y < 0.0 && cc.depth * perspTanY - cc.y < 0.0)) {
                    if (stats) ++stats->frustumCulledTriangles;
                    continue;
                }
            }
            // Distant small-clutter LOD: skip tiny trunks/bushes/rocks beyond
            // 280 m while keeping full forest canopy domes visible to the horizon.
            if (matEnum == MeshMaterial::TreeTrunk || matEnum == MeshMaterial::Bush ||
                matEnum == MeshMaterial::Rock) {
                if (ca.depth > 220.0 && cb.depth > 220.0 && cc.depth > 220.0) {
                    if (stats) ++stats->frustumCulledTriangles;
                    continue;
                }
            }
            // Temporarily hide non-ground obstacles inside the camera lens/sightline.
            const bool isRemovableObstacle =
                matEnum == MeshMaterial::Building ||
                matEnum == MeshMaterial::BuildingCream ||
                matEnum == MeshMaterial::BuildingPeach ||
                matEnum == MeshMaterial::BuildingSage ||
                matEnum == MeshMaterial::BuildingOchre ||
                matEnum == MeshMaterial::BuildingRoof ||
                matEnum == MeshMaterial::BuildingRoofSlate ||
                matEnum == MeshMaterial::TreeTrunk ||
                matEnum == MeshMaterial::TreeConifer ||
                matEnum == MeshMaterial::TreeBroadleaf ||
                matEnum == MeshMaterial::Bush ||
                matEnum == MeshMaterial::Rock ||
                matEnum == MeshMaterial::Landmark;
            if (isRemovableObstacle) {
                const double avgX = (ca.x + cb.x + cc.x) * (1.0 / 3.0);
                const double avgY = (ca.y + cb.y + cc.y) * (1.0 / 3.0);
                const double avgD = (ca.depth + cb.depth + cc.depth) * (1.0 / 3.0);
                if ((avgX * avgX + avgY * avgY + avgD * avgD) < (2.6 * 2.6) ||
                    (avgD >= -0.8 && avgD <= 3.6 && (avgX * avgX + avgY * avgY) < (2.2 * 2.2))) {
                    if (stats) ++stats->frustumCulledTriangles;
                    continue;
                }
            }
        }
        const QVector3D &va = verts[ia];
        const QVector3D &vb = verts[ib];
        const QVector3D &vc = verts[ic];
        QVector3D normal = QVector3D::crossProduct(vb - va, vc - va);
        if (normal.lengthSquared() < 1e-10F) {
            if (stats) ++stats->degenerateSkippedTriangles;
            continue;
        }
        normal.normalize();
        if (normal.z() < 0.0F) normal = -normal;
        const double illumination = qMax(0.0, QVector3D::dotProduct(normal, light));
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
        const bool isRoadFeature = (matEnum == MeshMaterial::Road ||
                                    matEnum == MeshMaterial::RoadGravel ||
                                    matEnum == MeshMaterial::RoadDirt ||
                                    matEnum == MeshMaterial::RoadMarking ||
                                    matEnum == MeshMaterial::RoadEdgeLine);
        const float triDepthBias =
            (matEnum == MeshMaterial::RoadMarking || matEnum == MeshMaterial::RoadEdgeLine) ? 1.008F
            : (matEnum == MeshMaterial::Road || matEnum == MeshMaterial::RoadGravel || matEnum == MeshMaterial::RoadDirt) ? 1.0045F
            : (matEnum == MeshMaterial::RoadShoulder) ? 1.002F
            : 1.0F;
        const double minPixelExtent = isRoadFeature ? 0.25 : 0.65;
        const QImage *tex = nullptr;
        const uchar *texBits = nullptr;
        qsizetype texStride = 0;
        if (options.enableTextures && material < 24) {
            if (matEnum == MeshMaterial::Terrain && steepRock) {
                tex = steepRockTex;
                texBits = steepRockBits;
                texStride = steepRockStride;
            } else {
                tex = texByMat[material];
                texBits = texBitsByMat[material];
                texStride = texStrideByMat[material];
            }
        }
        QColor color;
        if (!tex) {
            const double averageElevation = (static_cast<double>(va.z()) +
                                             static_cast<double>(vb.z()) +
                                             static_cast<double>(vc.z())) * (1.0 / 3.0);
            switch (matEnum) {
            case MeshMaterial::Terrain:
                color = terrainColor(averageElevation, minElevation, maxElevation,
                                     steepRock ? options.rockColor : options.lowland,
                                     steepRock ? options.rockColor.lighter(115) : options.highland, illumination);
                break;
            case MeshMaterial::Road:
                color = terrainColor(averageElevation, minElevation, maxElevation, options.roadColor, options.roadColor, illumination);
                break;
            case MeshMaterial::Building:
            case MeshMaterial::BuildingCream:
            case MeshMaterial::BuildingPeach:
            case MeshMaterial::BuildingSage:
            case MeshMaterial::BuildingOchre:
                color = terrainColor(averageElevation, minElevation, maxElevation, options.buildingLowland, options.buildingHighland, illumination);
                break;
            case MeshMaterial::Water:
                color = terrainColor(averageElevation, minElevation, maxElevation, options.waterLowland, options.waterHighland, illumination);
                break;
            case MeshMaterial::Vegetation:
                color = terrainColor(averageElevation, minElevation, maxElevation, options.vegetationLowland, options.vegetationHighland, illumination);
                break;
            case MeshMaterial::Landmark:
                color = terrainColor(averageElevation, minElevation, maxElevation, options.landmarkLowland, options.landmarkHighland, illumination);
                break;
            case MeshMaterial::RoadShoulder:
                color = terrainColor(averageElevation, minElevation, maxElevation, options.roadShoulderColor, options.roadShoulderColor, illumination);
                break;
            case MeshMaterial::RoadMarking:
                color = terrainColor(averageElevation, minElevation, maxElevation, options.roadMarkingColor, options.roadMarkingColor, qMax(0.75, illumination));
                break;
            case MeshMaterial::Field:
                color = terrainColor(averageElevation, minElevation, maxElevation, options.fieldLowland, options.fieldHighland, illumination);
                break;
            case MeshMaterial::BuildingRoof:
            case MeshMaterial::BuildingRoofSlate:
                color = terrainColor(averageElevation, minElevation, maxElevation,
                                     matEnum == MeshMaterial::BuildingRoofSlate ? QColor(72, 78, 86) : options.buildingRoofColor,
                                     matEnum == MeshMaterial::BuildingRoofSlate ? QColor(88, 94, 104) : options.buildingRoofColor, illumination);
                break;
            case MeshMaterial::RoadGravel:
                color = terrainColor(averageElevation, minElevation, maxElevation, options.roadGravelColor, options.roadGravelColor, illumination);
                break;
            case MeshMaterial::RoadDirt:
                color = terrainColor(averageElevation, minElevation, maxElevation, options.roadDirtColor, options.roadDirtColor, illumination);
                break;
            case MeshMaterial::RoadEdgeLine:
                color = terrainColor(averageElevation, minElevation, maxElevation, options.roadEdgeLineColor, options.roadEdgeLineColor, qMax(0.8, illumination));
                break;
            case MeshMaterial::RoadDitch:
                color = terrainColor(averageElevation, minElevation, maxElevation, options.roadDitchColor, options.roadDitchColor, illumination);
                break;
            case MeshMaterial::TreeTrunk:
                color = terrainColor(averageElevation, minElevation, maxElevation, options.treeTrunkColor, options.treeTrunkColor, illumination);
                break;
            case MeshMaterial::TreeConifer:
                color = terrainColor(averageElevation, minElevation, maxElevation, options.treeConiferColor, options.treeConiferColor.lighter(118), illumination);
                break;
            case MeshMaterial::TreeBroadleaf:
                color = terrainColor(averageElevation, minElevation, maxElevation, options.treeBroadleafColor, options.treeBroadleafColor.lighter(118), illumination);
                break;
            case MeshMaterial::Bush:
                color = terrainColor(averageElevation, minElevation, maxElevation, options.bushColor, options.bushColor.lighter(115), illumination);
                break;
            case MeshMaterial::Rock:
                color = terrainColor(averageElevation, minElevation, maxElevation, options.rockColor, options.rockColor.lighter(118), illumination);
                break;
            }
        }
        PreparedTri prep;
        if (options.usePerspectiveCamera) {
            const CameraVertex &ca = camVerts[ia];
            const CameraVertex &cb = camVerts[ib];
            const CameraVertex &cc = camVerts[ic];
            double fogFactor = 0.0;
            if (hasAtmosphereFog) {
                const double avgDepth = (ca.depth + cb.depth + cc.depth) * (1.0 / 3.0);
                fogFactor = qBound(0.0, (avgDepth - options.fogStartMeters) * invFogSpan, 1.0);
                if (fogFactor > 0.0 && !tex) {
                    color.setRed(qRound(color.red() + (options.fogColor.red() - color.red()) * fogFactor));
                    color.setGreen(qRound(color.green() + (options.fogColor.green() - color.green()) * fogFactor));
                    color.setBlue(qRound(color.blue() + (options.fogColor.blue() - color.blue()) * fogFactor));
                }
            }
            const bool crossesNear = ca.depth < NearPlaneMeters || cb.depth < NearPlaneMeters || cc.depth < NearPlaneMeters;
            if (!crossesNear) {
                const ProjectedVertex pa = projectCameraVertex(ca, size, focalLength);
                const ProjectedVertex pb = projectCameraVertex(cb, size, focalLength);
                const ProjectedVertex pc = projectCameraVertex(cc, size, focalLength);
                double ua = 0.0, vaU = 0.0, ub = 0.0, vbU = 0.0, uc = 0.0, vcU = 0.0;
                if (tex) {
                    computeWorldUv(va, matEnum, normal, &ua, &vaU);
                    computeWorldUv(vb, matEnum, normal, &ub, &vbU);
                    computeWorldUv(vc, matEnum, normal, &uc, &vcU);
                }
                if (prepareTriangle(fbWidth, fbHeight, pa, pb, pc, ua, vaU, ub, vbU, uc, vcU,
                                    tex, texBits, texStride, shadeR, shadeG, shadeB,
                                    fogFactor, options.fogColor, color.rgba(), true, minPixelExtent, triDepthBias, &prep)) {
                    preparedTris.push_back(prep);
                    if (stats) ++stats->rasterizedTriangles;
                }
                continue;
            }
            if (stats) ++stats->nearPlaneClips;
            CameraVertex caUv = ca, cbUv = cb, ccUv = cc;
            if (tex) {
                computeWorldUv(va, matEnum, normal, &caUv.u, &caUv.v);
                computeWorldUv(vb, matEnum, normal, &cbUv.u, &cbUv.v);
                computeWorldUv(vc, matEnum, normal, &ccUv.u, &ccUv.v);
            }
            const CameraVertex triIn[3] = {caUv, cbUv, ccUv};
            CameraVertex clipped[6];
            const int clippedCount = clipAgainstNearPlaneStack(triIn, NearPlaneMeters, clipped);
            if (clippedCount < 3) continue;
            double clippedFogFactor = 0.0;
            if (hasAtmosphereFog) {
                double sumDepth = 0.0;
                for (int ci = 0; ci < clippedCount; ++ci) sumDepth += clipped[ci].depth;
                clippedFogFactor = qBound(0.0, (sumDepth / static_cast<double>(clippedCount) - options.fogStartMeters) * invFogSpan, 1.0);
            }
            const CameraVertex &c0 = clipped[0];
            const ProjectedVertex first = projectCameraVertex(c0, size, focalLength);
            for (int corner = 1; corner + 1 < clippedCount; ++corner) {
                const CameraVertex &c1 = clipped[corner];
                const CameraVertex &c2 = clipped[corner + 1];
                const ProjectedVertex second = projectCameraVertex(c1, size, focalLength);
                const ProjectedVertex third = projectCameraVertex(c2, size, focalLength);
                if (prepareTriangle(fbWidth, fbHeight, first, second, third,
                                    c0.u, c0.v, c1.u, c1.v, c2.u, c2.v,
                                    tex, texBits, texStride, shadeR, shadeG, shadeB,
                                    clippedFogFactor, options.fogColor, color.rgba(), true, minPixelExtent, triDepthBias, &prep)) {
                    preparedTris.push_back(prep);
                    if (stats) ++stats->rasterizedTriangles;
                }
            }
        } else {
            const ProjectedVertex &a = projVerts[ia];
            const ProjectedVertex &b = projVerts[ib];
            const ProjectedVertex &c = projVerts[ic];
            if (!a.visible || !b.visible || !c.visible) continue;
            double ua = 0.0, vaU = 0.0, ub = 0.0, vbU = 0.0, uc = 0.0, vcU = 0.0;
            if (tex) {
                computeWorldUv(va, matEnum, normal, &ua, &vaU);
                computeWorldUv(vb, matEnum, normal, &ub, &vbU);
                computeWorldUv(vc, matEnum, normal, &uc, &vcU);
            }
            if (prepareTriangle(fbWidth, fbHeight, a, b, c, ua, vaU, ub, vbU, uc, vcU,
                                tex, texBits, texStride, shadeR, shadeG, shadeB,
                                0.0, options.fogColor, color.rgba(), false, 0.0, triDepthBias, &prep)) {
                preparedTris.push_back(prep);
                if (stats) ++stats->rasterizedTriangles;
            }
        }
    }

    // Bin surviving triangles into disjoint horizontal bands + 4 front-to-back
    // depth buckets so closest roads/buildings/trees populate the depth buffer
    // first (early-Z rejects hidden hillside/forest overdraw automatically).
    const int numBands = (workerThreads > 1 && fbHeight >= 120 && preparedTris.size() >= 128)
        ? qBound(2, workerThreads, 8) : 1;
    const int rowsPerBand = (fbHeight + numBands - 1) / numBands;
    thread_local std::vector<std::array<std::vector<quint32>, 4>> bandDepthBuckets;
    bandDepthBuckets.resize(static_cast<size_t>(numBands));
    for (int b = 0; b < numBands; ++b)
        for (int db = 0; db < 4; ++db)
            bandDepthBuckets[static_cast<size_t>(b)][static_cast<size_t>(db)].clear();

    for (size_t ti = 0; ti < preparedTris.size(); ++ti) {
        const PreparedTri &pt = preparedTris[ti];
        const float maxInvZ = qMax(pt.za, qMax(pt.zb, pt.zc));
        // Higher invZ = closer to camera (bucket 0 = closest, 3 = farthest).
        const int db = maxInvZ >= 0.033F ? 0 : (maxInvZ >= 0.012F ? 1 : (maxInvZ >= 0.004F ? 2 : 3));
        const int b0 = qBound(0, pt.minY / rowsPerBand, numBands - 1);
        const int b1 = qBound(0, pt.maxY / rowsPerBand, numBands - 1);
        for (int b = b0; b <= b1; ++b)
            bandDepthBuckets[static_cast<size_t>(b)][static_cast<size_t>(db)].push_back(static_cast<quint32>(ti));
    }

    thread_local std::vector<std::vector<quint32>> bandLists;
    bandLists.resize(static_cast<size_t>(numBands));
    for (int b = 0; b < numBands; ++b) {
        auto &dst = bandLists[static_cast<size_t>(b)];
        dst.clear();
        for (int db = 0; db < 4; ++db) {
            const auto &src = bandDepthBuckets[static_cast<size_t>(b)][static_cast<size_t>(db)];
            dst.insert(dst.end(), src.begin(), src.end());
        }
    }

    if (numBands == 1) {
        rasterizePreparedBand(preparedTris, bandLists[0], fbBits, fbStride, fbWidth, depthPtr, 0, fbHeight - 1);
    } else {
        std::vector<std::thread> pool;
        pool.reserve(numBands - 1);
        for (int b = 1; b < numBands; ++b) {
            const int y0 = b * rowsPerBand;
            if (y0 >= fbHeight) break;
            const int y1 = qMin(fbHeight - 1, y0 + rowsPerBand - 1);
            pool.emplace_back(rasterizePreparedBand, std::cref(preparedTris),
                              std::cref(bandLists[static_cast<size_t>(b)]),
                              fbBits, fbStride, fbWidth, depthPtr, y0, y1);
        }
        rasterizePreparedBand(preparedTris, bandLists[0], fbBits, fbStride, fbWidth, depthPtr,
                              0, qMin(fbHeight - 1, rowsPerBand - 1));
        for (auto &th : pool) th.join();
    }

    // Fast multi-threaded contrast-edge AA eliminates stair-stepping on curved
    // road edges, white markings, railings and rooflines.
    if (options.usePerspectiveCamera && fbWidth >= 200 && fbHeight >= 150) {
        thread_local std::vector<uchar> aaSrc;
        const size_t totalBytes = static_cast<size_t>(fbStride) * static_cast<size_t>(fbHeight);
        if (aaSrc.size() != totalBytes) aaSrc.resize(totalBytes);
        std::copy(fbBits, fbBits + totalBytes, aaSrc.data());
        if (numBands == 1) {
            smoothEdgesBand(aaSrc.data(), fbBits, fbStride, fbWidth, fbHeight, 0, fbHeight - 1);
        } else {
            std::vector<std::thread> pool;
            pool.reserve(numBands - 1);
            for (int b = 1; b < numBands; ++b) {
                const int y0 = b * rowsPerBand;
                if (y0 >= fbHeight) break;
                const int y1 = qMin(fbHeight - 1, y0 + rowsPerBand - 1);
                pool.emplace_back(smoothEdgesBand, aaSrc.data(), fbBits, fbStride, fbWidth, fbHeight, y0, y1);
            }
            smoothEdgesBand(aaSrc.data(), fbBits, fbStride, fbWidth, fbHeight,
                            0, qMin(fbHeight - 1, rowsPerBand - 1));
            for (auto &th : pool) th.join();
        }
    }
    if (stats) stats->renderTimeMs = frameTimer.elapsed();
    return image;
}

bool AdaptiveRenderQualityController::observeFrame(qint64 renderTimeMs)
{
    if (renderTimeMs <= 0) return false;

    constexpr double EmaAlpha = 0.25;
    constexpr double SlowFrameThresholdMs = 75.0; // avoid premature downscaling on detailed CPU frames
    constexpr double FastFrameThresholdMs = 50.0; // headroom before restoring full resolution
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
