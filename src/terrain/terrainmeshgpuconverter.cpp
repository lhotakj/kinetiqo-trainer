#include "terrainmeshgpuconverter.h"

#include <QHash>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace Terrain3D {
namespace {

struct QuantizedPosKey {
    qint32 x = 0;
    qint32 y = 0;
    qint32 z = 0;
    bool operator==(const QuantizedPosKey &o) const { return x == o.x && y == o.y && z == o.z; }
};

inline size_t qHash(const QuantizedPosKey &k, size_t seed = 0) noexcept
{
    size_t h = seed;
    h ^= static_cast<size_t>(k.x) * 2654435761U;
    h ^= static_cast<size_t>(k.y) * 2246822519U + (h << 6) + (h >> 2);
    h ^= static_cast<size_t>(k.z) * 3266489917U + (h << 6) + (h >> 2);
    return h;
}

inline QuantizedPosKey quantizePos(const QVector3D &p)
{
    return QuantizedPosKey{
        static_cast<qint32>(std::llround(p.x() * 10.0F)),
        static_cast<qint32>(std::llround(p.y() * 10.0F)),
        static_cast<qint32>(std::llround(p.z() * 10.0F))
    };
}

void computeBatchUv(const QVector3D &worldPos, MeshMaterial material,
                    const QVector3D &normal, float *u, float *v)
{
    if (material == MeshMaterial::Building ||
        material == MeshMaterial::BuildingCream ||
        material == MeshMaterial::BuildingPeach ||
        material == MeshMaterial::BuildingSage ||
        material == MeshMaterial::BuildingOchre) {
        const float tLen = std::hypot(normal.x(), normal.y());
        const float tx = tLen > 1e-5F ? (-normal.y() / tLen) : 1.0F;
        const float ty = tLen > 1e-5F ? (normal.x() / tLen) : 0.0F;
        *u = (worldPos.x() * tx + worldPos.y() * ty) / 10.0F;
        *v = -worldPos.z() / 6.2F;
        return;
    }
    if (material == MeshMaterial::TreeTrunk) {
        const float tLen = std::hypot(normal.x(), normal.y());
        const float tx = tLen > 1e-5F ? (-normal.y() / tLen) : 1.0F;
        const float ty = tLen > 1e-5F ? (normal.x() / tLen) : 0.0F;
        *u = (worldPos.x() * tx + worldPos.y() * ty) / 2.0F;
        *v = -worldPos.z() / 3.5F;
        return;
    }
    float scale = 28.0F;
    switch (material) {
    case MeshMaterial::Road: scale = 6.0F; break;
    case MeshMaterial::RoadGravel:
    case MeshMaterial::RoadShoulder: scale = 5.0F; break;
    case MeshMaterial::RoadDirt:
    case MeshMaterial::RoadDitch: scale = 6.0F; break;
    case MeshMaterial::Field: scale = 22.0F; break;
    case MeshMaterial::Vegetation: scale = 18.0F; break;
    case MeshMaterial::BuildingRoof:
    case MeshMaterial::BuildingRoofSlate: scale = 7.0F; break;
    case MeshMaterial::Water: scale = 16.0F; break;
    case MeshMaterial::Rock: scale = 10.0F; break;
    case MeshMaterial::TreeConifer: scale = 4.5F; break;
    case MeshMaterial::TreeBroadleaf:
    case MeshMaterial::Bush: scale = 4.2F; break;
    default: scale = 28.0F; break;
    }
    *u = worldPos.x() / scale;
    *v = worldPos.y() / scale;
}

QVector3D colorToVec3(const QColor &c)
{
    return QVector3D(static_cast<float>(c.redF()),
                     static_cast<float>(c.greenF()),
                     static_cast<float>(c.blueF()));
}

} // namespace

