#include "terrainmeshchunkserializer.h"

#include "terrainmeshserializer.h"

#include <QDataStream>
#include <QIODevice>
#include <cmath>
#include <utility>

namespace Terrain3D {
namespace {
constexpr quint32 Magic = 0x4B543343; // KT3C
constexpr quint16 LegacyFormatVersion = 1;
constexpr quint16 FormatVersion = 2;
constexpr quint64 HeaderSizeBytes = 38ULL;
constexpr quint64 MaximumPayloadBytes = 128ULL * 1024ULL * 1024ULL;
constexpr quint64 MaximumChunkGridSamples = 4ULL * 1024ULL * 1024ULL;

bool finiteOrigin(const QVector3D &origin)
{
    return std::isfinite(origin.x()) && std::isfinite(origin.y()) &&
           std::isfinite(origin.z());
}
}

bool TerrainMeshChunkSerializer::serialize(const TerrainMeshChunk &chunk,
                                           QByteArray *bytes, QString *error)
{
    if (!bytes || !chunk.mesh.isValid() || !finiteOrigin(chunk.worldOrigin)) {
        if (error) *error = QStringLiteral(
            "Terrain chunk is invalid or has a non-finite world origin.");
        return false;
    }
    const bool hasGrid = chunk.gridMetadata.valid;
    if (hasGrid && !chunk.gridMetadata.isValid()) {
        if (error) *error = QStringLiteral("Terrain chunk grid metadata is invalid.");
        return false;
    }

    QByteArray meshBytes;
    if (!TerrainMeshSerializer::serialize(chunk.mesh, &meshBytes, error))
        return false;
    if (static_cast<quint64>(meshBytes.size()) > MaximumPayloadBytes) {
        if (error) *error = QStringLiteral("Terrain chunk payload exceeds the safe size limit.");
        return false;
    }

    QByteArray output;
    QDataStream stream(&output, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.setFloatingPointPrecision(QDataStream::SinglePrecision);
    stream << Magic << FormatVersion << chunk.column << chunk.row
           << chunk.worldOrigin.x() << chunk.worldOrigin.y() << chunk.worldOrigin.z()
           << static_cast<quint32>(meshBytes.size());
    if (stream.status() != QDataStream::Ok || stream.writeRawData(
            meshBytes.constData(), meshBytes.size()) != meshBytes.size()) {
        if (error) *error = QStringLiteral("Could not serialize terrain chunk payload.");
        return false;
    }
    stream << static_cast<quint8>(hasGrid ? 1 : 0);
    if (hasGrid) {
        const TerrainChunkGridMetadata &grid = chunk.gridMetadata;
        stream.setFloatingPointPrecision(QDataStream::DoublePrecision);
        stream << static_cast<qint32>(grid.startColumn)
               << static_cast<qint32>(grid.startRow)
               << static_cast<qint32>(grid.width)
               << static_cast<qint32>(grid.height)
               << static_cast<qint32>(grid.parentGridWidth)
               << static_cast<qint32>(grid.parentGridHeight)
               << grid.verticalScale
               << grid.boundaryFlags;
        for (quint8 mask : grid.validMask) stream << mask;
        stream.setFloatingPointPrecision(QDataStream::SinglePrecision);
        for (const QVector3D &pos : grid.localPositions)
            stream << pos.x() << pos.y() << pos.z();
    }
    if (stream.status() != QDataStream::Ok) {
        if (error) *error = QStringLiteral("Could not serialize terrain chunk grid metadata.");
        return false;
    }
    *bytes = std::move(output);
    if (error) error->clear();
    return true;
}

bool TerrainMeshChunkSerializer::deserialize(const QByteArray &bytes,
                                             TerrainMeshChunk *chunk, QString *error)
{
    if (!chunk || static_cast<quint64>(bytes.size()) < HeaderSizeBytes) {
        if (error) *error = QStringLiteral("Terrain chunk file is missing or too small.");
        return false;
    }

    QDataStream stream(bytes);
    stream.setVersion(QDataStream::Qt_6_0);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.setFloatingPointPrecision(QDataStream::SinglePrecision);

    quint32 magic = 0;
    quint16 version = 0;
    qint64 column = 0;
    qint64 row = 0;
    float originX = 0.0F, originY = 0.0F, originZ = 0.0F;
    quint32 payloadSize = 0;
    stream >> magic >> version >> column >> row
           >> originX >> originY >> originZ >> payloadSize;
    if (stream.status() != QDataStream::Ok || magic != Magic ||
        (version != LegacyFormatVersion && version != FormatVersion) ||
        payloadSize < 42U || payloadSize > MaximumPayloadBytes ||
        !finiteOrigin(QVector3D(originX, originY, originZ))) {
        if (error) *error = QStringLiteral("Terrain chunk header is invalid or unsupported.");
        return false;
    }
    const quint64 meshEnd = HeaderSizeBytes + payloadSize;
    if ((version == LegacyFormatVersion && static_cast<quint64>(bytes.size()) != meshEnd) ||
        (version == FormatVersion && static_cast<quint64>(bytes.size()) < meshEnd + 1ULL)) {
        if (error) *error = QStringLiteral("Terrain chunk payload length is invalid.");
        return false;
    }

    QByteArray meshBytes(static_cast<qsizetype>(payloadSize), Qt::Uninitialized);
    if (stream.readRawData(meshBytes.data(), static_cast<int>(payloadSize)) !=
        static_cast<int>(payloadSize)) {
        if (error) *error = QStringLiteral("Terrain chunk payload is truncated.");
        return false;
    }

    TerrainMesh parsedMesh;
    if (!TerrainMeshSerializer::deserialize(meshBytes, &parsedMesh, error))
        return false;

    TerrainChunkGridMetadata parsedGrid;
    if (version == FormatVersion) {
        quint8 hasGrid = 0;
        stream >> hasGrid;
        if (stream.status() != QDataStream::Ok || hasGrid > 1) {
            if (error) *error = QStringLiteral("Terrain chunk grid metadata flag is invalid.");
            return false;
        }
        if (hasGrid == 0) {
            if (static_cast<quint64>(bytes.size()) != meshEnd + 1ULL) {
                if (error) *error = QStringLiteral("Terrain chunk contains unexpected trailing bytes.");
                return false;
            }
        } else {
            constexpr quint64 GridHeaderBytes = 6ULL * 4ULL + 8ULL + 1ULL;
            if (static_cast<quint64>(bytes.size()) < meshEnd + 1ULL + GridHeaderBytes) {
                if (error) *error = QStringLiteral("Terrain chunk grid header is truncated.");
                return false;
            }
            qint32 startCol = 0, startRow = 0, width = 0, height = 0;
            qint32 parentW = 0, parentH = 0;
            double verticalScale = 1.0;
            quint8 flags = 0;
            stream.setFloatingPointPrecision(QDataStream::DoublePrecision);
            stream >> startCol >> startRow >> width >> height
                   >> parentW >> parentH >> verticalScale >> flags;
            if (stream.status() != QDataStream::Ok || width < 2 || height < 2) {
                if (error) *error = QStringLiteral("Terrain chunk grid dimensions are invalid.");
                return false;
            }
            const quint64 sampleCount = static_cast<quint64>(width) * static_cast<quint64>(height);
            if (sampleCount > MaximumChunkGridSamples) {
                if (error) *error = QStringLiteral("Terrain chunk grid exceeds safe sample limits.");
                return false;
            }
            const quint64 expectedTail = sampleCount * (1ULL + 12ULL);
            if (static_cast<quint64>(bytes.size()) != meshEnd + 1ULL + GridHeaderBytes + expectedTail) {
                if (error) *error = QStringLiteral("Terrain chunk grid payload size mismatch.");
                return false;
            }
            parsedGrid.valid = true;
            parsedGrid.startColumn = startCol;
            parsedGrid.startRow = startRow;
            parsedGrid.width = width;
            parsedGrid.height = height;
            parsedGrid.parentGridWidth = parentW;
            parsedGrid.parentGridHeight = parentH;
            parsedGrid.verticalScale = verticalScale;
            parsedGrid.boundaryFlags = flags;
            parsedGrid.validMask.reserve(static_cast<qsizetype>(sampleCount));
            for (quint64 i = 0; i < sampleCount; ++i) {
                quint8 mask = 0; stream >> mask; parsedGrid.validMask.append(mask);
            }
            stream.setFloatingPointPrecision(QDataStream::SinglePrecision);
            parsedGrid.localPositions.reserve(static_cast<qsizetype>(sampleCount));
            for (quint64 i = 0; i < sampleCount; ++i) {
                float x = 0.0F, y = 0.0F, z = 0.0F; stream >> x >> y >> z;
                parsedGrid.localPositions.append(QVector3D(x, y, z));
            }
            if (stream.status() != QDataStream::Ok || !parsedGrid.isValid()) {
                if (error) *error = QStringLiteral("Terrain chunk grid metadata failed validation.");
                return false;
            }
        }
    }

    TerrainMeshChunk parsed;
    parsed.column = column;
    parsed.row = row;
    parsed.worldOrigin = QVector3D(originX, originY, originZ);
    parsed.mesh = std::move(parsedMesh);
    parsed.gridMetadata = std::move(parsedGrid);
    *chunk = std::move(parsed);
    if (error) error->clear();
    return true;
}

} // namespace Terrain3D
