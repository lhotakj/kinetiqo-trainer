#include "terrainrouteprocessor.h"

#include "terrainscenebuilder.h"

#include <QVector3D>
#include <QtMath>
#include <cmath>
#include <utility>

namespace Terrain3D {
namespace {
int resolveTerrainStride(const ElevationRaster &raster, int requestedStride)
{
    if (requestedStride >= 1) return requestedStride;
    // Target ~480,000 terrain grid samples so Copernicus routes render smoothly
    // with high polygon density across hills, valleys and curves.
    constexpr double TargetGridSamples = 480000.0;
    const double totalSamples = static_cast<double>(raster.width) * static_cast<double>(raster.height);
    if (totalSamples <= TargetGridSamples) return 1;
    const int autoStride = static_cast<int>(std::ceil(std::sqrt(totalSamples / TargetGridSamples)));
    return qBound(1, autoStride, 16);
}

double catmullRom1D(double p0, double p1, double p2, double p3, double t)
{
    const double t2 = t * t;
    const double t3 = t2 * t;
    return 0.5 * ((2.0 * p1) +
                  (-p0 + p2) * t +
                  (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t2 +
                  (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t3);
}

ElevationRaster upsampleSmoothIfCoarse(const ElevationRaster &src, int requestedStride)
{
    // Only upsample visual terrain when using adaptive stride on coarse (~15-35 m)
    // DEMs and the 2x interpolated grid stays safely inside the polygon budget.
    if (requestedStride >= 1 || !src.isValid() ||
        src.width < 4 || src.height < 4 ||
        src.pixelSpacingMeters < 15.0) {
        return src;
    }
    constexpr int Factor = 2;
    constexpr qint64 MaxUpsampledSamples = 420000;
    const int outW = (src.width - 1) * Factor + 1;
    const int outH = (src.height - 1) * Factor + 1;
    if (static_cast<qint64>(outW) * outH > MaxUpsampledSamples) {
        return src;
    }
    // Check that the source raster has full coverage in the interior so Catmull-Rom
    // interpolation never propagates NoData spikes.
    auto safeElev = [&src](int x, int y, float *val) {
        const int cx = qBound(0, x, src.width - 1);
        const int cy = qBound(0, y, src.height - 1);
        if (!src.hasSample(cx, cy)) return false;
        *val = src.elevationsMeters.at(cy * src.width + cx);
        return std::isfinite(*val);
    };
    ElevationRaster out;
    out.width = outW;
    out.height = outH;
    out.projection = src.projection;
    out.westLongitude = src.westLongitude;
    out.eastLongitude = src.eastLongitude;
    out.southLatitude = src.southLatitude;
    out.northLatitude = src.northLatitude;
    out.boundsDescribePixelArea = src.boundsDescribePixelArea;
    out.pixelSpacingMeters = src.pixelSpacingMeters / Factor;
    out.pixelSpacingXmeters = src.pixelSpacingXmeters > 0.0
        ? src.pixelSpacingXmeters / Factor : src.pixelSpacingMeters / Factor;
    out.pixelSpacingYmeters = src.pixelSpacingYmeters > 0.0
        ? src.pixelSpacingYmeters / Factor : src.pixelSpacingMeters / Factor;
    out.elevationsMeters.resize(outW * outH);
    out.validSamples.fill(0, outW * outH);

    for (int oy = 0; oy < outH; ++oy) {
        const double sy = static_cast<double>(oy) / Factor;
        const int iy = qBound(0, static_cast<int>(std::floor(sy)), src.height - 2);
        const double ty = sy - iy;
        for (int ox = 0; ox < outW; ++ox) {
            const double sx = static_cast<double>(ox) / Factor;
            const int ix = qBound(0, static_cast<int>(std::floor(sx)), src.width - 2);
            const double tx = sx - ix;
            float rowVals[4];
            bool ok = true;
            for (int r = -1; r <= 2; ++r) {
                float p[4];
                for (int c = -1; c <= 2; ++c) {
                    if (!safeElev(ix + c, iy + r, &p[c + 1])) {
                        ok = false;
                        break;
                    }
                }
                if (!ok) break;
                rowVals[r + 1] = static_cast<float>(catmullRom1D(p[0], p[1], p[2], p[3], tx));
            }
            const int idx = oy * outW + ox;
            if (ok) {
                const float z = static_cast<float>(
                    catmullRom1D(rowVals[0], rowVals[1], rowVals[2], rowVals[3], ty));
                if (std::isfinite(z)) {
                    out.elevationsMeters[idx] = z;
                    out.validSamples[idx] = 1;
                    continue;
                }
            }
            // Fallback to bilinear sample if near NoData boundary.
            float bz = 0.0F;
            if (src.sampleBilinear(sx, sy, &bz) && std::isfinite(bz)) {
                out.elevationsMeters[idx] = bz;
                out.validSamples[idx] = 1;
            }
        }
    }
    return out.isValid() ? out : src;
}
ElevationRaster gradeRoadbedCorridor(const ElevationRaster &src, const GpxRoute &route, int requestedStride)
{
    // Only apply natural cut-and-fill roadbed grading on adaptive full-detail
    // route builds (never alter explicit fixed-stride synthetic test rasters).
    if (requestedStride >= 1 || !src.isValid() || !route.isValid() || route.points.size() < 2)
        return src;
    constexpr double EarthRadiusMeters = 6371008.8;
    constexpr double DegreesToRadians = 0.01745329251994329577;
    constexpr double Pi = 3.14159265358979323846;
    constexpr double FlatHalfWidthMeters = 7.5;
    constexpr double BlendOuterMeters = 34.0;
    const double originLat = route.points.constFirst().latitude;
    const double originLon = route.points.constFirst().longitude;
    const double originCos = std::cos(originLat * DegreesToRadians);
    const double lonSpan = src.eastLongitude >= src.westLongitude
        ? (src.eastLongitude - src.westLongitude)
        : (src.eastLongitude - src.westLongitude + 360.0);
    const double latSpan = src.northLatitude - src.southLatitude;
    if (lonSpan <= 1e-6 || latSpan <= 1e-6) return src;

    // Sample route elevations from the ungraded visual raster so the cut-and-fill
    // target matches the true DEM terrain height along the road centreline.
    auto sampleAtLatLon = [&](double lat, double lon, float *zOut) {
        double offLon = lon - src.westLongitude;
        while (offLon < 0.0) offLon += 360.0;
        if (offLon > lonSpan) return false;
        const double fx = src.boundsDescribePixelArea
            ? qBound(0.0, offLon / lonSpan * src.width - 0.5, static_cast<double>(src.width - 1))
            : qBound(0.0, offLon / lonSpan * (src.width - 1), static_cast<double>(src.width - 1));
        const double fy = src.boundsDescribePixelArea
            ? qBound(0.0, (src.northLatitude - lat) / latSpan * src.height - 0.5, static_cast<double>(src.height - 1))
            : qBound(0.0, (src.northLatitude - lat) / latSpan * (src.height - 1), static_cast<double>(src.height - 1));
        return src.sampleBilinear(fx, fy, zOut);
    };

    QVector<QVector3D> rawPts;
    rawPts.reserve(route.points.size());
    double minX = 1e18, maxX = -1e18, minY = 1e18, maxY = -1e18;
    for (const RoutePoint &rp : route.points) {
        float rz = 0.0F;
        if (!sampleAtLatLon(rp.latitude, rp.longitude, &rz)) continue;
        double dLon = rp.longitude - originLon;
        while (dLon > 180.0) dLon -= 360.0;
        while (dLon < -180.0) dLon += 360.0;
        const double px = EarthRadiusMeters * originCos * dLon * DegreesToRadians;
        const double py = EarthRadiusMeters * (rp.latitude - originLat) * DegreesToRadians;
        minX = qMin(minX, px); maxX = qMax(maxX, px);
        minY = qMin(minY, py); maxY = qMax(maxY, py);
        rawPts.append(QVector3D(static_cast<float>(px), static_cast<float>(py), rz));
    }
    if (rawPts.size() < 2) return src;

    // Densify corridor points (~4 m) so curves grade smoothly without cutting
    // corners across steep hillsides.
    QVector<QVector3D> pts;
    pts.reserve(rawPts.size() * 4);
    for (int i = 0; i + 1 < rawPts.size(); ++i) {
        const QVector3D &a = rawPts.at(i);
        const QVector3D &b = rawPts.at(i + 1);
        pts.append(a);
        const double segLen = std::hypot(b.x() - a.x(), b.y() - a.y());
        const int steps = qBound(1, qCeil(segLen / 4.0), 16);
        for (int s = 1; s < steps; ++s) {
            const float f = static_cast<float>(s) / steps;
            const float mx = a.x() + (b.x() - a.x()) * f;
            const float my = a.y() + (b.y() - a.y()) * f;
            const float mz = a.z() + (b.z() - a.z()) * f;
            pts.append(QVector3D(mx, my, mz));
        }
    }
    pts.append(rawPts.constLast());

    // Multi-pass longitudinal smoothing eliminates stair-like terrain humps.
    QVector<float> smoothZ(pts.size());
    for (int pass = 0; pass < 3; ++pass) {
        for (int i = 0; i < pts.size(); ++i) {
            const float zPrev = pts.at(qMax(0, i - 1)).z();
            const float zCurr = pts.at(i).z();
            const float zNext = pts.at(qMin(pts.size() - 1, i + 1)).z();
            smoothZ[i] = 0.25F * zPrev + 0.50F * zCurr + 0.25F * zNext;
        }
        for (int i = 0; i < pts.size(); ++i) pts[i].setZ(smoothZ.at(i));
    }

    ElevationRaster graded = src;
    for (int ry = 0; ry < src.height; ++ry) {
        const double fy = src.boundsDescribePixelArea
            ? (ry + 0.5) / src.height : static_cast<double>(ry) / (src.height - 1);
        const double lat = src.northLatitude - fy * latSpan;
        const double gy = EarthRadiusMeters * (lat - originLat) * DegreesToRadians;
        if (gy < minY - BlendOuterMeters || gy > maxY + BlendOuterMeters) continue;
        for (int rx = 0; rx < src.width; ++rx) {
            const int idx = ry * src.width + rx;
            if (!src.hasSample(rx, ry)) continue;
            const double fx = src.boundsDescribePixelArea
                ? (rx + 0.5) / src.width : static_cast<double>(rx) / (src.width - 1);
            const double lon = src.westLongitude + fx * lonSpan;
            double dLon = lon - originLon;
            while (dLon > 180.0) dLon -= 360.0;
            while (dLon < -180.0) dLon += 360.0;
            const double gx = EarthRadiusMeters * originCos * dLon * DegreesToRadians;
            if (gx < minX - BlendOuterMeters || gx > maxX + BlendOuterMeters) continue;

            double bestDistSq = BlendOuterMeters * BlendOuterMeters;
            double targetZ = 0.0;
            bool hit = false;
            for (int i = 0; i + 1 < pts.size(); ++i) {
                const QVector3D &a = pts.at(i);
                const QVector3D &b = pts.at(i + 1);
                if (gx < qMin(a.x(), b.x()) - BlendOuterMeters || gx > qMax(a.x(), b.x()) + BlendOuterMeters ||
                    gy < qMin(a.y(), b.y()) - BlendOuterMeters || gy > qMax(a.y(), b.y()) + BlendOuterMeters)
                    continue;
                const double dx = b.x() - a.x(), dy = b.y() - a.y();
                const double lenSq = dx * dx + dy * dy;
                const double t = lenSq > 1e-8 ? qBound(0.0, ((gx - a.x()) * dx + (gy - a.y()) * dy) / lenSq, 1.0) : 0.0;
                const double cx = a.x() + dx * t - gx;
                const double cy = a.y() + dy * t - gy;
                const double dSq = cx * cx + cy * cy;
                if (dSq < bestDistSq) {
                    bestDistSq = dSq;
                    targetZ = a.z() + (b.z() - a.z()) * t;
                    hit = true;
                }
            }
            if (!hit) continue;
            const double dist = std::sqrt(bestDistSq);
            double weight = 1.0;
            if (dist > FlatHalfWidthMeters) {
                const double frac = qBound(0.0, (dist - FlatHalfWidthMeters) / (BlendOuterMeters - FlatHalfWidthMeters), 1.0);
                weight = 0.5 * (1.0 + std::cos(Pi * frac));
            }
            const float curZ = graded.elevationsMeters.at(idx);
            const double delta = qBound(-10.0, (targetZ - curZ) * weight, 10.0);
            graded.elevationsMeters[idx] = static_cast<float>(curZ + delta);
        }
    }
    return graded;
}
} // namespace

bool TerrainRouteProcessor::build(const GpxRoute &route,
                                  const QVector<TerrainTileData> &tiles,
                                  const TerrainRouteBuildOptions &options,
                                  TerrainRouteBuildResult *result,
                                  QString *error)
{
    if (!result) {
        if (error) *error = QStringLiteral("Output terrain route build result is null.");
        return false;
    }
    if (!route.isValid() || !std::isfinite(options.verticalScale) ||
        options.verticalScale <= 0.0 || options.terrainSampleStride < 0) {
        if (error) *error = QStringLiteral("Route processing inputs are invalid.");
        return false;
    }

    TerrainRouteBuildResult built;
    if (!ElevationMosaicBuilder::build(tiles, &built.elevationMosaic, error))
        return false;
    const ElevationRaster upsampled = upsampleSmoothIfCoarse(
        built.elevationMosaic, options.terrainSampleStride);
    const ElevationRaster visualRaster = gradeRoadbedCorridor(
        upsampled, route, options.terrainSampleStride);
    const int stride = resolveTerrainStride(visualRaster, options.terrainSampleStride);
    if (!TerrainMeshBuilder::buildInRouteFrame(
            visualRaster, route, options.verticalScale,
            stride, &built.terrainMesh, error))
        return false;
    if (!RoadGeometryBuilder::build(
            route, built.elevationMosaic, options.road,
            &built.roadGeometry, error, &built.terrainMesh))
        return false;
    if (!TerrainSceneBuilder::combine(
            built.terrainMesh, built.roadGeometry, &built.sceneMesh, error))
        return false;

    built.gpxDemMismatchCount = built.roadGeometry.gpxDemMismatchCount;
    *result = std::move(built);
    if (error) error->clear();
    return true;
}

bool TerrainRouteProcessor::buildFromRaster(
    const GpxRoute &route, const ElevationRaster &raster,
    const TerrainRouteBuildOptions &options,
    TerrainRouteBuildResult *result, QString *error)
{
    if (!result || !route.isValid() || !raster.isValid() ||
        !std::isfinite(options.verticalScale) || options.verticalScale <= 0.0 ||
        options.terrainSampleStride < 0) {
        if (error) *error = QStringLiteral("Single-raster route processing inputs are invalid.");
        return false;
    }

    TerrainRouteBuildResult built;
    built.elevationMosaic = raster;
    const ElevationRaster upsampled = upsampleSmoothIfCoarse(
        raster, options.terrainSampleStride);
    const ElevationRaster visualRaster = gradeRoadbedCorridor(
        upsampled, route, options.terrainSampleStride);
    const int stride = resolveTerrainStride(visualRaster, options.terrainSampleStride);
    if (!TerrainMeshBuilder::buildInRouteFrame(
            visualRaster, route, options.verticalScale, stride,
            &built.terrainMesh, error) ||
        !RoadGeometryBuilder::build(
            route, raster, options.road, &built.roadGeometry, error, &built.terrainMesh) ||
        !TerrainSceneBuilder::combine(
            built.terrainMesh, built.roadGeometry, &built.sceneMesh, error))
        return false;

    built.gpxDemMismatchCount = built.roadGeometry.gpxDemMismatchCount;
    *result = std::move(built);
    if (error) error->clear();
    return true;
}

} // namespace Terrain3D
