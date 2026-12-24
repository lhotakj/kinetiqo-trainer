#include "terrainmeshserializer.h"

#include <QDataStream>
#include <QIODevice>
#include <limits>
#include <utility>

namespace Terrain3D {
namespace {
constexpr quint32 Magic = 0x4B54334D; // KT3M
constexpr quint16 LegacyFormatVersion = 1;
constexpr quint16 MaterialFormatVersion = 2;
constexpr quint16 GridFormatVersion = 3;
constexpr quint16 RoadDetailFormatVersion = 4;
constexpr quint16 FormatVersion = 5;
constexpr quint32 MaximumVertices = 4U * 1024U * 1024U;
constexpr quint32 MaximumIndices = 12U * 1024U * 1024U;
constexpr quint64 MaximumGridSamples = 4ULL * 1024ULL * 1024ULL;
constexpr quint64 HeaderSizeBytes = 42ULL;
}

bool TerrainMeshSerializer::serialize(const TerrainMesh &mesh, QByteArray *bytes,
                                      QString *error)
{
    if (!bytes || !mesh.isValid() ||
        static_cast<quint64>(mesh.vertices.size()) > MaximumVertices ||
        static_cast<quint64>(mesh.indices.size()) > MaximumIndices) {
        if (error) *error = QStringLiteral("Terrain mesh is invalid or exceeds serialization limits.");
        return false;
    }
    const bool hasGrid = mesh.sourceGrid.valid;
    if (hasGrid && !mesh.sourceGrid.isValid()) {
        if (error) *error = QStringLiteral("Terrain mesh source grid metadata is invalid.");
        return false;
    }
    QByteArray output;
    QDataStream stream(&output, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.setFloatingPointPrecision(QDataStream::SinglePrecision);
    stream << Magic << FormatVersion
           << static_cast<quint32>(mesh.vertices.size())
           << static_cast<quint32>(mesh.indices.size())
           << static_cast<quint32>(mesh.triangleMaterials.size())
           << mesh.minimum.x() << mesh.minimum.y() << mesh.minimum.z()
           << mesh.maximum.x() << mesh.maximum.y() << mesh.maximum.z();
    for (const QVector3D &vertex : mesh.vertices)
        stream << vertex.x() << vertex.y() << vertex.z();
    for (quint32 index : mesh.indices) stream << index;
    for (quint8 material : mesh.triangleMaterials) stream << material;
    stream << static_cast<quint8>(hasGrid ? 1 : 0);
    if (hasGrid) {
        const TerrainSourceGridMetadata &grid = mesh.sourceGrid;
        stream.setFloatingPointPrecision(QDataStream::DoublePrecision);
        stream << static_cast<qint32>(grid.width)
               << static_cast<qint32>(grid.height)
               << static_cast<qint32>(grid.sourceRasterWidth)
               << static_cast<qint32>(grid.sourceRasterHeight)
               << static_cast<qint32>(grid.sampleStride)
               << grid.verticalScale
               << static_cast<quint8>(grid.boundsDescribePixelArea ? 1 : 0)
               << static_cast<quint8>(grid.hasRouteFrame ? 1 : 0)
               << static_cast<quint8>(grid.projection)
               << grid.westLongitude << grid.eastLongitude
               << grid.southLatitude << grid.northLatitude
               << grid.originLatitude << grid.originLongitude
               << grid.pixelSpacingXmeters << grid.pixelSpacingYmeters;
        for (int col : grid.sampleColumns) stream << static_cast<qint32>(col);
        for (int row : grid.sampleRows) stream << static_cast<qint32>(row);
        for (quint8 mask : grid.validMask) stream << mask;
        stream.setFloatingPointPrecision(QDataStream::SinglePrecision);
        for (float elevation : grid.elevationsMeters) stream << elevation;
        for (const QVector3D &pos : grid.gridPositions) stream << pos.x() << pos.y() << pos.z();
    }
    if (stream.status() != QDataStream::Ok) {
        if (error) *error = QStringLiteral("Could not serialize terrain mesh data.");
        return false;
    }
    *bytes = std::move(output);
    if (error) error->clear();
    return true;
}

bool TerrainMeshSerializer::deserialize(const QByteArray &bytes, TerrainMesh *mesh,
                                        QString *error)
{
    if (!mesh || static_cast<quint64>(bytes.size()) < HeaderSizeBytes) {
        if (error) *error = QStringLiteral("Terrain mesh file is missing or too small.");
        return false;
    }
    QDataStream stream(bytes);
    stream.setVersion(QDataStream::Qt_6_0);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.setFloatingPointPrecision(QDataStream::SinglePrecision);

    quint32 magic = 0;
    quint16 version = 0;
    quint32 vertexCount = 0;
    quint32 indexCount = 0;
    quint32 materialCount = 0;
    float minX = 0.0F, minY = 0.0F, minZ = 0.0F;
    float maxX = 0.0F, maxY = 0.0F, maxZ = 0.0F;
    stream >> magic >> version >> vertexCount >> indexCount >> materialCount
           >> minX >> minY >> minZ >> maxX >> maxY >> maxZ;

    if (stream.status() != QDataStream::Ok || magic != Magic ||
        (version != LegacyFormatVersion && version != MaterialFormatVersion &&
         version != GridFormatVersion && version != RoadDetailFormatVersion &&
         version != FormatVersion) || vertexCount < 3 ||
        vertexCount > MaximumVertices || indexCount < 3 ||
        indexCount > MaximumIndices || indexCount % 3 != 0 ||
        (materialCount != 0 && materialCount != indexCount / 3)) {
        if (error) *error = QStringLiteral("Terrain mesh header is invalid or unsupported.");
        return false;
    }

    const quint64 expectedPayload = static_cast<quint64>(vertexCount) * 12ULL +
                                    static_cast<quint64>(indexCount) * 4ULL +
                                    static_cast<quint64>(materialCount);
    const quint64 baseSize = HeaderSizeBytes + expectedPayload;
    const bool hasGridFlag = (version == GridFormatVersion ||
                              version == RoadDetailFormatVersion ||
                              version == FormatVersion);
    if ((!hasGridFlag && baseSize != static_cast<quint64>(bytes.size())) ||
        (hasGridFlag && baseSize + 1ULL > static_cast<quint64>(bytes.size()))) {
        if (error) *error = QStringLiteral("Terrain mesh payload length does not match its header.");
        return false;
    }

    TerrainMesh parsed;
    parsed.minimum = QVector3D(minX, minY, minZ);
    parsed.maximum = QVector3D(maxX, maxY, maxZ);
    parsed.vertices.reserve(static_cast<qsizetype>(vertexCount));
    for (quint32 i = 0; i < vertexCount; ++i) {
        float x = 0.0F, y = 0.0F, z = 0.0F;
        stream >> x >> y >> z;
        parsed.vertices.append(QVector3D(x, y, z));
    }
    parsed.indices.reserve(static_cast<qsizetype>(indexCount));
    for (quint32 i = 0; i < indexCount; ++i) {
        quint32 index = 0;
        stream >> index;
        parsed.indices.append(index);
    }
    parsed.triangleMaterials.reserve(static_cast<qsizetype>(materialCount));
    const quint8 maximumMaterial = version == LegacyFormatVersion
        ? static_cast<quint8>(MeshMaterial::Road)
        : (version == FormatVersion
               ? static_cast<quint8>(MeshMaterial::BuildingRoofSlate)
               : (version == RoadDetailFormatVersion
                      ? static_cast<quint8>(MeshMaterial::RoadMarking)
                      : static_cast<quint8>(MeshMaterial::Landmark)));
    for (quint32 i = 0; i < materialCount; ++i) {
        quint8 material = 0;
        stream >> material;
        if (material > maximumMaterial) {
            if (error) *error = QStringLiteral("Terrain mesh material is unsupported by its format version.");
            return false;
        }
        parsed.triangleMaterials.append(material);
    }

    if (hasGridFlag) {
        quint8 hasGrid = 0;
        stream >> hasGrid;
        if (stream.status() != QDataStream::Ok || hasGrid > 1) {
            if (error) *error = QStringLiteral("Terrain mesh source grid flag is invalid.");
            return false;
        }
        if (hasGrid == 0) {
            if (baseSize + 1ULL != static_cast<quint64>(bytes.size())) {
                if (error) *error = QStringLiteral("Terrain mesh contains unexpected trailing bytes.");
                return false;
            }
        } else {
            constexpr quint64 GridHeaderBytes = 5ULL * 4ULL + 9ULL * 8ULL + 3ULL;
            if (baseSize + 1ULL + GridHeaderBytes > static_cast<quint64>(bytes.size())) {
                if (error) *error = QStringLiteral("Terrain mesh source grid header is truncated.");
                return false;
            }
            TerrainSourceGridMetadata grid;
            qint32 width = 0, height = 0, srcWidth = 0, srcHeight = 0, stride = 0;
            quint8 pixelArea = 0, hasRoute = 0, proj = 0;
            stream.setFloatingPointPrecision(QDataStream::DoublePrecision);
            stream >> width >> height >> srcWidth >> srcHeight >> stride
                   >> grid.verticalScale >> pixelArea >> hasRoute >> proj
                   >> grid.westLongitude >> grid.eastLongitude
                   >> grid.southLatitude >> grid.northLatitude
                   >> grid.originLatitude >> grid.originLongitude
                   >> grid.pixelSpacingXmeters >> grid.pixelSpacingYmeters;
            if (stream.status() != QDataStream::Ok || width < 2 || height < 2 ||
                pixelArea > 1 || hasRoute > 1 || proj > 1) {
                if (error) *error = QStringLiteral("Terrain mesh source grid header is invalid.");
                return false;
            }
            const quint64 sampleCount = static_cast<quint64>(width) * static_cast<quint64>(height);
            if (sampleCount > MaximumGridSamples) {
                if (error) *error = QStringLiteral("Terrain mesh source grid exceeds safe sample limits.");
                return false;
            }
            const quint64 expectedGridTail =
                (static_cast<quint64>(width) + static_cast<quint64>(height)) * 4ULL +
                sampleCount * (1ULL + 4ULL + 12ULL);
            if (baseSize + 1ULL + GridHeaderBytes + expectedGridTail != static_cast<quint64>(bytes.size())) {
                if (error) *error = QStringLiteral("Terrain mesh source grid payload size mismatch.");
                return false;
            }
            grid.valid = true;
            grid.width = width;
            grid.height = height;
            grid.sourceRasterWidth = srcWidth;
            grid.sourceRasterHeight = srcHeight;
            grid.sampleStride = stride;
            grid.boundsDescribePixelArea = pixelArea != 0;
            grid.hasRouteFrame = hasRoute != 0;
            grid.projection = proj == 1 ? ElevationRasterProjection::WebMercator
                                        : ElevationRasterProjection::Geographic;
            grid.sampleColumns.reserve(width);
            for (int i = 0; i < width; ++i) {
                qint32 col = 0; stream >> col; grid.sampleColumns.append(col);
            }
            grid.sampleRows.reserve(height);
            for (int i = 0; i < height; ++i) {
                qint32 row = 0; stream >> row; grid.sampleRows.append(row);
            }
            grid.validMask.reserve(static_cast<qsizetype>(sampleCount));
            for (quint64 i = 0; i < sampleCount; ++i) {
                quint8 mask = 0; stream >> mask; grid.validMask.append(mask);
            }
            stream.setFloatingPointPrecision(QDataStream::SinglePrecision);
            grid.elevationsMeters.reserve(static_cast<qsizetype>(sampleCount));
            for (quint64 i = 0; i < sampleCount; ++i) {
                float elevation = 0.0F; stream >> elevation; grid.elevationsMeters.append(elevation);
            }
            grid.gridPositions.reserve(static_cast<qsizetype>(sampleCount));
            for (quint64 i = 0; i < sampleCount; ++i) {
                float x = 0.0F, y = 0.0F, z = 0.0F; stream >> x >> y >> z;
                grid.gridPositions.append(QVector3D(x, y, z));
            }
            if (stream.status() != QDataStream::Ok || !grid.isValid()) {
                if (error) *error = QStringLiteral("Terrain mesh source grid payload failed validation.");
                return false;
            }
            parsed.sourceGrid = std::move(grid);
        }
    }

    if (stream.status() != QDataStream::Ok || !parsed.isValid()) {
        if (error) *error = QStringLiteral("Terrain mesh payload failed geometry validation.");
        return false;
    }
    *mesh = std::move(parsed);
    if (error) error->clear();
    return true;
}

} // namespace Terrain3D