GpuChunkPayload TerrainMeshGpuConverter::convert(const TerrainMeshChunk &chunk)
{
    GpuChunkPayload out;
    out.column = chunk.column;
    out.row = chunk.row;
    out.worldOrigin = chunk.worldOrigin;
    out.localMin = chunk.mesh.minimum;
    out.localMax = chunk.mesh.maximum;
    out.sourceTriangles = chunk.mesh.triangleCount();
    const TerrainMesh &mesh = chunk.mesh;
    if (!mesh.isValid() || mesh.indices.size() < 3) return out;

    const qsizetype indexCount = mesh.indices.size();
    const bool hasMats = !mesh.triangleMaterials.isEmpty();
    QHash<quint8, std::vector<GpuVertex>> buckets;
    buckets.reserve(16);

    for (qsizetype i = 0; i + 2 < indexCount; i += 3) {
        const quint32 ia = mesh.indices.at(i);
        const quint32 ib = mesh.indices.at(i + 1);
        const quint32 ic = mesh.indices.at(i + 2);
        const QVector3D &va = mesh.vertices.at(ia);
        const QVector3D &vb = mesh.vertices.at(ib);
        const QVector3D &vc = mesh.vertices.at(ic);
        const QVector3D crossN = QVector3D::crossProduct(vb - va, vc - va);
        if (crossN.lengthSquared() < 1e-10F) continue;
        QVector3D n = crossN.normalized();
        if (n.z() < 0.0F) n = -n;

        const quint8 rawMat = hasMats ? mesh.triangleMaterials.at(i / 3)
                                      : static_cast<quint8>(MeshMaterial::Terrain);
        const MeshMaterial matEnum = static_cast<MeshMaterial>(rawMat);
        const bool steepRock = (matEnum == MeshMaterial::Terrain && n.z() < 0.45F);
        const quint8 batchKey = steepRock ? SteepRockBatchKey : rawMat;
        const MeshMaterial uvMat = steepRock ? MeshMaterial::Rock : matEnum;

        auto &vec = buckets[batchKey];
        const QVector3D corners[3] = {va, vb, vc};
        for (const QVector3D &localPos : corners) {
            float u = 0.0F, v = 0.0F;
            computeBatchUv(localPos + chunk.worldOrigin, uvMat, n, &u, &v);
            vec.push_back(GpuVertex{localPos.x(), localPos.y(), localPos.z(),
                                    n.x(), n.y(), n.z(), u, v});
        }
    }

    // Smooth area-weighted vertex normals across shared Terrain vertices, and
    // project those smooth hillside normals onto draped Field/Vegetation overlays.
    // This eliminates both faceted embankment shading AND diagonal sliver lighting
    // lines on ear-clipped farmland/meadow polygons with zero extra geometry.
    auto terrainIt = buckets.find(static_cast<quint8>(MeshMaterial::Terrain));
    if (terrainIt != buckets.end() && terrainIt.value().size() >= 3) {
        auto &vec = terrainIt.value();
        QHash<QuantizedPosKey, QVector3D> accum;
        accum.reserve(static_cast<qsizetype>(vec.size()));
        struct CellKey {
            qint32 cx = 0;
            qint32 cy = 0;
            bool operator==(const CellKey &o) const { return cx == o.cx && cy == o.cy; }
        };
        auto hashCell = [](const CellKey &k) -> size_t {
            return (static_cast<size_t>(k.cx) * 73856093U) ^
                   (static_cast<size_t>(k.cy) * 19349663U);
        };
        std::unordered_map<CellKey, QVector3D, decltype(hashCell)> cellAccum(256, hashCell);
        constexpr float NormalCellMeters = 16.0F;
        for (size_t i = 0; i + 2 < vec.size(); i += 3) {
            const QVector3D pa(vec[i].px, vec[i].py, vec[i].pz);
            const QVector3D pb(vec[i + 1].px, vec[i + 1].py, vec[i + 1].pz);
            const QVector3D pc(vec[i + 2].px, vec[i + 2].py, vec[i + 2].pz);
            QVector3D areaN = QVector3D::crossProduct(pb - pa, pc - pa);
            if (areaN.z() < 0.0F) areaN = -areaN;
            accum[quantizePos(pa)] += areaN;
            accum[quantizePos(pb)] += areaN;
            accum[quantizePos(pc)] += areaN;
            const QVector3D mid = (pa + pb + pc) * (1.0F / 3.0F);
            const CellKey ck{
                static_cast<qint32>(std::floor(mid.x() / NormalCellMeters)),
                static_cast<qint32>(std::floor(mid.y() / NormalCellMeters))
            };
            cellAccum[ck] += areaN;
        }
        for (GpuVertex &gv : vec) {
            const auto nIt = accum.constFind(quantizePos({gv.px, gv.py, gv.pz}));
            if (nIt != accum.cend() && nIt.value().lengthSquared() > 1e-10F) {
                QVector3D sn = nIt.value().normalized();
                if (sn.z() < 0.0F) sn = -sn;
                gv.nx = sn.x();
                gv.ny = sn.y();
                gv.nz = sn.z();
            }
        }
        // Apply continuous hillside normals to draped Field & Vegetation overlays
        // so long ear-clipped sliver triangles never show diagonal shading lines.
        auto sampleSmoothNormal = [&](float x, float y, QVector3D fallback) -> QVector3D {
            const qint32 bx = static_cast<qint32>(std::floor(x / NormalCellMeters));
            const qint32 by = static_cast<qint32>(std::floor(y / NormalCellMeters));
            QVector3D sum;
            for (qint32 dy = -1; dy <= 1; ++dy) {
                for (qint32 dx = -1; dx <= 1; ++dx) {
                    const auto it = cellAccum.find(CellKey{bx + dx, by + dy});
                    if (it != cellAccum.end()) sum += it->second;
                }
            }
            if (sum.lengthSquared() > 1e-10F) {
                QVector3D sn = sum.normalized();
                if (sn.z() < 0.0F) sn = -sn;
                return sn;
            }
            return fallback;
        };
        const quint8 overlayMats[2] = {
            static_cast<quint8>(MeshMaterial::Field),
            static_cast<quint8>(MeshMaterial::Vegetation)
        };
        for (quint8 mk : overlayMats) {
            auto oIt = buckets.find(mk);
            if (oIt == buckets.end()) continue;
            for (GpuVertex &gv : oIt.value()) {
                const QVector3D sn = sampleSmoothNormal(gv.px, gv.py, {gv.nx, gv.ny, gv.nz});
                gv.nx = sn.x();
                gv.ny = sn.y();
                gv.nz = sn.z();
            }
        }
    }

    QVector<quint8> keys = buckets.keys().toVector();
    std::sort(keys.begin(), keys.end(), [](quint8 a, quint8 b) {
        const int oa = renderOrderForBatch(a);
        const int ob = renderOrderForBatch(b);
        return oa != ob ? (oa < ob) : (a < b);
    });

    qsizetype totalVerts = 0;
    for (quint8 k : keys) totalVerts += static_cast<qsizetype>(buckets.value(k).size());
    if (totalVerts <= 0) return out;

    out.interleavedVertices.resize(totalVerts * static_cast<qsizetype>(sizeof(GpuVertex)));
    auto *dst = reinterpret_cast<GpuVertex *>(out.interleavedVertices.data());
    quint32 cursor = 0;
    for (quint8 k : keys) {
        const auto &vec = buckets[k];
        if (vec.empty()) continue;
        std::memcpy(dst + cursor, vec.data(), vec.size() * sizeof(GpuVertex));
        out.batches.append(GpuMaterialBatch{
            k, cursor, static_cast<quint32>(vec.size())});
        cursor += static_cast<quint32>(vec.size());
    }
    return out;
}

