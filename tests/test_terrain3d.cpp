#include "../src/loglevel.h"
#include "../src/terrain/elevationraster.h"
#include "../src/terrain/softwarerenderer.h"
#include "../src/terrain/terrainmesh.h"
#include "../src/terrain/terrainmeshchunker.h"
#include "../src/terrain/terrainmeshgpuconverter.h"
#include "../src/terrain/terrainmeshchunkserializer.h"
#include "../src/terrain/terrainmeshserializer.h"
#include "../src/terrain/terrariumprovider.h"
#include "../src/terrain/terrainmanifest.h"
#include "../src/terrain/terraincoverageplanner.h"
#include "../src/terrain/roadgeometrybuilder.h"
#include "../src/terrain/terrainscenebuilder.h"
#include "../src/terrain/terraincameracontroller.h"
#include "../src/terrain/terrainassetcache.h"
#include "../src/terrain/terraintiledownloadmanager.h"
#include "../src/terrain/terrainrouteprocessor.h"
#include "../src/terrain/terrainpreparationqueue.h"
#include "../src/terrain/osmfeatureparser.h"
#include "../src/terrain/terrainmeshserializer.h"
#include "../src/terrain/elevationmosaicbuilder.h"
#include "../src/terrain/copernicusglo30cogadapter.h"
#include "../src/terrain/copernicusglo30provider.h"
#include "../src/terrain/copernicuscogobjecttransfer.h"
#include "../src/terrain/geographicelevationmosaicbuilder.h"
#include "../src/terrain/osmfeaturedownloader.h"
#include "../src/terrain/osmscenebuilder.h"
#include "../src/terrain/terrainrenderworker.h"

#include <tiffio.h>
#include <vector>
#include <iterator>
#include <algorithm>
#include <array>
#include <map>

#include <memory>

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QEventLoop>
#include <QTimer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <QCoreApplication>
#include <QImage>
#include <QtGlobal>
#include <cmath>
#include <limits>


namespace {
void registerFixtureGeoTags(TIFF *tiff)
{
    static const TIFFFieldInfo fields[] = {
        {33550, TIFF_VARIABLE, TIFF_VARIABLE, TIFF_DOUBLE, FIELD_CUSTOM, 1, 1,
         const_cast<char *>("ModelPixelScaleTag")},
        {33922, TIFF_VARIABLE, TIFF_VARIABLE, TIFF_DOUBLE, FIELD_CUSTOM, 1, 1,
         const_cast<char *>("ModelTiepointTag")},
        {34735, TIFF_VARIABLE, TIFF_VARIABLE, TIFF_SHORT, FIELD_CUSTOM, 1, 1,
         const_cast<char *>("GeoKeyDirectoryTag")},
        {42113, TIFF_VARIABLE, TIFF_VARIABLE, TIFF_ASCII, FIELD_CUSTOM, 1, 0,
         const_cast<char *>("GDAL_NODATA")}
    };
    TIFFMergeFieldInfo(tiff, fields, static_cast<uint32_t>(std::size(fields)));
}

bool writeCopernicusFixture(const QString &path, bool tiled, uint16_t geographicCrs = 4326)
{
    const QByteArray nativePath = QFile::encodeName(path);
    TIFF *tiff = TIFFOpen(nativePath.constData(), "w");
    if (!tiff) return false;
    registerFixtureGeoTags(tiff);
    const uint16_t keys[] = {
        1, 1, 0, 4,
        1024, 0, 1, 2,
        2048, 0, 1, geographicCrs,
        1025, 0, 1, 1,
        4096, 0, 1, 3855
    };
    const double pixelScale[] = {0.01, 0.01, 1.0};
    const double tiepoints[] = {0.0, 0.0, 0.0, 14.0, 50.0, 0.0};
    bool ok =
        TIFFSetField(tiff, TIFFTAG_IMAGEWIDTH, 2U) == 1 &&
        TIFFSetField(tiff, TIFFTAG_IMAGELENGTH, 2U) == 1 &&
        TIFFSetField(tiff, TIFFTAG_SAMPLESPERPIXEL, 1) == 1 &&
        TIFFSetField(tiff, TIFFTAG_BITSPERSAMPLE, 32) == 1 &&
        TIFFSetField(tiff, TIFFTAG_SAMPLEFORMAT, SAMPLEFORMAT_IEEEFP) == 1 &&
        TIFFSetField(tiff, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG) == 1 &&
        TIFFSetField(tiff, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_MINISBLACK) == 1 &&
        TIFFSetField(tiff, TIFFTAG_ORIENTATION, ORIENTATION_TOPLEFT) == 1 &&
        TIFFSetField(tiff, TIFFTAG_COMPRESSION, COMPRESSION_NONE) == 1 &&
        TIFFSetField(tiff, 33550, static_cast<uint32_t>(3), pixelScale) == 1 &&
        TIFFSetField(tiff, 33922, static_cast<uint32_t>(6), tiepoints) == 1 &&
        TIFFSetField(tiff, 34735, static_cast<uint32_t>(std::size(keys)), keys) == 1 &&
        TIFFSetField(tiff, 42113, const_cast<char *>("-9999")) == 1;
    const float row0[] = {100.0F, 110.0F};
    const float row1[] = {120.0F, -9999.0F};
    if (ok && tiled) {
        ok = TIFFSetField(tiff, TIFFTAG_TILEWIDTH, 16U) == 1 &&
             TIFFSetField(tiff, TIFFTAG_TILELENGTH, 16U) == 1;
        std::vector<float> tile(16U * 16U, -9999.0F);
        tile[0] = row0[0]; tile[1] = row0[1];
        tile[16] = row1[0]; tile[17] = row1[1];
        if (ok) ok = TIFFWriteTile(tiff, tile.data(), 0, 0, 0, 0) >= 0;
    } else if (ok) {
        ok = TIFFSetField(tiff, TIFFTAG_ROWSPERSTRIP, 2U) == 1 &&
             TIFFWriteScanline(tiff, const_cast<float *>(row0), 0, 0) >= 0 &&
             TIFFWriteScanline(tiff, const_cast<float *>(row1), 1, 0) >= 0;
    }
    TIFFClose(tiff);
    return ok;
}


#ifdef KINETIQO_TERRAIN_TESTING
class TestCogHttpServer final {
public:
    QByteArray payload;
    bool ignoreRanges = false;
    bool shortenRangeResponses = false;
    bool omitFullValidators = false;
    int headRequests = 0;
    int rangeRequests = 0;
    int shortenedRangeResponses = 0;
    int fullRequests = 0;
    int conditionalRangeRequests = 0;
    QVector<qint64> rangeStarts;
    QTcpServer server;

    bool start()
    {
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                auto *buffer = new QByteArray;
                QObject::connect(socket, &QObject::destroyed, &server,
                                 [buffer] { delete buffer; });
                QObject::connect(socket, &QTcpSocket::readyRead, socket,
                                 [this, socket, buffer] {
                    *buffer += socket->readAll();
                    const qsizetype headerEnd = buffer->indexOf("\r\n\r\n");
                    if (headerEnd < 0 || socket->property("requestHandled").toBool())
                        return;
                    socket->setProperty("requestHandled", true);
                    const QList<QByteArray> lines = buffer->left(headerEnd).split('\n');
                    const QList<QByteArray> requestLine = lines.value(0).trimmed().split(' ');
                    const QByteArray method = requestLine.value(0);
                    QByteArray rangeHeader;
                    bool hasIfMatch = false;
                    for (const QByteArray &line : lines) {
                        const QByteArray lower = line.trimmed().toLower();
                        if (lower.startsWith("range:"))
                            rangeHeader = line.mid(line.indexOf(':') + 1).trimmed();
                        if (lower.startsWith("if-match:"))
                            hasIfMatch = true;
                    }

                    QByteArray responseBody;
                    QByteArray statusLine("HTTP/1.1 200 OK\r\n");
                    QByteArray contentRange;
                    qint64 responseLength = payload.size();
                    if (method == "HEAD") {
                        ++headRequests;
                    } else if (!rangeHeader.isEmpty()) {
                        ++rangeRequests;
                        if (hasIfMatch) ++conditionalRangeRequests;
                        if (ignoreRanges) {
                            responseBody = payload;
                        } else {
                            const QByteArray value = rangeHeader.mid(6);
                            const int dash = value.indexOf('-');
                            bool firstOk = false, lastOk = false;
                            const qint64 first = value.left(dash).toLongLong(&firstOk);
                            const qint64 last = value.mid(dash + 1).toLongLong(&lastOk);
                            if (!firstOk || !lastOk || first < 0 || last < first ||
                                last >= payload.size()) {
                                statusLine = "HTTP/1.1 416 Range Not Satisfiable\r\n";
                                responseBody.clear();
                                responseLength = 0;
                            } else {
                                rangeStarts.append(first);
                                const qint64 returnedLast = shortenRangeResponses
                                    ? qMax(first, last - 1) : last;
                                if (shortenRangeResponses) ++shortenedRangeResponses;
                                responseBody = payload.mid(first, returnedLast - first + 1);
                                responseLength = responseBody.size();
                                contentRange = "Content-Range: bytes " +
                                    QByteArray::number(first) + "-" +
                                    QByteArray::number(returnedLast) + "/" +
                                    QByteArray::number(payload.size()) + "\r\n";
                                statusLine = "HTTP/1.1 206 Partial Content\r\n";
                            }
                        }
                    } else {
                        ++fullRequests;
                        responseBody = payload;
                    }

                    QByteArray response = statusLine;
                    response += "Content-Length: " + QByteArray::number(responseLength) + "\r\n";
                    response += "Accept-Ranges: bytes\r\n";
                    if (!(omitFullValidators && method != "HEAD" && rangeHeader.isEmpty())) {
                        response += "ETag: \"test-cog-v1\"\r\n";
                        response += "Last-Modified: Wed, 21 Oct 2015 07:28:00 GMT\r\n";
                    }
                    response += contentRange;
                    response += "Connection: close\r\n\r\n";
                    socket->write(response);
                    if (method != "HEAD" && !responseBody.isEmpty())
                        socket->write(responseBody);
                    socket->flush();
                    socket->disconnectFromHost();
                });
            }
        });
        return server.listen(QHostAddress::LocalHost, 0);
    }

    QUrl url() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/copernicus.tif")
                        .arg(server.serverPort()));
    }
};

bool waitForCogTransfer(Terrain3D::CopernicusCogObjectTransfer &transfer,
                        const QUrl &url, const QString &destination,
                        QString *sha256, QString *failure)
{
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    bool completed = false;
    QObject::connect(&transfer, &Terrain3D::CopernicusCogObjectTransfer::completed,
                     &loop, [&](const QString &, const QString &hash, qint64) {
        completed = true;
        if (sha256) *sha256 = hash;
        loop.quit();
    });
    QObject::connect(&transfer, &Terrain3D::CopernicusCogObjectTransfer::failed,
                     &loop, [&](const QString &reason) {
        if (failure) *failure = reason;
        loop.quit();
    });
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    timeout.start(30000);
    transfer.start(url, destination, 128LL * 1024LL * 1024LL, 2);
    loop.exec();
    timeout.stop();
    if (!completed) transfer.cancel();
    return completed;
}
#endif


#ifdef KINETIQO_TERRAIN_TESTING
class TestOverpassHttpServer final {
public:
    QByteArray responseBody;
    int postRequests = 0;
    QByteArray receivedBody;
    QTcpServer server;

    bool start()
    {
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                auto *buffer = new QByteArray;
                QObject::connect(socket, &QObject::destroyed, &server,
                                 [buffer] { delete buffer; });
                QObject::connect(socket, &QTcpSocket::readyRead, socket,
                                 [this, socket, buffer] {
                    *buffer += socket->readAll();
                    const qsizetype headerEnd = buffer->indexOf("\r\n\r\n");
                    if (headerEnd < 0 || socket->property("requestHandled").toBool())
                        return;
                    const QByteArray header = buffer->left(headerEnd);
                    const QList<QByteArray> lines = header.split('\n');
                    const QList<QByteArray> requestLine = lines.value(0).trimmed().split(' ');
                    qint64 contentLength = 0;
                    for (const QByteArray &line : lines) {
                        if (line.trimmed().toLower().startsWith("content-length:"))
                            contentLength = line.mid(line.indexOf(':') + 1).trimmed().toLongLong();
                    }
                    const qsizetype bodyStart = headerEnd + 4;
                    if (contentLength < 0 || contentLength > 1024 * 1024 ||
                        buffer->size() < bodyStart + contentLength) return;
                    socket->setProperty("requestHandled", true);
                    if (requestLine.value(0) == "POST") {
                        ++postRequests;
                        receivedBody = buffer->mid(bodyStart, contentLength);
                    }
                    QByteArray response = "HTTP/1.1 200 OK\r\n";
                    response += "Content-Type: application/json\r\n";
                    response += "Content-Length: " + QByteArray::number(responseBody.size()) + "\r\n";
                    response += "Connection: close\r\n\r\n";
                    response += responseBody;
                    socket->write(response);
                    socket->flush();
                    socket->disconnectFromHost();
                });
            }
        });
        return server.listen(QHostAddress::LocalHost, 0);
    }

    QString url() const
    {
        return QStringLiteral("http://127.0.0.1:%1/api/interpreter")
            .arg(server.serverPort());
    }
};
#endif

