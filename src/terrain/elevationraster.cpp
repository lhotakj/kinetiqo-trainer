#include "elevationraster.h"

#include <QtGlobal>
#include <QtMath>
#include <cmath>
#include <utility>

namespace Terrain3D {

bool ElevationRaster::isValid() const
{
    if (width < 2 || height < 2) return false;
    const qsizetype expected = static_cast<qsizetype>(width) * height;
    if (elevationsMeters.size() != expected || validSamples.size() != expected)
        return false;
    if ((pixelSpacingXmeters < 0.0) || (pixelSpacingYmeters < 0.0) ||
        !std::isfinite(pixelSpacingXmeters) || !std::isfinite(pixelSpacingYmeters))
        return false;
    if (hasGeoTransform) {
        for (double value : geoTransform)
            if (!std::isfinite(value)) return false;
        const double determinant = geoTransform[1] * geoTransform[5] -
                                   geoTransform[2] * geoTransform[4];
        if (qAbs(determinant) < 1e-18 || horizontalCrs.isEmpty() ||
            horizontalCrsCode <= 0 || horizontalUnits.isEmpty()) return false;
    }
    return true;
}

bool ElevationRaster::hasSample(int x, int y) const
{
    if (!isValid() || x < 0 || y < 0 || x >= width || y >= height) return false;
    const qsizetype index = static_cast<qsizetype>(y) * width + x;
    return validSamples.at(index) != 0 &&
           std::isfinite(elevationsMeters.at(index));
}

bool ElevationRaster::sampleBilinear(double x, double y, float *elevationMeters) const
{
    if (!elevationMeters || !isValid() || !std::isfinite(x) || !std::isfinite(y) ||
        x < 0.0 || y < 0.0 || x > width - 1.0 || y > height - 1.0) {
        return false;
    }

    const int x0 = qFloor(x);
    const int y0 = qFloor(y);
    const int x1 = qMin(x0 + 1, width - 1);
    const int y1 = qMin(y0 + 1, height - 1);
    const double tx = x - x0;
    const double ty = y - y0;

    const int xs[4] = {x0, x1, x0, x1};
    const int ys[4] = {y0, y0, y1, y1};
    const double weights[4] = {
        (1.0 - tx) * (1.0 - ty),
        tx * (1.0 - ty),
        (1.0 - tx) * ty,
        tx * ty
    };

    double weightedElevation = 0.0;
    double totalWeight = 0.0;
    for (int i = 0; i < 4; ++i) {
        if (weights[i] <= 1e-12) continue;
        if (!hasSample(xs[i], ys[i])) return false;
        const qsizetype index = static_cast<qsizetype>(ys[i]) * width + xs[i];
        weightedElevation += weights[i] * elevationsMeters.at(index);
        totalWeight += weights[i];
    }

    if (totalWeight < 1.0 - 1e-9) return false;
    *elevationMeters = static_cast<float>(weightedElevation / totalWeight);
    return std::isfinite(*elevationMeters);
}

bool ElevationRaster::decodeTerrarium(const QImage &image, ElevationRaster *raster,
                                      QString *error)
{
    if (!raster) {
        if (error) *error = QStringLiteral("Output elevation raster is null.");
        return false;
    }
    if (image.isNull() || image.width() < 2 || image.height() < 2) {
        if (error) *error = QStringLiteral("Terrarium image must be at least 2 by 2 pixels.");
        return false;
    }

    ElevationRaster decoded;
    decoded.width = image.width();
    decoded.height = image.height();
    // Terrarium decoding normalizes XYZ tile bounds to the first and last
    // pixel centres; they are not GeoTIFF cell-footprint bounds.
    decoded.boundsDescribePixelArea = false;
    const qsizetype count = static_cast<qsizetype>(decoded.width) * decoded.height;
    decoded.elevationsMeters.resize(count);
    decoded.validSamples.resize(count);

    const QImage rgba = image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < decoded.height; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(rgba.constScanLine(y));
        for (int x = 0; x < decoded.width; ++x) {
            const qsizetype index = static_cast<qsizetype>(y) * decoded.width + x;
            const QRgb pixel = line[x];
            if (qAlpha(pixel) == 0) {
                decoded.elevationsMeters[index] = 0.0F;
                decoded.validSamples[index] = 0;
                continue;
            }

            // Mapzen Terrarium encoding: metres = (R * 256 + G + B / 256) - 32768.
            const double elevation = (qRed(pixel) * 256.0 + qGreen(pixel) +
                                      qBlue(pixel) / 256.0) - 32768.0;
            decoded.elevationsMeters[index] = static_cast<float>(elevation);
            decoded.validSamples[index] = 1;
        }
    }

    *raster = std::move(decoded);
    if (error) error->clear();
    return true;
}

} // namespace Terrain3D
