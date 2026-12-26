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


bool TerrainChunkGridMetadata::isValid() const
{
    if (!valid || width < 2 || height < 2 ||
        startColumn < 0 || startRow < 0 ||
        parentGridWidth < width || parentGridHeight < height ||
        startColumn + width > parentGridWidth ||
        startRow + height > parentGridHeight ||
        !std::isfinite(verticalScale) || verticalScale <= 0.0 ||
        boundaryFlags > (EdgeWest | EdgeEast | EdgeSouth | EdgeNorth)) {
        return false;
    }
    const qsizetype expectedCount = static_cast<qsizetype>(width) * height;
    constexpr qsizetype MaximumGridSamples = 4LL * 1024LL * 1024LL;
    if (expectedCount > MaximumGridSamples ||
        validMask.size() != expectedCount ||
        localPositions.size() != expectedCount) {
        return false;
    }
    for (qsizetype i = 0; i < expectedCount; ++i) {
        if (validMask.at(i) > 1) return false;
        if (validMask.at(i) != 0) {
            const QVector3D &p = localPositions.at(i);
            if (!std::isfinite(p.x()) || !std::isfinite(p.y()) || !std::isfinite(p.z()))
                return false;
        }
    }
    return true;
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

    // If the source mesh carries regular height-grid topology, preserve the
    // matching sub-grid (including shared boundary samples and edge flags) on
    // every chunk whose terrain cells intersect the chunk grid cell.
    if (source.sourceGrid.isValid()) {
        const TerrainSourceGridMetadata &srcGrid = source.sourceGrid;
        auto sampleValid = [&srcGrid](int gx, int gy) {
            return srcGrid.validMask.at(static_cast<qsizetype>(gy) * srcGrid.width + gx) != 0;
        };
        auto samplePos = [&srcGrid](int gx, int gy) -> const QVector3D & {
            return srcGrid.gridPositions.at(static_cast<qsizetype>(gy) * srcGrid.width + gx);
        };
        struct CellBounds { int minCol, maxCol, minRow, maxRow; };
        std::map<GridKey, CellBounds> chunkCells;
        for (int gy = 0; gy + 1 < srcGrid.height; ++gy) {
            for (int gx = 0; gx + 1 < srcGrid.width; ++gx) {
                double sumX = 0.0, sumY = 0.0;
                int count = 0;
                const int cx[4] = {gx, gx + 1, gx, gx + 1};
                const int cy[4] = {gy, gy, gy + 1, gy + 1};
                for (int k = 0; k < 4; ++k) {
                    if (!sampleValid(cx[k], cy[k])) continue;
                    const QVector3D &p = samplePos(cx[k], cy[k]);
                    sumX += p.x();
                    sumY += p.y();
                    ++count;
                }
                if (count < 3) continue;
                qint64 col = 0, row = 0;
                if (!gridCoordinate(sumX / count, chunkSizeMeters, &col) ||
                    !gridCoordinate(sumY / count, chunkSizeMeters, &row)) continue;
                const GridKey key{col, row};
                if (partitioned.find(key) == partitioned.end()) continue;
                auto it = chunkCells.find(key);
                if (it == chunkCells.end()) {
                    chunkCells.emplace(key, CellBounds{gx, gx + 1, gy, gy + 1});
                } else {
                    it->second.minCol = qMin(it->second.minCol, gx);
                    it->second.maxCol = qMax(it->second.maxCol, gx + 1);
                    it->second.minRow = qMin(it->second.minRow, gy);
                    it->second.maxRow = qMax(it->second.maxRow, gy + 1);
                }
            }
        }
        for (const auto &boundsEntry : chunkCells) {
            const GridKey &key = boundsEntry.first;
            const CellBounds &b = boundsEntry.second;
            TerrainMeshChunk &chunk = partitioned.find(key)->second;
            TerrainChunkGridMetadata meta;
            meta.valid = true;
            meta.startColumn = b.minCol;
            meta.startRow = b.minRow;
            meta.width = b.maxCol - b.minCol + 1;
            meta.height = b.maxRow - b.minRow + 1;
            meta.parentGridWidth = srcGrid.width;
            meta.parentGridHeight = srcGrid.height;
            meta.verticalScale = srcGrid.verticalScale;
            meta.boundaryFlags = 0;
            if (b.minCol > 0) meta.boundaryFlags |= TerrainChunkGridMetadata::EdgeWest;
            if (b.maxCol < srcGrid.width - 1) meta.boundaryFlags |= TerrainChunkGridMetadata::EdgeEast;
            if (b.minRow > 0) meta.boundaryFlags |= TerrainChunkGridMetadata::EdgeSouth;
            if (b.maxRow < srcGrid.height - 1) meta.boundaryFlags |= TerrainChunkGridMetadata::EdgeNorth;
            const qsizetype count = static_cast<qsizetype>(meta.width) * meta.height;
            meta.validMask.resize(count);
            meta.localPositions.resize(count);
            for (int ly = 0; ly < meta.height; ++ly) {
                for (int lx = 0; lx < meta.width; ++lx) {
                    const qsizetype srcIdx = static_cast<qsizetype>(b.minRow + ly) * srcGrid.width + (b.minCol + lx);
                    const qsizetype dstIdx = static_cast<qsizetype>(ly) * meta.width + lx;
                    meta.validMask[dstIdx] = srcGrid.validMask.at(srcIdx);
                    meta.localPositions[dstIdx] = srcGrid.validMask.at(srcIdx)
                        ? (srcGrid.gridPositions.at(srcIdx) - chunk.worldOrigin)
                        : QVector3D();
                }
            }
            if (meta.isValid()) chunk.gridMetadata = std::move(meta);
        }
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

bool TerrainMeshChunker::buildTerrainLod(const TerrainMeshChunk &chunk, int lodLevel,
                                         const TerrainLodEdgePinning &pinning,
                                         TerrainMesh *output, QString *error)
{
    if (!output || !chunk.mesh.isValid() || !chunk.gridMetadata.isValid() ||
        lodLevel < 0 || lodLevel > 8) {
        if (error) *error = QStringLiteral(
            "Terrain LOD generation requires a valid chunk, grid metadata, output mesh, and LOD in [0, 8].");
        return false;
    }
    const TerrainChunkGridMetadata &grid = chunk.gridMetadata;
    const int step = 1 << lodLevel;
    auto isValid = [&grid](int gx, int gy) {
        return gx >= 0 && gy >= 0 && gx < grid.width && gy < grid.height &&
               grid.validMask.at(static_cast<qsizetype>(gy) * grid.width + gx) != 0;
    };
    auto posAt = [&grid](int gx, int gy) -> const QVector3D & {
        return grid.localPositions.at(static_cast<qsizetype>(gy) * grid.width + gx);
    };

    TerrainMesh built;
    QVector<int> vertexMap(static_cast<qsizetype>(grid.width) * grid.height, -1);
    auto emitGridVertex = [&](int gx, int gy) -> int {
        if (!isValid(gx, gy)) return -1;
        const qsizetype cellIdx = static_cast<qsizetype>(gy) * grid.width + gx;
        if (vertexMap.at(cellIdx) >= 0) return vertexMap.at(cellIdx);
        const quint32 idx = static_cast<quint32>(built.vertices.size());
        const QVector3D &pos = posAt(gx, gy);
        built.vertices.append(pos);
        includeVertex(&built, pos);
        vertexMap[cellIdx] = static_cast<int>(idx);
        return static_cast<int>(idx);
    };
    auto emitTriangle = [&](int a, int b, int c, quint8 material) {
        if (a < 0 || b < 0 || c < 0 || a == b || b == c || c == a) return;
        built.indices << static_cast<quint32>(a)
                      << static_cast<quint32>(b)
                      << static_cast<quint32>(c);
        built.triangleMaterials.append(material);
    };

    QVector<int> xs;
    QVector<int> ys;
    for (int x = 0; x < grid.width; x += step) xs.append(x);
    for (int y = 0; y < grid.height; y += step) ys.append(y);
    if (xs.isEmpty() || xs.constLast() != grid.width - 1) xs.append(grid.width - 1);
    if (ys.isEmpty() || ys.constLast() != grid.height - 1) ys.append(grid.height - 1);

    constexpr quint8 TerrainMat = static_cast<quint8>(MeshMaterial::Terrain);
    for (int j = 0; j + 1 < ys.size(); ++j) {
        const int y0 = ys.at(j);
        const int y1 = ys.at(j + 1);
        for (int i = 0; i + 1 < xs.size(); ++i) {
            const int x0 = xs.at(i);
            const int x1 = xs.at(i + 1);
            const bool pinWest = pinning.pinWest && x0 == 0 && (y1 - y0) > 1;
            const bool pinEast = pinning.pinEast && x1 == grid.width - 1 && (y1 - y0) > 1;
            const bool pinSouth = pinning.pinSouth && y0 == 0 && (x1 - x0) > 1;
            const bool pinNorth = pinning.pinNorth && y1 == grid.height - 1 && (x1 - x0) > 1;

            if (!pinWest && !pinEast && !pinSouth && !pinNorth) {
                const int a = emitGridVertex(x0, y0);
                const int b = emitGridVertex(x1, y0);
                const int c = emitGridVertex(x0, y1);
                const int d = emitGridVertex(x1, y1);
                const int validCount = (a >= 0) + (b >= 0) + (c >= 0) + (d >= 0);
                if (validCount < 3) continue;
                if (validCount == 3) {
                    if (a < 0) emitTriangle(b, c, d, TerrainMat);
                    else if (b < 0) emitTriangle(a, c, d, TerrainMat);
                    else if (c < 0) emitTriangle(a, d, b, TerrainMat);
                    else emitTriangle(a, c, b, TerrainMat);
                } else {
                    const float diagBC = (built.vertices.at(b) - built.vertices.at(c)).lengthSquared();
                    const float diagAD = (built.vertices.at(a) - built.vertices.at(d)).lengthSquared();
                    if (diagBC <= diagAD) {
                        emitTriangle(a, c, b, TerrainMat);
                        emitTriangle(b, c, d, TerrainMat);
                    } else {
                        emitTriangle(a, c, d, TerrainMat);
                        emitTriangle(a, d, b, TerrainMat);
                    }
                }
                continue;
            }

            // Build ordered CCW perimeter vertices including every fine sample
            // along pinned edges, then fan from the interior centre sample.
            QVector<int> ring;
            auto appendSample = [&](int gx, int gy) {
                const int v = emitGridVertex(gx, gy);
                if (v >= 0 && (ring.isEmpty() || ring.constLast() != v)) ring.append(v);
            };
            if (pinSouth) {
                for (int x = x0; x < x1; ++x) appendSample(x, y0);
            } else {
                appendSample(x0, y0);
            }
            if (pinEast) {
                for (int y = y0; y < y1; ++y) appendSample(x1, y);
            } else {
                appendSample(x1, y0);
            }
            if (pinNorth) {
                for (int x = x1; x > x0; --x) appendSample(x, y1);
            } else {
                appendSample(x1, y1);
            }
            if (pinWest) {
                for (int y = y1; y > y0; --y) appendSample(x0, y);
            } else {
                appendSample(x0, y1);
            }
            if (ring.size() < 3) continue;
            const int midX = (x0 + x1) / 2;
            const int midY = (y0 + y1) / 2;
            int center = (midX > x0 && midX < x1 && midY > y0 && midY < y1)
                ? emitGridVertex(midX, midY) : -1;
            if (center >= 0) {
                for (int k = 0; k < ring.size(); ++k)
                    emitTriangle(center, ring.at(k), ring.at((k + 1) % ring.size()), TerrainMat);
            } else {
                for (int k = 1; k + 1 < ring.size(); ++k)
                    emitTriangle(ring.at(0), ring.at(k), ring.at(k + 1), TerrainMat);
            }
        }
    }

    // Preserve all non-Terrain triangles (roads, buildings, water, vegetation,
    // landmarks) verbatim at full detail.
    if (!chunk.mesh.triangleMaterials.isEmpty()) {
        std::map<quint32, quint32> overlayMap;
        for (int tri = 0; tri < chunk.mesh.triangleCount(); ++tri) {
            const quint8 material = chunk.mesh.triangleMaterials.at(tri);
            if (material == TerrainMat) continue;
            const qsizetype base = static_cast<qsizetype>(tri) * 3;
            quint32 dstIdx[3] = {0, 0, 0};
            for (int c = 0; c < 3; ++c) {
                const quint32 srcIdx = chunk.mesh.indices.at(base + c);
                auto found = overlayMap.find(srcIdx);
                if (found == overlayMap.end()) {
                    const quint32 nextIdx = static_cast<quint32>(built.vertices.size());
                    const QVector3D &v = chunk.mesh.vertices.at(static_cast<qsizetype>(srcIdx));
                    built.vertices.append(v);
                    includeVertex(&built, v);
                    overlayMap.emplace(srcIdx, nextIdx);
                    dstIdx[c] = nextIdx;
                } else {
                    dstIdx[c] = found->second;
                }
            }
            built.indices << dstIdx[0] << dstIdx[1] << dstIdx[2];
            built.triangleMaterials.append(material);
        }
    }

    if (!built.isValid()) {
        if (error) *error = QStringLiteral("Terrain LOD generation produced an invalid mesh.");
        return false;
    }
    *output = std::move(built);
    if (error) error->clear();
    return true;
}

QHash<int, TerrainChunkLodDecision> TerrainLodSelector::select(
    const QVector<TerrainMeshChunk> &chunks,
    const QVector<int> &visibleChunkIndices,
    const QSize &viewport,
    const SoftwareRenderOptions &options,
    const TerrainChunkLodMap &previousLodLevels,
    const TerrainLodPolicy &policy,
    TerrainChunkLodMap *updatedLodLevels)
{
    QHash<int, TerrainChunkLodDecision> decisions;
    TerrainChunkLodMap nextLods;
    if (visibleChunkIndices.isEmpty()) {
        if (updatedLodLevels) *updatedLodLevels = std::move(nextLods);
        return decisions;
    }

    const auto forceAllLod0 = [&]() {
        decisions.clear();
        nextLods.clear();
        for (int index : visibleChunkIndices) {
            if (index < 0 || index >= chunks.size()) continue;
            decisions.insert(index, TerrainChunkLodDecision{});
            const auto &chunk = chunks.at(index);
            nextLods.insert({chunk.column, chunk.row}, 0);
        }
        if (updatedLodLevels) *updatedLodLevels = std::move(nextLods);
        return decisions;
    };

    if (!options.usePerspectiveCamera || viewport.width() < 2 || viewport.height() < 2 ||
        !std::isfinite(options.fieldOfViewDegrees) ||
        options.fieldOfViewDegrees < 20.0 || options.fieldOfViewDegrees > 100.0 ||
        !std::isfinite(options.cameraPosition.x()) ||
        !std::isfinite(options.cameraPosition.y()) ||
        !std::isfinite(options.cameraPosition.z())) {
        return forceAllLod0();
    }
    const QVector3D forward = options.cameraTarget - options.cameraPosition;
    const QVector3D right = QVector3D::crossProduct(forward, options.cameraUp);
    if (forward.lengthSquared() < 1e-8F || right.lengthSquared() < 1e-8F)
        return forceAllLod0();

    const int maxLod = qBound(0, policy.maxLodLevel, 8);
    const int maxDelta = qBound(1, policy.maxNeighborDelta, 8);
    const double maxError = (std::isfinite(policy.maxPixelError) && policy.maxPixelError > 0.0)
        ? policy.maxPixelError : 3.0;
    const double hysteresis = (std::isfinite(policy.hysteresisRatio))
        ? qBound(0.0, policy.hysteresisRatio, 0.5) : 0.2;
    const double baseError = (std::isfinite(policy.baseGeometricErrorMeters) &&
                              policy.baseGeometricErrorMeters > 0.0)
        ? policy.baseGeometricErrorMeters : 1.5;
    const double focalLength = 0.5 * viewport.height() /
        std::tan(qDegreesToRadians(options.fieldOfViewDegrees) * 0.5);

    QHash<QPair<qint64, qint64>, int> coordToIndex;
    for (int index : visibleChunkIndices) {
        if (index < 0 || index >= chunks.size()) continue;
        const TerrainMeshChunk &chunk = chunks.at(index);
        const QPair<qint64, qint64> coord{chunk.column, chunk.row};
        coordToIndex.insert(coord, index);

        int chosenLod = 0;
        if (chunk.gridMetadata.isValid() && maxLod > 0) {
            const QVector3D lo = chunk.mesh.minimum + chunk.worldOrigin;
            const QVector3D hi = chunk.mesh.maximum + chunk.worldOrigin;
            const float cx = qBound(lo.x(), options.cameraPosition.x(), hi.x());
            const float cy = qBound(lo.y(), options.cameraPosition.y(), hi.y());
            const float cz = qBound(lo.z(), options.cameraPosition.z(), hi.z());
            const double distance = qMax(0.1,
                static_cast<double>((QVector3D(cx, cy, cz) - options.cameraPosition).length()));

            const bool hasPrev = previousLodLevels.contains(coord);
            const int prevLod = hasPrev ? qBound(0, previousLodLevels.value(coord), maxLod) : 0;
            for (int level = 1; level <= maxLod; ++level) {
                const double geomError = baseError * static_cast<double>((1 << level) - 1);
                const double projectedError = focalLength * geomError / distance;
                const double threshold = (hasPrev && level <= prevLod)
                    ? maxError * (1.0 + hysteresis)
                    : maxError * (1.0 - hysteresis);
                if (projectedError <= threshold) chosenLod = level;
                else break;
            }
        }
        decisions.insert(index, TerrainChunkLodDecision{chosenLod, {}});
    }

    // Enforce bounded LOD delta across 4-connected neighbors by refining coarser chunks.
    bool changed = true;
    constexpr int dx[4] = {-1, 1, 0, 0};
    constexpr int dy[4] = {0, 0, -1, 1};
    while (changed) {
        changed = false;
        for (auto it = coordToIndex.cbegin(); it != coordToIndex.cend(); ++it) {
            const int myIndex = it.value();
            int myLod = decisions[myIndex].lodLevel;
            if (myLod == 0) continue;
            for (int dir = 0; dir < 4; ++dir) {
                const QPair<qint64, qint64> neighborCoord{it.key().first + dx[dir],
                                                          it.key().second + dy[dir]};
                const auto neighborIt = coordToIndex.constFind(neighborCoord);
                if (neighborIt == coordToIndex.cend()) continue;
                const int neighborLod = decisions.value(neighborIt.value()).lodLevel;
                if (myLod > neighborLod + maxDelta) {
                    myLod = neighborLod + maxDelta;
                    decisions[myIndex].lodLevel = myLod;
                    changed = true;
                }
            }
        }
    }

    // Derive exact edge-pinning flags strictly for faces bordering a finer neighbor.
    for (auto it = coordToIndex.cbegin(); it != coordToIndex.cend(); ++it) {
        const int myIndex = it.value();
        TerrainChunkLodDecision &decision = decisions[myIndex];
        const qint64 col = it.key().first;
        const qint64 row = it.key().second;
        auto isFiner = [&](qint64 nc, qint64 nr) {
            const auto neighborIt = coordToIndex.constFind({nc, nr});
            return neighborIt != coordToIndex.cend() &&
                   decisions.value(neighborIt.value()).lodLevel < decision.lodLevel;
        };
        decision.pinning.pinWest = isFiner(col - 1, row);
        decision.pinning.pinEast = isFiner(col + 1, row);
        decision.pinning.pinSouth = isFiner(col, row - 1);
        decision.pinning.pinNorth = isFiner(col, row + 1);
        nextLods.insert(it.key(), decision.lodLevel);
    }

    if (updatedLodLevels) *updatedLodLevels = std::move(nextLods);
    return decisions;
}

TerrainChunkStreamPlan TerrainChunkStreamer::plan(
    const QVector<TerrainChunkDescriptor> &descriptors,
    const QSet<QPair<qint64, qint64>> &loadedKeys,
    const QSet<QPair<qint64, qint64>> &inFlightKeys,
    const QVector3D &cameraPosition,
    const QVector3D &cameraForward,
    const TerrainChunkStreamPolicy &policy)
{
    TerrainChunkStreamPlan result;
    if (descriptors.isEmpty()) return result;

    const double loadRadius = qMax(100.0, policy.loadRadiusMeters);
    const double unloadRadius = qMax(loadRadius + 50.0, policy.unloadRadiusMeters);
    const double prefetchDist = qMax(0.0, policy.prefetchDistanceMeters);
    const int maxLoaded = qMax(1, policy.maxLoadedChunks);
    const int maxInFlight = qMax(1, policy.maxInFlightLoads);

    QVector3D fwd = cameraForward;
    fwd.setZ(0.0F);
    const bool hasForward = fwd.lengthSquared() > 1e-6F &&
        std::isfinite(fwd.x()) && std::isfinite(fwd.y());
    if (hasForward) fwd.normalize();
    const QVector3D focusPoint = hasForward
        ? (cameraPosition + fwd * static_cast<float>(prefetchDist * 0.5))
        : cameraPosition;

    struct Candidate { int index; double score; };
    QVector<Candidate> toLoad;
    for (int i = 0; i < descriptors.size(); ++i) {
        const TerrainChunkDescriptor &d = descriptors.at(i);
        const QPair<qint64, qint64> key{d.column, d.row};
        const QVector3D lo = d.minimum + d.worldOrigin;
        const QVector3D hi = d.maximum + d.worldOrigin;
        const QVector3D closest(qBound(lo.x(), cameraPosition.x(), hi.x()),
                                qBound(lo.y(), cameraPosition.y(), hi.y()),
                                qBound(lo.z(), cameraPosition.z(), hi.z()));
        const double camDist = (closest - cameraPosition).length();
        const QVector3D center = (lo + hi) * 0.5F;
        const double focusDist = (center - focusPoint).length();
        double forwardBias = 0.0;
        if (hasForward) {
            QVector3D toChunk = center - cameraPosition;
            toChunk.setZ(0.0F);
            if (toChunk.lengthSquared() > 1e-6F) {
                toChunk.normalize();
                const double dot = QVector3D::dotProduct(toChunk, fwd);
                if (dot > 0.0) forwardBias = dot * prefetchDist;
            }
        }
        const bool isLoaded = loadedKeys.contains(key);
        const bool isInFlight = inFlightKeys.contains(key);
        if (isLoaded) {
            if (camDist > unloadRadius) result.unloadList.append(i);
        } else if (!isInFlight && camDist <= loadRadius + forwardBias) {
            toLoad.append({i, focusDist - forwardBias * 0.35});
        }
    }

    std::sort(toLoad.begin(), toLoad.end(), [](const Candidate &a, const Candidate &b) {
        if (qAbs(a.score - b.score) > 1e-6) return a.score < b.score;
        return a.index < b.index;
    });

    const int availableLoadedSlots = qMax(0, maxLoaded - (loadedKeys.size() - result.unloadList.size()));
    const int availableInFlightSlots = qMax(0, maxInFlight - inFlightKeys.size());
    const int takeCount = qMin(static_cast<int>(toLoad.size()),
                               qMin(availableLoadedSlots, availableInFlightSlots));
    result.loadOrder.reserve(takeCount);
    for (int k = 0; k < takeCount; ++k)
        result.loadOrder.append(toLoad.at(k).index);
    return result;
}

} // namespace Terrain3D