void check(bool condition, const char *message)
{
    if (!condition) qFatal("Terrain 3D test failed: %s", message);
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    QImage terrarium(2, 2, QImage::Format_ARGB32);
    terrarium.fill(Qt::black);
    terrarium.setPixelColor(0, 0, QColor(128, 0, 0, 255)); // 0 m
    terrarium.setPixelColor(1, 0, QColor(128, 1, 0, 255)); // 1 m
    terrarium.setPixelColor(0, 1, QColor(128, 2, 0, 255)); // 2 m
    terrarium.setPixelColor(1, 1, QColor(128, 3, 0, 255)); // 3 m

    Terrain3D::ElevationRaster raster;
    QString error;
    check(Terrain3D::ElevationRaster::decodeTerrarium(terrarium, &raster, &error),
          "valid Terrarium image decodes");
    check(raster.isValid(), "decoded raster is valid");
    check(qAbs(raster.elevationsMeters.at(0)) < 0.0001F, "Terrarium zero elevation");
    check(qAbs(raster.elevationsMeters.at(1) - 1.0F) < 0.0001F, "Terrarium one metre elevation");
    check(qAbs(raster.elevationsMeters.at(2) - 2.0F) < 0.0001F, "Terrarium two metre elevation");
    check(qAbs(raster.elevationsMeters.at(3) - 3.0F) < 0.0001F, "Terrarium three metre elevation");

    float sampled = -1.0F;
    check(raster.sampleBilinear(0.5, 0.5, &sampled), "bilinear sample succeeds");
    check(qAbs(sampled - 1.5F) < 0.0001F, "bilinear sample interpolates centre");
    check(!raster.sampleBilinear(-0.1, 0.0, &sampled), "out-of-bounds sample is rejected");
    check(!raster.sampleBilinear(0.0, 0.0, nullptr), "null sample output is rejected");

    QImage withNoData = terrarium;
    withNoData.setPixelColor(1, 1, QColor(0, 0, 0, 0));
    Terrain3D::ElevationRaster noDataRaster;
    check(Terrain3D::ElevationRaster::decodeTerrarium(withNoData, &noDataRaster, &error),
          "transparent Terrarium pixel is accepted as NoData");
    check(!noDataRaster.hasSample(1, 1), "transparent pixel is marked NoData");
    check(!noDataRaster.sampleBilinear(0.5, 0.5, &sampled),
          "bilinear sampling does not silently interpolate across NoData");

    QImage invalid;
    check(!Terrain3D::ElevationRaster::decodeTerrarium(invalid, &raster, &error),
          "null image is rejected");
    check(!error.isEmpty(), "decoder explains invalid input");

    raster.pixelSpacingMeters = 30.0;
    Terrain3D::TerrainMesh mesh;
    check(Terrain3D::TerrainMeshBuilder::build(raster, 1.0, 1, &mesh, &error),
          "complete raster builds a terrain mesh");
    check(mesh.isValid(), "built terrain mesh is valid");
    check(mesh.vertices.size() == 4, "mesh contains all four raster vertices");
    check(mesh.triangleCount() == 2, "mesh contains two terrain triangles");

    Terrain3D::TerrainMesh partitionFixture;
    partitionFixture.vertices = {
        QVector3D(6.0F, 0.0F, 1.0F), QVector3D(12.0F, 0.0F, 2.0F),
        QVector3D(9.0F, 3.0F, 3.0F), QVector3D(15.0F, 3.0F, 4.0F),
        QVector3D(-15.0F, 0.0F, 5.0F), QVector3D(-9.0F, 0.0F, 6.0F),
        QVector3D(-12.0F, 3.0F, 7.0F)
    };
    partitionFixture.indices = {0, 1, 2, 1, 3, 2, 4, 5, 6};
    partitionFixture.triangleMaterials = {
        static_cast<quint8>(Terrain3D::MeshMaterial::Terrain),
        static_cast<quint8>(Terrain3D::MeshMaterial::Road),
        static_cast<quint8>(Terrain3D::MeshMaterial::Building)
    };
    partitionFixture.minimum = QVector3D(-15.0F, 0.0F, 1.0F);
    partitionFixture.maximum = QVector3D(15.0F, 3.0F, 7.0F);
    QVector<Terrain3D::TerrainMeshChunk> chunks;
    check(Terrain3D::TerrainMeshChunker::build(
              partitionFixture, 10.0, &chunks, &error),
          "terrain chunker partitions a valid route-local mesh");
    check(chunks.size() == 3,
          "terrain chunker creates deterministic negative, zero and positive columns");
    int chunkTriangleCount = 0;
    bool foundNegativeColumn = false;
    bool foundZeroColumn = false;
    bool foundPositiveColumn = false;
    bool foundDuplicatedSeamVertex = false;
    for (const Terrain3D::TerrainMeshChunk &chunk : chunks) {
        check(chunk.mesh.isValid(), "each terrain chunk is independently valid");
        chunkTriangleCount += chunk.mesh.triangleCount();
        foundNegativeColumn = foundNegativeColumn || chunk.column == -2;
        foundZeroColumn = foundZeroColumn || chunk.column == 0;
        foundPositiveColumn = foundPositiveColumn || chunk.column == 1;
        if (chunk.column == 0 || chunk.column == 1) {
            for (const QVector3D &local : chunk.mesh.vertices) {
                const QVector3D world = local + chunk.worldOrigin;
                if (qAbs(world.x() - 12.0F) < 0.0001F &&
                    qAbs(world.y()) < 0.0001F)
                    foundDuplicatedSeamVertex = true;
            }
        }
        check(chunk.mesh.triangleMaterials.size() == chunk.mesh.triangleCount(),
              "chunking preserves per-triangle materials");
        if (chunk.column == 0)
            check(qAbs(chunk.mesh.minimum.x() - 6.0F) < 0.0001F,
                  "positive chunk bounds are initialized from their first vertex");
        if (chunk.column == 1)
            check(qAbs(chunk.mesh.minimum.x() + 1.0F) < 0.0001F,
                  "cross-boundary chunk bounds include negative local vertices");
        if (chunk.column == -2)
            check(qAbs(chunk.mesh.minimum.x() - 5.0F) < 0.0001F,
                  "negative-world chunk bounds are initialized correctly");
    }
    check(chunkTriangleCount == partitionFixture.triangleCount(),
          "chunking preserves every source triangle exactly once");
    check(foundNegativeColumn && foundZeroColumn && foundPositiveColumn,
          "chunk grid uses floor semantics for negative and positive coordinates");
    check(foundDuplicatedSeamVertex,
          "chunk-local origins reconstruct shared boundary vertices without clipping");
    QVector<int> allChunkIndices;
    for (int i = 0; i < chunks.size(); ++i) allChunkIndices.append(i);
    Terrain3D::TerrainMesh reconstructedPartition;
    auto triangleMaterialMultiset = [](const Terrain3D::TerrainMesh &value) {
        using VertexKey = std::array<qint64, 3>;
        using TriangleKey = std::array<qint64, 10>;
        std::map<TriangleKey, int> result;
        for (int triangle = 0; triangle < value.triangleCount(); ++triangle) {
            std::array<VertexKey, 3> vertices{};
            for (int corner = 0; corner < 3; ++corner) {
                const QVector3D &point = value.vertices.at(
                    static_cast<qsizetype>(value.indices.at(triangle * 3 + corner)));
                vertices[corner] = {
                    static_cast<qint64>(std::llround(static_cast<double>(point.x()) * 100.0)),
                    static_cast<qint64>(std::llround(static_cast<double>(point.y()) * 100.0)),
                    static_cast<qint64>(std::llround(static_cast<double>(point.z()) * 100.0))
                };
            }
            std::sort(vertices.begin(), vertices.end());
            TriangleKey key{};
            key[0] = value.triangleMaterials.isEmpty()
                ? -1 : static_cast<qint64>(value.triangleMaterials.at(triangle));
            for (int vertex = 0; vertex < 3; ++vertex)
                for (int axis = 0; axis < 3; ++axis)
                    key[1 + vertex * 3 + axis] = vertices[vertex][axis];
            ++result[key];
        }
        return result;
    };
    check(Terrain3D::TerrainMeshChunker::assemble(
              chunks, allChunkIndices, &reconstructedPartition, &error) &&
          reconstructedPartition.isValid() &&
          reconstructedPartition.triangleCount() == partitionFixture.triangleCount() &&
          reconstructedPartition.triangleMaterials.size() ==
              partitionFixture.triangleMaterials.size() &&
          triangleMaterialMultiset(reconstructedPartition) ==
              triangleMaterialMultiset(partitionFixture),
          "assembling all spatial chunks preserves the world-space triangle/material multiset");

    QVector<Terrain3D::TerrainMeshChunk> invalidChunks;
    check(!Terrain3D::TerrainMeshChunker::build(
              partitionFixture, 0.0, &invalidChunks, &error),
          "terrain chunker rejects a non-positive chunk size");

    QByteArray chunkBytes;
    check(Terrain3D::TerrainMeshChunkSerializer::serialize(
              chunks.first(), &chunkBytes, &error),
          "terrain chunk serializer writes a bounded chunk payload");
    Terrain3D::TerrainMeshChunk restoredChunk;
    check(Terrain3D::TerrainMeshChunkSerializer::deserialize(
              chunkBytes, &restoredChunk, &error),
          "terrain chunk serializer reads its versioned payload");
    check(restoredChunk.column == chunks.first().column &&
          restoredChunk.row == chunks.first().row &&
          restoredChunk.worldOrigin == chunks.first().worldOrigin,
          "terrain chunk serialization preserves grid identity and world origin");
    check(restoredChunk.mesh.vertices == chunks.first().mesh.vertices &&
          restoredChunk.mesh.indices == chunks.first().mesh.indices &&
          restoredChunk.mesh.triangleMaterials == chunks.first().mesh.triangleMaterials,
          "terrain chunk serialization preserves geometry and materials");
    QByteArray corruptChunkBytes = chunkBytes;
    corruptChunkBytes.append('x');
    check(!Terrain3D::TerrainMeshChunkSerializer::deserialize(
              corruptChunkBytes, &restoredChunk, &error),
          "terrain chunk serializer rejects trailing or mismatched payload bytes");
    Terrain3D::TerrainMeshChunk invalidChunk = chunks.first();
    invalidChunk.worldOrigin.setX(std::numeric_limits<float>::quiet_NaN());
    check(!Terrain3D::TerrainMeshChunkSerializer::serialize(
              invalidChunk, &chunkBytes, &error),
          "terrain chunk serializer rejects non-finite origins");


    Terrain3D::SoftwareRenderOptions chunkCamera;
    chunkCamera.usePerspectiveCamera = true;
    chunkCamera.cameraPosition = QVector3D(0.0F, -20.0F, 10.0F);
    chunkCamera.cameraTarget = QVector3D(0.0F, 0.0F, 0.0F);
    chunkCamera.cameraUp = QVector3D(0.0F, 0.0F, 1.0F);
    chunkCamera.fieldOfViewDegrees = 60.0;
    const auto chunkSelection = Terrain3D::TerrainMeshChunker::selectVisible(chunks, QSize(640, 480), chunkCamera);
    check(chunkSelection.totalTriangles == partitionFixture.triangleCount() &&
          !chunkSelection.visibleChunkIndices.isEmpty() &&
          chunkSelection.visibleTriangles <= chunkSelection.totalTriangles,
          "chunk visibility selection reports bounded visible geometry");
    Terrain3D::TerrainMesh visibleChunkMesh;
    check(Terrain3D::TerrainMeshChunker::assemble(chunks, chunkSelection.visibleChunkIndices, &visibleChunkMesh, &error) &&
          visibleChunkMesh.isValid() && visibleChunkMesh.triangleCount() == chunkSelection.visibleTriangles,
          "visible chunk assembly reconstructs only selected spatial partitions");
    check(!Terrain3D::TerrainMeshChunker::assemble(chunks, QVector<int>{static_cast<int>(chunks.size())}, &visibleChunkMesh, &error),
          "visible chunk assembly rejects out-of-range chunk references");
    const auto allChunks = Terrain3D::TerrainMeshChunker::selectVisible(chunks, QSize(640, 480), Terrain3D::SoftwareRenderOptions{});
    check(allChunks.visibleChunkIndices.size() == chunks.size(),
          "non-perspective rendering safely retains all chunks");

    Terrain3D::TerrainRenderWorker chunkWorker;
    auto chunkPayload = std::make_shared<const QVector<Terrain3D::TerrainMeshChunk>>(chunks);
    QImage chunkFrame;
    int reportedVisibleChunks = -1;
    QObject::connect(&chunkWorker, &Terrain3D::TerrainRenderWorker::frameReady,
                     [&chunkFrame](const QImage &image, quint64, qint64) {
        chunkFrame = image;
    });
    QObject::connect(&chunkWorker, &Terrain3D::TerrainRenderWorker::chunkVisibilityReady,
                     [&reportedVisibleChunks](int visible, int, qint64, qint64, quint64) {
        reportedVisibleChunks = visible;
    });
    chunkWorker.renderChunkFrame(chunkPayload, QSize(160, 120),
                                 Terrain3D::SoftwareRenderOptions{}, 1);
    check(!chunkFrame.isNull() && reportedVisibleChunks == chunks.size(),
          "chunk render worker renders immutable chunk payload and reports visibility");
    check(chunkWorker.visibleMeshCacheMisses() == 1 &&
          chunkWorker.visibleMeshCacheHits() == 0 &&
          chunkWorker.visibleMeshCacheEntryCount() == 1 &&
          chunkWorker.visibleMeshCacheBytes() > 0,
          "chunk render worker records cache miss and byte accounting on first render");
    chunkWorker.renderChunkFrame(chunkPayload, QSize(160, 120),
                                 Terrain3D::SoftwareRenderOptions{}, 2);
    check(chunkWorker.visibleMeshCacheMisses() == 1 &&
          chunkWorker.visibleMeshCacheHits() == 1,
          "chunk render worker hits cache for identical source chunks and visibility selection");

    auto makeSingleChunkRoute = [](Terrain3D::MeshMaterial material, float z) {
        Terrain3D::TerrainMeshChunk single;
        single.column = 0;
        single.row = 0;
        single.worldOrigin = QVector3D(0.0F, 0.0F, 0.0F);
        single.mesh.vertices = {
            QVector3D(-10.0F, -10.0F, z),
            QVector3D(10.0F, -10.0F, z),
            QVector3D(0.0F, 10.0F, z)
        };
        single.mesh.indices = {0, 1, 2};
        single.mesh.triangleMaterials = {static_cast<quint8>(material)};
        single.mesh.minimum = QVector3D(-10.0F, -10.0F, z);
        single.mesh.maximum = QVector3D(10.0F, 10.0F, z);
        return std::make_shared<const QVector<Terrain3D::TerrainMeshChunk>>(
            QVector<Terrain3D::TerrainMeshChunk>{single});
    };
    const auto routeAChunks = makeSingleChunkRoute(Terrain3D::MeshMaterial::Water, 5.0F);
    const auto routeBChunks = makeSingleChunkRoute(Terrain3D::MeshMaterial::Landmark, 5.0F);
    const qsizetype singleChunkBytes = static_cast<qsizetype>(
        3 * sizeof(QVector3D) + 3 * sizeof(quint32) + sizeof(quint8));
    Terrain3D::SoftwareRenderOptions identityRenderOptions;
    identityRenderOptions.background = QColor(10, 12, 16);
    identityRenderOptions.waterLowland = QColor(0, 0, 240);
    identityRenderOptions.waterHighland = QColor(0, 0, 240);
    identityRenderOptions.landmarkLowland = QColor(240, 0, 0);
    identityRenderOptions.landmarkHighland = QColor(240, 0, 0);
    auto dominantRgb = [](const QImage &img, const QColor &bg) {
        qint64 redSum = 0, blueSum = 0, count = 0;
        for (int y = 0; y < img.height(); ++y) {
            for (int x = 0; x < img.width(); ++x) {
                const QColor c = img.pixelColor(x, y);
                if (c == bg) continue;
                redSum += c.red();
                blueSum += c.blue();
                ++count;
            }
        }
        return count > 0
            ? QColor(static_cast<int>(redSum / count), 0, static_cast<int>(blueSum / count))
            : QColor(0, 0, 0);
    };
    Terrain3D::TerrainRenderWorker identityWorker;
    identityWorker.setVisibleMeshCacheLimitBytes(singleChunkBytes);
    QImage identityFrame;
    QObject::connect(&identityWorker, &Terrain3D::TerrainRenderWorker::frameReady,
                     [&identityFrame](const QImage &image, quint64, qint64) {
        identityFrame = image;
    });
    identityWorker.renderChunkFrame(routeAChunks, QSize(64, 64), identityRenderOptions, 10);
    const QColor routeAColor = dominantRgb(identityFrame, identityRenderOptions.background);
    identityWorker.renderChunkFrame(routeBChunks, QSize(64, 64), identityRenderOptions, 11);
    const QColor routeBColor = dominantRgb(identityFrame, identityRenderOptions.background);
    check(routeAColor.blue() > routeAColor.red() &&
          routeBColor.red() > routeBColor.blue() &&
          identityWorker.visibleMeshCacheMisses() == 2 &&
          identityWorker.visibleMeshCacheEvictions() >= 1 &&
          identityWorker.visibleMeshCacheBytes() <= singleChunkBytes,
          "chunk cache isolates identical chunk coordinates across routes and evicts to byte budget");

    Terrain3D::TerrainRenderWorker peerWorker;
    QImage peerFrame;
    QObject::connect(&peerWorker, &Terrain3D::TerrainRenderWorker::frameReady,
                     [&peerFrame](const QImage &image, quint64, qint64) {
        peerFrame = image;
    });
    peerWorker.renderChunkFrame(routeAChunks, QSize(64, 64), identityRenderOptions, 20);
    const QColor peerColor = dominantRgb(peerFrame, identityRenderOptions.background);
    check(peerColor.blue() > peerColor.red() &&
          peerWorker.visibleMeshCacheMisses() == 1 &&
          identityWorker.visibleMeshCacheMisses() == 2,
          "separate render workers maintain isolated visible-mesh caches");

    identityWorker.setVisibleMeshCacheLimitBytes(singleChunkBytes - 1);
    check(identityWorker.visibleMeshCacheEntryCount() == 0 &&
          identityWorker.visibleMeshCacheBytes() == 0,
          "lowering cache byte budget immediately evicts stored entries");
    identityWorker.renderChunkFrame(routeBChunks, QSize(64, 64), identityRenderOptions, 12);
    const QColor oversizedColor = dominantRgb(identityFrame, identityRenderOptions.background);
    check(oversizedColor.red() > oversizedColor.blue() &&
          identityWorker.visibleMeshCacheEntryCount() == 0 &&
          identityWorker.visibleMeshCacheBytes() == 0,
          "oversized visible mesh renders correctly without exceeding cache byte budget");
    chunkWorker.clearVisibleMeshCache();
    check(chunkWorker.visibleMeshCacheEntryCount() == 0 &&
          chunkWorker.visibleMeshCacheBytes() == 0,
          "clearing visible-mesh cache resets entries and byte accounting");

    const QImage frame = Terrain3D::SoftwareTerrainRenderer::render(
        mesh, QSize(160, 120));
    check(!frame.isNull(), "CPU renderer returns a framebuffer");
    check(frame.size() == QSize(160, 120), "framebuffer dimensions match request");
    bool hasTerrainPixel = false;
    for (int y = 0; y < frame.height() && !hasTerrainPixel; ++y) {
        for (int x = 0; x < frame.width(); ++x) {
            if (frame.pixelColor(x, y) != QColor(18, 24, 34)) {
                hasTerrainPixel = true;
                break;
            }
        }
    }
    check(hasTerrainPixel, "CPU renderer rasterizes terrain pixels");

    Terrain3D::AdaptiveRenderQualityController adaptiveQuality;
    check(qAbs(adaptiveQuality.resolutionScale() - 1.0) < 1e-6,
          "adaptive render quality starts at full resolution");
    check(!adaptiveQuality.observeFrame(120),
          "adaptive render quality waits for sustained slow frames");
    check(adaptiveQuality.observeFrame(120) &&
          qAbs(adaptiveQuality.resolutionScale() - 0.85) < 1e-6,
          "adaptive render quality lowers resolution after repeated slow frames");
    // After two 120 ms samples, the EMA decays below the 32 ms recovery
    // threshold only after several fast samples. Keep feeding headroom until
    // hysteresis has enough qualifying frames to restore full resolution.
    for (int i = 0; i < 60 && adaptiveQuality.resolutionScale() < 1.0; ++i)
        adaptiveQuality.observeFrame(8);
    check(qAbs(adaptiveQuality.resolutionScale() - 1.0) < 1e-6,
          "adaptive render quality recovers gradually after sustained headroom");
    for (int i = 0; i < 12; ++i)
        adaptiveQuality.observeFrame(120);
    check(adaptiveQuality.resolutionScale() >= 0.55 &&
          adaptiveQuality.resolutionScale() <= 0.70,
          "adaptive render quality never drops below its bounded minimum");
    adaptiveQuality.reset();
    check(qAbs(adaptiveQuality.resolutionScale() - 1.0) < 1e-6 &&
          qAbs(adaptiveQuality.averageRenderTimeMs()) < 1e-6,
          "adaptive render quality reset restores its initial state");
    const double qualityBeforeInvalidSample = adaptiveQuality.resolutionScale();
    check(!adaptiveQuality.observeFrame(0) &&
          qAbs(adaptiveQuality.resolutionScale() - qualityBeforeInvalidSample) < 1e-6,
          "adaptive render quality ignores invalid timing samples");

    noDataRaster.pixelSpacingMeters = 30.0;
    Terrain3D::TerrainMesh noDataMesh;
    check(Terrain3D::TerrainMeshBuilder::build(
              noDataRaster, 1.0, 1, &noDataMesh, &error) &&
          noDataMesh.isValid() && noDataMesh.triangleCount() == 1,
          "mesh builder preserves the valid triangle beside one NoData corner");

    for (int missingCorner = 0; missingCorner < 4; ++missingCorner) {
        Terrain3D::ElevationRaster cornerNoData = raster;
        cornerNoData.validSamples[missingCorner] = 0;
        Terrain3D::TerrainMesh cornerMesh;
        const bool builtCorner = Terrain3D::TerrainMeshBuilder::build(
            cornerNoData, 1.0, 1, &cornerMesh, &error);
        const QByteArray assertion = QStringLiteral(
            "mesh builder triangulates a cell with missing corner %1")
                .arg(missingCorner).toUtf8();
        check(builtCorner && cornerMesh.isValid() &&
              cornerMesh.triangleCount() == 1, assertion.constData());
    }

    Terrain3D::TerrainMesh mostlyMissingMesh;
    Terrain3D::ElevationRaster mostlyMissing = raster;
    mostlyMissing.validSamples[1] = 0;
    mostlyMissing.validSamples[2] = 0;
    check(!Terrain3D::TerrainMeshBuilder::build(
              mostlyMissing, 1.0, 1, &mostlyMissingMesh, &error),
          "mesh builder rejects a cell with fewer than three valid elevation samples");


    Terrain3D::TerrariumProvider provider;
    const auto worldTiles = provider.tilesForBounds(
        Terrain3D::GeographicBounds{-180.0, -85.0, 180.0, 85.0}, 1);
    check(worldTiles.size() == 4, "zoom-one world bounds resolve to four XYZ tiles");
    check(provider.tileUrl({1, 0, 0}).toString().endsWith("/1/0/0.png"),
          "provider builds XYZ tile URL");
    check(!provider.tileUrl({-1, 0, 0}).isValid(), "invalid tile key has no URL");

    const auto datelineTiles = provider.tilesForBounds(
        Terrain3D::GeographicBounds{170.0, -1.0, -170.0, 1.0}, 2);
    check(datelineTiles.size() == 4, "bounds crossing the antimeridian split into both sides");
    check(provider.tilesForBounds(
              Terrain3D::GeographicBounds{-180.0, -90.0, 180.0, 90.0}, 16).isEmpty(),
          "tile request above the Terrarium maximum zoom is rejected");

    QImage providerTile(256, 256, QImage::Format_ARGB32);
    providerTile.fill(QColor(128, 0, 0, 255));
    QByteArray pngBytes;
    QBuffer pngBuffer(&pngBytes);
    check(pngBuffer.open(QIODevice::WriteOnly), "PNG test buffer opens");
    check(providerTile.save(&pngBuffer, "PNG"), "test tile encodes as PNG");
    pngBuffer.close();

    Terrain3D::ElevationRaster providerRaster;
    check(provider.decodeTile(pngBytes, {0, 0, 0}, &providerRaster, &error),
          "provider decodes a valid 256-pixel Terrarium tile");
    check(providerRaster.providerId == QStringLiteral("terrarium"),
          "provider provenance is attached");
    check(providerRaster.datasetId == QStringLiteral("elevation-tiles-prod:terrarium"),
          "dataset provenance is attached");
    check(providerRaster.pixelSpacingMeters > 0.0,
          "ground pixel spacing is calculated");
    check(providerRaster.projection == Terrain3D::ElevationRasterProjection::WebMercator,
          "Terrarium raster records its Web Mercator projection");
    check(providerRaster.nativeResolutionMeters == 0.0,
          "native source resolution is not inferred from tile zoom");


    QTemporaryDir temporaryDirectory;
    check(temporaryDirectory.isValid(), "temporary asset directory is created");
    const QString assetRoot = temporaryDirectory.filePath(QStringLiteral("assets"));
    check(QDir().mkpath(assetRoot + QStringLiteral("/elevation")),
          "asset subdirectory is created");

    qint64 rangeFirst = -1, rangeLast = -1, rangeTotal = -1;
    check(Terrain3D::CopernicusCogObjectTransfer::parseContentRange(
              QByteArray("bytes 4194304-8388607/16777216"),
              &rangeFirst, &rangeLast, &rangeTotal) &&
          rangeFirst == 4194304 && rangeLast == 8388607 &&
          rangeTotal == 16777216,
          "Copernicus range parser accepts a valid inclusive Content-Range");
    check(!Terrain3D::CopernicusCogObjectTransfer::parseContentRange(
              QByteArray("bytes 4194304-8388607/*"),
              &rangeFirst, &rangeLast, &rangeTotal),
          "Copernicus range parser rejects unknown object lengths");
    check(!Terrain3D::CopernicusCogObjectTransfer::parseContentRange(
              QByteArray("bytes 8388608-8388607/16777216"),
              &rangeFirst, &rangeLast, &rangeTotal),
          "Copernicus range parser rejects reversed ranges");
    check(!Terrain3D::CopernicusCogObjectTransfer::parseContentRange(
              QByteArray("bytes 0-16777216/16777216"),
              &rangeFirst, &rangeLast, &rangeTotal),
          "Copernicus range parser rejects ranges beyond object length");


#ifdef KINETIQO_TERRAIN_TESTING
    TestCogHttpServer rangedServer;
    rangedServer.payload.resize(9 * 1024 * 1024);
    for (qsizetype i = 0; i < rangedServer.payload.size(); ++i)
        rangedServer.payload[i] = static_cast<char>((i * 31) & 0xff);
    check(rangedServer.start(), "local HTTP server starts for Copernicus range tests");
    QTemporaryDir cogTransferDirectory;
    check(cogTransferDirectory.isValid(), "temporary COG transfer directory is available");
    const QString rangedPath = cogTransferDirectory.filePath(QStringLiteral("ranged.tif"));
    QFile previousCachedObject(rangedPath);
    check(previousCachedObject.open(QIODevice::WriteOnly) &&
          previousCachedObject.write("previous-valid-cache") == 20,
          "existing Copernicus cache fixture is created before replacement");
    previousCachedObject.close();
    Terrain3D::CopernicusCogObjectTransfer rangedTransfer;
    QString transferHash, transferFailure;
    check(waitForCogTransfer(rangedTransfer, rangedServer.url(), rangedPath,
                             &transferHash, &transferFailure),
          "Copernicus transfer completes from validated HTTP byte ranges");
    QFile rangedFile(rangedPath);
    check(rangedFile.open(QIODevice::ReadOnly) &&
          rangedFile.readAll() == rangedServer.payload,
          "ranged Copernicus transfer atomically replaces an existing cache with exact object bytes");
    check(rangedServer.rangeRequests == 3 && rangedServer.fullRequests == 0 &&
          rangedServer.conditionalRangeRequests == 3,
          "Copernicus transfer uses conditional 4 MiB ranges and no full GET");
    check(transferHash == QString::fromLatin1(
              QCryptographicHash::hash(rangedServer.payload,
                                       QCryptographicHash::Sha256).toHex()),
          "Copernicus transfer computes the complete-object SHA-256");

    TestCogHttpServer shortRangeServer;
    shortRangeServer.payload = rangedServer.payload;
    shortRangeServer.shortenRangeResponses = true;
    check(shortRangeServer.start(), "local HTTP server starts for shortened-range rejection test");
    const QString shortRangePath = cogTransferDirectory.filePath(QStringLiteral("short-range.tif"));
    Terrain3D::CopernicusCogObjectTransfer shortRangeTransfer;
    QString shortRangeFailure;
    const bool shortRangeCompleted = waitForCogTransfer(
        shortRangeTransfer, shortRangeServer.url(), shortRangePath,
        nullptr, &shortRangeFailure);
    check(!shortRangeCompleted && !shortRangeFailure.isEmpty() &&
          !QFile::exists(shortRangePath),
          "Copernicus transfer rejects a 206 response shorter than the requested inclusive byte range");
    check(shortRangeServer.shortenedRangeResponses > 0 &&
          shortRangeServer.shortenedRangeResponses == shortRangeServer.rangeRequests,
          "short-range server fixture consistently returns internally valid but incomplete 206 intervals");

    TestCogHttpServer resumeServer;
    resumeServer.payload = rangedServer.payload;
    check(resumeServer.start(), "local HTTP server starts for COG resume test");
    const QString resumePath = cogTransferDirectory.filePath(QStringLiteral("resume.tif"));
    Terrain3D::CopernicusCogObjectTransfer interruptedTransfer;
    QEventLoop interruptedLoop;
    QTimer resumePoll;
    resumePoll.setInterval(5);
    bool interruptedAtBoundary = false;
    QObject::connect(&resumePoll, &QTimer::timeout, &interruptedLoop, [&] {
        QFile metadata(resumePath + QStringLiteral(".partial.json"));
        if (!metadata.open(QIODevice::ReadOnly)) return;
        const QJsonObject state = QJsonDocument::fromJson(metadata.readAll()).object();
        if (state.value(QStringLiteral("next_offset")).toVariant().toLongLong() >=
            4LL * 1024LL * 1024LL) {
            interruptedAtBoundary = true;
            interruptedTransfer.cancel();
            interruptedLoop.quit();
        }
    });
    QTimer::singleShot(30000, &interruptedLoop, &QEventLoop::quit);
    resumePoll.start();
    interruptedTransfer.start(resumeServer.url(), resumePath,
                               128LL * 1024LL * 1024LL, 2);
    interruptedLoop.exec();
    resumePoll.stop();
    check(interruptedAtBoundary,
          "Copernicus transfer persists the first complete range for resume");
    resumeServer.rangeStarts.clear();
    Terrain3D::CopernicusCogObjectTransfer resumedTransfer;
    check(waitForCogTransfer(resumedTransfer, resumeServer.url(), resumePath,
                             &transferHash, &transferFailure),
          "Copernicus transfer resumes a validated partial object");
    check(!resumeServer.rangeStarts.isEmpty() &&
          resumeServer.rangeStarts.constFirst() == 4LL * 1024LL * 1024LL,
          "Copernicus resume starts at the persisted next byte offset");
    QFile resumedFile(resumePath);
    check(resumedFile.open(QIODevice::ReadOnly) &&
          resumedFile.readAll() == resumeServer.payload,
          "resumed Copernicus transfer reconstructs the exact complete object");

    TestCogHttpServer ignoredRangeServer;
    ignoredRangeServer.payload = rangedServer.payload;
    ignoredRangeServer.ignoreRanges = true;
    check(ignoredRangeServer.start(), "local HTTP server starts for ignored-Range fallback test");
    const QString fallbackPath = cogTransferDirectory.filePath(QStringLiteral("fallback.tif"));
    Terrain3D::CopernicusCogObjectTransfer fallbackTransfer;
    check(waitForCogTransfer(fallbackTransfer, ignoredRangeServer.url(), fallbackPath,
                             &transferHash, &transferFailure),
          "Copernicus transfer falls back when the server ignores Range");
    check(ignoredRangeServer.rangeRequests == 1 &&
          ignoredRangeServer.fullRequests == 1,
          "ignored HTTP Range response is aborted and replaced by one full GET");
    QFile fallbackFile(fallbackPath);
    check(fallbackFile.open(QIODevice::ReadOnly) &&
          fallbackFile.readAll() == ignoredRangeServer.payload,
          "bounded Copernicus full-object fallback publishes exact bytes");

    TestCogHttpServer validatorlessFallbackServer;
    validatorlessFallbackServer.payload = rangedServer.payload;
    validatorlessFallbackServer.ignoreRanges = true;
    validatorlessFallbackServer.omitFullValidators = true;
    check(validatorlessFallbackServer.start(),
          "local HTTP server starts for validatorless full-fallback rejection test");
    const QString validatorlessFallbackPath =
        cogTransferDirectory.filePath(QStringLiteral("validatorless-fallback.tif"));
    Terrain3D::CopernicusCogObjectTransfer validatorlessFallbackTransfer;
    QString validatorlessFailure;
    const bool validatorlessCompleted = waitForCogTransfer(
        validatorlessFallbackTransfer, validatorlessFallbackServer.url(),
        validatorlessFallbackPath, nullptr, &validatorlessFailure);
    check(!validatorlessCompleted && !validatorlessFailure.isEmpty() &&
          !QFile::exists(validatorlessFallbackPath),
          "Copernicus full-object fallback rejects a missing validator after HEAD established object identity");
    check(validatorlessFallbackServer.headRequests == 1 &&
          validatorlessFallbackServer.rangeRequests == 1 &&
          validatorlessFallbackServer.fullRequests == 1,
          "validatorless fallback test exercises HEAD, ignored Range and bounded full GET");
#endif


    auto makeGeographicRaster = [](double west, double north, double pixelX,
                                   double pixelY, const QVector<float> &values,
                                   const QString &provider, const QString &dataset,
                                   const QString &datum, double resolution) {
        Terrain3D::ElevationRaster raster;
        raster.width = 2;
        raster.height = 2;
        raster.projection = Terrain3D::ElevationRasterProjection::Geographic;
        raster.elevationsMeters = values;
        raster.validSamples.fill(1, 4);
        raster.westLongitude = west;
        raster.eastLongitude = west + pixelX;
        raster.northLatitude = north;
        raster.southLatitude = north - pixelY;
        raster.geoTransform = {west, pixelX, 0.0, north, 0.0, -pixelY};
        raster.hasGeoTransform = true;
        raster.pixelIsArea = false;
        raster.horizontalCrs = QStringLiteral("EPSG:4326");
        raster.horizontalCrsCode = 4326;
        raster.horizontalUnits = QStringLiteral("degree");
        raster.verticalDatum = datum;
        raster.providerId = provider;
        raster.datasetId = dataset;
        raster.pixelSpacingXmeters = pixelX * 1000.0;
        raster.pixelSpacingYmeters = pixelY * 1000.0;
        raster.pixelSpacingMeters = std::sqrt(
            raster.pixelSpacingXmeters * raster.pixelSpacingYmeters);
        raster.nativeResolutionMeters = resolution;
        return raster;
    };
    Terrain3D::TerrainTileData geoWest;
    geoWest.key = {0, 194, 39};
    geoWest.raster = makeGeographicRaster(
        10.0, 2.0, 1.0, 1.0, {100.0F, 110.0F, 120.0F, 130.0F},
        QStringLiteral("copernicus-glo30"), QStringLiteral("COP-DEM_GLO-30-DGED"),
        QStringLiteral("EGM2008"), 1000.0);
    Terrain3D::TerrainTileData geoEast;
    geoEast.key = {0, 195, 39};
    geoEast.raster = makeGeographicRaster(
        11.0, 2.0, 1.0, 1.0, {110.0F, 120.0F, 130.0F, 140.0F},
        QStringLiteral("copernicus-glo30"), QStringLiteral("COP-DEM_GLO-30-DGED"),
        QStringLiteral("EGM2008"), 1000.0);
    Terrain3D::GeographicBounds twoCellBounds;
    twoCellBounds.westLongitude = 10.0;
    twoCellBounds.eastLongitude = 12.0;
    twoCellBounds.southLatitude = 1.0;
    twoCellBounds.northLatitude = 2.0;
    Terrain3D::ElevationRaster geographicMosaic;
    Terrain3D::GeographicElevationMosaicDiagnostics mosaicDiagnostics;
    check(Terrain3D::GeographicElevationMosaicBuilder::build(
              {geoWest, geoEast}, twoCellBounds, &geographicMosaic,
              &mosaicDiagnostics, &error),
          "geographic mosaic combines adjacent native Copernicus geocells");
    check(geographicMosaic.width == 3 && geographicMosaic.height == 2 &&
          geographicMosaic.elevationsMeters ==
              QVector<float>({100.0F, 110.0F, 120.0F,
                              120.0F, 130.0F, 140.0F}),
          "geographic mosaic preserves native sample grid and reconciles the shared edge");
    check(mosaicDiagnostics.sourceCount == 2 &&
          mosaicDiagnostics.reconciledOverlapSamples == 2,
          "geographic mosaic reports deterministic overlap seam reconciliation");

    Terrain3D::TerrainTileData geoCoarse;
    geoCoarse.key = {0, 194, 38};
    geoCoarse.raster = makeGeographicRaster(
        10.0, 2.0, 2.0, 1.0, {99.0F, 121.0F, 119.0F, 141.0F},
        QStringLiteral("copernicus-glo30"), QStringLiteral("COP-DEM_GLO-30-DGED"),
        QStringLiteral("EGM2008"), 2000.0);
    Terrain3D::ElevationRaster mixedResolutionMosaic;
    check(Terrain3D::GeographicElevationMosaicBuilder::build(
              {geoWest, geoEast, geoCoarse}, twoCellBounds,
              &mixedResolutionMosaic, &mosaicDiagnostics, &error) &&
          mixedResolutionMosaic.width == 3 &&
          mosaicDiagnostics.mixedResolutionSourceCount == 1 &&
          mixedResolutionMosaic.elevationsMeters == geographicMosaic.elevationsMeters &&
          qFuzzyCompare(mixedResolutionMosaic.nativeResolutionMeters, 2000.0) &&
          qFuzzyCompare(geographicMosaic.nativeResolutionMeters, 1000.0),
          "mixed-resolution mosaic prefers fine samples and reports conservative source resolution");

    Terrain3D::TerrainTileData badDatum = geoEast;
    badDatum.raster.verticalDatum = QStringLiteral("unknown");
    mosaicDiagnostics.sourceCount = 99;
    check(!Terrain3D::GeographicElevationMosaicBuilder::build(
              {geoWest, badDatum}, twoCellBounds, &mixedResolutionMosaic,
              &mosaicDiagnostics, &error) &&
          mosaicDiagnostics.sourceCount == 0 &&
          mosaicDiagnostics.reconciledOverlapSamples == 0,
          "geographic mosaic rejects mixed or unknown vertical datums and clears stale diagnostics");
    Terrain3D::TerrainTileData seamMismatch = geoEast;
    seamMismatch.raster.elevationsMeters[0] = 160.0F;
    seamMismatch.raster.elevationsMeters[2] = 180.0F;
    check(!Terrain3D::GeographicElevationMosaicBuilder::build(
              {geoWest, seamMismatch}, twoCellBounds, &mixedResolutionMosaic,
              nullptr, &error),
          "geographic mosaic rejects overlap discontinuities beyond the seam tolerance");

    Terrain3D::TerrainTileData datelineWest = geoWest;
    datelineWest.key = {0, 359, 39};
    datelineWest.raster = makeGeographicRaster(
        179.0, 2.0, 1.0, 1.0, {10.0F, 20.0F, 30.0F, 40.0F},
        QStringLiteral("copernicus-glo30"), QStringLiteral("COP-DEM_GLO-30-DGED"),
        QStringLiteral("EGM2008"), 1000.0);
    Terrain3D::TerrainTileData datelineEast = geoEast;
    datelineEast.key = {0, 0, 39};
    datelineEast.raster = makeGeographicRaster(
        -180.0, 2.0, 1.0, 1.0, {20.0F, 30.0F, 40.0F, 50.0F},
        QStringLiteral("copernicus-glo30"), QStringLiteral("COP-DEM_GLO-30-DGED"),
        QStringLiteral("EGM2008"), 1000.0);
    Terrain3D::GeographicBounds datelineBounds;
    datelineBounds.westLongitude = 179.0;
    datelineBounds.eastLongitude = -179.0;
    datelineBounds.southLatitude = 1.0;
    datelineBounds.northLatitude = 2.0;
    Terrain3D::ElevationRaster datelineMosaic;
    check(Terrain3D::GeographicElevationMosaicBuilder::build(
              {datelineWest, datelineEast}, datelineBounds,
              &datelineMosaic, nullptr, &error) &&
          datelineMosaic.width == 3 && datelineMosaic.westLongitude == 179.0 &&
          datelineMosaic.eastLongitude == 181.0,
          "geographic mosaic unwraps adjacent geocells across the antimeridian");

    GpxRoute datelineMosaicRoute;
    datelineMosaicRoute.distanceMeters = 100000.0;
    RoutePoint datelineMosaicStart;
    datelineMosaicStart.latitude = 1.5;
    datelineMosaicStart.longitude = 179.5;
    datelineMosaicStart.distanceMeters = 0.0;
    datelineMosaicStart.trackSegment = 0;
    RoutePoint datelineMosaicEnd = datelineMosaicStart;
    datelineMosaicEnd.longitude = -179.5;
    datelineMosaicEnd.distanceMeters = 100000.0;
    datelineMosaicRoute.points = {datelineMosaicStart, datelineMosaicEnd};
    Terrain3D::TerrainRouteBuildOptions datelineMosaicBuildOptions;
    datelineMosaicBuildOptions.terrainSampleStride = 1;
    Terrain3D::TerrainRouteBuildResult datelineMosaicBuildResult;
    check(Terrain3D::TerrainRouteProcessor::buildFromRaster(
              datelineMosaicRoute, datelineMosaic, datelineMosaicBuildOptions,
              &datelineMosaicBuildResult, &error) &&
          datelineMosaicBuildResult.sceneMesh.isValid(),
          "route DEM sampling and route-local geometry work across the antimeridian");

    Terrain3D::CopernicusGlo30Provider copernicusProvider;
    Terrain3D::GeographicBounds oneDegreeBounds;
    oneDegreeBounds.westLongitude = 14.1;
    oneDegreeBounds.eastLongitude = 14.9;
    oneDegreeBounds.southLatitude = 50.1;
    oneDegreeBounds.northLatitude = 50.9;
    const QVector<Terrain3D::TerrainTileKey> copernicusKeys =
        copernicusProvider.tilesForBounds(oneDegreeBounds, 0);
    check(copernicusProvider.providerId() == QStringLiteral("copernicus-glo30") &&
          copernicusProvider.datasetId() == QStringLiteral("COP-DEM_GLO-30-DGED") &&
          copernicusKeys == QVector<Terrain3D::TerrainTileKey>{{0, 194, 39}},
          "Copernicus provider maps a geographic corridor to its one-degree GLO-30 geocell");
    const QUrl copernicusUrl = copernicusProvider.tileUrl({0, 194, 39});
    check(copernicusUrl.scheme() == QStringLiteral("https") &&
          copernicusUrl.host() == QStringLiteral("copernicus-dem-30m.s3.eu-central-1.amazonaws.com") &&
          copernicusUrl.path().endsWith(
              QStringLiteral("/Copernicus_DSM_COG_10_N50_00_E014_00_DEM/Copernicus_DSM_COG_10_N50_00_E014_00_DEM.tif")),
          "Copernicus provider resolves the documented public GLO-30 COG object layout");
    Terrain3D::GeographicBounds antimeridianCopernicus = oneDegreeBounds;
    antimeridianCopernicus.westLongitude = 179.2;
    antimeridianCopernicus.eastLongitude = -179.2;
    check(copernicusProvider.tilesForBounds(antimeridianCopernicus, 0).size() == 2,
          "Copernicus provider splits geocells across the antimeridian");
    const QString providerFixturePath = temporaryDirectory.filePath(QStringLiteral("copernicus-provider-cell.tif"));
    check(writeCopernicusFixture(providerFixturePath, false),
          "Copernicus provider geocell fixture is written");
    QFile providerFixture(providerFixturePath);
    check(providerFixture.open(QIODevice::ReadOnly),
          "Copernicus provider geocell fixture opens");
    Terrain3D::ElevationRaster providerDecodedRaster;
    check(copernicusProvider.decodeTile(providerFixture.readAll(), {0, 194, 40},
              &providerDecodedRaster, &error),
          "Copernicus provider validates and decodes a matching one-degree product tile");
    providerFixture.close();
    check(copernicusProvider.maximumDownloadBytes() ==
              Terrain3D::CopernicusGlo30CogAdapter::MaximumCogBytes &&
          copernicusProvider.maximumDownloadBytes() <= 128LL * 1024LL * 1024LL,
          "Copernicus downloads use the decoder's strict 128 MiB object ceiling");
    check(!copernicusProvider.tileUrl({1, 194, 39}).isValid() &&
          !copernicusProvider.tileUrl({0, 360, 39}).isValid(),
          "Copernicus provider rejects invalid geocell keys");

    // Exercise both striped and tiled GeoTIFF decoding using synthetic
    // WGS84/EGM2008 fixtures; no third-party elevation data is redistributed.
    Terrain3D::CopernicusGlo30CogAdapter::registerTiffExtensions();
    const QString stripFixturePath = temporaryDirectory.filePath(QStringLiteral("copernicus-strip.tif"));
    check(writeCopernicusFixture(stripFixturePath, false),
          "striped Copernicus GeoTIFF fixture is written");
    QFile stripFixture(stripFixturePath);
    check(stripFixture.open(QIODevice::ReadOnly), "striped GeoTIFF fixture opens");
    const QByteArray stripBytes = stripFixture.readAll();
    stripFixture.close();
    Terrain3D::ElevationRaster copernicusRaster;
    check(Terrain3D::CopernicusGlo30CogAdapter::decodeCog(
              stripBytes, &copernicusRaster, &error),
          "striped Copernicus GLO-30 GeoTIFF decodes");
    check(copernicusRaster.isValid() &&
          copernicusRaster.providerId == QStringLiteral("copernicus-glo30") &&
          copernicusRaster.datasetId == QStringLiteral("COP-DEM_GLO-30-DGED") &&
          copernicusRaster.verticalDatum == QStringLiteral("EGM2008") &&
          copernicusRaster.horizontalCrsCode == 4326 &&
          copernicusRaster.hasGeoTransform,
          "Copernicus adapter retains dataset, datum and CRS provenance");
    check(copernicusRaster.pixelIsArea &&
          qAbs(copernicusRaster.westLongitude - 14.005) < 1e-8 &&
          qAbs(copernicusRaster.eastLongitude - 14.015) < 1e-8 &&
          qAbs(copernicusRaster.northLatitude - 49.995) < 1e-8 &&
          qAbs(copernicusRaster.southLatitude - 49.985) < 1e-8,
          "PixelIsArea transform is converted to sample-centre bounds");
    check(copernicusRaster.pixelSpacingXmeters > 0.0 &&
          copernicusRaster.pixelSpacingYmeters > 0.0 &&
          qAbs(copernicusRaster.pixelSpacingXmeters -
               copernicusRaster.pixelSpacingYmeters) > 1.0,
          "geographic GeoTIFF retains latitude-dependent non-square ground spacing");
    Terrain3D::ElevationRaster completeCopernicusRaster = copernicusRaster;
    completeCopernicusRaster.validSamples = {1, 1, 1, 1};
    completeCopernicusRaster.elevationsMeters[3] = 125.0F;
    GpxRoute copernicusRoute;
    copernicusRoute.distanceMeters = 100.0;
    RoutePoint copernicusStart;
    copernicusStart.latitude = 49.99;
    copernicusStart.longitude = 14.01;
    copernicusStart.distanceMeters = 0.0;
    copernicusStart.trackSegment = 0;
    RoutePoint copernicusEnd = copernicusStart;
    copernicusEnd.longitude = 14.011;
    copernicusEnd.distanceMeters = 100.0;
    copernicusRoute.points = {copernicusStart, copernicusEnd};
    Terrain3D::TerrainRouteBuildOptions copernicusBuildOptions;
    copernicusBuildOptions.terrainSampleStride = 1;
    Terrain3D::TerrainRouteBuildResult copernicusBuildResult;
    check(Terrain3D::TerrainRouteProcessor::buildFromRaster(
              copernicusRoute, completeCopernicusRaster,
              copernicusBuildOptions, &copernicusBuildResult, &error) &&
          copernicusBuildResult.sceneMesh.isValid() &&
          copernicusBuildResult.elevationMosaic.providerId ==
              QStringLiteral("copernicus-glo30"),
          "single native Copernicus raster builds terrain and route geometry without XYZ resampling");

    check(copernicusRaster.hasSample(0, 0) &&
          qAbs(copernicusRaster.elevationsMeters.at(0) - 100.0F) < 0.001F &&
          !copernicusRaster.hasSample(1, 1),
          "GeoTIFF float samples and GDAL NoData mask are decoded");

    const QString tiledFixturePath = temporaryDirectory.filePath(QStringLiteral("copernicus-tiled.tif"));
    check(writeCopernicusFixture(tiledFixturePath, true),
          "tiled Copernicus GeoTIFF fixture is written");
    QFile tiledFixture(tiledFixturePath);
    check(tiledFixture.open(QIODevice::ReadOnly), "tiled GeoTIFF fixture opens");
    Terrain3D::ElevationRaster tiledCopernicusRaster;
    check(Terrain3D::CopernicusGlo30CogAdapter::decodeCog(
              tiledFixture.readAll(), &tiledCopernicusRaster, &error) &&
          tiledCopernicusRaster.elevationsMeters == copernicusRaster.elevationsMeters &&
          tiledCopernicusRaster.validSamples == copernicusRaster.validSamples,
          "tiled GeoTIFF decoding matches the striped raster samples");
    tiledFixture.close();

    Terrain3D::ElevationRaster unsupportedCrsRaster;
    const QString unsupportedCrsPath = temporaryDirectory.filePath(QStringLiteral("copernicus-unsupported-crs.tif"));
    check(writeCopernicusFixture(unsupportedCrsPath, false, 3857),
          "unsupported-CRS GeoTIFF fixture is written");
    QFile unsupportedCrsFile(unsupportedCrsPath);
    check(unsupportedCrsFile.open(QIODevice::ReadOnly) &&
          !Terrain3D::CopernicusGlo30CogAdapter::decodeCog(
              unsupportedCrsFile.readAll(), &unsupportedCrsRaster, &error) &&
          !error.isEmpty(),
          "Copernicus adapter rejects unsupported projected CRS");
    unsupportedCrsFile.close();
    check(!Terrain3D::CopernicusGlo30CogAdapter::decodeCog(
              QByteArray("not a TIFF"), &unsupportedCrsRaster, &error),
          "Copernicus adapter rejects malformed TIFF payloads");
    check(!Terrain3D::CopernicusGlo30CogAdapter::decodeCog(
              QByteArray(Terrain3D::CopernicusGlo30CogAdapter::MaximumCogBytes + 1,
                         char(0)),
              &unsupportedCrsRaster, &error),
          "Copernicus adapter rejects oversized COG payloads");

    Terrain3D::ElevationRaster terrariumFallbackRaster;
    terrariumFallbackRaster.width = 2;
    terrariumFallbackRaster.height = 2;
    terrariumFallbackRaster.elevationsMeters = {1.0F, 1.0F, 1.0F, 1.0F};
    terrariumFallbackRaster.validSamples = {1, 1, 1, 1};
    terrariumFallbackRaster.providerId = QStringLiteral("terrarium");
    terrariumFallbackRaster.westLongitude = 13.0;
    terrariumFallbackRaster.eastLongitude = 15.0;
    terrariumFallbackRaster.southLatitude = 49.0;
    terrariumFallbackRaster.northLatitude = 51.0;
    Terrain3D::GeographicBounds coveredByBoth;
    coveredByBoth.westLongitude = 14.006;
    coveredByBoth.eastLongitude = 14.014;
    coveredByBoth.southLatitude = 49.986;
    coveredByBoth.northLatitude = 49.994;
    Terrain3D::ElevationSourceSelection sourceSelection;
    check(Terrain3D::ElevationSourceResolver::select(
              &copernicusRaster, &terrariumFallbackRaster, coveredByBoth,
              &sourceSelection, &error) &&
          sourceSelection.sourceId == QStringLiteral("copernicus-glo30"),
          "source resolver prefers complete compatible Copernicus coverage");
    Terrain3D::GeographicBounds outsideCopernicus = coveredByBoth;
    outsideCopernicus.westLongitude = 14.02;
    outsideCopernicus.eastLongitude = 14.03;
    check(Terrain3D::ElevationSourceResolver::select(
              &copernicusRaster, &terrariumFallbackRaster, outsideCopernicus,
              &sourceSelection, &error) &&
          sourceSelection.sourceId == QStringLiteral("terrarium") &&
          !sourceSelection.fallbackReason.isEmpty(),
          "source resolver falls back when Copernicus does not cover the corridor");
    Terrain3D::ElevationRaster incompatibleCopernicus = copernicusRaster;
    incompatibleCopernicus.verticalDatum = QStringLiteral("unknown");
    check(Terrain3D::ElevationSourceResolver::select(
              &incompatibleCopernicus, &terrariumFallbackRaster, coveredByBoth,
              &sourceSelection, &error) &&
          sourceSelection.sourceId == QStringLiteral("terrarium"),
          "source resolver never mixes incompatible vertical datums");

    const QByteArray assetBytes("deterministic terrain fixture");
    const QString assetPath = assetRoot + QStringLiteral("/elevation/tile.bin");
    QFile assetFile(assetPath);
    check(assetFile.open(QIODevice::WriteOnly), "fixture asset opens for writing");
    check(assetFile.write(assetBytes) == assetBytes.size(), "fixture asset is written");
    assetFile.close();

    Terrain3D::TerrainPreparationManifest manifest;
    manifest.routeId = 42;
    manifest.routeRevision = QStringLiteral("route-sha256");
    manifest.processingVersion = QStringLiteral("terrain-v1");
    manifest.state = Terrain3D::PreparationState::Preparing;
    manifest.progressPercent = 100;
    manifest.updatedAt = QDateTime::currentDateTimeUtc();
    Terrain3D::TerrainAssetRecord assetRecord;
    assetRecord.assetId = QStringLiteral("dem-z12-x1-y2");
    assetRecord.relativePath = QStringLiteral("elevation/tile.bin");
    assetRecord.sha256 = QString::fromLatin1(
        QCryptographicHash::hash(assetBytes, QCryptographicHash::Sha256).toHex());
    assetRecord.sizeBytes = assetBytes.size();
    assetRecord.providerId = QStringLiteral("fixture");
    assetRecord.datasetId = QStringLiteral("fixture-dem");
    assetRecord.licenceUrl = QStringLiteral("https://example.test/fixture-license");
    assetRecord.attribution = QStringLiteral("Fixture DEM © Kinetiqo tests");
    manifest.assets.append(assetRecord);

    const QString manifestPath = temporaryDirectory.filePath(QStringLiteral("route.json"));
    check(manifest.saveAtomically(manifestPath, &error), "manifest saves atomically");
    Terrain3D::TerrainPreparationManifest restoredManifest;
    check(Terrain3D::TerrainPreparationManifest::load(
              manifestPath, &restoredManifest, &error), "manifest loads from disk");
    check(restoredManifest.routeId == 42 &&
          restoredManifest.state == Terrain3D::PreparationState::Preparing &&
          restoredManifest.assets.size() == 1, "manifest round-trips route and asset state");

    Terrain3D::TerrainPreparationManifest legacyManifest = restoredManifest;
    legacyManifest.schemaVersion = 1;
    const QString migratedManifestPath = temporaryDirectory.filePath(QStringLiteral("legacy-v1.json"));
    check(legacyManifest.saveAtomically(migratedManifestPath, &error),
          "legacy schema-v1 manifest can be atomically rewritten");
    Terrain3D::TerrainPreparationManifest migratedManifest;
    check(Terrain3D::TerrainPreparationManifest::load(
              migratedManifestPath, &migratedManifest, &error) &&
          migratedManifest.schemaVersion == Terrain3D::TerrainPreparationManifest::CurrentSchemaVersion,
          "saving a legacy manifest upgrades it to the current schema version");
    check(restoredManifest.validateMandatoryAssets(assetRoot, &error),
          "manifest validates mandatory asset size and checksum");

    Terrain3D::TerrainPreparationManifest missingAttribution = restoredManifest;
    missingAttribution.assets[0].attribution.clear();
    check(!missingAttribution.validateMandatoryAssets(assetRoot, &error),
          "manifest rejects mandatory assets without source attribution");
    Terrain3D::TerrainPreparationManifest insecureLicence = restoredManifest;
    insecureLicence.assets[0].licenceUrl = QStringLiteral("http://example.test/license");
    check(!insecureLicence.validateMandatoryAssets(assetRoot, &error),
          "manifest rejects non-HTTPS mandatory asset licence URLs");

    QFile tamperedAsset(assetPath);
    check(tamperedAsset.open(QIODevice::WriteOnly | QIODevice::Truncate),
          "fixture asset opens for tampering");
    tamperedAsset.write("tampered");
    tamperedAsset.close();
    check(!restoredManifest.validateMandatoryAssets(assetRoot, &error),
          "manifest detects changed asset checksum");

    restoredManifest.assets[0].relativePath = QStringLiteral("../outside.bin");
    check(!restoredManifest.validateMandatoryAssets(assetRoot, &error),
          "manifest rejects path traversal in asset references");

    QDir().mkpath(assetRoot + QStringLiteral("/coverage"));
    auto writeCoverageAsset = [&](const QString &name, const QByteArray &bytes) {
        const QString relativePath = QStringLiteral("coverage/") + name;
        QFile file(QDir(assetRoot).filePath(relativePath));
        check(file.open(QIODevice::WriteOnly), "coverage fixture asset opens");
        check(file.write(bytes) == bytes.size(), "coverage fixture asset writes");
        file.close();
        Terrain3D::TerrainAssetRecord record;
        record.assetId = name;
        record.relativePath = relativePath;
        record.sha256 = QString::fromLatin1(
            QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        record.sizeBytes = bytes.size();
        record.mandatory = true;
        record.hasGeographicCoverage = true;
        record.westLongitude = 14.0;
        record.eastLongitude = 14.1;
        record.southLatitude = 49.9;
        record.northLatitude = 50.0;
        return record;
    };
    Terrain3D::TerrainPreparationManifest readyCoverageManifest;
    readyCoverageManifest.routeId = 43;
    readyCoverageManifest.routeRevision = QStringLiteral("route-coverage-sha");
    readyCoverageManifest.processingVersion = QStringLiteral("terrain-v2");
    readyCoverageManifest.state = Terrain3D::PreparationState::Ready;
    readyCoverageManifest.hasCorridorBounds = true;
    readyCoverageManifest.corridorWestLongitude = 14.0;
    readyCoverageManifest.corridorEastLongitude = 14.1;
    readyCoverageManifest.corridorSouthLatitude = 49.9;
    readyCoverageManifest.corridorNorthLatitude = 50.0;
    auto elevationCoverageAsset = writeCoverageAsset(
        QStringLiteral("elevation.bin"), QByteArray("elevation"));
    elevationCoverageAsset.assetId = QStringLiteral("copernicus-glo30-z0-x1-y1");
    elevationCoverageAsset.providerId = QStringLiteral("copernicus-glo30");
    elevationCoverageAsset.datasetId = QStringLiteral("COP-DEM_GLO-30-DGED");
    elevationCoverageAsset.licenceUrl = QStringLiteral("https://example.test/copernicus-license");
    elevationCoverageAsset.attribution = QStringLiteral("Copernicus DEM");
    readyCoverageManifest.assets.append(elevationCoverageAsset);
    auto osmCoverageAsset = writeCoverageAsset(
        QStringLiteral("osm.json"), QByteArray("{\"elements\":[]}"));
    osmCoverageAsset.assetId = QStringLiteral("osm-feature-data-v1");
    osmCoverageAsset.providerId = QStringLiteral("openstreetmap-overpass");
    osmCoverageAsset.datasetId = QStringLiteral("OpenStreetMap route corridor features");
    osmCoverageAsset.licenceUrl = QStringLiteral("https://www.openstreetmap.org/copyright");
    osmCoverageAsset.attribution = QStringLiteral("© OpenStreetMap contributors");
    readyCoverageManifest.assets.append(osmCoverageAsset);
    auto finalSceneCoverageAsset = writeCoverageAsset(
        QStringLiteral("scene.bin"), QByteArray("serialized-scene"));
    finalSceneCoverageAsset.assetId = QStringLiteral("terrain-scene-v2");
    finalSceneCoverageAsset.providerId = QStringLiteral("kinetiqo");
    finalSceneCoverageAsset.datasetId = QStringLiteral("terrain-scene-v2");
    finalSceneCoverageAsset.licenceUrl = QStringLiteral("https://kinetiqo.org");
    finalSceneCoverageAsset.attribution =
        QStringLiteral("Derived scene with © OpenStreetMap contributors.");
    readyCoverageManifest.assets.append(finalSceneCoverageAsset);
    check(readyCoverageManifest.validateMandatoryAssets(assetRoot, &error),
          "3D Ready manifest requires and validates elevation, attributed OSM data, final scene and corridor coverage");
    Terrain3D::TerrainPreparationManifest missingElevationCoverage = readyCoverageManifest;
    missingElevationCoverage.assets.removeAt(0);
    check(!missingElevationCoverage.validateMandatoryAssets(assetRoot, &error),
          "3D Ready manifest rejects missing mandatory elevation coverage");
    Terrain3D::TerrainPreparationManifest missingOsmCoverage = readyCoverageManifest;
    missingOsmCoverage.assets.removeAt(1);
    check(!missingOsmCoverage.validateMandatoryAssets(assetRoot, &error),
          "3D Ready manifest rejects missing mandatory OSM source data");
    Terrain3D::TerrainPreparationManifest missingFinalScene = readyCoverageManifest;
    missingFinalScene.assets.removeAt(2);
    check(!missingFinalScene.validateMandatoryAssets(assetRoot, &error),
          "3D Ready manifest rejects a missing final terrain scene");
    readyCoverageManifest.assets[1].westLongitude = 13.9;
    check(!readyCoverageManifest.validateMandatoryAssets(assetRoot, &error),
          "3D Ready manifest rejects OSM assets that do not cover the requested route corridor");


    GpxRoute ordinaryRoute;
    ordinaryRoute.distanceMeters = 10000.0;
    RoutePoint ordinaryStart;
    ordinaryStart.latitude = 50.0;
    ordinaryStart.longitude = 14.0;
    RoutePoint ordinaryEnd;
    ordinaryEnd.latitude = 50.05;
    ordinaryEnd.longitude = 14.1;
    ordinaryRoute.points = {ordinaryStart, ordinaryEnd};
    Terrain3D::TerrainCoveragePlan coveragePlan;
    check(Terrain3D::TerrainCoveragePlanner::build(
              ordinaryRoute, 1000.0, 12, provider, &coveragePlan, &error),
          "route corridor coverage plan is created");
    check(coveragePlan.isValid() && coveragePlan.corridorHalfWidthMeters == 1000.0,
          "coverage plan retains requested corridor width");
    check(coveragePlan.bounds.westLongitude < 14.0 &&
          coveragePlan.bounds.eastLongitude > 14.1,
          "coverage bounds include route and lateral corridor");

    GpxRoute datelineRoute;
    datelineRoute.distanceMeters = 100000.0;
    RoutePoint datelineStart;
    datelineStart.latitude = 10.0;
    datelineStart.longitude = 179.5;
    RoutePoint datelineEnd;
    datelineEnd.latitude = 10.1;
    datelineEnd.longitude = -179.5;
    datelineRoute.points = {datelineStart, datelineEnd};
    Terrain3D::TerrainCoveragePlan datelinePlan;
    check(Terrain3D::TerrainCoveragePlanner::build(
              datelineRoute, 1000.0, 8, provider, &datelinePlan, &error),
          "antimeridian route corridor is planned");
    check(datelinePlan.bounds.westLongitude > datelinePlan.bounds.eastLongitude,
          "antimeridian bounds retain wrapped longitude interval");


    Terrain3D::ElevationRaster roadTerrain;
    roadTerrain.width = 2;
    roadTerrain.height = 2;
    roadTerrain.elevationsMeters = {0.0F, 10.0F, 20.0F, 30.0F};
    roadTerrain.validSamples = {1, 1, 1, 1};
    roadTerrain.westLongitude = -1.0;
    roadTerrain.eastLongitude = 1.0;
    roadTerrain.northLatitude = 1.0;
    roadTerrain.southLatitude = -1.0;

    GpxRoute roadRoute;
    roadRoute.distanceMeters = 100000.0;
    RoutePoint roadStart;
    roadStart.latitude = 0.0;
    roadStart.longitude = 0.0;
    roadStart.distanceMeters = 0.0;
    roadStart.hasElevation = true;
    roadStart.filteredElevationMeters = 100.0;
    roadStart.trackSegment = 0;
    RoutePoint roadEnd;
    roadEnd.latitude = 0.5;
    roadEnd.longitude = 0.5;
    roadEnd.distanceMeters = 100000.0;
    roadEnd.hasElevation = true;
    roadEnd.elevationInterpolated = true;
    roadEnd.trackSegment = 0;
    roadRoute.points = {roadStart, roadEnd};

    Terrain3D::RoadGeometryOptions roadOptions;
    roadOptions.gpxDemMismatchWarningMeters = 50.0;
    Terrain3D::RoadGeometry roadGeometry;
    check(Terrain3D::RoadGeometryBuilder::build(
              roadRoute, roadTerrain, roadOptions, &roadGeometry, &error),
          "GPX road geometry builds against covered DEM");
    check(roadGeometry.isValid() && roadGeometry.vertices.size() == 4 &&
          roadGeometry.indices.size() == 6, "road mesh contains a single continuous strip");
    check(roadGeometry.routeDistanceAtVertexMeters.at(0) == 0.0 &&
          roadGeometry.routeDistanceAtVertexMeters.at(2) == 100000.0,
          "road vertices preserve original GPX route distance");
    check(roadGeometry.elevationSourceByPoint.at(0) == Terrain3D::VisualElevationSource::Gpx &&
          roadGeometry.elevationSourceByPoint.at(1) == Terrain3D::VisualElevationSource::Dem,
          "reliable GPX elevation is preferred and interpolated GPX uses DEM");
    check(roadGeometry.gpxDemMismatchCount == 1,
          "large GPX/DEM visual elevation mismatch is reported");
    const double roadWidth = (roadGeometry.vertices.at(0) -
                              roadGeometry.vertices.at(1)).length();
    check(qAbs(roadWidth - 3.0) < 0.001, "unknown road uses configured 3 metre default width");

    Terrain3D::ElevationRaster incompleteRoadTerrain = roadTerrain;
    incompleteRoadTerrain.validSamples[3] = 0;
    Terrain3D::RoadGeometry rejectedRoad;
    check(!Terrain3D::RoadGeometryBuilder::build(
              roadRoute, incompleteRoadTerrain, roadOptions, &rejectedRoad, &error),
          "road generation rejects missing mandatory DEM coverage");


    Terrain3D::RoadGeometry sceneRoad;
    sceneRoad.vertices = {
        QVector3D(5.0F, 5.0F, 5.0F), QVector3D(5.0F, 8.0F, 5.0F),
        QVector3D(25.0F, 5.0F, 5.0F), QVector3D(25.0F, 8.0F, 5.0F)
    };
    sceneRoad.indices = {0, 1, 2, 1, 3, 2};
    sceneRoad.routeDistanceAtVertexMeters = {0.0, 0.0, 20.0, 20.0};
    sceneRoad.elevationSourceByPoint = {
        Terrain3D::VisualElevationSource::Gpx,
        Terrain3D::VisualElevationSource::Gpx
    };
    sceneRoad.minimumRouteDistanceMeters = 0.0;
    sceneRoad.maximumRouteDistanceMeters = 20.0;
    Terrain3D::TerrainMesh combinedScene;
    check(Terrain3D::TerrainSceneBuilder::combine(
              mesh, sceneRoad, &combinedScene, &error),
          "terrain and road combine into one render scene");
    check(combinedScene.triangleCount() == mesh.triangleCount() + sceneRoad.indices.size() / 3,
          "combined scene preserves terrain and road triangles");
    check(combinedScene.triangleMaterials.size() == combinedScene.triangleCount() &&
          combinedScene.triangleMaterials.constLast() ==
              static_cast<quint8>(Terrain3D::MeshMaterial::Road),
          "combined scene preserves distinct road material");


    QVector<Terrain3D::TerrainTileData> mosaicTiles;
    const QList<Terrain3D::TerrainTileKey> mosaicKeys = {
        {1, 0, 0}, {1, 1, 0}, {1, 0, 1}, {1, 1, 1}
    };
    for (const Terrain3D::TerrainTileKey &key : mosaicKeys) {
        Terrain3D::ElevationRaster tileRaster;
        check(provider.decodeTile(pngBytes, key, &tileRaster, &error),
              "mosaic fixture tile decodes");
        mosaicTiles.append({key, tileRaster});
    }
    Terrain3D::ElevationRaster mosaic;
    check(Terrain3D::ElevationMosaicBuilder::build(mosaicTiles, &mosaic, &error),
          "complete 2 by 2 tile grid builds an elevation mosaic");
    check(mosaic.width == 512 && mosaic.height == 512 && mosaic.isValid(),
          "elevation mosaic has expected stitched dimensions");
    check(mosaic.westLongitude == -180.0 && mosaic.eastLongitude == 180.0,
          "mosaic geographic bounds span source tile grid");
    check(mosaic.providerId == QStringLiteral("terrarium") &&
          mosaic.nativeResolutionMeters == 0.0,
          "mosaic preserves provenance without inventing native resolution");
    check(mosaic.projection == Terrain3D::ElevationRasterProjection::WebMercator,
          "mosaic preserves its common source projection");
    QVector<Terrain3D::TerrainTileData> pixelAreaTiles = mosaicTiles;
    for (Terrain3D::TerrainTileData &tile : pixelAreaTiles)
        tile.raster.boundsDescribePixelArea = true;
    Terrain3D::ElevationRaster pixelAreaMosaic;
    check(Terrain3D::ElevationMosaicBuilder::build(pixelAreaTiles, &pixelAreaMosaic, &error) &&
          pixelAreaMosaic.boundsDescribePixelArea,
          "mosaic propagates uniform PixelIsArea bounds flag from source tiles");
    QVector<Terrain3D::TerrainTileData> mixedPixelInterpretationTiles = pixelAreaTiles;
    mixedPixelInterpretationTiles[0].raster.boundsDescribePixelArea = false;
    Terrain3D::ElevationRaster rejectedPixelInterpretationMosaic;
    check(!Terrain3D::ElevationMosaicBuilder::build(
              mixedPixelInterpretationTiles, &rejectedPixelInterpretationMosaic, &error),
          "mosaic rejects tiles with mixed pixel-area and sample-centre bounds interpretation");
    Terrain3D::RoadGeometry fullWorldRoadGeometry;
    check(Terrain3D::RoadGeometryBuilder::build(
              roadRoute, mosaic, roadOptions, &fullWorldRoadGeometry, &error) &&
          fullWorldRoadGeometry.isValid(),
          "full-world mosaic covers positive longitudes without false antimeridian wrapping");

    GpxRoute mercatorRoute;
    mercatorRoute.distanceMeters = 10000.0;
    RoutePoint mercatorStart;
    mercatorStart.latitude = 40.0;
    mercatorStart.longitude = -90.0;
    RoutePoint mercatorEnd;
    mercatorEnd.latitude = 39.5;
    mercatorEnd.longitude = -89.5;
    mercatorRoute.points = {mercatorStart, mercatorEnd};
    Terrain3D::ElevationRaster mercatorRaster;
    check(provider.decodeTile(pngBytes, {1, 0, 0}, &mercatorRaster, &error),
          "Web Mercator tile decodes for projection test");
    Terrain3D::TerrainMesh mercatorMesh;
    check(Terrain3D::TerrainMeshBuilder::buildInRouteFrame(
              mercatorRaster, mercatorRoute, 1.0, 128, &mercatorMesh, &error),
          "Web Mercator terrain mesh converts into route ENU");
    const double northMercator = std::asinh(std::tan(
        qDegreesToRadians(mercatorRaster.northLatitude)));
    const double southMercator = std::asinh(std::tan(
        qDegreesToRadians(mercatorRaster.southLatitude)));
    // buildInRouteFrame samples row 128 of a 256-pixel tile. Raster
    // coordinates span the first and last pixel centres, so use 128/255
    // rather than an assumed exact half-way point between tile boundaries.
    const double middleRowFraction = 128.0 / 255.0;
    const double middleMercator = northMercator +
        middleRowFraction * (southMercator - northMercator);
    const double middleLatitude = qRadiansToDegrees(std::atan(std::sinh(middleMercator)));
    const double expectedMiddleNorth = 6371008.8 *
        qDegreesToRadians(middleLatitude - mercatorRoute.points.constFirst().latitude);
    check(qAbs(mercatorMesh.vertices.at(4).y() - expectedMiddleNorth) < 0.5,
          "Web Mercator rows are inverse-projected rather than linearly spaced in latitude");

    QVector<Terrain3D::TerrainTileData> incompleteMosaicTiles = mosaicTiles;
    incompleteMosaicTiles.removeLast();
    Terrain3D::ElevationRaster rejectedMosaic;
    check(!Terrain3D::ElevationMosaicBuilder::build(
              incompleteMosaicTiles, &rejectedMosaic, &error),
          "mosaic builder rejects incomplete tile rectangles");


    Terrain3D::TerrainCameraSettings cameraSettings;
    cameraSettings.lookAheadMeters = 30.0;
    cameraSettings.followDistanceMeters = 18.0;
    GpxRoute cameraRoute = roadRoute;
    cameraRoute.points[0].hasGrade = true;
    cameraRoute.points[0].gradePercent = 12.0;
    cameraRoute.points[1].hasGrade = true;
    cameraRoute.points[1].gradePercent = 12.0;
    Terrain3D::TerrainCameraPose cameraPose;
    check(Terrain3D::TerrainCameraController::poseForRoute(
              cameraRoute, 50000.0, cameraSettings, &cameraPose, &error),
          "route-following camera pose is generated");
    check(cameraPose.valid && qAbs(cameraPose.routeDistanceMeters - 50000.0) < 0.01,
          "camera pose retains current route progress");
    check(cameraPose.pitchDegrees > 42.0,
          "steep climb increases camera pitch");
    check(cameraPose.position.z() > cameraPose.target.z(),
          "camera is elevated above the look-ahead target");
    Terrain3D::TerrainCameraSettings reverseCameraSettings = cameraSettings;
    reverseCameraSettings.reverseDirection = true;
    Terrain3D::TerrainCameraPose reverseCameraPose;
    check(Terrain3D::TerrainCameraController::poseForRoute(
              cameraRoute, 50000.0, reverseCameraSettings,
              &reverseCameraPose, &error),
          "reverse route camera pose is generated");
    double headingDifference = qAbs(reverseCameraPose.yawDegrees - cameraPose.yawDegrees);
    while (headingDifference >= 360.0) headingDifference -= 360.0;
    check(qAbs(headingDifference - 180.0) < 1.0 &&
          qAbs(reverseCameraPose.gradePercent + cameraPose.gradePercent) < 0.001,
          "reverse camera faces opposite direction and reverses gradient");

    Terrain3D::TerrainCameraController cameraController;
    Terrain3D::TerrainCameraPose smoothedCameraPose;
    check(cameraController.updateForRoute(cameraRoute, 0.0, 0.0,
              cameraSettings, &smoothedCameraPose, &error),
          "camera controller initializes its pose");
    const QVector3D initialCameraPosition = smoothedCameraPose.position;
    check(cameraController.updateForRoute(cameraRoute, 50000.0, 0.05,
              cameraSettings, &smoothedCameraPose, &error),
          "camera controller updates with time smoothing");
    check((smoothedCameraPose.position - initialCameraPosition).length() > 0.0F &&
          (smoothedCameraPose.position - cameraPose.position).length() > 0.0F,
          "camera transitions smoothly rather than jumping to the target pose");
    cameraController.reset();
    check(!cameraController.updateForRoute(cameraRoute, 50000.0, -1.0,
              cameraSettings, &smoothedCameraPose, &error),
          "camera controller rejects invalid frame delta");


    Terrain3D::SoftwareRenderOptions perspectiveOptions;
    perspectiveOptions.usePerspectiveCamera = true;
    perspectiveOptions.cameraPosition = QVector3D(15.0F, -25.0F, 20.0F);
    perspectiveOptions.cameraTarget = QVector3D(15.0F, 15.0F, 0.0F);
    perspectiveOptions.cameraUp = QVector3D(0.0F, 0.0F, 1.0F);
    const QImage perspectiveFrame = Terrain3D::SoftwareTerrainRenderer::render(
        combinedScene, QSize(160, 120), perspectiveOptions);
    check(!perspectiveFrame.isNull(),
          "CPU renderer supports an explicit perspective route camera");

    Terrain3D::TerrainMesh nearPlaneFixture;
    nearPlaneFixture.vertices = {
        QVector3D(-1.0F, 0.05F, 0.0F), // behind the 0.1 m near plane
        QVector3D(-1.0F, 2.0F, -1.0F),
        QVector3D(1.0F, 2.0F, -1.0F)
    };
    nearPlaneFixture.indices = {0, 1, 2};
    nearPlaneFixture.triangleMaterials = {
        static_cast<quint8>(Terrain3D::MeshMaterial::Terrain)};
    nearPlaneFixture.minimum = QVector3D(-1.0F, 0.05F, -1.0F);
    nearPlaneFixture.maximum = QVector3D(1.0F, 2.0F, 0.0F);
    Terrain3D::SoftwareRenderOptions nearPlaneOptions;
    nearPlaneOptions.usePerspectiveCamera = true;
    nearPlaneOptions.cameraPosition = QVector3D(0.0F, 0.0F, 0.0F);
    nearPlaneOptions.cameraTarget = QVector3D(0.0F, 1.0F, 0.0F);
    nearPlaneOptions.cameraUp = QVector3D(0.0F, 0.0F, 1.0F);
    const QImage clippedNearPlaneFrame = Terrain3D::SoftwareTerrainRenderer::render(
        nearPlaneFixture, QSize(160, 120), nearPlaneOptions);
    int clippedTrianglePixels = 0;
    if (!clippedNearPlaneFrame.isNull()) {
        for (int y = 0; y < clippedNearPlaneFrame.height(); ++y)
            for (int x = 0; x < clippedNearPlaneFrame.width(); ++x)
                if (clippedNearPlaneFrame.pixelColor(x, y) != nearPlaneOptions.background)
                    ++clippedTrianglePixels;
    }
    check(clippedTrianglePixels > 100,
          "perspective renderer clips a triangle crossing the near plane instead of dropping the whole polygon");


    roadTerrain.pixelSpacingMeters = 111000.0;
    Terrain3D::TerrainMesh routeLocalTerrain;
    check(Terrain3D::TerrainMeshBuilder::buildInRouteFrame(
              roadTerrain, roadRoute, 1.0, 1, &routeLocalTerrain, &error),
          "terrain mesh transforms into the same route-local ENU frame as road geometry");
    check(routeLocalTerrain.isValid() &&
          routeLocalTerrain.minimum.x() < 0.0F &&
          routeLocalTerrain.maximum.x() > 0.0F &&
          routeLocalTerrain.minimum.y() < 0.0F &&
          routeLocalTerrain.maximum.y() > 0.0F,
          "route-local terrain bounds straddle the route origin");


    const QString cacheRoot = temporaryDirectory.filePath(QStringLiteral("asset-cache"));
    Terrain3D::TerrainAssetCache assetCache(cacheRoot);
    check(assetCache.open(&error), "SQLite terrain asset cache opens");
    const QByteArray cachedBytes("content-addressed terrain source fixture");
    Terrain3D::TerrainAssetMetadata cacheMetadata;
    cacheMetadata.providerId = QStringLiteral("fixture-provider");
    cacheMetadata.datasetId = QStringLiteral("fixture-dataset");
    cacheMetadata.licenceUrl = QStringLiteral("https://example.invalid/licence");
    cacheMetadata.attribution = QStringLiteral("Fixture attribution");
    QString cachedHash;
    QString cachedRelativePath;
    check(assetCache.storeAsset(cachedBytes, cacheMetadata,
              &cachedHash, &cachedRelativePath, &error),
          "asset cache stores source bytes atomically");
    QString duplicateHash;
    QString duplicatePath;
    check(assetCache.storeAsset(cachedBytes, cacheMetadata,
              &duplicateHash, &duplicatePath, &error) &&
          duplicateHash == cachedHash && duplicatePath == cachedRelativePath,
          "asset cache deduplicates identical content");
    check(assetCache.addRouteReference(101, cachedHash, &error) &&
          assetCache.addRouteReference(202, cachedHash, &error),
          "asset cache tracks shared route references");
    QByteArray cachedReadback;
    check(assetCache.readAsset(cachedHash, &cachedReadback, &error) &&
          cachedReadback == cachedBytes,
          "asset cache verifies checksum when reading");
    check(assetCache.storageUsageBytes(&error) == cachedBytes.size(),
          "asset cache accounts for physical content only once");

    QList<qint64> invalidatedRoutes;
    check(assetCache.evictToLimit(0, {101}, &invalidatedRoutes, &error) &&
          assetCache.assetExists(cachedHash) && invalidatedRoutes.isEmpty(),
          "cache eviction protects assets referenced by protected routes");
    check(assetCache.evictToLimit(0, {}, &invalidatedRoutes, &error) &&
          !assetCache.assetExists(cachedHash) &&
          assetCache.storageUsageBytes(&error) == 0,
          "cache eviction removes an unprotected shared asset to meet limit");
    check(invalidatedRoutes.contains(101) && invalidatedRoutes.contains(202),
          "cache eviction reports every route invalidated by shared asset removal");

    const QByteArray cleanupBytes("route-exclusive cache cleanup fixture");
    QString cleanupHash, cleanupPath;
    check(assetCache.storeAsset(cleanupBytes, cacheMetadata,
              &cleanupHash, &cleanupPath, &error) &&
          assetCache.addRouteReference(303, cleanupHash, &error) &&
          assetCache.addRouteReference(404, cleanupHash, &error),
          "route cleanup fixture is shared by two routes");
    check(assetCache.removeRouteReferencesAndPrune(303, &error) &&
          assetCache.assetExists(cleanupHash),
          "route cleanup preserves an asset still referenced by another route");
    check(assetCache.removeRouteReferencesAndPrune(404, &error) &&
          !assetCache.assetExists(cleanupHash),
          "route cleanup deletes a cache asset after its final reference is removed");
    assetCache.close();


    Terrain3D::TerrainTileDownloadManager downloadManager;
    downloadManager.setMaximumConcurrentDownloads(99);
    check(downloadManager.maximumConcurrentDownloads() == 8,
          "tile downloader clamps concurrent requests to a safe maximum");
    Terrain3D::TerrainTileDownload invalidDownload;
    invalidDownload.taskId = QStringLiteral("invalid");
    check(!downloadManager.enqueue(invalidDownload, &error),
          "tile downloader rejects tasks without a provider");
    invalidDownload.provider = std::make_shared<Terrain3D::TerrariumProvider>();
    invalidDownload.tileKey = {-1, 0, 0};
    invalidDownload.destinationPath = temporaryDirectory.filePath(QStringLiteral("invalid.png"));
    check(!downloadManager.enqueue(invalidDownload, &error),
          "tile downloader rejects invalid provider tile URLs");
    downloadManager.pause();
    check(downloadManager.isPaused(), "tile downloader pauses queue dispatch");
    downloadManager.resume();
    check(!downloadManager.isPaused(), "tile downloader resumes queue dispatch");
    downloadManager.cancelAll();


    Terrain3D::TerrainRouteBuildOptions routeBuildOptions;
    routeBuildOptions.terrainSampleStride = 32;
    routeBuildOptions.road = roadOptions;
    Terrain3D::TerrainRouteBuildResult routeBuildResult;
    const bool routeSceneBuilt = Terrain3D::TerrainRouteProcessor::build(
        roadRoute, mosaicTiles, routeBuildOptions, &routeBuildResult, &error);
    if (!routeSceneBuilt)
        qCritical().noquote() << "Terrain route processor fixture failed:" << error;
    check(routeSceneBuilt,
          "local route processor builds terrain, road and combined scene from tiles");
    check(routeBuildResult.elevationMosaic.isValid() &&
          routeBuildResult.terrainMesh.isValid() &&
          routeBuildResult.roadGeometry.isValid() &&
          routeBuildResult.sceneMesh.isValid(),
          "route processor returns validated local scene assets");
    check(routeBuildResult.gpxDemMismatchCount == 1,
          "route processor preserves GPX/DEM mismatch diagnostics");


    const QString queuePath = temporaryDirectory.filePath(QStringLiteral("queue/terrain-queue.json"));
    Terrain3D::TerrainPreparationQueue preparationQueue(queuePath);
    check(preparationQueue.load(&error), "persistent preparation queue initializes");
    check(preparationQueue.enqueue(1001, &error) &&
          preparationQueue.enqueue(1002, &error),
          "preparation queue accepts routes in FIFO order");
    check(!preparationQueue.enqueue(1001, &error),
          "preparation queue rejects duplicate route IDs");
    check(preparationQueue.setPaused(true, &error) &&
          preparationQueue.acquireNext(&error) == 0,
          "paused preparation queue does not dispatch work");
    check(preparationQueue.setPaused(false, &error) &&
          preparationQueue.acquireNext(&error) == 1001,
          "preparation queue dispatches the first imported route");
    check(preparationQueue.acquireNext(&error) == 1001,
          "preparation queue retains one active route at a time");

    Terrain3D::TerrainPreparationQueue restoredQueue(queuePath);
    check(restoredQueue.load(&error) && restoredQueue.activeRouteId() == 1001 &&
          restoredQueue.pendingRouteIds() == QVector<qint64>{1002},
          "preparation queue restores active route and FIFO backlog after restart");
    check(restoredQueue.complete(1001, &error) &&
          restoredQueue.acquireNext(&error) == 1002,
          "preparation queue advances only after active route completes");
    check(restoredQueue.cancel(1002, &error) &&
          restoredQueue.activeRouteId() == 0 &&
          restoredQueue.pendingCount() == 0,
          "preparation queue cancels active route cleanly");
    check(restoredQueue.enqueue(1003, &error) &&
          restoredQueue.enqueue(1004, &error) &&
          restoredQueue.cancel(1003, &error) &&
          restoredQueue.pendingRouteIds() == QVector<qint64>{1004},
          "preparation queue removes a pending route without reordering others");
    check(restoredQueue.cancelAll(&error) &&
          restoredQueue.pendingCount() == 0,
          "preparation queue supports transactional cancel-all");


    GpxRoute turnRoute;
    turnRoute.distanceMeters = 200.0;
    RoutePoint turnStart;
    turnStart.latitude = 0.0;
    turnStart.longitude = 0.0;
    turnStart.distanceMeters = 0.0;
    turnStart.trackSegment = 0;
    RoutePoint turnCorner;
    turnCorner.latitude = 0.0;
    turnCorner.longitude = 0.001;
    turnCorner.distanceMeters = 100.0;
    turnCorner.trackSegment = 0;
    RoutePoint turnEnd;
    turnEnd.latitude = 0.001;
    turnEnd.longitude = 0.001;
    turnEnd.distanceMeters = 200.0;
    turnEnd.trackSegment = 0;
    turnRoute.points = {turnStart, turnCorner, turnEnd};
    Terrain3D::TerrainCameraPose turnPose;
    check(Terrain3D::TerrainCameraController::poseForRoute(
              turnRoute, 100.0, cameraSettings, &turnPose, &error),
          "camera pose handles a route with a sharp turn");
    check(turnPose.turnAngleDegrees > 45.0 &&
          turnPose.position.z() > cameraSettings.baseHeightMeters,
          "sharp turns trigger additional camera height and distance");


    const QByteArray osmJson = R"json({
      "elements": [
        {"type":"node","id":1,"lat":50.0,"lon":14.0},
        {"type":"node","id":2,"lat":50.0,"lon":14.001},
        {"type":"node","id":3,"lat":50.001,"lon":14.001},
        {"type":"node","id":4,"lat":50.001,"lon":14.0},
        {"type":"node","id":5,"lat":50.002,"lon":14.0},
        {"type":"node","id":6,"lat":50.002,"lon":14.001},
        {"type":"node","id":7,"lat":50.003,"lon":14.001},
        {"type":"node","id":8,"lat":50.003,"lon":14.0},
        {"type":"node","id":9,"lat":50.004,"lon":14.0,
         "tags":{"historic":"castle"}},
        {"type":"way","id":100,"nodes":[1,2,3,4,1],
         "tags":{"building":"yes","height":"12.5"}},
        {"type":"way","id":101,"nodes":[5,6,7,8,5],
         "tags":{"natural":"water"}},
        {"type":"way","id":102,"nodes":[1,2,3,4,1],
         "tags":{"landuse":"forest"}},
        {"type":"way","id":103,"nodes":[1,2],
         "tags":{"highway":"cycleway","surface":"asphalt","bridge":"yes"}},
        {"type":"way","id":104,"nodes":[1,2],
         "tags":{"waterway":"stream"}},
        {"type":"relation","id":200,"members":[],"tags":{"type":"multipolygon"}}
      ]
    })json";
    Terrain3D::OsmFeatureSet osmFeatures;
    check(Terrain3D::OsmFeatureParser::parse(osmJson, &osmFeatures, &error),
          "OSM parser accepts valid Overpass JSON");
    check(osmFeatures.isValid() && osmFeatures.ignoredRelations == 1,
          "OSM parser records successful parse and ignored relation count");
    auto findOsmFeature = [&osmFeatures](Terrain3D::OsmFeatureType type, qint64 id)
        -> const Terrain3D::OsmFeature * {
        for (const Terrain3D::OsmFeature &feature : osmFeatures.features)
            if (feature.type == type && feature.osmId == id) return &feature;
        return nullptr;
    };
    const Terrain3D::OsmFeature *buildingFeature =
        findOsmFeature(Terrain3D::OsmFeatureType::Building, 100);
    check(buildingFeature && qAbs(buildingFeature->heightMeters - 12.5) < 0.001 &&
          !buildingFeature->estimatedHeight,
          "OSM building parser preserves explicit height");
    check(findOsmFeature(Terrain3D::OsmFeatureType::Water, 101) != nullptr &&
          findOsmFeature(Terrain3D::OsmFeatureType::Vegetation, 102) != nullptr &&
          findOsmFeature(Terrain3D::OsmFeatureType::Landmark, 9) != nullptr &&
          findOsmFeature(Terrain3D::OsmFeatureType::Water, 104) != nullptr,
          "OSM parser classifies water, vegetation and landmark features");
    const Terrain3D::OsmFeature *roadMetadata =
        findOsmFeature(Terrain3D::OsmFeatureType::RoadMetadata, 103);
    check(roadMetadata && roadMetadata->tags.value(QStringLiteral("surface")) ==
              QStringLiteral("asphalt") &&
          findOsmFeature(Terrain3D::OsmFeatureType::BridgeOrTunnel, 103) != nullptr,
          "OSM parser preserves road surface and bridge metadata");

    Terrain3D::GeographicBounds ordinaryOsmBounds;
    ordinaryOsmBounds.westLongitude = 13.9;
    ordinaryOsmBounds.eastLongitude = 14.1;
    ordinaryOsmBounds.southLatitude = 49.9;
    ordinaryOsmBounds.northLatitude = 50.1;
    check(Terrain3D::OsmFeatureParser::queriesForBounds(ordinaryOsmBounds).size() == 1,
          "OSM query planner emits one request for ordinary bounds");
    Terrain3D::GeographicBounds wrappedOsmBounds = ordinaryOsmBounds;
    wrappedOsmBounds.westLongitude = 179.0;
    wrappedOsmBounds.eastLongitude = -179.0;
    check(Terrain3D::OsmFeatureParser::queriesForBounds(wrappedOsmBounds).size() == 4,
          "OSM query planner splits antimeridian bounds into bounded query cells");
    Terrain3D::GeographicBounds wideOsmBounds;
    wideOsmBounds.westLongitude = 0.0;
    wideOsmBounds.eastLongitude = 2.0;
    wideOsmBounds.southLatitude = 0.0;
    wideOsmBounds.northLatitude = 2.0;
    const QStringList wideOsmQueries =
        Terrain3D::OsmFeatureParser::queriesForBounds(wideOsmBounds);
    check(wideOsmQueries.size() == 16 && wideOsmQueries.size() <= 64 &&
          wideOsmQueries.constFirst().contains(QStringLiteral("out body")),
          "OSM query planner partitions large route bounds into bounded Overpass cells");
    Terrain3D::OsmFeatureSet emptyOsmFeatures;
    check(Terrain3D::OsmFeatureParser::parse(QByteArray("{\"elements\":[]}"),
              &emptyOsmFeatures, &error) && emptyOsmFeatures.isValid() &&
          emptyOsmFeatures.features.isEmpty(),
          "OSM parser accepts a valid empty feature response");