QImage TerrainMeshGpuConverter::toRgba8Texture(const QImage &src, int maxTextureSize)
{
    if (src.isNull()) return {};
    QImage out = src;
    const int cap = qMax(16, maxTextureSize);
    if (out.width() > cap || out.height() > cap) {
        out = out.scaled(cap, cap, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    if (out.format() != QImage::Format_RGBA8888) {
        out = out.convertToFormat(QImage::Format_RGBA8888);
    }
    return out;
}

QString TerrainMeshGpuConverter::textureResourceForBatch(quint8 materialKey)
{
    if (materialKey == SteepRockBatchKey) return QStringLiteral("rock_cliff.png");
    switch (static_cast<MeshMaterial>(materialKey)) {
    case MeshMaterial::Terrain: return QStringLiteral("grass_meadow.png");
    case MeshMaterial::Road: return QStringLiteral("asphalt_road.png");
    case MeshMaterial::RoadGravel:
    case MeshMaterial::RoadShoulder: return QStringLiteral("gravel_road.png");
    case MeshMaterial::RoadDirt:
    case MeshMaterial::RoadDitch: return QStringLiteral("dirt_trail.png");
    case MeshMaterial::Field: return QStringLiteral("field_crop.png");
    case MeshMaterial::Vegetation: return QStringLiteral("forest_floor.png");
    case MeshMaterial::Building:
    case MeshMaterial::BuildingCream:
    case MeshMaterial::BuildingPeach:
    case MeshMaterial::BuildingSage:
    case MeshMaterial::BuildingOchre: return QStringLiteral("building_facade.png");
    case MeshMaterial::BuildingRoof: return QStringLiteral("building_roof.png");
    case MeshMaterial::BuildingRoofSlate: return QStringLiteral("building_roof_slate.png");
    case MeshMaterial::Water: return QStringLiteral("water_surface.png");
    case MeshMaterial::Rock: return QStringLiteral("rock_cliff.png");
    case MeshMaterial::TreeTrunk: return QStringLiteral("tree_bark.png");
    case MeshMaterial::TreeConifer: return QStringLiteral("foliage_conifer.png");
    case MeshMaterial::TreeBroadleaf:
    case MeshMaterial::Bush: return QStringLiteral("foliage_broadleaf.png");
    default: return {};
    }
}

QString TerrainMeshGpuConverter::normalResourceForBatch(quint8 materialKey)
{
    if (materialKey == SteepRockBatchKey) return QStringLiteral("rock_cliff_normal.png");
    switch (static_cast<MeshMaterial>(materialKey)) {
    case MeshMaterial::Terrain: return QStringLiteral("grass_meadow_normal.png");
    case MeshMaterial::Road: return QStringLiteral("asphalt_road_normal.png");
    case MeshMaterial::RoadGravel:
    case MeshMaterial::RoadShoulder: return QStringLiteral("gravel_road_normal.png");
    case MeshMaterial::RoadDirt:
    case MeshMaterial::RoadDitch: return QStringLiteral("dirt_trail_normal.png");
    case MeshMaterial::Field: return QStringLiteral("field_crop_normal.png");
    case MeshMaterial::Vegetation: return QStringLiteral("forest_floor_normal.png");
    case MeshMaterial::BuildingRoof: return QStringLiteral("building_roof_normal.png");
    case MeshMaterial::BuildingRoofSlate: return QStringLiteral("building_roof_slate_normal.png");
    case MeshMaterial::Rock: return QStringLiteral("rock_cliff_normal.png");
    case MeshMaterial::TreeTrunk: return QStringLiteral("tree_bark_normal.png");
    default: return {};
    }
}

float TerrainMeshGpuConverter::normalStrengthForBatch(quint8 materialKey)
{
    if (materialKey == SteepRockBatchKey) return 0.85F;
    switch (static_cast<MeshMaterial>(materialKey)) {
    case MeshMaterial::Road: return 0.55F;
    case MeshMaterial::RoadGravel:
    case MeshMaterial::RoadShoulder: return 0.70F;
    case MeshMaterial::RoadDirt:
    case MeshMaterial::RoadDitch: return 0.65F;
    case MeshMaterial::Terrain: return 0.22F;
    case MeshMaterial::Field: return 0.24F;
    case MeshMaterial::Vegetation: return 0.60F;
    case MeshMaterial::BuildingRoof: return 0.65F;
    case MeshMaterial::BuildingRoofSlate: return 0.75F;
    case MeshMaterial::Rock: return 0.85F;
    case MeshMaterial::TreeTrunk: return 0.75F;
    default: return 0.0F;
    }
}

QVector3D TerrainMeshGpuConverter::tintForBatch(quint8 materialKey,
                                                const SoftwareRenderOptions &options,
                                                bool texturesEnabled,
                                                bool *useTexture)
{
    const bool hasTex = texturesEnabled && !textureResourceForBatch(materialKey).isEmpty();
    if (useTexture) *useTexture = hasTex;
    if (materialKey == SteepRockBatchKey)
        return hasTex ? QVector3D(1.0F, 1.0F, 1.0F) : colorToVec3(options.rockColor);
    const auto mat = static_cast<MeshMaterial>(materialKey);
    if (hasTex) {
        switch (mat) {
        case MeshMaterial::BuildingCream: return QVector3D(1.06F, 1.04F, 0.98F);
        case MeshMaterial::BuildingPeach: return QVector3D(1.12F, 0.88F, 0.76F);
        case MeshMaterial::BuildingSage: return QVector3D(0.86F, 1.00F, 0.90F);
        case MeshMaterial::BuildingOchre: return QVector3D(1.10F, 0.98F, 0.70F);
        case MeshMaterial::BuildingRoofSlate: return QVector3D(1.0F, 1.0F, 1.0F);
        case MeshMaterial::Rock: return QVector3D(1.16F, 1.12F, 1.04F);
        default: return QVector3D(1.0F, 1.0F, 1.0F);
        }
    }
    switch (mat) {
    case MeshMaterial::Terrain: return colorToVec3(options.lowland);
    case MeshMaterial::Road: return colorToVec3(options.roadColor);
    case MeshMaterial::RoadGravel: return colorToVec3(options.roadGravelColor);
    case MeshMaterial::RoadDirt: return colorToVec3(options.roadDirtColor);
    case MeshMaterial::RoadShoulder: return colorToVec3(options.roadShoulderColor);
    case MeshMaterial::RoadMarking: return colorToVec3(options.roadMarkingColor);
    case MeshMaterial::RoadEdgeLine: return colorToVec3(options.roadEdgeLineColor);
    case MeshMaterial::RoadDitch: return colorToVec3(options.roadDitchColor);
    case MeshMaterial::Field: return colorToVec3(options.fieldLowland);
    case MeshMaterial::Vegetation: return colorToVec3(options.vegetationLowland);
    case MeshMaterial::Water: return colorToVec3(options.waterLowland);
    case MeshMaterial::Landmark: return colorToVec3(options.landmarkLowland);
    case MeshMaterial::Building:
    case MeshMaterial::BuildingCream:
    case MeshMaterial::BuildingPeach:
    case MeshMaterial::BuildingSage:
    case MeshMaterial::BuildingOchre: return colorToVec3(options.buildingLowland);
    case MeshMaterial::BuildingRoof: return colorToVec3(options.buildingRoofColor);
    case MeshMaterial::BuildingRoofSlate: return colorToVec3(QColor(78, 84, 96));
    case MeshMaterial::TreeTrunk: return colorToVec3(options.treeTrunkColor);
    case MeshMaterial::TreeConifer: return colorToVec3(options.treeConiferColor);
    case MeshMaterial::TreeBroadleaf: return colorToVec3(options.treeBroadleafColor);
    case MeshMaterial::Bush: return colorToVec3(options.bushColor);
    case MeshMaterial::Rock: return colorToVec3(options.rockColor);
    }
    return QVector3D(0.7F, 0.7F, 0.7F);
}

float TerrainMeshGpuConverter::depthPullForBatch(quint8 materialKey)
{
    if (materialKey == SteepRockBatchKey) return 0.0F;
    switch (static_cast<MeshMaterial>(materialKey)) {
    // Tuned for near=0.5 m: strictly separates markings > road > shoulder >
    // ditch > vegetation/forest-floor/dirt > field > terrain so copses ALWAYS
    // render cleanly on top of farmland/meadows with zero z-fighting.
    case MeshMaterial::RoadMarking:
    case MeshMaterial::RoadEdgeLine: return 0.000095F;
    case MeshMaterial::Road:
    case MeshMaterial::RoadGravel: return 0.000062F;
    case MeshMaterial::RoadShoulder: return 0.000040F;
    case MeshMaterial::RoadDitch: return 0.000032F;
    case MeshMaterial::RoadDirt:
    case MeshMaterial::Vegetation: return 0.000024F;
    case MeshMaterial::Field: return 0.000014F;
    default: return 0.0F;
    }
}

int TerrainMeshGpuConverter::renderOrderForBatch(quint8 materialKey)
{
    if (materialKey == SteepRockBatchKey) return 0;
    switch (static_cast<MeshMaterial>(materialKey)) {
    // 0: opaque base (terrain, buildings, trees, water, rock)
    // 1: farmland/meadow overlays (below forests/copses)
    // 2: forest floor/copses & dirt trails (ALWAYS visible above surrounding grass/fields)
    // 3: continuous road shoulders & verges
    // 4: road carriageways
    // 5: road markings & edge lines
    case MeshMaterial::Field: return 1;
    case MeshMaterial::Vegetation:
    case MeshMaterial::RoadDirt: return 2;
    case MeshMaterial::RoadDitch:
    case MeshMaterial::RoadShoulder: return 3;
    case MeshMaterial::Road:
    case MeshMaterial::RoadGravel: return 4;
    case MeshMaterial::RoadMarking:
    case MeshMaterial::RoadEdgeLine: return 5;
    default: return 0;
    }
}

bool TerrainMeshGpuConverter::isFoliageBatch(quint8 materialKey)
{
    if (materialKey == SteepRockBatchKey) return false;
    const auto m = static_cast<MeshMaterial>(materialKey);
    return m == MeshMaterial::TreeConifer || m == MeshMaterial::TreeBroadleaf ||
           m == MeshMaterial::Bush;
}

bool TerrainMeshGpuConverter::isBuildingWallBatch(quint8 materialKey)
{
    if (materialKey == SteepRockBatchKey) return false;
    const auto m = static_cast<MeshMaterial>(materialKey);
    return m == MeshMaterial::Building || m == MeshMaterial::BuildingCream ||
           m == MeshMaterial::BuildingPeach || m == MeshMaterial::BuildingSage ||
           m == MeshMaterial::BuildingOchre;
}

bool TerrainMeshGpuConverter::isRockBatch(quint8 materialKey)
{
    return materialKey == SteepRockBatchKey ||
           static_cast<MeshMaterial>(materialKey) == MeshMaterial::Rock;
}

bool TerrainMeshGpuConverter::isBlendedGroundBatch(quint8)
{
    // Reverted vertex-alpha centroid-fan blending: ear-clipped polygons (small
    // copses & sliver fields) place nearly every vertex on the outer ring,
    // turning internal diagonals into spiky cutouts. Keep all ground layers
    // opaque with strictly ordered depthPull + shared smooth hillside normals.
    return false;
}

} // namespace Terrain3D
