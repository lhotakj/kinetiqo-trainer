#include "terrainmeshserializer.h"

#include <QDataStream>
#include <QIODevice>
#include <limits>
#include <utility>

namespace Terrain3D {
namespace {
constexpr quint32 Magic = 0x4B54334D; // KT3M
constexpr quint16 LegacyFormatVersion = 1;
constexpr quint16 FormatVersion = 2;
constexpr quint32 MaximumVertices = 4U * 1024U * 1024U;
constexpr quint32 MaximumIndices = 12U * 1024U * 1024U;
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
        (version != LegacyFormatVersion && version != FormatVersion) || vertexCount < 3 ||
        vertexCount > MaximumVertices || indexCount < 3 ||
        indexCount > MaximumIndices || indexCount % 3 != 0 ||
        (materialCount != 0 && materialCount != indexCount / 3)) {
        if (error) *error = QStringLiteral("Terrain mesh header is invalid or unsupported.");
        return false;
    }

    const quint64 expectedPayload = static_cast<quint64>(vertexCount) * 12ULL +
                                    static_cast<quint64>(indexCount) * 4ULL +
                                    static_cast<quint64>(materialCount);
    if (expectedPayload + HeaderSizeBytes != static_cast<quint64>(bytes.size())) {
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
        : static_cast<quint8>(MeshMaterial::Landmark);
    for (quint32 i = 0; i < materialCount; ++i) {
        quint8 material = 0;
        stream >> material;
        if (material > maximumMaterial) {
            if (error) *error = QStringLiteral("Terrain mesh material is unsupported by its format version.");
            return false;
        }
        parsed.triangleMaterials.append(material);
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