#ifdef KINETIQO_TERRAIN_TESTING
    TestOverpassHttpServer overpassServer;
    overpassServer.responseBody = QByteArray(
        "{\"elements\":[{\"type\":\"node\",\"id\":9001,\"lat\":50.0,\"lon\":14.0,"
        "\"tags\":{\"historic\":\"castle\"}}]}");
    check(overpassServer.start(), "local Overpass HTTP server starts");
    Terrain3D::OsmFeatureDownloader osmDownloader;
    QEventLoop osmLoop;
    QTimer osmTimeout;
    osmTimeout.setSingleShot(true);
    QByteArray downloadedOsmJson;
    QString osmDownloadError;
    bool osmDownloadCompleted = false;
    QObject::connect(&osmDownloader, &Terrain3D::OsmFeatureDownloader::completed,
                     &osmLoop, [&](const QByteArray &json) {
        downloadedOsmJson = json;
        osmDownloadCompleted = true;
        osmLoop.quit();
    });
    QObject::connect(&osmDownloader, &Terrain3D::OsmFeatureDownloader::failed,
                     &osmLoop, [&](const QString &reason) {
        osmDownloadError = reason;
        osmLoop.quit();
    });
    QObject::connect(&osmTimeout, &QTimer::timeout, &osmLoop, &QEventLoop::quit);
    osmTimeout.start(30000);
    osmDownloader.start({QStringLiteral("[out:json];out body;")},
                        {overpassServer.url()});
    osmLoop.exec();
    osmTimeout.stop();
    check(osmDownloadCompleted && osmDownloadError.isEmpty() &&
          overpassServer.postRequests == 1 &&
          overpassServer.receivedBody.startsWith("data="),
          "OSM downloader submits a bounded Overpass POST and receives JSON");
    Terrain3D::OsmFeatureSet downloadedFeatures;
    check(Terrain3D::OsmFeatureParser::parse(downloadedOsmJson,
              &downloadedFeatures, &error) &&
          downloadedFeatures.features.size() == 1 &&
          downloadedFeatures.features.constFirst().type ==
              Terrain3D::OsmFeatureType::Landmark,
          "OSM downloader merges valid Overpass response elements for the feature parser");
