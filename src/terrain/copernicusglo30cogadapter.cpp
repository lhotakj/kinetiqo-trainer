#include "copernicusglo30cogadapter.h"

#include <tiffio.h>

#include <QtMath>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <mutex>
#include <iterator>
#include <vector>

namespace Terrain3D {
namespace {

constexpr uint32_t ModelPixelScaleTag = 33550;
constexpr uint32_t ModelTiepointTag = 33922;
constexpr uint32_t ModelTransformationTag = 34264;
constexpr uint32_t GeoKeyDirectoryTag = 34735;
constexpr uint32_t GdalNoDataTag = 42113;

struct MemoryTiff {
    const QByteArray *bytes = nullptr;
    toff_t position = 0;
};

TIFFExtendProc previousTagExtender = nullptr;
std::once_flag tagExtenderOnce;

const TIFFFieldInfo GeoTiffFields[] = {
    {static_cast<ttag_t>(ModelPixelScaleTag), TIFF_VARIABLE, TIFF_VARIABLE,
     TIFF_DOUBLE, FIELD_CUSTOM, 1, 1, const_cast<char *>("ModelPixelScaleTag")},
    {static_cast<ttag_t>(ModelTiepointTag), TIFF_VARIABLE, TIFF_VARIABLE,
     TIFF_DOUBLE, FIELD_CUSTOM, 1, 1, const_cast<char *>("ModelTiepointTag")},
    {static_cast<ttag_t>(ModelTransformationTag), TIFF_VARIABLE, TIFF_VARIABLE,
     TIFF_DOUBLE, FIELD_CUSTOM, 1, 1, const_cast<char *>("ModelTransformationTag")},
    {static_cast<ttag_t>(GeoKeyDirectoryTag), TIFF_VARIABLE, TIFF_VARIABLE,
     TIFF_SHORT, FIELD_CUSTOM, 1, 1, const_cast<char *>("GeoKeyDirectoryTag")},
    {static_cast<ttag_t>(GdalNoDataTag), TIFF_VARIABLE, TIFF_VARIABLE,
     TIFF_ASCII, FIELD_CUSTOM, 1, 0, const_cast<char *>("GDAL_NODATA")}
};

void extendTiffTags(TIFF *tiff)
{
    if (previousTagExtender) previousTagExtender(tiff);
    TIFFMergeFieldInfo(tiff, GeoTiffFields,
                       static_cast<uint32_t>(std::size(GeoTiffFields)));
}

tmsize_t memoryRead(thandle_t handle, void *destination, tmsize_t requested)
{
    auto *memory = static_cast<MemoryTiff *>(handle);
    if (!memory || !memory->bytes || !destination || requested <= 0) return 0;
    const quint64 size = static_cast<quint64>(memory->bytes->size());
    if (memory->position >= size) return 0;
    const quint64 available = size - memory->position;
    const quint64 count = qMin<quint64>(available, static_cast<quint64>(requested));
    std::memcpy(destination, memory->bytes->constData() + memory->position,
                static_cast<size_t>(count));
    memory->position += count;
    return static_cast<tmsize_t>(count);
}

tmsize_t memoryWrite(thandle_t, void *, tmsize_t)
{
    return 0;
}

toff_t memorySeek(thandle_t handle, toff_t offset, int origin)
{
    auto *memory = static_cast<MemoryTiff *>(handle);
    if (!memory || !memory->bytes) return static_cast<toff_t>(-1);
    const qint64 length = memory->bytes->size();
    qint64 base = 0;
    if (origin == SEEK_SET) {
        base = 0;
    } else if (origin == SEEK_CUR) {
        base = static_cast<qint64>(memory->position);
    } else if (origin == SEEK_END) {
        base = length;
    } else {
        return static_cast<toff_t>(-1);
    }
    const qint64 target = base + static_cast<qint64>(offset);
    if (target < 0 || target > length) return static_cast<toff_t>(-1);
    memory->position = static_cast<toff_t>(target);
    return memory->position;
}

int memoryClose(thandle_t)
{
    return 0;
}

toff_t memorySize(thandle_t handle)
{
    const auto *memory = static_cast<const MemoryTiff *>(handle);
    return memory && memory->bytes
        ? static_cast<toff_t>(memory->bytes->size()) : 0;
}

bool keyValue(const uint16_t *keys, uint32_t keyCount,
              uint16_t wanted, uint16_t *value)
{
    if (!keys || !value || keyCount < 4) return false;
    const uint16_t entries = keys[3];
    if (4U + static_cast<uint32_t>(entries) * 4U > keyCount) return false;
    for (uint16_t i = 0; i < entries; ++i) {
        const uint16_t *entry = keys + 4 + static_cast<uint32_t>(i) * 4;
        if (entry[0] == wanted && entry[1] == 0 && entry[2] == 1) {
            *value = entry[3];
            return true;
        }
    }
    return false;
}

bool coversLongitude(double west, double east, double requiredWest,
                     double requiredEast)
{
    auto span = [](double a, double b) {
        double value = b - a;
        if (value < 0.0) value += 360.0;
        return value;
    };
    double offset = requiredWest - west;
    if (offset < 0.0) offset += 360.0;
    const double requiredSpan = span(requiredWest, requiredEast);
    const double rasterSpan = span(west, east);
    return offset <= rasterSpan + 1e-8 &&
           offset + requiredSpan <= rasterSpan + 1e-8;
}

bool coversBounds(const ElevationRaster &raster,
                  const GeographicBounds &bounds)
{
    return raster.isValid() && bounds.isValid() &&
           raster.northLatitude + 1e-8 >= bounds.northLatitude &&
           raster.southLatitude - 1e-8 <= bounds.southLatitude &&
           coversLongitude(raster.westLongitude, raster.eastLongitude,
                           bounds.westLongitude, bounds.eastLongitude);
}

bool readGeoreferencing(TIFF *tiff, uint32_t width, uint32_t height,
                        double *originX, double *pixelX,
                        double *originY, double *pixelY,
                        bool *pixelIsArea, QString *error)
{
    uint32_t transformCount = 0;
    double *transform = nullptr;
    if (TIFFGetField(tiff, static_cast<ttag_t>(ModelTransformationTag),
                     &transformCount, &transform) && transform && transformCount >= 16) {
        if (qAbs(transform[1]) > 1e-12 || qAbs(transform[4]) > 1e-12 ||
            qAbs(transform[2]) > 1e-12 || qAbs(transform[6]) > 1e-12 ||
            qAbs(transform[8]) > 1e-12 || qAbs(transform[9]) > 1e-12 ||
            qAbs(transform[10] - 1.0) > 1e-9) {
            if (error) *error = QStringLiteral("Rotated or non-2D GeoTIFF transforms are not supported.");
            return false;
        }
        *originX = transform[3];
        *pixelX = transform[0];
        *originY = transform[7];
        *pixelY = -transform[5];
    } else {
        uint32_t scaleCount = 0;
        uint32_t tiepointCount = 0;
        double *scale = nullptr;
        double *tiepoints = nullptr;
        if (!TIFFGetField(tiff, static_cast<ttag_t>(ModelPixelScaleTag),
                          &scaleCount, &scale) || !scale || scaleCount < 2 ||
            !TIFFGetField(tiff, static_cast<ttag_t>(ModelTiepointTag),
                          &tiepointCount, &tiepoints) || !tiepoints ||
            tiepointCount < 6 || tiepointCount % 6 != 0) {
            if (error) *error = QStringLiteral("GeoTIFF is missing a supported pixel scale/tiepoint transform.");
            return false;
        }
        *pixelX = scale[0];
        *pixelY = scale[1];
        *originX = tiepoints[3] - tiepoints[0] * scale[0];
        *originY = tiepoints[4] + tiepoints[1] * scale[1];
    }

    if (!std::isfinite(*originX) || !std::isfinite(*originY) ||
        !std::isfinite(*pixelX) || !std::isfinite(*pixelY) ||
        *pixelX <= 0.0 || *pixelY <= 0.0) {
        if (error) *error = QStringLiteral("GeoTIFF geotransform is invalid or not north-up.");
        return false;
    }

    uint32_t keyCount = 0;
    uint16_t *keys = nullptr;
    if (!TIFFGetField(tiff, static_cast<ttag_t>(GeoKeyDirectoryTag),
                      &keyCount, &keys) || !keys || keyCount < 4) {
        if (error) *error = QStringLiteral("GeoTIFF is missing its GeoKey directory.");
        return false;
    }
    uint16_t modelType = 0;
    uint16_t geographicCrs = 0;
    uint16_t rasterType = 1;
    uint16_t verticalCrs = 0;
    if (!keyValue(keys, keyCount, 1024, &modelType) || modelType != 2 ||
        !keyValue(keys, keyCount, 2048, &geographicCrs) || geographicCrs != 4326) {
        if (error) *error = QStringLiteral("Only WGS84 geographic GeoTIFFs (EPSG:4326) are supported.");
        return false;
    }
    keyValue(keys, keyCount, 1025, &rasterType);
    if (rasterType != 1 && rasterType != 2) {
        if (error) *error = QStringLiteral("GeoTIFF raster pixel interpretation is unsupported.");
        return false;
    }
    if (keyValue(keys, keyCount, 4096, &verticalCrs) && verticalCrs != 0 &&
        verticalCrs != 3855) {
        if (error) *error = QStringLiteral("Copernicus GLO-30 tile declares an unsupported vertical CRS.");
        return false;
    }
    *pixelIsArea = rasterType == 1;

    const double east = *originX + static_cast<double>(width) * *pixelX;
    const double south = *originY - static_cast<double>(height) * *pixelY;
    if (east > 180.000001 || *originX < -180.000001 ||
        *originY > 90.000001 || south < -90.000001) {
        if (error) *error = QStringLiteral("GeoTIFF geographic bounds exceed WGS84 limits.");
        return false;
    }
    return true;
}

bool copyFloatSamples(const uint8_t *source, qsizetype sourceBytes,
                      uint32_t count, QVector<float> *values,
                      QVector<quint8> *valid, qsizetype destinationOffset,
                      double noData, bool hasNoData, double scale,
                      double offset, QString *error)
{
    const qsizetype required = static_cast<qsizetype>(count) * sizeof(float);
    if (!source || !values || !valid || sourceBytes < required ||
        destinationOffset < 0 ||
        destinationOffset + count > values->size()) {
        if (error) *error = QStringLiteral("GeoTIFF decoded row or tile has an invalid byte length.");
        return false;
    }
    for (uint32_t x = 0; x < count; ++x) {
        float raw = 0.0F;
        std::memcpy(&raw, source + static_cast<qsizetype>(x) * sizeof(float), sizeof(float));
        const double value = static_cast<double>(raw) * scale + offset;
        const qsizetype index = destinationOffset + x;
        const bool isNoData = hasNoData &&
            ((std::isnan(noData) && std::isnan(value)) ||
             (std::isfinite(noData) && qAbs(value - noData) <= 1e-6));
        const bool validSample = std::isfinite(value) && !isNoData;
        (*values)[index] = validSample ? static_cast<float>(value) : 0.0F;
        (*valid)[index] = validSample ? 1 : 0;
    }
    return true;
}

} // namespace

void CopernicusGlo30CogAdapter::registerTiffExtensions()
{
    std::call_once(tagExtenderOnce, [] {
        previousTagExtender = TIFFSetTagExtender(extendTiffTags);
    });
}

bool CopernicusGlo30CogAdapter::decodeCog(const QByteArray &bytes,
                                           ElevationRaster *raster,
                                           QString *error)
{
    if (!raster || bytes.isEmpty() || bytes.size() > MaximumCogBytes) {
        if (error) *error = QStringLiteral("Copernicus COG payload is empty, oversized, or has no output raster.");
        return false;
    }
    registerTiffExtensions();

    MemoryTiff memory{&bytes, 0};
    TIFF *tiff = TIFFClientOpen("copernicus-glo30-cog", "r", &memory,
        memoryRead, memoryWrite, memorySeek, memoryClose, memorySize,
        nullptr, nullptr);
    if (!tiff) {
        if (error) *error = QStringLiteral("Copernicus payload is not a readable TIFF/COG file.");
        return false;
    }

    bool success = false;
    do {
        uint32_t width = 0, height = 0;
        uint16_t samplesPerPixel = 1, bitsPerSample = 0, sampleFormat = SAMPLEFORMAT_UINT;
        uint16_t planarConfig = PLANARCONFIG_CONTIG, orientation = ORIENTATION_TOPLEFT;
        if (!TIFFGetField(tiff, TIFFTAG_IMAGEWIDTH, &width) ||
            !TIFFGetField(tiff, TIFFTAG_IMAGELENGTH, &height) ||
            !TIFFGetFieldDefaulted(tiff, TIFFTAG_SAMPLESPERPIXEL, &samplesPerPixel) ||
            !TIFFGetField(tiff, TIFFTAG_BITSPERSAMPLE, &bitsPerSample) ||
            !TIFFGetFieldDefaulted(tiff, TIFFTAG_SAMPLEFORMAT, &sampleFormat) ||
            !TIFFGetFieldDefaulted(tiff, TIFFTAG_PLANARCONFIG, &planarConfig) ||
            !TIFFGetFieldDefaulted(tiff, TIFFTAG_ORIENTATION, &orientation)) {
            if (error) *error = QStringLiteral("GeoTIFF is missing required raster dimensions or sample metadata.");
            break;
        }
        if (width < 2 || height < 2 || width > 20000 || height > 20000 ||
            static_cast<qsizetype>(width) * height > MaximumDecodedSamples) {
            if (error) *error = QStringLiteral("Copernicus raster dimensions exceed supported limits.");
            break;
        }
        if (samplesPerPixel != 1 || bitsPerSample != 32 ||
            sampleFormat != SAMPLEFORMAT_IEEEFP || planarConfig != PLANARCONFIG_CONTIG ||
            (orientation != ORIENTATION_TOPLEFT && orientation != ORIENTATION_BOTLEFT)) {
            if (error) *error = QStringLiteral("Copernicus raster must be a single-band 32-bit float, top/bottom-left GeoTIFF.");
            break;
        }

        double originX = 0.0, pixelX = 0.0, originY = 0.0, pixelY = 0.0;
        bool pixelIsArea = true;
        if (!readGeoreferencing(tiff, width, height, &originX, &pixelX,
                                &originY, &pixelY, &pixelIsArea, error)) break;

        double noData = 0.0;
        bool hasNoData = false;
        char *noDataText = nullptr;
        if (TIFFGetField(tiff, static_cast<ttag_t>(GdalNoDataTag), &noDataText) &&
            noDataText) {
            char *end = nullptr;
            noData = std::strtod(noDataText, &end);
            hasNoData = end != noDataText;
        }

        ElevationRaster decoded;
        decoded.width = static_cast<int>(width);
        decoded.height = static_cast<int>(height);
        const qsizetype sampleCount = static_cast<qsizetype>(width) * height;
        decoded.elevationsMeters.fill(0.0F, sampleCount);
        decoded.validSamples.fill(0, sampleCount);

        if (TIFFIsTiled(tiff)) {
            uint32_t tileWidth = 0, tileHeight = 0;
            if (!TIFFGetField(tiff, TIFFTAG_TILEWIDTH, &tileWidth) ||
                !TIFFGetField(tiff, TIFFTAG_TILELENGTH, &tileHeight) ||
                tileWidth == 0 || tileHeight == 0) {
                if (error) *error = QStringLiteral("Tiled GeoTIFF has invalid tile dimensions.");
                break;
            }
            const uint64_t tileSize = TIFFTileSize64(tiff);
            const uint64_t tileRowSize = TIFFTileRowSize64(tiff);
            if (tileSize == 0 || tileSize > 64ULL * 1024ULL * 1024ULL ||
                tileRowSize < static_cast<uint64_t>(tileWidth) * sizeof(float)) {
                if (error) *error = QStringLiteral("GeoTIFF tile byte layout exceeds supported limits.");
                break;
            }
            std::vector<uint8_t> tile(static_cast<size_t>(tileSize));
            bool tileFailed = false;
            for (uint32_t y = 0; y < height && !tileFailed; y += tileHeight) {
                for (uint32_t x = 0; x < width; x += tileWidth) {
                    if (TIFFReadTile(tiff, tile.data(), x, y, 0, 0) < 0) {
                        if (error) *error = QStringLiteral("LibTIFF could not decode a Copernicus raster tile.");
                        tileFailed = true;
                        break;
                    }
                    const uint32_t rows = qMin(tileHeight, height - y);
                    const uint32_t columns = qMin(tileWidth, width - x);
                    for (uint32_t row = 0; row < rows; ++row) {
                        const uint32_t targetY = orientation == ORIENTATION_BOTLEFT
                            ? height - 1 - (y + row) : y + row;
                        const qsizetype destination =
                            static_cast<qsizetype>(targetY) * width + x;
                        const uint8_t *rowData = tile.data() +
                            static_cast<qsizetype>(row) * tileRowSize;
                        if (!copyFloatSamples(rowData, static_cast<qsizetype>(tileRowSize),
                                columns, &decoded.elevationsMeters, &decoded.validSamples,
                                destination, noData, hasNoData, 1.0, 0.0, error)) {
                            tileFailed = true;
                            break;
                        }
                    }
                    if (tileFailed) break;
                }
            }
            if (tileFailed) break;
        } else {
            const uint64_t scanlineSize = TIFFScanlineSize64(tiff);
            if (scanlineSize < static_cast<uint64_t>(width) * sizeof(float) ||
                scanlineSize > 64ULL * 1024ULL * 1024ULL) {
                if (error) *error = QStringLiteral("Striped GeoTIFF scanline size is invalid.");
                break;
            }
            std::vector<uint8_t> scanline(static_cast<size_t>(scanlineSize));
            bool rowFailed = false;
            for (uint32_t y = 0; y < height; ++y) {
                if (TIFFReadScanline(tiff, scanline.data(), y, 0) < 0) {
                    if (error) *error = QStringLiteral("LibTIFF could not decode a Copernicus raster scanline.");
                    rowFailed = true;
                    break;
                }
                const uint32_t targetY = orientation == ORIENTATION_BOTLEFT
                    ? height - 1 - y : y;
                const qsizetype destination = static_cast<qsizetype>(targetY) * width;
                if (!copyFloatSamples(scanline.data(), static_cast<qsizetype>(scanlineSize),
                        width, &decoded.elevationsMeters, &decoded.validSamples,
                        destination, noData, hasNoData, 1.0, 0.0, error)) {
                    rowFailed = true;
                    break;
                }
            }
            if (rowFailed) break;
        }

        const double sampleOffset = pixelIsArea ? 0.5 : 0.0;
        decoded.westLongitude = originX + sampleOffset * pixelX;
        decoded.eastLongitude = originX + (static_cast<double>(width) - 1.0 + sampleOffset) * pixelX;
        decoded.northLatitude = originY - sampleOffset * pixelY;
        decoded.southLatitude = originY - (static_cast<double>(height) - 1.0 + sampleOffset) * pixelY;
        const double centreLatitude = (decoded.northLatitude + decoded.southLatitude) * 0.5;
        const double latitudeRadians = qDegreesToRadians(centreLatitude);
        const double metresPerDegreeLon = 111412.84 * std::cos(latitudeRadians)
            - 93.5 * std::cos(3.0 * latitudeRadians)
            + 0.118 * std::cos(5.0 * latitudeRadians);
        const double metresPerDegreeLat = 111132.92
            - 559.82 * std::cos(2.0 * latitudeRadians)
            + 1.175 * std::cos(4.0 * latitudeRadians)
            - 0.0023 * std::cos(6.0 * latitudeRadians);
        decoded.pixelSpacingXmeters = pixelX * metresPerDegreeLon;
        decoded.pixelSpacingYmeters = pixelY * metresPerDegreeLat;
        decoded.pixelSpacingMeters = std::sqrt(
            decoded.pixelSpacingXmeters * decoded.pixelSpacingYmeters);
        decoded.nativeResolutionMeters = decoded.pixelSpacingMeters;
        decoded.projection = ElevationRasterProjection::Geographic;
        decoded.providerId = QStringLiteral("copernicus-glo30");
        decoded.datasetId = QStringLiteral("COP-DEM_GLO-30-DGED");
        decoded.verticalDatum = QStringLiteral("EGM2008");
        decoded.horizontalCrs = QStringLiteral("EPSG:4326");
        decoded.horizontalCrsCode = 4326;
        decoded.horizontalUnits = QStringLiteral("degree");
        decoded.pixelIsArea = pixelIsArea;
        decoded.boundsDescribePixelArea = pixelIsArea;
        decoded.hasGeoTransform = true;
        decoded.geoTransform = {originX, pixelX, 0.0, originY, 0.0, -pixelY};

        if (!decoded.isValid() || decoded.eastLongitude <= decoded.westLongitude ||
            decoded.northLatitude <= decoded.southLatitude ||
            decoded.pixelSpacingMeters <= 0.0) {
            if (error) *error = QStringLiteral("Decoded Copernicus elevation raster failed normalized metadata validation.");
            break;
        }
        *raster = std::move(decoded);
        if (error) error->clear();
        success = true;
    } while (false);

    TIFFClose(tiff);
    return success;
}

QString CopernicusGlo30CogAdapter::attribution()
{
    return QStringLiteral("© DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH 2014-2018 provided under COPERNICUS by the European Union and ESA; all rights reserved. Produced using Copernicus WorldDEM-30.");
}

QString CopernicusGlo30CogAdapter::licenceUrl()
{
    return QStringLiteral("https://dataspace.copernicus.eu/explore-data/data-collections/copernicus-contributing-missions/collections-description/COP-DEM");
}

bool ElevationSourceResolver::select(const ElevationRaster *copernicus,
                                     const ElevationRaster *terrarium,
                                     const GeographicBounds &requiredBounds,
                                     ElevationSourceSelection *selection,
                                     QString *error)
{
    if (!selection || !requiredBounds.isValid()) {
        if (error) *error = QStringLiteral("Elevation source selection request is invalid.");
        return false;
    }
    ElevationSourceSelection result;
    if (copernicus && copernicus->providerId == QLatin1String("copernicus-glo30") &&
        copernicus->verticalDatum == QLatin1String("EGM2008") &&
        copernicus->horizontalCrsCode == 4326 &&
        coversBounds(*copernicus, requiredBounds)) {
        result.raster = copernicus;
        result.sourceId = QStringLiteral("copernicus-glo30");
        *selection = result;
        if (error) error->clear();
        return true;
    }

    if (terrarium && terrarium->providerId == QLatin1String("terrarium") &&
        coversBounds(*terrarium, requiredBounds)) {
        result.raster = terrarium;
        result.sourceId = QStringLiteral("terrarium");
        result.fallbackReason = copernicus
            ? QStringLiteral("Copernicus GLO-30 is unavailable, incompatible, or does not cover the complete requested corridor.")
            : QStringLiteral("Copernicus GLO-30 is unavailable; using the Terrarium fallback.");
        *selection = result;
        if (error) error->clear();
        return true;
    }

    if (error) *error = QStringLiteral("Neither Copernicus nor Terrarium provides complete coverage for the requested corridor.");
    return false;
}

} // namespace Terrain3D
