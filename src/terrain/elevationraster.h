#pragma once

#include <QImage>
#include <QString>
#include <QVector>

namespace Terrain3D {

enum class ElevationRasterProjection { Geographic, WebMercator };

struct ElevationRaster {
    int width = 0;
    int height = 0;
    ElevationRasterProjection projection = ElevationRasterProjection::Geographic;
    QVector<float> elevationsMeters;
    QVector<quint8> validSamples;

    // Ground spacing between adjacent samples. The provider adapter must set
    // this using the tile's actual geographic scale, not its pixel dimensions.
    double pixelSpacingMeters = 0.0;
    double westLongitude = 0.0;
    double northLatitude = 0.0;
    double eastLongitude = 0.0;
    double southLatitude = 0.0;
    double nativeResolutionMeters = 0.0;
    QString providerId;
    QString datasetId;
    QString verticalDatum;

    bool isValid() const;
    bool hasSample(int x, int y) const;
    bool sampleBilinear(double x, double y, float *elevationMeters) const;

    static bool decodeTerrarium(const QImage &image, ElevationRaster *raster,
                                QString *error = nullptr);
};

} // namespace Terrain3D
