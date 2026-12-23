#include "terrainmeshchunker.h"

#include <cmath>
#include <QtMath>
#include <limits>
#include <map>
#include <utility>

namespace Terrain3D {
namespace {
constexpr qsizetype MaximumChunkCount = 65536;
constexpr qsizetype MaximumChunkIndices = 12LL * 1024LL * 1024LL;

bool gridCoordinate(double value, double chunkSize, qint64 *coordinate)
{
    if (!coordinate || !std::isfinite(value)) return false;
    const double cell = std::floor(value / chunkSize);
    const long double wideCell = static_cast<long double>(cell);
    if (!std::isfinite(cell) ||
        wideCell < static_cast<long double>(std::numeric_limits<qint64>::min()) ||
        wideCell > static_cast<long double>(std::numeric_limits<qint64>::max())) return false;
    *coordinate = static_cast<qint64>(cell);
    return true;
}

void includeVertex(TerrainMesh *mesh, const QVector3D &vertex)
{
    if (mesh->vertices.size() == 1) {
        mesh->minimum = vertex;
        mesh->maximum = vertex;
        return;
    }
    mesh->minimum.setX(qMin(mesh->minimum.x(), vertex.x()));
    mesh->minimum.setY(qMin(mesh->minimum.y(), vertex.y()));
    mesh->minimum.setZ(qMin(mesh->minimum.z(), vertex.z()));
    mesh->maximum.setX(qMax(mesh->maximum.x(), vertex.x()));
    mesh->maximum.setY(qMax(mesh->maximum.y(), vertex.y()));
    mesh->maximum.setZ(qMax(mesh->maximum.z(), vertex.z()));
}
}


TerrainChunkSelection TerrainMeshChunker::selectVisible(
    const QVector<TerrainMeshChunk> &chunks, const QSize &viewport,
    const SoftwareRenderOptions &options)
{
    TerrainChunkSelection result;
    result.visibleChunkIndices.reserve(chunks.size());
    if (!options.usePerspectiveCamera || viewport.width() < 2 || viewport.height() < 2) {
        for (int i = 0; i < chunks.size(); ++i) {
            result.visibleChunkIndices.append(i);
            result.totalTriangles += chunks.at(i).mesh.triangleCount();
        }
        result.visibleTriangles = result.totalTriangles;
        return result;
    }
    QVector3D forward = options.cameraTarget - options.cameraPosition;
    QVector3D right = QVector3D::crossProduct(forward, options.cameraUp);
    if (forward.lengthSquared() < 1e-8F || right.lengthSquared() < 1e-8F ||
        !std::isfinite(options.fieldOfViewDegrees) ||
        options.fieldOfViewDegrees < 20.0 || options.fieldOfViewDegrees > 100.0) {
        for (int i = 0; i < chunks.size(); ++i) {
            result.visibleChunkIndices.append(i);
            result.totalTriangles += chunks.at(i).mesh.triangleCount();
        }
        result.visibleTriangles = result.totalTriangles;
        return result;
    }
    forward.normalize();
    right.normalize();
    const QVector3D up = QVector3D::crossProduct(right, forward).normalized();
    const double tangent = std::tan(qDegreesToRadians(options.fieldOfViewDegrees) * 0.5);
    const double horizontal = tangent * static_cast<double>(viewport.width()) / viewport.height();
    const auto allOutside = [](const QVector<double> &values) {
        return std::all_of(values.cbegin(), values.cend(), [](double v) { return v < 0.0; });
    };
    for (int i = 0; i < chunks.size(); ++i) {
        const TerrainMeshChunk &chunk = chunks.at(i);
        result.totalTriangles += chunk.mesh.triangleCount();
        const QVector3D lo = chunk.mesh.minimum + chunk.worldOrigin;
        const QVector3D hi = chunk.mesh.maximum + chunk.worldOrigin;
        QVector<double> nearD, leftD, rightD, topD, bottomD;
        for (int corner = 0; corner < 8; ++corner) {
            const QVector3D p((corner & 1) ? hi.x() : lo.x(),
                              (corner & 2) ? hi.y() : lo.y(),
                              (corner & 4) ? hi.z() : lo.z());
            const QVector3D rel = p - options.cameraPosition;
            const double x = QVector3D::dotProduct(rel, right);
            const double y = QVector3D::dotProduct(rel, up);
            const double z = QVector3D::dotProduct(rel, forward);
            nearD.append(z - 0.1);
            leftD.append(x + z * horizontal);
            rightD.append(z * horizontal - x);
            topD.append(y + z * tangent);
            bottomD.append(z * tangent - y);
        }
        if (allOutside(nearD) || allOutside(leftD) || allOutside(rightD) ||
            allOutside(topD) || allOutside(bottomD)) continue;
        result.visibleChunkIndices.append(i);
        result.visibleTriangles += chunk.mesh.triangleCount();
    }
    return result;
}

bool TerrainMeshChunker::assemble(const QVector<TerrainMeshChunk> &chunks,
                                  const QVector<int> &indices,
                                  TerrainMesh *mesh, QString *error)
{
    if (!mesh || indices.isEmpty()) {
        if (error) *error = QStringLiteral("Visible terrain chunk selection is empty or has no output mesh.");
        return false;
    }
    qsizetype vertices = 0, indexCount = 0, materials = 0;
    for (int index : indices) {
        if (index < 0 || index >= chunks.size()) {
            if (error) *error = QStringLiteral("Visible terrain chunk index is out of range.");
            return false;
        }
        const TerrainMesh &part = chunks.at(index).mesh;
        if (!part.isValid() || part.vertices.size() > static_cast<qsizetype>(std::numeric_limits<quint32>::max()) - vertices ||
            part.indices.size() > std::numeric_limits<qsizetype>::max() - indexCount ||
            part.triangleMaterials.size() > std::numeric_limits<qsizetype>::max() - materials) {
            if (error) *error = QStringLiteral("Visible terrain chunks exceed safe mesh assembly limits.");
            return false;
        }
        vertices += part.vertices.size();
        indexCount += part.indices.size();
        materials += part.triangleMaterials.size();
    }
    TerrainMesh output;
    output.vertices.reserve(vertices);
    output.indices.reserve(indexCount);
    output.triangleMaterials.reserve(materials);
    bool first = true;
    for (int index : indices) {
        const TerrainMeshChunk &chunk = chunks.at(index);
        const quint32 offset = static_cast<quint32>(output.vertices.size());
        for (const QVector3D &local : chunk.mesh.vertices) {
            const QVector3D world = local + chunk.worldOrigin;
            output.vertices.append(world);
            if (first) { output.minimum = world; output.maximum = world; first = false; }
            else {
                output.minimum.setX(qMin(output.minimum.x(), world.x()));
                output.minimum.setY(qMin(output.minimum.y(), world.y()));
                output.minimum.setZ(qMin(output.minimum.z(), world.z()));
                output.maximum.setX(qMax(output.maximum.x(), world.x()));
                output.maximum.setY(qMax(output.maximum.y(), world.y()));
                output.maximum.setZ(qMax(output.maximum.z(), world.z()));
            }
        }
        for (quint32 value : chunk.mesh.indices) output.indices.append(offset + value);
        if (!chunk.mesh.triangleMaterials.isEmpty()) output.triangleMaterials.append(chunk.mesh.triangleMaterials);
    }
    if (!output.isValid()) {
        if (error) *error = QStringLiteral("Visible terrain chunk assembly produced an invalid mesh.");
        return false;
    }
    *mesh = std::move(output);
    if (error) error->clear();
    return true;
}

bool TerrainMeshChunker::build(const TerrainMesh &source, double chunkSizeMeters,
                               QVector<TerrainMeshChunk> *chunks, QString *error)
{
    if (!chunks || !source.isValid() ||
        source.indices.size() > MaximumChunkIndices ||
        !std::isfinite(chunkSizeMeters) ||
        chunkSizeMeters <= 0.0 || chunkSizeMeters > 1000000.0) {
        if (error) *error = QStringLiteral(
            "Terrain chunking requires a valid bounded mesh, output and chunk size in (0, 1000000] metres.");
        return false;
    }

    using GridKey = std::pair<qint64, qint64>;
    std::map<GridKey, TerrainMeshChunk> partitioned;
    std::map<GridKey, std::map<quint32, quint32>> vertexMaps;

    for (qsizetype triangle = 0; triangle < source.indices.size(); triangle += 3) {
        const quint32 ia = source.indices.at(triangle);
        const quint32 ib = source.indices.at(triangle + 1);
        const quint32 ic = source.indices.at(triangle + 2);
        const QVector3D &a = source.vertices.at(static_cast<qsizetype>(ia));
        const QVector3D &b = source.vertices.at(static_cast<qsizetype>(ib));
        const QVector3D &c = source.vertices.at(static_cast<qsizetype>(ic));
        const double centroidX = (static_cast<double>(a.x()) + b.x() + c.x()) / 3.0;
        const double centroidY = (static_cast<double>(a.y()) + b.y() + c.y()) / 3.0;
        qint64 column = 0;
        qint64 row = 0;
        if (!gridCoordinate(centroidX, chunkSizeMeters, &column) ||
            !gridCoordinate(centroidY, chunkSizeMeters, &row)) {
            if (error) *error = QStringLiteral("Terrain triangle centroid exceeds the chunk grid range.");
            return false;
        }

        const GridKey key{column, row};
        if (partitioned.find(key) == partitioned.end()) {
            if (static_cast<qsizetype>(partitioned.size()) >= MaximumChunkCount) {
                if (error) *error = QStringLiteral("Terrain mesh exceeds the safe chunk count.");
                return false;
            }
            const double originX = static_cast<double>(column) * chunkSizeMeters;
            const double originY = static_cast<double>(row) * chunkSizeMeters;
            if (!std::isfinite(originX) || !std::isfinite(originY) ||
                std::abs(originX) > std::numeric_limits<float>::max() ||
                std::abs(originY) > std::numeric_limits<float>::max()) {
                if (error) *error = QStringLiteral("Terrain chunk origin exceeds the supported coordinate range.");
                return false;
            }
            TerrainMeshChunk chunk;
            chunk.column = column;
            chunk.row = row;
            chunk.worldOrigin = QVector3D(static_cast<float>(originX),
                                          static_cast<float>(originY), 0.0F);
            partitioned.emplace(key, std::move(chunk));
        }

        TerrainMeshChunk &chunk = partitioned.find(key)->second;
        auto &vertexMap = vertexMaps[key];
        const quint32 sourceIndices[] = {ia, ib, ic};
        for (quint32 sourceIndex : sourceIndices) {
            auto found = vertexMap.find(sourceIndex);
            quint32 localIndex = 0;
            if (found == vertexMap.end()) {
                const QVector3D &worldVertex =
                    source.vertices.at(static_cast<qsizetype>(sourceIndex));
                const QVector3D localVertex = worldVertex - chunk.worldOrigin;
                if (!std::isfinite(localVertex.x()) ||
                    !std::isfinite(localVertex.y()) ||
                    !std::isfinite(localVertex.z())) {
                    if (error) *error = QStringLiteral("Terrain chunk produced a non-finite local vertex.");
                    return false;
                }
                localIndex = static_cast<quint32>(chunk.mesh.vertices.size());
                chunk.mesh.vertices.append(localVertex);
                includeVertex(&chunk.mesh, localVertex);
                vertexMap.emplace(sourceIndex, localIndex);
            } else {
                localIndex = found->second;
            }
            chunk.mesh.indices.append(localIndex);
        }
        if (!source.triangleMaterials.isEmpty())
            chunk.mesh.triangleMaterials.append(source.triangleMaterials.at(triangle / 3));
    }

    QVector<TerrainMeshChunk> result;
    result.reserve(static_cast<qsizetype>(partitioned.size()));
    for (auto &entry : partitioned) {
        if (!entry.second.mesh.isValid()) {
            if (error) *error = QStringLiteral("Terrain chunk failed geometry validation.");
            return false;
        }
        result.append(std::move(entry.second));
    }
    if (result.isEmpty()) {
        if (error) *error = QStringLiteral("Terrain mesh did not produce any chunks.");
        return false;
    }
    *chunks = std::move(result);
    if (error) error->clear();
    return true;
}

} // namespace Terrain3D
