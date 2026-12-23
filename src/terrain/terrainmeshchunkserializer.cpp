#include "terrainmeshchunkserializer.h"

#include "terrainmeshserializer.h"

#include <QDataStream>
#include <QIODevice>
#include <cmath>
#include <utility>

namespace Terrain3D {
namespace {
constexpr quint32 Magic = 0x4B543343; // KT3C
constexpr quint16 FormatVersion = 1;
constexpr quint64 HeaderSizeBytes = 38ULL;
constexpr quint64 MaximumPayloadBytes = 128ULL * 1024ULL * 1024ULL;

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
        version != FormatVersion || payloadSize < 42U ||
        payloadSize > MaximumPayloadBytes ||
        static_cast<quint64>(bytes.size()) != HeaderSizeBytes + payloadSize ||
        !finiteOrigin(QVector3D(originX, originY, originZ))) {
        if (error) *error = QStringLiteral("Terrain chunk header is invalid or unsupported.");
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
    TerrainMeshChunk parsed;
    parsed.column = column;
    parsed.row = row;
    parsed.worldOrigin = QVector3D(originX, originY, originZ);
    parsed.mesh = std::move(parsedMesh);
    *chunk = std::move(parsed);
    if (error) error->clear();
    return true;
}

} // namespace Terrain3D