#endif


    Terrain3D::OsmFeatureSet sceneryFeatures;
    sceneryFeatures.parsedSuccessfully = true;
    Terrain3D::OsmFeature buildingScenery;
    buildingScenery.osmId = 7001;
    buildingScenery.type = Terrain3D::OsmFeatureType::Building;
    buildingScenery.closed = true;
    buildingScenery.heightMeters = 12.5;
    buildingScenery.points = {{49.986, 14.006}, {49.986, 14.008},
                              {49.988, 14.008}, {49.988, 14.006}};
    sceneryFeatures.features.append(buildingScenery);
    Terrain3D::OsmFeature waterScenery;
    waterScenery.osmId = 7002;
    waterScenery.type = Terrain3D::OsmFeatureType::Water;
    waterScenery.closed = true;
    waterScenery.points = {{49.992, 14.006}, {49.992, 14.008},
                           {49.994, 14.008}, {49.994, 14.006}};
    sceneryFeatures.features.append(waterScenery);
    Terrain3D::OsmFeature vegetationScenery;
    vegetationScenery.osmId = 7003;
    vegetationScenery.type = Terrain3D::OsmFeatureType::Vegetation;
    vegetationScenery.closed = true;
    vegetationScenery.points = {{49.986, 14.012}, {49.986, 14.014},
                                {49.988, 14.014}, {49.988, 14.012}};
    sceneryFeatures.features.append(vegetationScenery);
    Terrain3D::OsmFeature landmarkScenery;
    landmarkScenery.osmId = 7004;
    landmarkScenery.type = Terrain3D::OsmFeatureType::Landmark;
    landmarkScenery.points = {{49.990, 14.013}};
    sceneryFeatures.features.append(landmarkScenery);
    Terrain3D::OsmFeature bridgeScenery;
    bridgeScenery.osmId = 7005;
    bridgeScenery.type = Terrain3D::OsmFeatureType::BridgeOrTunnel;
    bridgeScenery.points = {{49.990, 14.006}, {49.990, 14.014}};
    bridgeScenery.tags.insert(QStringLiteral("bridge"), QStringLiteral("yes"));
    sceneryFeatures.features.append(bridgeScenery);

    Terrain3D::TerrainMesh osmSceneryMesh;
    Terrain3D::OsmSceneBuildDiagnostics osmSceneDiagnostics;
    check(Terrain3D::OsmSceneBuilder::build(
              sceneryFeatures, completeCopernicusRaster, copernicusRoute,
              &osmSceneryMesh, &osmSceneDiagnostics, &error) &&
          osmSceneryMesh.isValid() &&
          osmSceneDiagnostics.buildings == 1 &&
          osmSceneDiagnostics.waterFeatures == 1 &&
          osmSceneDiagnostics.vegetationAreas == 1 &&
          osmSceneDiagnostics.landmarks == 1 &&
          osmSceneDiagnostics.bridges == 1,
          "OSM scenery builder creates DEM-draped buildings, water, vegetation, landmarks and bridges");
    QSet<quint8> osmMaterials;
    for (quint8 material : osmSceneryMesh.triangleMaterials)
        osmMaterials.insert(material);
    QByteArray serializedOsmMesh;
    Terrain3D::TerrainMesh restoredOsmMesh;
    check(Terrain3D::TerrainMeshSerializer::serialize(
              osmSceneryMesh, &serializedOsmMesh, &error) &&
          Terrain3D::TerrainMeshSerializer::deserialize(
              serializedOsmMesh, &restoredOsmMesh, &error) &&
          restoredOsmMesh.triangleMaterials == osmSceneryMesh.triangleMaterials,
          "terrain mesh format v2 round-trips the extended OSM material palette");
    auto hasAnyBuildingMat = [](const QSet<quint8> &mats) {
        return mats.contains(static_cast<quint8>(Terrain3D::MeshMaterial::Building)) ||
               mats.contains(static_cast<quint8>(Terrain3D::MeshMaterial::BuildingCream)) ||
               mats.contains(static_cast<quint8>(Terrain3D::MeshMaterial::BuildingPeach)) ||
               mats.contains(static_cast<quint8>(Terrain3D::MeshMaterial::BuildingSage)) ||
               mats.contains(static_cast<quint8>(Terrain3D::MeshMaterial::BuildingOchre));
    };
    auto hasAnyRoofMat = [](const QSet<quint8> &mats) {
        return mats.contains(static_cast<quint8>(Terrain3D::MeshMaterial::BuildingRoof)) ||
               mats.contains(static_cast<quint8>(Terrain3D::MeshMaterial::BuildingRoofSlate));
    };
    check(hasAnyBuildingMat(osmMaterials) &&
          osmMaterials.contains(static_cast<quint8>(Terrain3D::MeshMaterial::Water)) &&
          osmMaterials.contains(static_cast<quint8>(Terrain3D::MeshMaterial::Vegetation)) &&
          osmMaterials.contains(static_cast<quint8>(Terrain3D::MeshMaterial::Landmark)) &&
          osmMaterials.contains(static_cast<quint8>(Terrain3D::MeshMaterial::Road)),
          "OSM scenery retains distinct renderer materials");
    Terrain3D::TerrainMesh completeOsmScene;
    check(Terrain3D::TerrainSceneBuilder::append(
              copernicusBuildResult.sceneMesh, osmSceneryMesh,
              &completeOsmScene, &error) &&
          completeOsmScene.isValid() &&
          completeOsmScene.vertices.size() >
              copernicusBuildResult.sceneMesh.vertices.size(),
          "OSM scenery overlays are appended to the terrain and GPX road scene");

    Terrain3D::ElevationRaster pixelAreaOsmRaster;
    pixelAreaOsmRaster.width = 4;
    pixelAreaOsmRaster.height = 4;
    pixelAreaOsmRaster.projection = Terrain3D::ElevationRasterProjection::Geographic;
    pixelAreaOsmRaster.westLongitude = 0.0;
    pixelAreaOsmRaster.eastLongitude = 4.0;
    pixelAreaOsmRaster.northLatitude = 4.0;
    pixelAreaOsmRaster.southLatitude = 0.0;
    pixelAreaOsmRaster.boundsDescribePixelArea = true;
    pixelAreaOsmRaster.elevationsMeters.resize(16);
    pixelAreaOsmRaster.validSamples.fill(1, 16);
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < 4; ++col)
            pixelAreaOsmRaster.elevationsMeters[row * 4 + col] = static_cast<float>(col * 100.0);
    GpxRoute pixelAreaOsmRoute;
    pixelAreaOsmRoute.distanceMeters = 1000.0;
    RoutePoint paStart; paStart.latitude = 2.0; paStart.longitude = 0.5; paStart.distanceMeters = 0.0;
    RoutePoint paEnd; paEnd.latitude = 2.0; paEnd.longitude = 1.5; paEnd.distanceMeters = 1000.0;
    pixelAreaOsmRoute.points = {paStart, paEnd};
    Terrain3D::OsmFeatureSet pixelAreaOsmFeatures;
    pixelAreaOsmFeatures.parsedSuccessfully = true;
    Terrain3D::OsmFeature paLandmark;
    paLandmark.osmId = 9901;
    paLandmark.type = Terrain3D::OsmFeatureType::Landmark;
    paLandmark.points = {{2.0, 1.5}}; // centre of column 1 -> exact sample 100 m
    pixelAreaOsmFeatures.features.append(paLandmark);
    Terrain3D::TerrainMesh pixelAreaOsmMesh;
    check(Terrain3D::OsmSceneBuilder::build(
              pixelAreaOsmFeatures, pixelAreaOsmRaster, pixelAreaOsmRoute,
              &pixelAreaOsmMesh, nullptr, &error) &&
          !pixelAreaOsmMesh.vertices.isEmpty() &&
          qAbs(pixelAreaOsmMesh.minimum.z() - 96.0F) < 0.01F &&
          qAbs(pixelAreaOsmMesh.maximum.z() - 115.5F) < 0.01F,
          "OSM scenery drapes PixelIsArea rasters using sample-centre offsets");

    QByteArray serializedMesh;
    check(Terrain3D::TerrainMeshSerializer::serialize(mesh, &serializedMesh, &error),
          "terrain scene mesh serializes");
    Terrain3D::TerrainMesh restoredMesh;
    check(Terrain3D::TerrainMeshSerializer::deserialize(
              serializedMesh, &restoredMesh, &error),
          "terrain scene mesh deserializes");
    check(restoredMesh.vertices == mesh.vertices &&
          restoredMesh.indices == mesh.indices &&
          restoredMesh.triangleMaterials == mesh.triangleMaterials,
          "terrain mesh serialization round-trips geometry and materials");
    QByteArray corruptedMesh = serializedMesh;
    corruptedMesh[0] = static_cast<char>(corruptedMesh.at(0) ^ 0x7f);
    check(!Terrain3D::TerrainMeshSerializer::deserialize(
              corruptedMesh, &restoredMesh, &error),
          "terrain mesh deserializer rejects corrupted magic");
    check(!Terrain3D::TerrainMeshSerializer::deserialize(
              serializedMesh.left(20), &restoredMesh, &error),
          "terrain mesh deserializer rejects truncated files");


    QByteArray serializedScene;
    check(Terrain3D::TerrainMeshSerializer::serialize(
              combinedScene, &serializedScene, &error),
          "combined terrain scene serializes to a bounded binary asset");
    Terrain3D::TerrainMesh restoredScene;
    check(Terrain3D::TerrainMeshSerializer::deserialize(
              serializedScene, &restoredScene, &error),
          "serialized terrain scene deserializes");
    check(restoredScene.vertices == combinedScene.vertices &&
          restoredScene.indices == combinedScene.indices &&
          restoredScene.triangleMaterials == combinedScene.triangleMaterials,
          "terrain scene round-trip preserves vertices indices and materials");
    QByteArray corruptScene = serializedScene;
    corruptScene[0] = static_cast<char>(corruptScene.at(0) ^ 0x7f);
    check(!Terrain3D::TerrainMeshSerializer::deserialize(
              corruptScene, &restoredScene, &error),
          "terrain scene serializer rejects corrupted magic header");
    check(!Terrain3D::TerrainMeshSerializer::deserialize(
              serializedScene.left(serializedScene.size() - 1),
              &restoredScene, &error),
          "terrain scene serializer rejects truncated payload");


    manifest.state = Terrain3D::PreparationState::GeometryReady;
    const QByteArray geometryManifest = QJsonDocument(manifest.toJson()).toJson();
    Terrain3D::TerrainPreparationManifest parsedGeometryManifest;
    check(Terrain3D::TerrainPreparationManifest::fromJson(
              QJsonDocument::fromJson(geometryManifest).object(),
              &parsedGeometryManifest, &error) &&
          parsedGeometryManifest.state == Terrain3D::PreparationState::GeometryReady,
          "manifest distinguishes terrain geometry completion from full 3D readiness");


    cameraSettings.reverseDirection = true;
    Terrain3D::TerrainCameraPose reversePose;
    check(Terrain3D::TerrainCameraController::poseForRoute(
              cameraRoute, 50000.0, cameraSettings, &reversePose, &error),
          "route-following camera supports reverse route direction");
    check(reversePose.turnAngleDegrees < 5.0,
          "reverse camera heading does not mistake a straight route for a sharp turn");
    check(reversePose.pitchDegrees < cameraPose.pitchDegrees,
          "reverse camera inverts climb/descent pitch response");
    cameraSettings.reverseDirection = false;

    // Phase 4 steps 1-4: source height-grid metadata, versioned serialization,
    // and seam-safe terrain-only LOD generation keeping overlays intact.
    Terrain3D::ElevationRaster lodRaster;
    lodRaster.width = 17;
    lodRaster.height = 9;
    lodRaster.pixelSpacingMeters = 100.0;
    lodRaster.pixelSpacingXmeters = 100.0;
    lodRaster.pixelSpacingYmeters = 100.0;
    lodRaster.elevationsMeters.resize(lodRaster.width * lodRaster.height);
    lodRaster.validSamples.fill(1, lodRaster.width * lodRaster.height);
    for (int y = 0; y < lodRaster.height; ++y) {
        for (int x = 0; x < lodRaster.width; ++x) {
            lodRaster.elevationsMeters[y * lodRaster.width + x] =
                static_cast<float>(10.0 * x + 5.0 * y + (x % 3) * 2.0);
        }
    }
    Terrain3D::TerrainMesh lodSourceMesh;
    check(Terrain3D::TerrainMeshBuilder::build(lodRaster, 1.0, 1, &lodSourceMesh, &error) &&
          lodSourceMesh.sourceGrid.isValid() &&
          lodSourceMesh.sourceGrid.width == 17 &&
          lodSourceMesh.sourceGrid.height == 9 &&
          lodSourceMesh.sourceGrid.sampleColumns.size() == 17 &&
          lodSourceMesh.sourceGrid.sampleRows.size() == 9 &&
          lodSourceMesh.sourceGrid.gridPositions.size() == 17 * 9,
          "terrain mesh builder retains source height-grid topology metadata");

    QByteArray v3MeshBytes;
    Terrain3D::TerrainMesh v3MeshRestored;
    check(Terrain3D::TerrainMeshSerializer::serialize(lodSourceMesh, &v3MeshBytes, &error) &&
          Terrain3D::TerrainMeshSerializer::deserialize(v3MeshBytes, &v3MeshRestored, &error) &&
          v3MeshRestored.sourceGrid.isValid() &&
          v3MeshRestored.sourceGrid.width == lodSourceMesh.sourceGrid.width &&
          v3MeshRestored.sourceGrid.height == lodSourceMesh.sourceGrid.height &&
          v3MeshRestored.sourceGrid.sampleColumns == lodSourceMesh.sourceGrid.sampleColumns &&
          v3MeshRestored.sourceGrid.sampleRows == lodSourceMesh.sourceGrid.sampleRows &&
          v3MeshRestored.sourceGrid.validMask == lodSourceMesh.sourceGrid.validMask &&
          v3MeshRestored.sourceGrid.gridPositions == lodSourceMesh.sourceGrid.gridPositions,
          "terrain mesh serializer v3 round-trips source height-grid metadata");

    check(!Terrain3D::TerrainMeshSerializer::deserialize(
              v3MeshBytes.left(v3MeshBytes.size() - 4), &v3MeshRestored, &error),
          "terrain mesh serializer v3 rejects truncated source-grid payload");

    // Append a Road overlay triangle inside the eastern chunk and verify LOD
    // never decimates or drops non-terrain geometry.
    const quint32 roadBase = static_cast<quint32>(lodSourceMesh.vertices.size());
    lodSourceMesh.vertices << QVector3D(1000.0F, 200.0F, 120.0F)
                           << QVector3D(1050.0F, 200.0F, 120.0F)
                           << QVector3D(1025.0F, 240.0F, 122.0F);
    lodSourceMesh.indices << roadBase << roadBase + 1 << roadBase + 2;
    lodSourceMesh.triangleMaterials.append(static_cast<quint8>(Terrain3D::MeshMaterial::Road));
    lodSourceMesh.maximum.setZ(qMax(lodSourceMesh.maximum.z(), 122.0F));

    QVector<Terrain3D::TerrainMeshChunk> lodChunks;
    check(Terrain3D::TerrainMeshChunker::build(lodSourceMesh, 800.0, &lodChunks, &error) &&
          lodChunks.size() >= 2,
          "chunker partitions grid-annotated terrain into multiple chunks");
    const Terrain3D::TerrainMeshChunk *westChunk = nullptr;
    const Terrain3D::TerrainMeshChunk *eastChunk = nullptr;
    for (const Terrain3D::TerrainMeshChunk &chunk : std::as_const(lodChunks)) {
        if (chunk.column == 0 && chunk.row == 0) westChunk = &chunk;
        if (chunk.column == 1 && chunk.row == 0) eastChunk = &chunk;
    }
    check(westChunk && eastChunk &&
          westChunk->gridMetadata.isValid() && eastChunk->gridMetadata.isValid() &&
          (westChunk->gridMetadata.boundaryFlags & Terrain3D::TerrainChunkGridMetadata::EdgeEast) != 0 &&
          (eastChunk->gridMetadata.boundaryFlags & Terrain3D::TerrainChunkGridMetadata::EdgeWest) != 0,
          "chunker retains sub-grid metadata and shared interior boundary flags");

    QByteArray v2ChunkBytes;
    Terrain3D::TerrainMeshChunk v2ChunkRestored;
    check(Terrain3D::TerrainMeshChunkSerializer::serialize(*eastChunk, &v2ChunkBytes, &error) &&
          Terrain3D::TerrainMeshChunkSerializer::deserialize(v2ChunkBytes, &v2ChunkRestored, &error) &&
          v2ChunkRestored.gridMetadata.isValid() &&
          v2ChunkRestored.gridMetadata.startColumn == eastChunk->gridMetadata.startColumn &&
          v2ChunkRestored.gridMetadata.startRow == eastChunk->gridMetadata.startRow &&
          v2ChunkRestored.gridMetadata.width == eastChunk->gridMetadata.width &&
          v2ChunkRestored.gridMetadata.height == eastChunk->gridMetadata.height &&
          v2ChunkRestored.gridMetadata.boundaryFlags == eastChunk->gridMetadata.boundaryFlags &&
          v2ChunkRestored.gridMetadata.localPositions == eastChunk->gridMetadata.localPositions,
          "chunk serializer v2 round-trips chunk grid metadata and boundary identity");

    Terrain3D::TerrainMesh eastLod0;
    Terrain3D::TerrainMesh eastLod1;
    Terrain3D::TerrainMesh eastLod1Pinned;
    Terrain3D::TerrainLodEdgePinning pinWest;
    pinWest.pinWest = true;
    check(Terrain3D::TerrainMeshChunker::buildTerrainLod(*eastChunk, 0, {}, &eastLod0, &error) &&
          Terrain3D::TerrainMeshChunker::buildTerrainLod(*eastChunk, 1, {}, &eastLod1, &error) &&
          Terrain3D::TerrainMeshChunker::buildTerrainLod(*eastChunk, 1, pinWest, &eastLod1Pinned, &error),
          "terrain-only LOD builder succeeds for LOD 0, LOD 1, and edge-pinned LOD 1");
    auto countMaterial = [](const Terrain3D::TerrainMesh &m, Terrain3D::MeshMaterial mat) {
        int count = 0;
        for (quint8 entry : m.triangleMaterials)
            if (entry == static_cast<quint8>(mat)) ++count;
        return count;
    };
    check(countMaterial(eastLod1, Terrain3D::MeshMaterial::Terrain) <
              countMaterial(eastLod0, Terrain3D::MeshMaterial::Terrain) &&
          countMaterial(eastLod1, Terrain3D::MeshMaterial::Road) == 1 &&
          countMaterial(eastLod1Pinned, Terrain3D::MeshMaterial::Road) == 1,
          "terrain-only LOD reduces terrain triangles while preserving road overlays at full detail");

    // Verify exact shared boundary samples exist on pinned LOD 1 west edge matching LOD 0 east edge.
    Terrain3D::TerrainMesh westLod0;
    check(Terrain3D::TerrainMeshChunker::buildTerrainLod(*westChunk, 0, {}, &westLod0, &error),
          "west chunk LOD 0 builds for seam verification");
    const float seamX = (eastChunk->gridMetadata.localPositions.constFirst() + eastChunk->worldOrigin).x();
    auto collectSeamY = [](const Terrain3D::TerrainMesh &m, const QVector3D &origin, float targetX) {
        QSet<int> ys;
        for (const QVector3D &v : m.vertices) {
            const QVector3D world = v + origin;
            if (qAbs(world.x() - targetX) < 0.01F)
                ys.insert(qRound(world.y() * 100.0F));
        }
        return ys;
    };
    const QSet<int> westSeamYs = collectSeamY(westLod0, westChunk->worldOrigin, seamX);
    const QSet<int> eastPinnedSeamYs = collectSeamY(eastLod1Pinned, eastChunk->worldOrigin, seamX);
    check(!westSeamYs.isEmpty() && westSeamYs == eastPinnedSeamYs,
          "pinned coarse LOD edge matches adjacent fine LOD boundary samples exactly");
    check(!Terrain3D::TerrainMeshChunker::buildTerrainLod(*eastChunk, 9, {}, &eastLod0, &error) &&
          !Terrain3D::TerrainMeshChunker::buildTerrainLod(*eastChunk, -1, {}, &eastLod0, &error),
          "terrain LOD builder rejects out-of-range LOD levels");

    // Verify backward compatibility with legacy v1 chunk header (no grid tail).
    QByteArray v1ChunkBytes = v2ChunkBytes;
    const quint16 legacyChunkVersion = 1;
    v1ChunkBytes[4] = static_cast<char>(legacyChunkVersion & 0xFF);
    v1ChunkBytes[5] = static_cast<char>((legacyChunkVersion >> 8) & 0xFF);
    quint32 v1MeshSize = 0;
    std::memcpy(&v1MeshSize, v2ChunkBytes.constData() + 34, sizeof(v1MeshSize));
    v1ChunkBytes.truncate(38 + static_cast<qsizetype>(v1MeshSize));
    Terrain3D::TerrainMeshChunk legacyChunkRestored;
    check(Terrain3D::TerrainMeshChunkSerializer::deserialize(v1ChunkBytes, &legacyChunkRestored, &error) &&
          legacyChunkRestored.mesh.isValid() && !legacyChunkRestored.gridMetadata.valid,
          "chunk serializer remains backward compatible with legacy v1 chunks");

    // Verify route-frame terrain builder also propagates grid metadata and hasRouteFrame.
    Terrain3D::TerrainMesh routeGridMesh;
    check(Terrain3D::TerrainMeshBuilder::buildInRouteFrame(
              roadTerrain, roadRoute, 1.0, 1, &routeGridMesh, &error) &&
          routeGridMesh.sourceGrid.isValid() &&
          routeGridMesh.sourceGrid.hasRouteFrame &&
          routeGridMesh.sourceGrid.originLatitude == roadRoute.points.constFirst().latitude,
          "route-frame terrain builder preserves ENU-transformed source grid metadata");

    // Phase 4 step 5 & 8: projected screen-error LOD selector with hysteresis,
    // max neighbor delta = 1, automatic edge pinning, and worker integration.
    Terrain3D::ElevationRaster stripRaster;
    stripRaster.width = 33;
    stripRaster.height = 9;
    stripRaster.pixelSpacingMeters = 100.0;
    stripRaster.pixelSpacingXmeters = 100.0;
    stripRaster.pixelSpacingYmeters = 100.0;
    stripRaster.elevationsMeters.resize(stripRaster.width * stripRaster.height);
    stripRaster.validSamples.fill(1, stripRaster.width * stripRaster.height);
    for (int y = 0; y < stripRaster.height; ++y)
        for (int x = 0; x < stripRaster.width; ++x)
            stripRaster.elevationsMeters[y * stripRaster.width + x] =
                static_cast<float>(5.0 * x + 3.0 * y + ((x + y) % 3));
    Terrain3D::TerrainMesh stripMesh;
    check(Terrain3D::TerrainMeshBuilder::build(stripRaster, 1.0, 1, &stripMesh, &error),
          "4-chunk terrain strip mesh builds for LOD selector tests");
    QVector<Terrain3D::TerrainMeshChunk> stripChunks;
    check(Terrain3D::TerrainMeshChunker::build(stripMesh, 800.0, &stripChunks, &error) &&
          stripChunks.size() == 4,
          "terrain strip partitions into 4 adjacent chunks");
    QVector<int> stripAllVisible = {0, 1, 2, 3};
    Terrain3D::SoftwareRenderOptions lodCam;
    lodCam.usePerspectiveCamera = true;
    lodCam.cameraPosition = QVector3D(-50.0F, 400.0F, 120.0F);
    lodCam.cameraTarget = QVector3D(1600.0F, 400.0F, 80.0F);
    lodCam.cameraUp = QVector3D(0.0F, 0.0F, 1.0F);
    lodCam.fieldOfViewDegrees = 55.0;
    Terrain3D::TerrainLodPolicy lodPolicy;
    lodPolicy.maxLodLevel = 3;
    lodPolicy.maxNeighborDelta = 1;
    lodPolicy.maxPixelError = 3.0;
    lodPolicy.hysteresisRatio = 0.2;
    lodPolicy.baseGeometricErrorMeters = 1.5;

    Terrain3D::TerrainChunkLodMap updatedLods;
    const auto lodDecisions = Terrain3D::TerrainLodSelector::select(
        stripChunks, stripAllVisible, QSize(640, 360), lodCam, {}, lodPolicy, &updatedLods);
    int chunkLod[4] = {0, 0, 0, 0};
    for (int i = 0; i < 4; ++i)
        chunkLod[static_cast<int>(stripChunks.at(i).column)] = lodDecisions.value(i).lodLevel;
    check(chunkLod[0] <= chunkLod[1] && chunkLod[1] <= chunkLod[2] && chunkLod[2] <= chunkLod[3] &&
          chunkLod[3] > chunkLod[0],
          "LOD selector assigns coarser levels to distant chunks than near chunks");
    bool deltaOk = true;
    for (int c = 0; c < 3; ++c)
        if (qAbs(chunkLod[c + 1] - chunkLod[c]) > lodPolicy.maxNeighborDelta) deltaOk = false;
    check(deltaOk, "LOD selector enforces max neighbor delta <= 1 across adjacent chunks");
    bool pinningOk = true;
    for (int i = 0; i < 4; ++i) {
        const auto d = lodDecisions.value(i);
        const int col = static_cast<int>(stripChunks.at(i).column);
        const bool expectWestPin = col > 0 && chunkLod[col - 1] < d.lodLevel;
        if (d.pinning.pinWest != expectWestPin) pinningOk = false;
    }
    check(pinningOk, "LOD selector pins strictly edges bordering a finer neighbor");

    // Verify conservative LOD 0 fallback when camera is non-perspective or invalid.
    Terrain3D::SoftwareRenderOptions nonPersp;
    nonPersp.usePerspectiveCamera = false;
    const auto conservativeLods = Terrain3D::TerrainLodSelector::select(
        stripChunks, stripAllVisible, QSize(640, 360), nonPersp, updatedLods, lodPolicy);
    bool allZero = true;
    for (int i = 0; i < 4; ++i)
        if (conservativeLods.value(i).lodLevel != 0) allZero = false;
    check(allZero, "LOD selector conservatively forces all chunks to LOD 0 for non-perspective camera");

    // Verify maxNeighborDelta=1 cascades even when a far chunk could jump to LOD 3.
    Terrain3D::TerrainLodPolicy aggressivePolicy = lodPolicy;
    aggressivePolicy.maxPixelError = 1000.0;
    QVector<Terrain3D::TerrainMeshChunk> cascadeChunks = stripChunks;
    cascadeChunks[0].gridMetadata.valid = false; // pin chunk 0 at LOD 0
    const auto cascadeDecisions = Terrain3D::TerrainLodSelector::select(
        cascadeChunks, stripAllVisible, QSize(640, 360), lodCam, {}, aggressivePolicy);
    int cascadeLod[4] = {0, 0, 0, 0};
    for (int i = 0; i < 4; ++i)
        cascadeLod[static_cast<int>(cascadeChunks.at(i).column)] = cascadeDecisions.value(i).lodLevel;
    check(cascadeLod[0] == 0 && cascadeLod[1] == 1 && cascadeLod[2] == 2 && cascadeLod[3] == 3,
          "LOD selector cascades neighbor delta refinement 0-1-2-3 from a LOD-0 anchor");

    // Verify hysteresis holds a chunk inside the dead-band rather than oscillating.
    Terrain3D::TerrainLodPolicy hystPolicy;
    hystPolicy.maxLodLevel = 1;
    hystPolicy.maxNeighborDelta = 1;
    hystPolicy.baseGeometricErrorMeters = 1.0;
    hystPolicy.hysteresisRatio = 0.25;
    // Compute exact projected error for chunk 3 at LOD 1, then place maxPixelError
    // right between (1 - hysteresis) and (1 + hysteresis) of that projected error.
    const auto &c3 = stripChunks.at(3);
    const QVector3D c3Lo = c3.mesh.minimum + c3.worldOrigin;
    const QVector3D c3Hi = c3.mesh.maximum + c3.worldOrigin;
    const QVector3D c3Closest(qBound(c3Lo.x(), lodCam.cameraPosition.x(), c3Hi.x()),
                              qBound(c3Lo.y(), lodCam.cameraPosition.y(), c3Hi.y()),
                              qBound(c3Lo.z(), lodCam.cameraPosition.z(), c3Hi.z()));
    const double c3Dist = qMax(0.1, static_cast<double>((c3Closest - lodCam.cameraPosition).length()));
    const double c3Focal = 0.5 * 360.0 / std::tan(qDegreesToRadians(lodCam.fieldOfViewDegrees) * 0.5);
    const double c3ProjErr = c3Focal * 1.0 / c3Dist;
    hystPolicy.maxPixelError = c3ProjErr; // exactly inside dead-band [0.75*err, 1.25*err]
    Terrain3D::TerrainChunkLodMap noPrev;
    Terrain3D::TerrainChunkLodMap prevLod1;
    prevLod1.insert({c3.column, c3.row}, 1);
    const auto from0 = Terrain3D::TerrainLodSelector::select(
        stripChunks, {3}, QSize(640, 360), lodCam, noPrev, hystPolicy);
    const auto from1 = Terrain3D::TerrainLodSelector::select(
        stripChunks, {3}, QSize(640, 360), lodCam, prevLod1, hystPolicy);
    check(from0.value(3).lodLevel == 0 && from1.value(3).lodLevel == 1,
          "LOD selector hysteresis keeps previous LOD inside dead-band without oscillation");

    // Verify TerrainRenderWorker LOD integration reduces triangles and caches cleanly.
    Terrain3D::TerrainRenderWorker lodWorker;
    lodWorker.setTerrainLodEnabled(true);
    lodWorker.setTerrainLodPolicy(aggressivePolicy);
    auto stripPayload = std::make_shared<const QVector<Terrain3D::TerrainMeshChunk>>(stripChunks);
    qint64 lodReportedTris = -1;
    qint64 lodTotalTris = -1;
    QImage lodFrame;
    QObject::connect(&lodWorker, &Terrain3D::TerrainRenderWorker::chunkVisibilityReady,
                     [&](int, int, qint64 visTris, qint64 totalTris, quint64) {
        lodReportedTris = visTris;
        lodTotalTris = totalTris;
    });
    QObject::connect(&lodWorker, &Terrain3D::TerrainRenderWorker::frameReady,
                     [&](const QImage &img, quint64, qint64) {
        lodFrame = img;
    });
    lodWorker.renderChunkFrame(stripPayload, QSize(160, 90), lodCam, 1);
    check(!lodFrame.isNull() && lodReportedTris > 0 && lodReportedTris < lodTotalTris &&
          lodWorker.visibleMeshCacheMisses() == 1,
          "render worker LOD mode reduces visible triangles on distant chunks");
    lodWorker.renderChunkFrame(stripPayload, QSize(160, 90), lodCam, 2);
    check(lodWorker.visibleMeshCacheHits() == 1 && lodWorker.visibleMeshCacheMisses() == 1,
          "render worker LOD mode hits cache for unchanged LOD selection");

    // Phase 1 recovery tests: corruption detection, self-healing, missing asset,
    // and corrupt preparation queue rejection.
    QTemporaryDir recoveryDir;
    check(recoveryDir.isValid(), "recovery test temporary directory created");
    Terrain3D::TerrainAssetCache recoveryCache(recoveryDir.path());
    check(recoveryCache.open(&error), "recovery asset cache opens");
    const QByteArray goodBlob("valid-offline-terrain-asset-payload");
    QString goodHash, goodRelPath;
    check(recoveryCache.storeAsset(goodBlob, cacheMetadata, &goodHash, &goodRelPath, &error),
          "recovery cache stores valid asset atomically");
    const QString goodAbsPath = QDir(recoveryDir.path()).filePath(goodRelPath);
    {
        QFile corruptFile(goodAbsPath);
        check(corruptFile.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
              corruptFile.write("corrupted-bytes-on-disk") > 0,
              "simulated on-disk corruption written");
    }
    QByteArray readAfterCorruption;
    check(!recoveryCache.readAsset(goodHash, &readAfterCorruption, &error),
          "asset cache rejects corrupted asset checksum");
    QString healedHash, healedPath;
    check(recoveryCache.storeAsset(goodBlob, cacheMetadata, &healedHash, &healedPath, &error) &&
          healedHash == goodHash &&
          recoveryCache.readAsset(goodHash, &readAfterCorruption, &error) &&
          readAfterCorruption == goodBlob,
          "asset cache atomically self-heals a corrupted blob when re-stored");

    QFile::remove(goodAbsPath);
    Terrain3D::TerrainPreparationManifest missingAssetManifest;
    missingAssetManifest.routeId = 77;
    missingAssetManifest.routeRevision = QStringLiteral("rev-77");
    missingAssetManifest.state = Terrain3D::PreparationState::Preparing;
    Terrain3D::TerrainAssetRecord missingRec;
    missingRec.assetId = QStringLiteral("missing-blob");
    missingRec.relativePath = goodRelPath;
    missingRec.sha256 = goodHash;
    missingRec.sizeBytes = goodBlob.size();
    missingRec.providerId = cacheMetadata.providerId;
    missingRec.datasetId = cacheMetadata.datasetId;
    missingRec.licenceUrl = cacheMetadata.licenceUrl;
    missingRec.attribution = cacheMetadata.attribution;
    missingRec.mandatory = true;
    missingAssetManifest.assets.append(missingRec);
    check(!missingAssetManifest.validateMandatoryAssets(recoveryDir.path(), &error),
          "manifest validation rejects a missing mandatory asset file");
    recoveryCache.close();

    const QString badQueuePath = recoveryDir.filePath(QStringLiteral("bad-queue.json"));
    {
        QFile f(badQueuePath);
        check(f.open(QIODevice::WriteOnly) && f.write("{not-valid-json") > 0,
              "corrupt queue fixture written");
    }
    Terrain3D::TerrainPreparationQueue badQueue(badQueuePath);
    check(!badQueue.load(&error), "preparation queue rejects corrupt JSON");
    {
        QFile f(badQueuePath);
        check(f.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
              f.write("{\"schemaVersion\":999,\"activeRouteId\":null,\"pendingRouteIds\":[]}") > 0,
              "unsupported schema queue fixture written");
    }
    check(!badQueue.load(&error), "preparation queue rejects unsupported schema version");

    // Phase 3: OSM multipolygon relation assembly (multi-way outer chain + inner hole)
    // and hole-aware triangulation in OsmSceneBuilder.
    const QByteArray multipolygonJson = R"json({
      "elements": [
        {"type":"node","id":1,"lat":49.986,"lon":14.006},
        {"type":"node","id":2,"lat":49.986,"lon":14.014},
        {"type":"node","id":3,"lat":49.994,"lon":14.014},
        {"type":"node","id":4,"lat":49.994,"lon":14.006},
        {"type":"node","id":11,"lat":49.989,"lon":14.009},
        {"type":"node","id":12,"lat":49.989,"lon":14.011},
        {"type":"node","id":13,"lat":49.991,"lon":14.011},
        {"type":"node","id":14,"lat":49.991,"lon":14.009},
        {"type":"way","id":301,"nodes":[1,2,3]},
        {"type":"way","id":302,"nodes":[1,4,3]},
        {"type":"way","id":303,"nodes":[11,12,13,14,11]},
        {"type":"relation","id":400,
         "members":[
           {"type":"way","ref":301,"role":"outer"},
           {"type":"way","ref":302,"role":"outer"},
           {"type":"way","ref":303,"role":"inner"}
         ],
         "tags":{"type":"multipolygon","natural":"water"}},
        {"type":"relation","id":401,
         "members":[{"type":"way","ref":301,"role":"outer"}],
         "tags":{"type":"route","route":"bicycle"}}
      ]
    })json";
    Terrain3D::OsmFeatureSet mpFeatures;
    check(Terrain3D::OsmFeatureParser::parse(multipolygonJson, &mpFeatures, &error) &&
          mpFeatures.assembledMultipolygons == 1 &&
          mpFeatures.ignoredRelations == 1 &&
          mpFeatures.features.size() == 1,
          "OSM parser chains reversed outer ways and inner ring into one multipolygon");
    const Terrain3D::OsmFeature &lakeMp = mpFeatures.features.constFirst();
    check(lakeMp.type == Terrain3D::OsmFeatureType::Water &&
          lakeMp.closed && lakeMp.points.size() == 4 &&
          lakeMp.innerRings.size() == 1 && lakeMp.innerRings.constFirst().size() == 4,
          "OSM multipolygon preserves outer ring and inner hole ring");
    check(Terrain3D::OsmFeatureParser::queriesForBounds(ordinaryOsmBounds)
              .constFirst().contains(QStringLiteral("relation[\"type\"=\"multipolygon\"]")),
          "OSM Overpass query planner requests multipolygon relations");

    Terrain3D::TerrainMesh lakeWithHoleMesh;
    Terrain3D::OsmSceneBuildDiagnostics lakeDiag;
    check(Terrain3D::OsmSceneBuilder::build(
              mpFeatures, completeCopernicusRaster, copernicusRoute,
              &lakeWithHoleMesh, &lakeDiag, &error) &&
          lakeWithHoleMesh.isValid() && lakeDiag.waterFeatures == 1,
          "OSM scene builder triangulates water multipolygon with inner hole");

    // Verify no triangulated water face covers the centre of the island hole.
    const double holeCenterLat = 49.990;
    const double holeCenterLon = 14.010;
    const double originLat = copernicusRoute.points.constFirst().latitude;
    const double originLon = copernicusRoute.points.constFirst().longitude;
    const double holeCx = 6371008.8 * std::cos(qDegreesToRadians(originLat)) *
                          qDegreesToRadians(holeCenterLon - originLon);
    const double holeCy = 6371008.8 * qDegreesToRadians(holeCenterLat - originLat);
    bool holeCoveredByWater = false;
    for (int t = 0; t < lakeWithHoleMesh.triangleCount(); ++t) {
        const QVector3D &a = lakeWithHoleMesh.vertices.at(lakeWithHoleMesh.indices.at(t * 3));
        const QVector3D &b = lakeWithHoleMesh.vertices.at(lakeWithHoleMesh.indices.at(t * 3 + 1));
        const QVector3D &c = lakeWithHoleMesh.vertices.at(lakeWithHoleMesh.indices.at(t * 3 + 2));
        auto triCross = [](double ax, double ay, double bx, double by, double px, double py) {
            return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
        };
        const double s1 = triCross(a.x(), a.y(), b.x(), b.y(), holeCx, holeCy);
        const double s2 = triCross(b.x(), b.y(), c.x(), c.y(), holeCx, holeCy);
        const double s3 = triCross(c.x(), c.y(), a.x(), a.y(), holeCx, holeCy);
        if ((s1 > 1e-3 && s2 > 1e-3 && s3 > 1e-3) || (s1 < -1e-3 && s2 < -1e-3 && s3 < -1e-3))
            holeCoveredByWater = true;
    }
    check(!holeCoveredByWater,
          "OSM multipolygon hole triangulation leaves island interior uncovered");

    // Verify building multipolygon with courtyard hole extrudes cleanly.
    Terrain3D::OsmFeatureSet courtyardFeatures;
    courtyardFeatures.parsedSuccessfully = true;
    Terrain3D::OsmFeature courtyard = lakeMp;
    courtyard.type = Terrain3D::OsmFeatureType::Building;
    courtyard.heightMeters = 10.0;
    courtyardFeatures.features.append(courtyard);
    Terrain3D::TerrainMesh courtyardMesh;
    Terrain3D::OsmSceneBuildDiagnostics courtyardDiag;
    GpxRoute courtyardRoute = copernicusRoute;
    courtyardRoute.points[1].longitude = 14.0108; // stay cleanly inside the open courtyard hole
    check(Terrain3D::OsmSceneBuilder::build(
              courtyardFeatures, completeCopernicusRaster, courtyardRoute,
              &courtyardMesh, &courtyardDiag, &error) &&
          courtyardMesh.isValid() && courtyardDiag.buildings == 1 &&
          courtyardMesh.triangleCount() >= 24 &&
          courtyardMesh.maximum.z() > lakeWithHoleMesh.maximum.z() + 5.0F,
          "OSM building multipolygon with courtyard extrudes roof plus outer and inner walls");

    // Phase 5: SoftwareRenderScratch buffer reuse and SoftwareRenderStats accuracy.
    Terrain3D::SoftwareRenderScratch renderScratch;
    Terrain3D::SoftwareRenderStats stats1, stats2;
    const QImage scratchFrame1 = Terrain3D::SoftwareTerrainRenderer::render(
        nearPlaneFixture, QSize(160, 120), nearPlaneOptions, &renderScratch, &stats1);
    const int depthCapAfterFirst = renderScratch.depthBuffer.capacity();
    const QImage scratchFrame2 = Terrain3D::SoftwareTerrainRenderer::render(
        nearPlaneFixture, QSize(160, 120), nearPlaneOptions, &renderScratch, &stats2);
    check(!scratchFrame1.isNull() && scratchFrame1 == scratchFrame2 &&
          renderScratch.depthBuffer.capacity() == depthCapAfterFirst &&
          stats1.totalTriangles == 1 &&
          stats1.nearPlaneClips == 1 &&
          stats1.rasterizedTriangles >= 1,
          "software renderer reuses scratch buffers deterministically and reports clip/raster stats");
    check(lodWorker.lastRenderStats().totalTriangles > 0 &&
          lodWorker.lastRenderStats().rasterizedTriangles > 0,
          "render worker exposes profiling stats from its last rendered frame");

    // Phase 6: Road shoulders, dashed centreline markings, sharp-turn miter
    // clamp, mesh format v4 round-trip & v3 backward compatibility.
    GpxRoute detailRoadRoute;
    detailRoadRoute.distanceMeters = 40.0;
    RoutePoint dr0; dr0.latitude = 0.0; dr0.longitude = 0.0; dr0.distanceMeters = 0.0; dr0.trackSegment = 0;
    RoutePoint dr1; dr1.latitude = 0.0; dr1.longitude = 0.00018; dr1.distanceMeters = 20.0; dr1.trackSegment = 0;
    RoutePoint dr2; dr2.latitude = 0.00018; dr2.longitude = 0.00018; dr2.distanceMeters = 40.0; dr2.trackSegment = 0;
    detailRoadRoute.points = {dr0, dr1, dr2};
    Terrain3D::RoadGeometryOptions detailRoadOpts;
    detailRoadOpts.buildShoulders = true;
    detailRoadOpts.shoulderWidthMeters = 1.0;
    detailRoadOpts.buildMarkings = true;
    detailRoadOpts.markingDashLengthMeters = 3.0;
    detailRoadOpts.markingGapLengthMeters = 4.0;
    detailRoadOpts.smoothCentreline = false;
    Terrain3D::RoadGeometry detailRoad;
    check(Terrain3D::RoadGeometryBuilder::build(
              detailRoadRoute, roadTerrain, detailRoadOpts, &detailRoad, &error) &&
          detailRoad.isValid() &&
          detailRoad.shoulderTriangleCount() == detailRoad.triangleCount() * 2 &&
          detailRoad.embankmentTriangleCount() == detailRoad.triangleCount() * 2 &&
          detailRoad.markingTriangleCount() >= 4,
          "road builder generates shoulders and dashed centreline markings on curved route");

    // Verify sharp-turn miter clamp prevents spikes on a 90-degree corner.
    const double cornerWidth = (detailRoad.vertices.at(2) - detailRoad.vertices.at(3)).length();
    check(cornerWidth <= 3.0 * 1.61 && cornerWidth >= 2.99,
          "road miter clamp bounds corner width without spiking or pinching");

    Terrain3D::TerrainMesh roadDetailScene;
    check(Terrain3D::TerrainSceneBuilder::combine(mesh, detailRoad, &roadDetailScene, &error) &&
          roadDetailScene.isValid(),
          "combined scene accepts road shoulder and marking layers");
    QSet<quint8> roadLayerMats;
    for (quint8 m : roadDetailScene.triangleMaterials) roadLayerMats.insert(m);
    check(roadLayerMats.contains(static_cast<quint8>(Terrain3D::MeshMaterial::Road)) &&
          roadLayerMats.contains(static_cast<quint8>(Terrain3D::MeshMaterial::RoadShoulder)) &&
          roadLayerMats.contains(static_cast<quint8>(Terrain3D::MeshMaterial::RoadMarking)),
          "combined scene preserves distinct Road, RoadShoulder, and RoadMarking materials");

    QByteArray v4Bytes;
    Terrain3D::TerrainMesh v4Restored;
    check(Terrain3D::TerrainMeshSerializer::serialize(roadDetailScene, &v4Bytes, &error) &&
          Terrain3D::TerrainMeshSerializer::deserialize(v4Bytes, &v4Restored, &error) &&
          v4Restored.triangleMaterials == roadDetailScene.triangleMaterials,
          "terrain mesh serializer v4 round-trips RoadShoulder and RoadMarking materials");

    // Verify v3 backward compatibility (mesh without shoulder/marking materials).
    QByteArray v3CompatBytes = v3MeshBytes;
    v3CompatBytes[4] = 3;
    v3CompatBytes[5] = 0;
    Terrain3D::TerrainMesh v3CompatRestored;
    check(Terrain3D::TerrainMeshSerializer::deserialize(v3CompatBytes, &v3CompatRestored, &error) &&
          v3CompatRestored.isValid() && v3CompatRestored.sourceGrid.isValid(),
          "terrain mesh serializer v4 remains backward compatible with v3 meshes");

    // Phase 5: opt-in atmosphere renders sky gradient and distance fog.
    Terrain3D::TerrainMesh fogQuad;
    fogQuad.vertices = {
        QVector3D(-20.0F, 500.0F, -10.0F),
        QVector3D(20.0F, 500.0F, -10.0F),
        QVector3D(0.0F, 500.0F, 10.0F)
    };
    fogQuad.indices = {0, 1, 2};
    fogQuad.triangleMaterials = {static_cast<quint8>(Terrain3D::MeshMaterial::Road)};
    fogQuad.minimum = QVector3D(-20.0F, 500.0F, -10.0F);
    fogQuad.maximum = QVector3D(20.0F, 500.0F, 10.0F);
    Terrain3D::SoftwareRenderOptions atmoOpts;
    atmoOpts.usePerspectiveCamera = true;
    atmoOpts.cameraPosition = QVector3D(0.0F, 0.0F, 0.0F);
    atmoOpts.cameraTarget = QVector3D(0.0F, 500.0F, 0.0F);
    atmoOpts.cameraUp = QVector3D(0.0F, 0.0F, 1.0F);
    atmoOpts.enableAtmosphere = true;
    atmoOpts.skyZenith = QColor(20, 60, 140);
    atmoOpts.skyHorizon = QColor(180, 210, 240);
    atmoOpts.fogColor = QColor(220, 230, 240);
    atmoOpts.fogStartMeters = 100.0;
    atmoOpts.fogEndMeters = 500.0;
    atmoOpts.roadColor = QColor(10, 10, 10);
    const QImage atmoFrame = Terrain3D::SoftwareTerrainRenderer::render(
        fogQuad, QSize(120, 90), atmoOpts);
    const QColor skyTop = atmoFrame.pixelColor(5, 2);
    const QColor skyLow = atmoFrame.pixelColor(5, 85);
    const QColor foggedTri = atmoFrame.pixelColor(60, 45);
    check(skyTop.blue() < skyLow.blue() &&
          qAbs(foggedTri.red() - atmoOpts.fogColor.red()) <= 2 &&
          qAbs(foggedTri.green() - atmoOpts.fogColor.green()) <= 2 &&
          qAbs(foggedTri.blue() - atmoOpts.fogColor.blue()) <= 2,
          "atmosphere renders vertical sky gradient and blends distant triangles into fog");

    // Iteration 6: grounded water (no floating rivers/ponds) and chunk streamer.
    Terrain3D::ElevationRaster valleyDem;
    valleyDem.width = 5;
    valleyDem.height = 5;
    valleyDem.projection = Terrain3D::ElevationRasterProjection::Geographic;
    valleyDem.westLongitude = 0.0;
    valleyDem.eastLongitude = 0.004;
    valleyDem.northLatitude = 0.004;
    valleyDem.southLatitude = 0.0;
    valleyDem.pixelSpacingMeters = 100.0;
    valleyDem.pixelSpacingXmeters = 100.0;
    valleyDem.pixelSpacingYmeters = 100.0;
    valleyDem.elevationsMeters.fill(100.0F, 25);
    valleyDem.validSamples.fill(1, 25);
    valleyDem.elevationsMeters[2 * 5 + 2] = 105.0F; // local bump on full DEM
    GpxRoute valleyRoute;
    valleyRoute.distanceMeters = 200.0;
    RoutePoint vp0; vp0.latitude = 0.0; vp0.longitude = 0.0; vp0.distanceMeters = 0.0;
    RoutePoint vp1; vp1.latitude = 0.002; vp1.longitude = 0.002; vp1.distanceMeters = 200.0;
    valleyRoute.points = {vp0, vp1};
    Terrain3D::TerrainMesh coarseRendered;
    check(Terrain3D::TerrainMeshBuilder::buildInRouteFrame(
              valleyDem, valleyRoute, 1.0, 2, &coarseRendered, &error),
          "coarse rendered terrain mesh builds for water grounding test");
    // Drop rendered terrain grid lower than full DEM to simulate coarse-stride dip.
    for (QVector3D &gp : coarseRendered.sourceGrid.gridPositions) gp.setZ(92.0F);
    for (QVector3D &v : coarseRendered.vertices) v.setZ(92.0F);
    coarseRendered.minimum.setZ(92.0F);
    coarseRendered.maximum.setZ(92.0F);
    Terrain3D::OsmFeatureSet waterFeatures;
    waterFeatures.parsedSuccessfully = true;
    Terrain3D::OsmFeature creek;
    creek.osmId = 8801;
    creek.type = Terrain3D::OsmFeatureType::Water;
    creek.closed = false;
    creek.points = {{0.001, 0.001}, {0.002, 0.003}};
    creek.tags.insert(QStringLiteral("waterway"), QStringLiteral("stream"));
    waterFeatures.features.append(creek);
    Terrain3D::OsmFeature pond;
    pond.osmId = 8802;
    pond.type = Terrain3D::OsmFeatureType::Water;
    pond.closed = true;
    pond.points = {{0.0005, 0.0005}, {0.0005, 0.0015}, {0.0015, 0.0015}, {0.0015, 0.0005}};
    pond.tags.insert(QStringLiteral("natural"), QStringLiteral("water"));
    waterFeatures.features.append(pond);
    Terrain3D::TerrainMesh groundedWaterMesh;
    check(Terrain3D::OsmSceneBuilder::build(
              waterFeatures, valleyDem, valleyRoute, &groundedWaterMesh,
              nullptr, &error, &coarseRendered) &&
          groundedWaterMesh.isValid(),
          "rivers and ponds build on coarse rendered terrain surface");
    float maxWaterZ = -1e9F;
    float minWaterZ = 1e9F;
    for (qsizetype t = 0; t + 2 < groundedWaterMesh.indices.size(); t += 3) {
        if (static_cast<Terrain3D::MeshMaterial>(groundedWaterMesh.triangleMaterials.at(t / 3)) !=
            Terrain3D::MeshMaterial::Water) continue;
        for (int k = 0; k < 3; ++k) {
            const float vz = groundedWaterMesh.vertices.at(groundedWaterMesh.indices.at(t + k)).z();
            maxWaterZ = qMax(maxWaterZ, vz);
            minWaterZ = qMin(minWaterZ, vz);
        }
    }
    check(maxWaterZ <= 92.2F && minWaterZ < 91.0F,
          "rivers and ponds clamp to coarse rendered terrain surface and include grounded bank skirts");

    // Phase 4 step 6: camera-driven chunk streamer prefetch, hysteresis & limits.
    QVector<Terrain3D::TerrainChunkDescriptor> streamDescs;
    for (int col = -3; col <= 4; ++col) {
        Terrain3D::TerrainChunkDescriptor d;
        d.column = col;
        d.row = 0;
        d.worldOrigin = QVector3D(col * 500.0F, 0.0F, 0.0F);
        d.minimum = QVector3D(0.0F, 0.0F, 0.0F);
        d.maximum = QVector3D(500.0F, 500.0F, 20.0F);
        streamDescs.append(d);
    }
    Terrain3D::TerrainChunkStreamPolicy streamPolicy;
    streamPolicy.loadRadiusMeters = 600.0;
    streamPolicy.unloadRadiusMeters = 1100.0;
    streamPolicy.prefetchDistanceMeters = 700.0;
    streamPolicy.maxLoadedChunks = 4;
    streamPolicy.maxInFlightLoads = 2;
    QSet<QPair<qint64, qint64>> loadedSet = {{-3, 0}, {0, 0}};
    QSet<QPair<qint64, qint64>> inFlightSet;
    const auto streamPlan = Terrain3D::TerrainChunkStreamer::plan(
        streamDescs, loadedSet, inFlightSet,
        QVector3D(250.0F, 250.0F, 10.0F), QVector3D(1.0F, 0.0F, 0.0F), streamPolicy);
    check(streamPlan.unloadList.size() == 1 && streamDescs.at(streamPlan.unloadList.constFirst()).column == -3 &&
          streamPlan.loadOrder.size() == 2 &&
          streamDescs.at(streamPlan.loadOrder.constFirst()).column > 0,
          "chunk streamer unloads distant chunks, caps in-flight loads, and prefetches ahead of camera");

    // Iterations 7-8: immersive two-way roads/edge lines/ditches/gravel,
    // fields, pitched-roof windowed buildings, dense multi-species forest,
    // rocks, mesh format v5, shipped textures, and 720p/1080p benchmarks.
    Terrain3D::RoadGeometryOptions twoWayOpts;
    twoWayOpts.twoWay = true;
    twoWayOpts.buildShoulders = true;
    twoWayOpts.buildEdgeLines = true;
    twoWayOpts.buildMarkings = true;
    twoWayOpts.buildDitches = true;
    twoWayOpts.useSurfaceMaterials = true;
    twoWayOpts.smoothCentreline = false;
    Terrain3D::RoadGeometry twoWayRoad;
    check(Terrain3D::RoadGeometryBuilder::build(
              detailRoadRoute, roadTerrain, twoWayOpts, &twoWayRoad, &error) &&
          twoWayRoad.isValid() &&
          twoWayRoad.edgeLineTriangleCount() == twoWayRoad.triangleCount() * 2 &&
          twoWayRoad.ditchTriangleCount() == twoWayRoad.triangleCount() * 6 &&
          twoWayRoad.markingTriangleCount() >= 4,
          "two-way road builds white side edge lines, centre markings, shoulders, and roadside ditches");

    Terrain3D::RoadGeometryOptions gravelOpts = twoWayOpts;
    gravelOpts.surfaceByTrackSegment.insert(0, Terrain3D::RoadSurfaceType::Gravel);
    Terrain3D::RoadGeometry gravelRoad;
    Terrain3D::TerrainMesh gravelScene;
    check(Terrain3D::RoadGeometryBuilder::build(
              detailRoadRoute, roadTerrain, gravelOpts, &gravelRoad, &error) &&
          gravelRoad.dominantSurface == Terrain3D::RoadSurfaceType::Gravel &&
          gravelRoad.edgeLineTriangleCount() == 0 &&
          gravelRoad.markingTriangleCount() == 0 &&
          Terrain3D::TerrainSceneBuilder::combine(mesh, gravelRoad, &gravelScene, &error) &&
          gravelScene.triangleMaterials.contains(static_cast<quint8>(Terrain3D::MeshMaterial::RoadGravel)),
          "gravel road uses RoadGravel material and suppresses painted highway lines");

    // Dense forest (should generate > 100 multi-species trees!), field, and pitched-roof building.
    Terrain3D::OsmFeatureSet immersiveFeatures;
    immersiveFeatures.parsedSuccessfully = true;
    Terrain3D::OsmFeature denseForest;
    denseForest.osmId = 12345;
    denseForest.type = Terrain3D::OsmFeatureType::Vegetation;
    denseForest.closed = true;
    denseForest.points = {{49.985, 14.005}, {49.985, 14.009}, {49.989, 14.009}, {49.989, 14.005}};
    denseForest.tags.insert(QStringLiteral("landuse"), QStringLiteral("forest"));
    immersiveFeatures.features.append(denseForest);
    Terrain3D::OsmFeature farmField;
    farmField.osmId = 12346;
    farmField.type = Terrain3D::OsmFeatureType::Vegetation;
    farmField.closed = true;
    farmField.points = {{49.991, 14.005}, {49.991, 14.008}, {49.993, 14.008}, {49.993, 14.005}};
    farmField.tags.insert(QStringLiteral("landuse"), QStringLiteral("farmland"));
    immersiveFeatures.features.append(farmField);
    Terrain3D::OsmFeature house;
    house.osmId = 12347;
    house.type = Terrain3D::OsmFeatureType::Building;
    house.closed = true;
    house.heightMeters = 9.0;
    house.points = {{49.9905, 14.0120}, {49.9905, 14.0122}, {49.9907, 14.0122}, {49.9907, 14.0120}};
    immersiveFeatures.features.append(house);

    Terrain3D::TerrainMesh immersiveOverlay;
    Terrain3D::OsmSceneBuildDiagnostics immDiag;
    check(Terrain3D::OsmSceneBuilder::build(
              immersiveFeatures, completeCopernicusRaster, copernicusRoute,
              &immersiveOverlay, &immDiag, &error, &copernicusBuildResult.terrainMesh) &&
          immersiveOverlay.isValid() &&
          immDiag.forestTrees >= 100 &&
          immDiag.fields == 1 &&
          immDiag.buildings == 1,
          "immersive OSM scenery creates dense forest (>=100 trees), field, and pitched-roof building");
    QSet<quint8> immMats;
    for (quint8 m : immersiveOverlay.triangleMaterials) immMats.insert(m);
    check(immMats.contains(static_cast<quint8>(Terrain3D::MeshMaterial::Field)) &&
          hasAnyBuildingMat(immMats) &&
          hasAnyRoofMat(immMats) &&
          immMats.contains(static_cast<quint8>(Terrain3D::MeshMaterial::TreeTrunk)) &&
          immMats.contains(static_cast<quint8>(Terrain3D::MeshMaterial::TreeConifer)) &&
          immMats.contains(static_cast<quint8>(Terrain3D::MeshMaterial::TreeBroadleaf)),
          "immersive scenery emits distinct Field, Building, BuildingRoof, and multi-species tree materials");

    // Mesh format v5 round-trip across the expanded immersive material palette.
    QByteArray v5Bytes;
    Terrain3D::TerrainMesh v5Restored;
    check(Terrain3D::TerrainMeshSerializer::serialize(immersiveOverlay, &v5Bytes, &error) &&
          Terrain3D::TerrainMeshSerializer::deserialize(v5Bytes, &v5Restored, &error) &&
          v5Restored.triangleMaterials == immersiveOverlay.triangleMaterials,
          "terrain mesh serializer v5 round-trips full immersive material palette");

    // Verify all 10 shipped procedural textures exist & load cleanly when present in repo root.
    QString repoTextures;
    for (const QString &candidate : {
             QDir::current().filePath(QStringLiteral("textures")),
             QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("../textures")),
             QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("../../../textures"))}) {
        if (QDir(candidate).exists()) {
            repoTextures = candidate;
            break;
        }
    }
    if (!repoTextures.isEmpty()) {
        Terrain3D::TerrainTextureAtlas diskAtlas;
        diskAtlas.ensureLoaded(repoTextures);
        check(diskAtlas.loadedCount() == 13,
              "all 13 original seamless procedural PNG textures load from disk");
    }

    // Phase 5 deterministic 720p/1080p frame-time benchmark (using SoftwareRenderStats).
    Terrain3D::TerrainMesh benchScene;
    check(Terrain3D::TerrainSceneBuilder::append(
              copernicusBuildResult.sceneMesh, immersiveOverlay, &benchScene, &error),
          "benchmark scene assembles terrain, road and immersive scenery");
    Terrain3D::SoftwareRenderOptions benchOpts;
    benchOpts.usePerspectiveCamera = true;
    benchOpts.enableAtmosphere = true;
    benchOpts.enableTextures = !repoTextures.isEmpty();
    benchOpts.texturePackPath = repoTextures;
    benchOpts.cameraPosition = QVector3D(0.0F, -30.0F, benchScene.minimum.z() + 40.0F);
    benchOpts.cameraTarget = QVector3D(300.0F, 300.0F, benchScene.minimum.z() + 10.0F);
    benchOpts.cameraUp = QVector3D(0.0F, 0.0F, 1.0F);
    Terrain3D::SoftwareRenderScratch benchScratch;
    Terrain3D::SoftwareRenderStats stats720, stats1080;
    const QImage img720 = Terrain3D::SoftwareTerrainRenderer::render(
        benchScene, QSize(1280, 720), benchOpts, &benchScratch, &stats720);
    const QImage img1080 = Terrain3D::SoftwareTerrainRenderer::render(
        benchScene, QSize(1920, 1080), benchOpts, &benchScratch, &stats1080);
    check(!img720.isNull() && !img1080.isNull() &&
          stats720.totalTriangles > 0 && stats1080.totalTriangles > 0,
          "720p and 1080p software renderer benchmark frames succeed");
    qInfo().noquote() << QStringLiteral("[TERRAIN-BENCH] 720p: %1 ms | tris=%2 culled=%3 raster=%4 | 1080p: %5 ms | tris=%6 culled=%7 raster=%8")
        .arg(stats720.renderTimeMs).arg(stats720.totalTriangles).arg(stats720.frustumCulledTriangles).arg(stats720.rasterizedTriangles)
        .arg(stats1080.renderTimeMs).arg(stats1080.totalTriangles).arg(stats1080.frustumCulledTriangles).arg(stats1080.rasterizedTriangles);

    // Iteration 9: adaptive terrain stride, Catmull-Rom curve subdivision anchored
    // to rendered terrain, adjacent OSM streets + roundabouts, building-vs-road
    // collision avoidance, foundation-skirted buildings on slopes, subdivided
    // draped field polygons, tree clearance from streets/buildings, and textured
    // near-plane clipping (no flat solid walls/slabs).
    {
        // 1) Adaptive terrain stride: 0 picks 1 on small raster and >1 on oversized raster.
        Terrain3D::TerrainRouteBuildOptions autoSmallOpts;
        autoSmallOpts.terrainSampleStride = 0;
        Terrain3D::TerrainRouteBuildResult autoSmallResult;
        check(Terrain3D::TerrainRouteProcessor::buildFromRaster(
                  copernicusRoute, completeCopernicusRaster, autoSmallOpts,
                  &autoSmallResult, &error) &&
              autoSmallResult.terrainMesh.sourceGrid.sampleStride == 1,
              "adaptive terrain stride selects 1 for small route rasters");

        Terrain3D::ElevationRaster bigDem;
        bigDem.width = 800;
        bigDem.height = 800;
        bigDem.projection = Terrain3D::ElevationRasterProjection::Geographic;
        bigDem.westLongitude = 14.0;
        bigDem.eastLongitude = 14.02;
        bigDem.southLatitude = 49.98;
        bigDem.northLatitude = 50.00;
        bigDem.pixelSpacingMeters = 3.0;
        bigDem.pixelSpacingXmeters = 3.0;
        bigDem.pixelSpacingYmeters = 3.0;
        bigDem.elevationsMeters.fill(100.0F, 800 * 800);
        bigDem.validSamples.fill(1, 800 * 800);
        Terrain3D::TerrainRouteBuildResult autoBigResult;
        check(Terrain3D::TerrainRouteProcessor::buildFromRaster(
                  copernicusRoute, bigDem, autoSmallOpts,
                  &autoBigResult, &error) &&
              autoBigResult.terrainMesh.sourceGrid.sampleStride > 1,
              "adaptive terrain stride scales up cleanly for oversized rasters");

        // 2) Catmull-Rom curve subdivision keeps RoadGeometry valid and anchored above terrain.
        Terrain3D::RoadGeometryOptions curveOpts = twoWayOpts;
        curveOpts.subdivideCurves = true;
        curveOpts.curveSampleSpacingMeters = 4.0;
        curveOpts.roadLiftMeters = 0.22;
        Terrain3D::RoadGeometry curveRoad;
        check(Terrain3D::RoadGeometryBuilder::build(
                  detailRoadRoute, roadTerrain, curveOpts, &curveRoad, &error,
                  &autoSmallResult.terrainMesh) &&
              curveRoad.isValid() &&
              curveRoad.triangleCount() > twoWayRoad.triangleCount() * 3,
              "Catmull-Rom road subdivision generates smooth high-density curves and stays valid");

        // 3) Adjacent OSM streets, roundabout + grassy island, road-colliding
        // building skip, foundation-skirted sloped house, and tree clearance.
        Terrain3D::ElevationRaster slopeDem;
        slopeDem.width = 9;
        slopeDem.height = 9;
        slopeDem.projection = Terrain3D::ElevationRasterProjection::Geographic;
        slopeDem.westLongitude = 14.000;
        slopeDem.eastLongitude = 14.020;
        slopeDem.southLatitude = 49.980;
        slopeDem.northLatitude = 50.000;
        slopeDem.pixelSpacingMeters = 180.0;
        slopeDem.pixelSpacingXmeters = 180.0;
        slopeDem.pixelSpacingYmeters = 180.0;
        slopeDem.elevationsMeters.resize(81);
        slopeDem.validSamples.fill(1, 81);
        for (int row = 0; row < 9; ++row) {
            for (int col = 0; col < 9; ++col) {
                // Smooth hillside + central valley dip to catch floating polygons.
                float z = 100.0F + col * 6.0F;
                if (row >= 3 && row <= 5 && col >= 3 && col <= 5) z -= 18.0F;
                slopeDem.elevationsMeters[row * 9 + col] = z;
            }
        }
        Terrain3D::TerrainMesh slopeTerrain;
        check(Terrain3D::TerrainMeshBuilder::buildInRouteFrame(
                  slopeDem, copernicusRoute, 1.0, 1, &slopeTerrain, &error),
              "sloped valley terrain mesh builds for Iteration 9 checks");

        Terrain3D::OsmFeatureSet townFeatures;
        townFeatures.parsedSuccessfully = true;

        // Adjacent residential street running east of route.
        Terrain3D::OsmFeature adjStreet;
        adjStreet.osmId = 9001;
        adjStreet.type = Terrain3D::OsmFeatureType::RoadMetadata;
        adjStreet.closed = false;
        adjStreet.points = {{49.989, 14.012}, {49.992, 14.012}};
        adjStreet.tags.insert(QStringLiteral("highway"), QStringLiteral("residential"));
        townFeatures.features.append(adjStreet);

        // Roundabout ring (8-node closed polygon, radius ~18 m).
        Terrain3D::OsmFeature roundabout;
        roundabout.osmId = 9002;
        roundabout.type = Terrain3D::OsmFeatureType::RoadMetadata;
        roundabout.closed = true;
        for (int k = 0; k < 8; ++k) {
            const double ang = (2.0 * M_PI * k) / 8.0;
            roundabout.points.append({49.991 + std::sin(ang) * 0.00016,
                                      14.0135 + std::cos(ang) * 0.00025});
        }
        roundabout.tags.insert(QStringLiteral("junction"), QStringLiteral("roundabout"));
        roundabout.tags.insert(QStringLiteral("highway"), QStringLiteral("tertiary"));
        townFeatures.features.append(roundabout);

        // Building overlapping the hero GPX road (MUST be skipped).
        Terrain3D::OsmFeature badBldg;
        badBldg.osmId = 9003;
        badBldg.type = Terrain3D::OsmFeatureType::Building;
        badBldg.closed = true;
        badBldg.heightMeters = 8.0;
        badBldg.points = {{49.98995, 14.00995}, {49.98995, 14.01015},
                          {49.99015, 14.01015}, {49.99015, 14.00995}};
        townFeatures.features.append(badBldg);

        // Valid building sitting on the sloped hillside (MUST have deep foundation skirt).
        Terrain3D::OsmFeature goodBldg;
        goodBldg.osmId = 9004;
        goodBldg.type = Terrain3D::OsmFeatureType::Building;
        goodBldg.closed = true;
        goodBldg.heightMeters = 9.0;
        goodBldg.points = {{49.9905, 14.0145}, {49.9905, 14.0149},
                           {49.9908, 14.0149}, {49.9908, 14.0145}};
        townFeatures.features.append(goodBldg);

        // Large field spanning across the valley dip (MUST subdivide and dip into valley).
        Terrain3D::OsmFeature valleyField;
        valleyField.osmId = 9005;
        valleyField.type = Terrain3D::OsmFeatureType::Vegetation;
        valleyField.closed = true;
        valleyField.points = {{49.988, 14.008}, {49.988, 14.012},
                              {49.992, 14.012}, {49.992, 14.008}};
        valleyField.tags.insert(QStringLiteral("landuse"), QStringLiteral("farmland"));
        townFeatures.features.append(valleyField);

        // Forest surrounding the adjacent street & valid house.
        Terrain3D::OsmFeature townForest;
        townForest.osmId = 9006;
        townForest.type = Terrain3D::OsmFeatureType::Vegetation;
        townForest.closed = true;
        townForest.points = {{49.9895, 14.0115}, {49.9895, 14.0155},
                             {49.9925, 14.0155}, {49.9925, 14.0115}};
        townForest.tags.insert(QStringLiteral("landuse"), QStringLiteral("forest"));
        townFeatures.features.append(townForest);

        Terrain3D::TerrainMesh townOverlay;
        Terrain3D::OsmSceneBuildDiagnostics townDiag;
        check(Terrain3D::OsmSceneBuilder::build(
                  townFeatures, slopeDem, copernicusRoute, &townOverlay,
                  &townDiag, &error, &slopeTerrain) &&
              townOverlay.isValid(),
              "Iteration 9 town scene builds cleanly with streets, roundabout, buildings, field and forest");
        check(townDiag.adjacentStreets == 1 && townDiag.roundabouts == 1,
              "adjacent OSM street and roundabout are rendered");
        check(townDiag.skippedRoadCollidingBuildings == 1 && townDiag.buildings == 1,
              "building overlapping GPX road is skipped while clear building is retained");

        // Verify foundation skirt extends well below min ground on sloped hillside.
        float minBldgZ = std::numeric_limits<float>::max();
        float minFieldZ = std::numeric_limits<float>::max();
        int fieldTris = 0;
        for (qsizetype t = 0; t < townOverlay.triangleCount(); ++t) {
            const auto mat = static_cast<Terrain3D::MeshMaterial>(townOverlay.triangleMaterials.at(t));
            for (int c = 0; c < 3; ++c) {
                const float vz = townOverlay.vertices.at(townOverlay.indices.at(t * 3 + c)).z();
                if (mat == Terrain3D::MeshMaterial::Rock ||
                    mat == Terrain3D::MeshMaterial::Building ||
                    mat == Terrain3D::MeshMaterial::BuildingCream ||
                    mat == Terrain3D::MeshMaterial::BuildingPeach ||
                    mat == Terrain3D::MeshMaterial::BuildingSage ||
                    mat == Terrain3D::MeshMaterial::BuildingOchre) minBldgZ = qMin(minBldgZ, vz);
                if (mat == Terrain3D::MeshMaterial::Field) minFieldZ = qMin(minFieldZ, vz);
            }
            if (mat == Terrain3D::MeshMaterial::Field) ++fieldTris;
        }
        check(minBldgZ < slopeTerrain.maximum.z() - 3.0F && fieldTris >= 32 && minFieldZ < 110.0F,
              "buildings include deep foundation skirts and large fields subdivide into valley dips");

        // Verify no tree trunk is placed right on top of the adjacent street centerline (lon 14.012).
        const double originLat = copernicusRoute.points.constFirst().latitude;
        const double originLon = copernicusRoute.points.constFirst().longitude;
        const double adjStreetX = 6371008.8 * std::cos(qDegreesToRadians(originLat)) *
                                  qDegreesToRadians(14.012 - originLon);
        bool treeOnStreet = false;
        for (qsizetype t = 0; t < townOverlay.triangleCount(); ++t) {
            if (townOverlay.triangleMaterials.at(t) !=
                static_cast<quint8>(Terrain3D::MeshMaterial::TreeTrunk)) continue;
            const QVector3D v0 = townOverlay.vertices.at(townOverlay.indices.at(t * 3));
            if (qAbs(v0.x() - adjStreetX) < 2.2) treeOnStreet = true;
        }
        check(!treeOnStreet, "forest trees keep clearance from adjacent OSM streets");

        // 4) Textured near-plane clipping preserves texture detail (not flat single RGB).
        if (!repoTextures.isEmpty()) {
            Terrain3D::TerrainMesh clipQuad;
            clipQuad.vertices = {
                QVector3D(-25.0F, -2.0F, -5.0F),
                QVector3D(25.0F, -2.0F, -5.0F),
                QVector3D(0.0F, 60.0F, -5.0F)
            };
            clipQuad.indices = {0, 1, 2};
            clipQuad.triangleMaterials = {static_cast<quint8>(Terrain3D::MeshMaterial::Road)};
            clipQuad.minimum = QVector3D(-25.0F, -2.0F, -5.0F);
            clipQuad.maximum = QVector3D(25.0F, 60.0F, -5.0F);
            Terrain3D::SoftwareRenderOptions clipOpts;
            clipOpts.usePerspectiveCamera = true;
            clipOpts.enableTextures = true;
            clipOpts.texturePackPath = repoTextures;
            clipOpts.enableAtmosphere = false;
            clipOpts.background = QColor(0, 0, 255);
            clipOpts.cameraPosition = QVector3D(0.0F, 0.0F, 0.0F);
            clipOpts.cameraTarget = QVector3D(0.0F, 30.0F, -5.0F);
            clipOpts.cameraUp = QVector3D(0.0F, 0.0F, 1.0F);
            Terrain3D::SoftwareRenderStats clipStats;
            const QImage clipImg = Terrain3D::SoftwareTerrainRenderer::render(
                clipQuad, QSize(160, 120), clipOpts, nullptr, &clipStats);
            QSet<QRgb> uniqueSurfaceColors;
            for (int y = 40; y < 115; ++y) {
                for (int x = 30; x < 130; ++x) {
                    const QRgb px = clipImg.pixel(x, y);
                    if (px != QColor(0, 0, 255).rgba()) uniqueSurfaceColors.insert(px);
                }
            }
            check(clipStats.nearPlaneClips == 1 && uniqueSurfaceColors.size() > 8,
                  "textured near-plane clipped triangles retain bilinear perspective-correct texture detail");
        }

        // Iteration 10 checks: exact barycentric triangle sampling, side-slope
        // road edge grounding, richer fluted/multi-lobe trees rooted deeply on
        // slopes, stone plinth + overhanging gabled/hipped buildings + chimney,
        // and angled facade UV texture rendering without flying artefacts.
        {
            // A) Exact triangle sampling matches the shorter-diagonal terrain surface.
            Terrain3D::ElevationRaster saddleDem;
            saddleDem.width = 3;
            saddleDem.height = 3;
            saddleDem.projection = Terrain3D::ElevationRasterProjection::Geographic;
            saddleDem.westLongitude = 14.0;
            saddleDem.eastLongitude = 14.004;
            saddleDem.southLatitude = 50.0;
            saddleDem.northLatitude = 50.004;
            saddleDem.pixelSpacingMeters = 150.0;
            saddleDem.pixelSpacingXmeters = 150.0;
            saddleDem.pixelSpacingYmeters = 150.0;
            saddleDem.validSamples.fill(1, 9);
            saddleDem.elevationsMeters = {
                100.0F, 120.0F, 100.0F,
                100.0F, 100.0F, 120.0F,
                120.0F, 100.0F, 100.0F
            };
            Terrain3D::TerrainMesh saddleMesh;
            check(Terrain3D::TerrainMeshBuilder::build(saddleDem, 1.0, 1, &saddleMesh, &error),
                  "saddle terrain builds for exact barycentric sampling check");
            // Pick a point strictly on the first triangle of cell (0,0) and verify exact planar Z.
            const QVector3D &pA = saddleMesh.sourceGrid.gridPositions.at(0);
            const QVector3D &pB = saddleMesh.sourceGrid.gridPositions.at(1);
            const QVector3D &pC = saddleMesh.sourceGrid.gridPositions.at(3);
            const QVector3D &pD = saddleMesh.sourceGrid.gridPositions.at(4);
            const float diagBC = (pB - pC).lengthSquared();
            const float diagAD = (pA - pD).lengthSquared();
            const QVector3D samplePt = (diagBC <= diagAD)
                ? (pA * 0.5F + pB * 0.25F + pC * 0.25F)
                : (pA * 0.5F + pC * 0.25F + pD * 0.25F);
            float sampledZ = 0.0F;
            check(Terrain3D::TerrainMesh::sampleTerrainSurfaceZ(
                      &saddleMesh, samplePt.x(), samplePt.y(), &sampledZ) &&
                  qAbs(sampledZ - samplePt.z()) < 0.02F,
                  "sampleTerrainSurfaceZ matches exact rendered terrain triangle plane");

            // B) Road left and right edges are strictly horizontal at every
            //    cross-section station and never dive beneath terrain (lower
            //    side is supported by sloped embankment mass).
            Terrain3D::RoadGeometryOptions slopeRoadOpts = twoWayOpts;
            slopeRoadOpts.subdivideCurves = true;
            slopeRoadOpts.curveSampleSpacingMeters = 2.5;
            slopeRoadOpts.roadLiftMeters = 0.26;
            Terrain3D::RoadGeometry slopeRoad;
            check(Terrain3D::RoadGeometryBuilder::build(
                      copernicusRoute, slopeDem, slopeRoadOpts, &slopeRoad, &error,
                      &slopeTerrain) &&
                  slopeRoad.isValid(),
                  "centripetal Catmull-Rom road builds cleanly on steep cross-slope terrain");
            bool roadEdgesLevelAndClear = true;
            for (int v = 0; v + 1 < slopeRoad.vertices.size(); v += 2) {
                const QVector3D &lv = slopeRoad.vertices.at(v);
                const QVector3D &rv = slopeRoad.vertices.at(v + 1);
                if (qAbs(lv.z() - rv.z()) > 1e-3F) {
                    roadEdgesLevelAndClear = false;
                    break;
                }
                float ltz = 0.0F, rtz = 0.0F;
                if (Terrain3D::TerrainMesh::sampleTerrainSurfaceZ(&slopeTerrain, lv.x(), lv.y(), &ltz) &&
                    lv.z() - ltz < 0.15F) {
                    roadEdgesLevelAndClear = false;
                    break;
                }
                if (Terrain3D::TerrainMesh::sampleTerrainSurfaceZ(&slopeTerrain, rv.x(), rv.y(), &rtz) &&
                    rv.z() - rtz < 0.15F) {
                    roadEdgesLevelAndClear = false;
                    break;
                }
            }
            check(roadEdgesLevelAndClear,
                  "road cross-sections stay strictly horizontal and never dive underground on side-slopes");

            // C) Rich buildings (stone plinth + belt + cornice + varied facades)
            //    & rich deeply rooted fluted conifers / multi-lobe broadleaf trees.
            int bldgRockTris = 0;
            int treeTrunkTris = 0;
            int treeFoliageTris = 0;
            for (qsizetype t = 0; t < townOverlay.triangleCount(); ++t) {
                const auto mat = static_cast<Terrain3D::MeshMaterial>(townOverlay.triangleMaterials.at(t));
                if (mat == Terrain3D::MeshMaterial::Rock) ++bldgRockTris;
                else if (mat == Terrain3D::MeshMaterial::TreeTrunk) ++treeTrunkTris;
                else if (mat == Terrain3D::MeshMaterial::TreeConifer ||
                         mat == Terrain3D::MeshMaterial::TreeBroadleaf) ++treeFoliageTris;
            }
            check(bldgRockTris >= 8 && townDiag.forestTrees > 0 &&
                  treeTrunkTris >= townDiag.forestTrees * 14 &&
                  treeFoliageTris >= townDiag.forestTrees * 80,
                  "buildings emit stone plinth/chimney rock geometry and trees emit rich multi-tier/multi-lobe foliage");

            // Verify smooth 2x terrain upsampling quadruples polygon density on coarse DEMs.
            Terrain3D::ElevationRaster coarseUpsampleDem;
            coarseUpsampleDem.width = 12;
            coarseUpsampleDem.height = 12;
            coarseUpsampleDem.projection = Terrain3D::ElevationRasterProjection::Geographic;
            coarseUpsampleDem.westLongitude = 14.000;
            coarseUpsampleDem.eastLongitude = 14.020;
            coarseUpsampleDem.southLatitude = 49.980;
            coarseUpsampleDem.northLatitude = 50.000;
            coarseUpsampleDem.pixelSpacingMeters = 30.0;
            coarseUpsampleDem.pixelSpacingXmeters = 30.0;
            coarseUpsampleDem.pixelSpacingYmeters = 30.0;
            coarseUpsampleDem.elevationsMeters.resize(144);
            coarseUpsampleDem.validSamples.fill(1, 144);
            for (int r = 0; r < 12; ++r)
                for (int c = 0; c < 12; ++c)
                    coarseUpsampleDem.elevationsMeters[r * 12 + c] =
                        static_cast<float>(100.0 + c * 4.0 + std::sin(r * 0.5) * 6.0);
            Terrain3D::TerrainRouteBuildOptions upsampleOpts;
            upsampleOpts.terrainSampleStride = 0;
            Terrain3D::TerrainRouteBuildResult upsampleRes;
            check(Terrain3D::TerrainRouteProcessor::buildFromRaster(
                      copernicusRoute, coarseUpsampleDem, upsampleOpts, &upsampleRes, &error) &&
                  upsampleRes.terrainMesh.sourceGrid.width == 23 &&
                  upsampleRes.terrainMesh.sourceGrid.height == 23 &&
                  upsampleRes.terrainMesh.triangleCount() == 22 * 22 * 2,
                  "adaptive terrain builder applies smooth 2x Catmull-Rom upsampling on coarse DEMs");

            // Verify Copernicus DSM canopy height spike infers procedural trees distinctly.
            Terrain3D::ElevationRaster canopyDem = slopeDem;
            canopyDem.elevationsMeters[6 * 9 + 2] = 120.0F; // +14 m canopy spike far from road/buildings
            Terrain3D::OsmFeatureSet emptyFeatures;
            emptyFeatures.parsedSuccessfully = true;
            Terrain3D::TerrainMesh canopyOverlay;
            Terrain3D::OsmSceneBuildDiagnostics canopyDiag;
            check(Terrain3D::OsmSceneBuilder::build(
                      emptyFeatures, canopyDem, copernicusRoute, &canopyOverlay,
                      &canopyDiag, &error, &slopeTerrain) &&
                  canopyDiag.dsmInferredTrees > 0,
                  "DSM canopy heuristic adds inferred trees on elevated non-building spikes");

            // Verify textured atlas loads tree bark + conifer + broadleaf onto materials.
            if (!repoTextures.isEmpty()) {
                Terrain3D::TerrainTextureAtlas richAtlas;
                richAtlas.ensureLoaded(repoTextures);
                check(richAtlas.forMaterial(Terrain3D::MeshMaterial::TreeTrunk, false) != nullptr &&
                      richAtlas.forMaterial(Terrain3D::MeshMaterial::TreeConifer, false) != nullptr &&
                      richAtlas.forMaterial(Terrain3D::MeshMaterial::TreeBroadleaf, false) != nullptr &&
                      richAtlas.forMaterial(Terrain3D::MeshMaterial::Bush, false) != nullptr,
                      "texture atlas binds bark and foliage textures to tree and bush materials");
            }
        }
    }

    // Verify shared console log-level parser & line filter rank helper.
    {
        LogLevel lvl = LogLevel::Off;
        QString canon;
        check(parseLogLevel(QStringLiteral("dbg"), &lvl, &canon) &&
              lvl == LogLevel::Debug && canon == QStringLiteral("DEBUG"),
              "log level alias dbg parses case-insensitively to DEBUG");
        check(parseLogLevel(QStringLiteral("Warning"), &lvl, &canon) &&
              lvl == LogLevel::Warn && canon == QStringLiteral("WARN"),
              "log level alias Warning parses case-insensitively to WARN");
        check(!parseLogLevel(QStringLiteral("verbose"), &lvl, &canon),
              "unknown log level is rejected");
        int rank = -1;
        check(parseLogLineLevelRank(QStringLiteral("2026-12-24 22:00:00.000 [DBG ] hi"), &rank) &&
              rank == static_cast<int>(LogLevel::Debug),
              "log line rank parser recognizes [DBG ]");
        check(parseLogLineLevelRank(QStringLiteral("2026-12-24 22:00:00.000 [WARN] hi"), &rank) &&
              rank == static_cast<int>(LogLevel::Warn),
              "log line rank parser recognizes [WARN]");
    }

    // Verify camera follows route polyline around sharp 90-degree bends instead
    // of swinging tangentially off the road over embankments.
    {
        GpxRoute bendRoute;
        bendRoute.name = QStringLiteral("Bend");
        bendRoute.hasElevation = true;
        bendRoute.distanceMeters = 120.0;
        RoutePoint b0, b1, b2;
        b0.latitude = 50.0; b0.longitude = 12.0; b0.elevationMeters = 650.0; b0.filteredElevationMeters = 650.0;
        b0.hasElevation = true; b0.distanceMeters = 0.0; b0.trackSegment = 0;
        b1.latitude = 50.0 + 60.0 / 111195.0; b1.longitude = 12.0; b1.elevationMeters = 650.0; b1.filteredElevationMeters = 650.0;
        b1.hasElevation = true; b1.distanceMeters = 60.0; b1.trackSegment = 0;
        b2.latitude = b1.latitude; b2.longitude = 12.0 + 60.0 / 71500.0; b2.elevationMeters = 650.0; b2.filteredElevationMeters = 650.0;
        b2.hasElevation = true; b2.distanceMeters = 120.0; b2.trackSegment = 0;
        bendRoute.points = {b0, b1, b2};
        Terrain3D::TerrainCameraSettings bendCfg;
        bendCfg.followDistanceMeters = 12.0;
        bendCfg.lookAheadMeters = 20.0;
        Terrain3D::TerrainCameraPose bendPose;
        check(Terrain3D::TerrainCameraController::poseForRoute(bendRoute, 60.0, bendCfg, &bendPose, &error),
              "camera pose succeeds at 90-degree bend");
        // Incoming segment lies along x = 0; following the polyline keeps camera centered near x = 0.
        check(qAbs(bendPose.position.x()) < 1.0F && bendPose.position.y() < 60.0F,
              "camera stays on the incoming road centerline instead of swinging off a bend");
    }

    // Verify leisure=park multipolygons are parsed and populated with trees.
    {
        const QByteArray parkJson = R"({
            "elements": [
                {"type":"node","id":1,"lat":50.0000,"lon":12.0000},
                {"type":"node","id":2,"lat":50.0000,"lon":12.0010},
                {"type":"node","id":3,"lat":50.0008,"lon":12.0010},
                {"type":"node","id":4,"lat":50.0008,"lon":12.0000},
                {"type":"way","id":10,"nodes":[1,2,3,4,1]},
                {"type":"relation","id":20,"tags":{"type":"multipolygon","leisure":"park"},
                 "members":[{"type":"way","ref":10,"role":"outer"}]}
            ]
        })";
        Terrain3D::OsmFeatureSet parkSet;
        check(Terrain3D::OsmFeatureParser::parse(parkJson, &parkSet, &error) &&
              parkSet.assembledMultipolygons == 1 && parkSet.features.size() == 1 &&
              parkSet.features.constFirst().type == Terrain3D::OsmFeatureType::Vegetation,
              "OSM parser assembles leisure=park multipolygon relations as vegetation");
    }

    // Verify road builder handles duplicate consecutive points and 180-degree
    // out-and-back folds cleanly without failing with a degenerate segment error.
    {
        Terrain3D::ElevationRaster flatDem;
        flatDem.width = 4;
        flatDem.height = 4;
        flatDem.projection = Terrain3D::ElevationRasterProjection::Geographic;
        flatDem.westLongitude = 12.23;
        flatDem.eastLongitude = 12.26;
        flatDem.southLatitude = 50.21;
        flatDem.northLatitude = 50.23;
        flatDem.pixelSpacingMeters = 30.0;
        flatDem.pixelSpacingXmeters = 30.0;
        flatDem.pixelSpacingYmeters = 30.0;
        flatDem.elevationsMeters.fill(620.0F, 16);
        flatDem.validSamples.fill(1, 16);

        GpxRoute dupRoute;
        dupRoute.name = QStringLiteral("Duplicates and Fold");
        dupRoute.hasElevation = true;
        auto mkPt = [](double lat, double lon, double dist) {
            RoutePoint p;
            p.latitude = lat; p.longitude = lon;
            p.elevationMeters = 620.0; p.filteredElevationMeters = 620.0;
            p.hasElevation = true; p.distanceMeters = dist; p.trackSegment = 0;
            return p;
        };
        dupRoute.points = {
            mkPt(50.2180, 12.2400, 0.0),
            mkPt(50.2200, 12.2440, 360.0),
            mkPt(50.2200, 12.2440, 360.0),
            mkPt(50.2200, 12.2440, 360.0),
            mkPt(50.2210, 12.2460, 540.0),
            mkPt(50.2200, 12.2440, 720.0)
        };
        dupRoute.distanceMeters = 720.0;
        Terrain3D::RoadGeometryOptions dupOpts;
        dupOpts.subdivideCurves = true;
        Terrain3D::RoadGeometry dupRoad;
        check(Terrain3D::RoadGeometryBuilder::build(dupRoute, flatDem, dupOpts, &dupRoad, &error) &&
              dupRoad.isValid(),
              "road builder collapses consecutive duplicate GPX points and handles out-and-back folds");

        // Verify short bridges stay level with the road (never elevated +2.5 m),
        // emit curb + railing ("zábradlí") rock geometry, and nearby streams
        // receive riparian trees.
        Terrain3D::OsmFeatureSet bridgeSet;
        bridgeSet.parsedSuccessfully = true;
        Terrain3D::OsmFeature shortBridge;
        shortBridge.osmId = 8001;
        shortBridge.type = Terrain3D::OsmFeatureType::BridgeOrTunnel;
        shortBridge.points = {{50.2200, 12.2439}, {50.2200, 12.2442}};
        shortBridge.tags.insert(QStringLiteral("bridge"), QStringLiteral("yes"));
        bridgeSet.features.append(shortBridge);
        Terrain3D::OsmFeature creek;
        creek.osmId = 8002;
        creek.type = Terrain3D::OsmFeatureType::Water;
        creek.points = {{50.2190, 12.24405}, {50.2210, 12.24405}};
        creek.tags.insert(QStringLiteral("waterway"), QStringLiteral("stream"));
        bridgeSet.features.append(creek);

        Terrain3D::TerrainMesh bridgeMesh;
        Terrain3D::OsmSceneBuildDiagnostics bridgeDiag;
        check(Terrain3D::OsmSceneBuilder::build(
                  bridgeSet, flatDem, dupRoute, &bridgeMesh, &bridgeDiag, &error) &&
              bridgeDiag.bridges == 1 && bridgeDiag.forestTrees > 0,
              "short bridge builds with riparian creek trees");
        float maxRoadZ = -1e9F;
        int rockTris = 0;
        for (qsizetype t = 0; t + 2 < bridgeMesh.indices.size(); t += 3) {
            const auto mat = static_cast<Terrain3D::MeshMaterial>(bridgeMesh.triangleMaterials.at(t / 3));
            if (mat == Terrain3D::MeshMaterial::Road) {
                for (int k = 0; k < 3; ++k)
                    maxRoadZ = qMax(maxRoadZ, bridgeMesh.vertices.at(bridgeMesh.indices.at(t + k)).z());
            } else if (mat == Terrain3D::MeshMaterial::Rock) {
                ++rockTris;
            }
        }
        check(maxRoadZ < 621.0F && rockTris >= 80,
              "bridge deck stays level with road and includes curbs and railings");

        // Verify trees in a forest overlapping a water polygon never spawn inside the water.
        Terrain3D::OsmFeatureSet forestWaterSet;
        forestWaterSet.parsedSuccessfully = true;
        Terrain3D::OsmFeature bigForest;
        bigForest.osmId = 9001;
        bigForest.type = Terrain3D::OsmFeatureType::Vegetation;
        bigForest.closed = true;
        bigForest.points = {{50.2185, 12.2410}, {50.2185, 12.2435}, {50.2205, 12.2435}, {50.2205, 12.2410}};
        bigForest.tags.insert(QStringLiteral("landuse"), QStringLiteral("forest"));
        forestWaterSet.features.append(bigForest);
        Terrain3D::OsmFeature lake;
        lake.osmId = 9002;
        lake.type = Terrain3D::OsmFeatureType::Water;
        lake.closed = true;
        lake.points = {{50.2190, 12.2416}, {50.2190, 12.2429}, {50.2200, 12.2429}, {50.2200, 12.2416}};
        lake.tags.insert(QStringLiteral("natural"), QStringLiteral("water"));
        forestWaterSet.features.append(lake);
        // Mapped tree node placed directly inside lake must also be rejected once water is pre-collected.
        Terrain3D::TerrainMesh forestWaterMesh;
        Terrain3D::OsmSceneBuildDiagnostics forestWaterDiag;
        check(Terrain3D::OsmSceneBuilder::build(
                  forestWaterSet, flatDem, dupRoute, &forestWaterMesh, &forestWaterDiag, &error) &&
              forestWaterDiag.forestTrees > 25,
              "dense forest populates around overlapping lake");
        // Verify zero TreeTrunk vertices sit inside the interior of the lake.
        const double origLatW = dupRoute.points.constFirst().latitude;
        const double origLonW = dupRoute.points.constFirst().longitude;
        const double cosW = std::cos(qDegreesToRadians(origLatW));
        auto toLW = [&](double la, double lo) {
            return QVector2D(static_cast<float>(6371008.8 * cosW * qDegreesToRadians(lo - origLonW)),
                             static_cast<float>(6371008.8 * qDegreesToRadians(la - origLatW)));
        };
        const QVector2D lMin = toLW(50.21905, 12.24165);
        const QVector2D lMax = toLW(50.21995, 12.24285);
        int trunksInLake = 0;
        for (qsizetype t = 0; t + 2 < forestWaterMesh.indices.size(); t += 3) {
            if (static_cast<Terrain3D::MeshMaterial>(forestWaterMesh.triangleMaterials.at(t / 3)) !=
                Terrain3D::MeshMaterial::TreeTrunk) continue;
            const QVector3D &v = forestWaterMesh.vertices.at(forestWaterMesh.indices.at(t));
            if (v.x() > lMin.x() && v.x() < lMax.x() && v.y() > lMin.y() && v.y() < lMax.y())
                ++trunksInLake;
        }
        check(trunksInLake == 0, "no forest tree trunks spawn inside water polygons");

        Terrain3D::SoftwareRenderOptions fovCheck;
        check(fovCheck.fieldOfViewDegrees >= 68.0, "default renderer FOV is widened for cyclist view");

        // Verify adaptive quality stays at full 100% resolution for ~60 ms frames
        // instead of aggressively downscaling into pixelated frames.
        Terrain3D::AdaptiveRenderQualityController mildLoad;
        for (int i = 0; i < 6; ++i) mildLoad.observeFrame(60);
        check(qAbs(mildLoad.resolutionScale() - 1.0) < 1e-6,
              "adaptive render quality keeps full resolution at 60 ms frames");

        // Verify road depth bias keeps road rendered on top of coplanar/slightly raised field.
        Terrain3D::TerrainMesh overlapMesh;
        overlapMesh.vertices = {
            {-10.0F, -10.0F, 0.0F}, {10.0F, -10.0F, 0.0F}, {10.0F, 10.0F, 0.0F}, {-10.0F, 10.0F, 0.0F},
            {-10.0F, -10.0F, 0.02F}, {10.0F, -10.0F, 0.02F}, {10.0F, 10.0F, 0.02F}, {-10.0F, 10.0F, 0.02F}
        };
        overlapMesh.indices = {0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7};
        overlapMesh.triangleMaterials = {
            static_cast<quint8>(Terrain3D::MeshMaterial::Road),
            static_cast<quint8>(Terrain3D::MeshMaterial::Road),
            static_cast<quint8>(Terrain3D::MeshMaterial::Field),
            static_cast<quint8>(Terrain3D::MeshMaterial::Field)
        };
        overlapMesh.minimum = {-10.0F, -10.0F, 0.0F};
        overlapMesh.maximum = {10.0F, 10.0F, 0.02F};
        Terrain3D::SoftwareRenderOptions overlapOpts;
        overlapOpts.usePerspectiveCamera = true;
        overlapOpts.cameraPosition = {0.0F, -12.0F, 6.0F};
        overlapOpts.cameraTarget = {0.0F, 0.0F, 0.0F};
        overlapOpts.roadColor = QColor(70, 70, 74);
        overlapOpts.fieldLowland = QColor(20, 200, 20);
        overlapOpts.fieldHighland = QColor(20, 200, 20);
        const QImage overlapImg = Terrain3D::SoftwareTerrainRenderer::render(
            overlapMesh, QSize(160, 120), overlapOpts);
        const QRgb centerPx = overlapImg.pixel(80, 60);
        check(qRed(centerPx) >= qGreen(centerPx) - 10 &&
                  qAbs(qRed(centerPx) - qBlue(centerPx)) < 20,
              "road renders cleanly on top of coplanar or slightly protruding field");

        // Verify a field polygon straddling the GPX route drops triangles crossing the carriageway.
        Terrain3D::OsmFeatureSet roadFieldSet;
        roadFieldSet.parsedSuccessfully = true;
        Terrain3D::OsmFeature acrossField;
        acrossField.osmId = 9101;
        acrossField.type = Terrain3D::OsmFeatureType::Vegetation;
        acrossField.closed = true;
        acrossField.points = {{50.2180, 12.2380}, {50.2180, 12.2440}, {50.2215, 12.2440}, {50.2215, 12.2380}};
        acrossField.tags.insert(QStringLiteral("landuse"), QStringLiteral("farmland"));
        roadFieldSet.features.append(acrossField);
        Terrain3D::TerrainMesh roadFieldMesh;
        check(Terrain3D::OsmSceneBuilder::build(
                  roadFieldSet, flatDem, dupRoute, &roadFieldMesh, nullptr, &error),
              "field straddling route builds cleanly");
        int fieldTrisOnRoute = 0;
        for (qsizetype t = 0; t + 2 < roadFieldMesh.indices.size(); t += 3) {
            if (static_cast<Terrain3D::MeshMaterial>(roadFieldMesh.triangleMaterials.at(t / 3)) !=
                Terrain3D::MeshMaterial::Field) continue;
            const QVector3D &va = roadFieldMesh.vertices.at(roadFieldMesh.indices.at(t));
            const QVector3D &vb = roadFieldMesh.vertices.at(roadFieldMesh.indices.at(t + 1));
            const QVector3D &vc = roadFieldMesh.vertices.at(roadFieldMesh.indices.at(t + 2));
            const float cx = (va.x() + vb.x() + vc.x()) / 3.0F;
            const float cy = (va.y() + vb.y() + vc.y()) / 3.0F;
            for (const auto &gp : dupRoute.points) {
                const QVector2D lp = toLW(gp.latitude, gp.longitude);
                if (std::hypot(cx - lp.x(), cy - lp.y()) < 2.4F) {
                    ++fieldTrisOnRoute;
                    break;
                }
            }
        }
        check(fieldTrisOnRoute == 0, "no field triangles sit inside the road carriageway");

        // Verify crossing OSM side streets & junction aprons stay cleanly below
        // the hero GPX road deck (never interrupting the lane or edge line).
        Terrain3D::OsmFeatureSet crossSet;
        crossSet.parsedSuccessfully = true;
        Terrain3D::OsmFeature streetA;
        streetA.osmId = 9201;
        streetA.type = Terrain3D::OsmFeatureType::RoadMetadata;
        streetA.points = {{50.2195, 12.2385}, {50.2195, 12.2405}, {50.2195, 12.2425}};
        streetA.tags.insert(QStringLiteral("highway"), QStringLiteral("residential"));
        crossSet.features.append(streetA);
        Terrain3D::OsmFeature streetB;
        streetB.osmId = 9202;
        streetB.type = Terrain3D::OsmFeatureType::RoadMetadata;
        streetB.points = {{50.2185, 12.2405}, {50.2195, 12.2405}, {50.2205, 12.2405}};
        streetB.tags.insert(QStringLiteral("highway"), QStringLiteral("residential"));
        crossSet.features.append(streetB);
        Terrain3D::TerrainMesh crossMesh;
        check(Terrain3D::OsmSceneBuilder::build(
                  crossSet, flatDem, dupRoute, &crossMesh, nullptr, &error),
              "crossing side streets build cleanly");
        float maxCrossRoadZOnHero = -1e9F;
        for (qsizetype t = 0; t + 2 < crossMesh.indices.size(); t += 3) {
            if (static_cast<Terrain3D::MeshMaterial>(crossMesh.triangleMaterials.at(t / 3)) !=
                Terrain3D::MeshMaterial::Road) continue;
            const QVector3D &va = crossMesh.vertices.at(crossMesh.indices.at(t));
            const QVector3D &vb = crossMesh.vertices.at(crossMesh.indices.at(t + 1));
            const QVector3D &vc = crossMesh.vertices.at(crossMesh.indices.at(t + 2));
            const float cx = (va.x() + vb.x() + vc.x()) / 3.0F;
            const float cy = (va.y() + vb.y() + vc.y()) / 3.0F;
            for (const auto &gp : dupRoute.points) {
                const QVector2D lp = toLW(gp.latitude, gp.longitude);
                if (std::hypot(cx - lp.x(), cy - lp.y()) < 2.0F) {
                    maxCrossRoadZOnHero = qMax(maxCrossRoadZOnHero, qMax(va.z(), qMax(vb.z(), vc.z())));
                    break;
                }
            }
        }
        check(maxCrossRoadZOnHero < 620.14F,
              "crossing side streets and aprons stay tucked below the hero road deck");
    }

    // TerrainMeshGpuConverter unit tests (pure QtCore + QtGui, headless safe).
    {
        static_assert(sizeof(Terrain3D::GpuVertex) == 32, "GpuVertex must be 32 bytes");
        Terrain3D::TerrainMeshChunk gpuChunk;
        gpuChunk.column = 2;
        gpuChunk.row = -3;
        gpuChunk.worldOrigin = QVector3D(100.0F, 200.0F, 10.0F);
        gpuChunk.mesh.vertices = {
            // Flat terrain triangle (nz = 1.0)
            {0.0F, 0.0F, 0.0F}, {6.0F, 0.0F, 0.0F}, {0.0F, 6.0F, 0.0F},
            // Steep terrain triangle (normal tilted nearly horizontal -> nz < 0.45 -> SteepRock 255)
            {10.0F, 0.0F, 0.0F}, {10.0F, 4.0F, 0.0F}, {10.0F, 0.0F, 4.0F},
            // Degenerate triangle (zero area -> skipped)
            {20.0F, 0.0F, 0.0F}, {20.0F, 0.0F, 0.0F}, {20.0F, 1.0F, 0.0F},
            // Road triangle (render order 2, rendered after terrain)
            {0.0F, 0.0F, 0.2F}, {6.0F, 0.0F, 0.2F}, {0.0F, 6.0F, 0.2F},
            // Road marking triangle (render order 3, rendered last)
            {0.0F, 0.0F, 0.25F}, {2.0F, 0.0F, 0.25F}, {0.0F, 2.0F, 0.25F}
        };
        // Winding of flat triangle gives +Z normal; test inverted winding too -> converter flips nz >= 0.
        gpuChunk.mesh.indices = {0, 2, 1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14};
        gpuChunk.mesh.triangleMaterials = {
            static_cast<quint8>(Terrain3D::MeshMaterial::Terrain),
            static_cast<quint8>(Terrain3D::MeshMaterial::Terrain),
            static_cast<quint8>(Terrain3D::MeshMaterial::Terrain),
            static_cast<quint8>(Terrain3D::MeshMaterial::Road),
            static_cast<quint8>(Terrain3D::MeshMaterial::RoadMarking)
        };
        gpuChunk.mesh.minimum = QVector3D(0.0F, 0.0F, 0.0F);
        gpuChunk.mesh.maximum = QVector3D(20.0F, 6.0F, 4.0F);

        const Terrain3D::GpuChunkPayload payload = Terrain3D::TerrainMeshGpuConverter::convert(gpuChunk);
        check(payload.isValid(), "GPU chunk converter produces valid payload");
        check(payload.byteSize() == 12 * static_cast<qsizetype>(sizeof(Terrain3D::GpuVertex)),
              "GPU chunk converter skips degenerate triangle and packs 12 vertices");
        const auto *verts = reinterpret_cast<const Terrain3D::GpuVertex *>(
            payload.interleavedVertices.constData());
        bool allNormalsUpward = true;
        for (int i = 0; i < 12; ++i) {
            if (verts[i].nz < 0.0F) allNormalsUpward = false;
        }
        check(allNormalsUpward, "GPU chunk converter ensures upward-facing normals (nz >= 0)");

        bool hasTerrain = false;
        bool hasSteepRock = false;
        int prevOrder = -1;
        bool ordersMonotonic = true;
        for (const auto &batch : payload.batches) {
            const int order = Terrain3D::TerrainMeshGpuConverter::renderOrderForBatch(batch.materialKey);
            if (order < prevOrder) ordersMonotonic = false;
            prevOrder = order;
            if (batch.materialKey == static_cast<quint8>(Terrain3D::MeshMaterial::Terrain)) {
                hasTerrain = true;
                // Check UV scale (28.0 m) using worldOrigin offset (100, 200).
                const Terrain3D::GpuVertex &v0 = verts[batch.firstVertex];
                check(std::abs(v0.u - (100.0F / 28.0F)) < 1e-4F &&
                          std::abs(v0.v - (200.0F / 28.0F)) < 1e-4F,
                      "GPU chunk converter computes world-space tiled UVs");
            }
            if (batch.materialKey == Terrain3D::TerrainMeshGpuConverter::SteepRockBatchKey) {
                hasSteepRock = true;
                check(Terrain3D::TerrainMeshGpuConverter::isRockBatch(batch.materialKey),
                      "steep rock batch key 255 is classified as rock");
            }
        }
        check(hasTerrain && hasSteepRock,
              "GPU chunk converter splits steep terrain triangles into rock batch 255");
        check(ordersMonotonic,
              "GPU chunk converter sorts batches by render order (terrain before road before markings)");

        check(Terrain3D::TerrainMeshGpuConverter::depthPullForBatch(
                  static_cast<quint8>(Terrain3D::MeshMaterial::RoadMarking)) >
                  Terrain3D::TerrainMeshGpuConverter::depthPullForBatch(
                      static_cast<quint8>(Terrain3D::MeshMaterial::Road)) &&
              Terrain3D::TerrainMeshGpuConverter::depthPullForBatch(
                  static_cast<quint8>(Terrain3D::MeshMaterial::Road)) >
                  Terrain3D::TerrainMeshGpuConverter::depthPullForBatch(
                      static_cast<quint8>(Terrain3D::MeshMaterial::RoadShoulder)) &&
              Terrain3D::TerrainMeshGpuConverter::depthPullForBatch(
                  static_cast<quint8>(Terrain3D::MeshMaterial::RoadShoulder)) >
                  Terrain3D::TerrainMeshGpuConverter::depthPullForBatch(
                      static_cast<quint8>(Terrain3D::MeshMaterial::RoadDitch)) &&
              Terrain3D::TerrainMeshGpuConverter::depthPullForBatch(
                  static_cast<quint8>(Terrain3D::MeshMaterial::RoadDitch)) >
                  Terrain3D::TerrainMeshGpuConverter::depthPullForBatch(
                      static_cast<quint8>(Terrain3D::MeshMaterial::Vegetation)) &&
              Terrain3D::TerrainMeshGpuConverter::depthPullForBatch(
                  static_cast<quint8>(Terrain3D::MeshMaterial::Vegetation)) >
                  Terrain3D::TerrainMeshGpuConverter::depthPullForBatch(
                      static_cast<quint8>(Terrain3D::MeshMaterial::Field)) &&
              Terrain3D::TerrainMeshGpuConverter::depthPullForBatch(
                  static_cast<quint8>(Terrain3D::MeshMaterial::Field)) > 0.0F,
              "depthPull keeps markings > road > shoulder > ditch > vegetation/copse > field > terrain");

        check(Terrain3D::TerrainMeshGpuConverter::renderOrderForBatch(
                  static_cast<quint8>(Terrain3D::MeshMaterial::Field)) <
                  Terrain3D::TerrainMeshGpuConverter::renderOrderForBatch(
                      static_cast<quint8>(Terrain3D::MeshMaterial::Vegetation)) &&
              Terrain3D::TerrainMeshGpuConverter::renderOrderForBatch(
                  static_cast<quint8>(Terrain3D::MeshMaterial::Vegetation)) <
                  Terrain3D::TerrainMeshGpuConverter::renderOrderForBatch(
                      static_cast<quint8>(Terrain3D::MeshMaterial::RoadShoulder)) &&
              Terrain3D::TerrainMeshGpuConverter::renderOrderForBatch(
                  static_cast<quint8>(Terrain3D::MeshMaterial::RoadShoulder)) <
                  Terrain3D::TerrainMeshGpuConverter::renderOrderForBatch(
                      static_cast<quint8>(Terrain3D::MeshMaterial::Road)),
              "renderOrder keeps forest floor/copses strictly on top of fields and under roads");

        // Verify area-weighted smooth vertex normals on shared Terrain vertices
        // AND smooth hillside normal inheritance onto draped Field overlays.
        Terrain3D::TerrainMeshChunk smoothChunk;
        smoothChunk.column = 0;
        smoothChunk.row = 0;
        smoothChunk.worldOrigin = QVector3D(0.0F, 0.0F, 0.0F);
        smoothChunk.mesh.vertices = {
            {0.0F, 0.0F, 0.0F}, {10.0F, 0.0F, 0.0F}, {0.0F, 10.0F, 0.0F}, {10.0F, 10.0F, 3.0F},
            {2.0F, 2.0F, 0.05F}, {8.0F, 2.0F, 0.05F}, {5.0F, 6.0F, 0.05F}
        };
        smoothChunk.mesh.indices = {0, 1, 2, 1, 3, 2, 4, 5, 6};
        smoothChunk.mesh.triangleMaterials = {
            static_cast<quint8>(Terrain3D::MeshMaterial::Terrain),
            static_cast<quint8>(Terrain3D::MeshMaterial::Terrain),
            static_cast<quint8>(Terrain3D::MeshMaterial::Field)
        };
        smoothChunk.mesh.minimum = QVector3D(0.0F, 0.0F, 0.0F);
        smoothChunk.mesh.maximum = QVector3D(10.0F, 10.0F, 3.05F);
        const Terrain3D::GpuChunkPayload smoothPayload = Terrain3D::TerrainMeshGpuConverter::convert(smoothChunk);
        const auto *sv = reinterpret_cast<const Terrain3D::GpuVertex *>(smoothPayload.interleavedVertices.constData());
        check(smoothPayload.isValid() &&
              sv[1].nz < 0.99F &&
              std::abs(sv[1].nx - sv[3].nx) < 1e-4F &&
              std::abs(sv[1].nz - sv[3].nz) < 1e-4F &&
              sv[6].nz < 0.999F,
              "GPU chunk converter computes smooth Terrain normals and inherits them onto Field slivers");

        // Verify ARGB32 (BGRA little-endian) converts to RGBA8888 with red in byte 0.
        QImage bgra(64, 32, QImage::Format_ARGB32);
        bgra.fill(QColor(255, 0, 0, 255));
        const QImage rgba = Terrain3D::TerrainMeshGpuConverter::toRgba8Texture(bgra, 32);
        check(rgba.format() == QImage::Format_RGBA8888 && rgba.width() == 32 && rgba.height() == 16,
              "toRgba8Texture converts to Format_RGBA8888 and caps max texture dimension preserving aspect");
        const uchar *px = rgba.constScanLine(0);
        check(px[0] == 255 && px[1] == 0 && px[2] == 0 && px[3] == 255,
              "toRgba8Texture places pure red in RGBA byte order [255,0,0,255]");

        check(Terrain3D::TerrainMeshGpuConverter::textureResourceForBatch(
                  static_cast<quint8>(Terrain3D::MeshMaterial::BuildingRoofSlate)) ==
                  QStringLiteral("building_roof_slate.png") &&
              Terrain3D::TerrainMeshGpuConverter::normalResourceForBatch(
                  static_cast<quint8>(Terrain3D::MeshMaterial::Road)) ==
                  QStringLiteral("asphalt_road_normal.png") &&
              Terrain3D::TerrainMeshGpuConverter::normalStrengthForBatch(
                  static_cast<quint8>(Terrain3D::MeshMaterial::Rock)) > 0.5F &&
              Terrain3D::TerrainMeshGpuConverter::normalStrengthForBatch(
                  static_cast<quint8>(Terrain3D::MeshMaterial::Water)) == 0.0F,
              "GPU material converter maps slate roof and adaptive normal resources cleanly");

        // Verify a single-ring Vegetation copse stays solid & unsplit (zero spiky
        // centroid-fan cutouts) and all ground layers stay opaque.
        Terrain3D::TerrainMeshChunk patchChunk;
        patchChunk.column = 0;
        patchChunk.row = 0;
        patchChunk.worldOrigin = QVector3D(0.0F, 0.0F, 0.0F);
        patchChunk.mesh.vertices = {
            {50.0F, 50.0F, 0.0F}, {80.0F, 50.0F, 0.0F}, {60.0F, 80.0F, 0.0F}
        };
        patchChunk.mesh.indices = {0, 1, 2};
        patchChunk.mesh.triangleMaterials = {
            static_cast<quint8>(Terrain3D::MeshMaterial::Vegetation)
        };
        patchChunk.mesh.minimum = QVector3D(50.0F, 50.0F, 0.0F);
        patchChunk.mesh.maximum = QVector3D(80.0F, 80.0F, 0.0F);
        const Terrain3D::GpuChunkPayload patchPayload = Terrain3D::TerrainMeshGpuConverter::convert(patchChunk);
        check(patchPayload.isValid() &&
              patchPayload.byteSize() == 3 * static_cast<qsizetype>(sizeof(Terrain3D::GpuVertex)) &&
              !Terrain3D::TerrainMeshGpuConverter::isBlendedGroundBatch(
                  static_cast<quint8>(Terrain3D::MeshMaterial::Vegetation)) &&
              !Terrain3D::TerrainMeshGpuConverter::isBlendedGroundBatch(
                  static_cast<quint8>(Terrain3D::MeshMaterial::Field)) &&
              !Terrain3D::TerrainMeshGpuConverter::isBlendedGroundBatch(
                  static_cast<quint8>(Terrain3D::MeshMaterial::RoadShoulder)),
              "Vegetation copse stays solid and unsplit with zero spiky centroid-fan cutouts");
    }

    return 0;
}
