#pragma once

#include <QImage>
#include <QString>
#include <QVector>
#include <array>

namespace Terrain3D {

enum class ElevationRasterProjection { Geographic, WebMercator };

struct ElevationRaster {
    int width = 0;
    int height = 0;
    ElevationRasterProjection projection = ElevationRasterProjection::Geographic;
    QVector<float> elevationsMeters;
    QVector<quint8> validSamples;

    // Pixel-is-area sources describe cell footprints whose first/last sample
    // centres are half a pixel inside the outer georeferenced bounds. Other
    // normalized raster sources (including the legacy Terrarium XYZ decoder)
    // already expose sample-centre bounds.
    bool boundsDescribePixelArea = false;

    // Ground spacing between adjacent samples. The provider adapter must set
    // this using the tile's actual geographic scale, not its pixel dimensions.
    double pixelSpacingMeters = 0.0;
    // Optional axis-specific ground spacing for geographic rasters. Zero
    // retains the legacy isotropic pixelSpacingMeters behaviour.
    double pixelSpacingXmeters = 0.0;
    double pixelSpacingYmeters = 0.0;
    double westLongitude = 0.0;
    double northLatitude = 0.0;
    double eastLongitude = 0.0;
    double southLatitude = 0.0;
    double nativeResolutionMeters = 0.0;
    QString providerId;
    QString datasetId;
    QString verticalDatum;
    QString horizontalCrs;
    int horizontalCrsCode = 0;
    QString horizontalUnits;
    bool pixelIsArea = true;
    bool hasGeoTransform = false;
    std::array<double, 6> geoTransform{{0.0, 1.0, 0.0, 0.0, 0.0, -1.0}};
    double sampleScale = 1.0;
    double sampleOffset = 0.0;

    bool isValid() const;
    bool hasSample(int x, int y) const;
    bool sampleBilinear(double x, double y, float *elevationMeters) const;

    static bool decodeTerrarium(const QImage &image, ElevationRaster *raster,
                                QString *error = nullptr);
};

} // namespace Terrain3D
