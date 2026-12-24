#include "terrainrouteprocessor.h"

#include "terrainscenebuilder.h"

#include <cmath>
#include <utility>
#include <cmath>

namespace Terrain3D {
namespace {
int resolveTerrainStride(const ElevationRaster &raster, int requestedStride)
{
    if (requestedStride >= 1) return requestedStride;
    // Target ~320,000 terrain grid samples so typical 3-15 km Copernicus routes
    // render at full native ~30 m DEM resolution with smooth hills and slopes.
    constexpr double TargetGridSamples = 320000.0;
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
    constexpr qint64 MaxUpsampledSamples = 260000;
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
    const ElevationRaster visualRaster = upsampleSmoothIfCoarse(
        built.elevationMosaic, options.terrainSampleStride);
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
    const ElevationRaster visualRaster = upsampleSmoothIfCoarse(
        raster, options.terrainSampleStride);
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
