#include "terrainscenebuilder.h"

#include <limits>
#include <utility>

namespace Terrain3D {

bool TerrainSceneBuilder::combine(const TerrainMesh &terrain, const RoadGeometry &road,
                                  TerrainMesh *scene, QString *error)
{
    if (!scene) {
        if (error) *error = QStringLiteral("Output terrain scene mesh is null.");
        return false;
    }
    if (!terrain.isValid() || !road.isValid() ||
        static_cast<quint64>(terrain.vertices.size()) +
            static_cast<quint64>(road.vertices.size()) >
                std::numeric_limits<quint32>::max()) {
        if (error) *error = QStringLiteral("Terrain or road geometry is invalid or too large.");
        return false;
    }

    TerrainMesh combined = terrain;
    if (combined.triangleMaterials.isEmpty()) {
        combined.triangleMaterials.fill(static_cast<quint8>(MeshMaterial::Terrain),
                                        combined.triangleCount());
    }
    const quint32 vertexOffset = static_cast<quint32>(combined.vertices.size());
    combined.vertices.reserve(combined.vertices.size() + road.vertices.size());
    combined.indices.reserve(combined.indices.size() + road.indices.size());
    combined.triangleMaterials.reserve(combined.triangleMaterials.size() + road.triangleCount());

    for (const QVector3D &vertex : road.vertices) {
        combined.vertices.append(vertex);
        combined.minimum.setX(qMin(combined.minimum.x(), vertex.x()));
        combined.minimum.setY(qMin(combined.minimum.y(), vertex.y()));
        combined.minimum.setZ(qMin(combined.minimum.z(), vertex.z()));
        combined.maximum.setX(qMax(combined.maximum.x(), vertex.x()));
        combined.maximum.setY(qMax(combined.maximum.y(), vertex.y()));
        combined.maximum.setZ(qMax(combined.maximum.z(), vertex.z()));
    }
    for (quint32 index : road.indices) combined.indices.append(vertexOffset + index);
    MeshMaterial roadMaterial = MeshMaterial::Road;
    if (road.useSurfaceMaterials) {
        if (road.dominantSurface == RoadSurfaceType::Gravel) roadMaterial = MeshMaterial::RoadGravel;
        else if (road.dominantSurface == RoadSurfaceType::DirtTrail) roadMaterial = MeshMaterial::RoadDirt;
    }
    for (int i = 0; i < road.triangleCount(); ++i)
        combined.triangleMaterials.append(static_cast<quint8>(roadMaterial));

    auto appendRoadLayer = [&combined](const QVector<QVector3D> &verts,
                                       const QVector<quint32> &inds,
                                       MeshMaterial material) {
        if (verts.isEmpty() || inds.isEmpty() || inds.size() % 3 != 0) return;
        const quint32 offset = static_cast<quint32>(combined.vertices.size());
        combined.vertices.reserve(combined.vertices.size() + verts.size());
        combined.indices.reserve(combined.indices.size() + inds.size());
        combined.triangleMaterials.reserve(combined.triangleMaterials.size() + inds.size() / 3);
        for (const QVector3D &vertex : verts) {
            combined.vertices.append(vertex);
            combined.minimum.setX(qMin(combined.minimum.x(), vertex.x()));
            combined.minimum.setY(qMin(combined.minimum.y(), vertex.y()));
            combined.minimum.setZ(qMin(combined.minimum.z(), vertex.z()));
            combined.maximum.setX(qMax(combined.maximum.x(), vertex.x()));
            combined.maximum.setY(qMax(combined.maximum.y(), vertex.y()));
            combined.maximum.setZ(qMax(combined.maximum.z(), vertex.z()));
        }
        for (quint32 index : inds) combined.indices.append(offset + index);
        for (qsizetype i = 0; i < inds.size() / 3; ++i)
            combined.triangleMaterials.append(static_cast<quint8>(material));
    };
    appendRoadLayer(road.shoulderVertices, road.shoulderIndices, MeshMaterial::RoadShoulder);
    appendRoadLayer(road.embankmentVertices, road.embankmentIndices, MeshMaterial::Terrain);
    appendRoadLayer(road.edgeLineVertices, road.edgeLineIndices, MeshMaterial::RoadEdgeLine);
    appendRoadLayer(road.markingVertices, road.markingIndices, MeshMaterial::RoadMarking);
    appendRoadLayer(road.ditchVertices, road.ditchIndices, MeshMaterial::RoadDitch);

    if (combined.sourceGrid.valid && !combined.sourceGrid.isValid()) {
        if (error) *error = QStringLiteral("Terrain source grid metadata failed validation.");
        return false;
    }
    if (!combined.isValid()) {
        if (error) *error = QStringLiteral("Combined terrain scene mesh failed validation.");
        return false;
    }
    *scene = std::move(combined);
    if (error) error->clear();
    return true;
}


bool TerrainSceneBuilder::append(const TerrainMesh &base, const TerrainMesh &overlay,
                                 TerrainMesh *scene, QString *error)
{
    if (!scene || !base.isValid()) {
        if (error) *error = QStringLiteral("Base terrain scene or output target is invalid.");
        return false;
    }
    if (overlay.vertices.isEmpty() && overlay.indices.isEmpty()) {
        *scene = base;
        if (error) error->clear();
        return true;
    }
    if (!overlay.isValid() ||
        static_cast<quint64>(base.vertices.size()) +
            static_cast<quint64>(overlay.vertices.size()) >
                std::numeric_limits<quint32>::max()) {
        if (error) *error = QStringLiteral("Overlay geometry is invalid or too large.");
        return false;
    }

    TerrainMesh combined = base;
    if (combined.triangleMaterials.isEmpty())
        combined.triangleMaterials.fill(static_cast<quint8>(MeshMaterial::Terrain),
                                        combined.triangleCount());
    const quint32 offset = static_cast<quint32>(combined.vertices.size());
    combined.vertices.reserve(combined.vertices.size() + overlay.vertices.size());
    combined.indices.reserve(combined.indices.size() + overlay.indices.size());
    combined.triangleMaterials.reserve(combined.triangleMaterials.size() +
                                         overlay.triangleCount());
    for (const QVector3D &vertex : overlay.vertices) {
        combined.vertices.append(vertex);
        combined.minimum.setX(qMin(combined.minimum.x(), vertex.x()));
        combined.minimum.setY(qMin(combined.minimum.y(), vertex.y()));
        combined.minimum.setZ(qMin(combined.minimum.z(), vertex.z()));
        combined.maximum.setX(qMax(combined.maximum.x(), vertex.x()));
        combined.maximum.setY(qMax(combined.maximum.y(), vertex.y()));
        combined.maximum.setZ(qMax(combined.maximum.z(), vertex.z()));
    }
    for (quint32 index : overlay.indices) combined.indices.append(offset + index);
    if (overlay.triangleMaterials.isEmpty()) {
        for (int i = 0; i < overlay.triangleCount(); ++i)
            combined.triangleMaterials.append(static_cast<quint8>(MeshMaterial::Terrain));
    } else {
        for (quint8 material : overlay.triangleMaterials)
            combined.triangleMaterials.append(material);
    }
    if (combined.sourceGrid.valid && !combined.sourceGrid.isValid()) {
        if (error) *error = QStringLiteral("Terrain source grid metadata failed validation.");
        return false;
    }
    if (!combined.isValid()) {
        if (error) *error = QStringLiteral("Combined terrain and OSM scene failed validation.");
        return false;
    }
    *scene = std::move(combined);
    if (error) error->clear();
    return true;
}


} // namespace Terrain3D
