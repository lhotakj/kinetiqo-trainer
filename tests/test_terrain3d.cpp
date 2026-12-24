#include "../src/terrain/elevationraster.h"
#include "../src/terrain/softwarerenderer.h"
#include "../src/terrain/terrainmesh.h"
#include "../src/terrain/terrainmeshchunker.h"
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
    adaptiveQuality.observeFrame(120);
    adaptiveQuality.observeFrame(120);
    adaptiveQuality.observeFrame(120);
    adaptiveQuality.observeFrame(120);
    adaptiveQuality.observeFrame(120);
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
    buildingScenery.points = {{49.989, 14.009}, {49.989, 14.011},
                              {49.991, 14.011}, {49.991, 14.009}};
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
    check(osmMaterials.contains(static_cast<quint8>(Terrain3D::MeshMaterial::Building)) &&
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
          qAbs(pixelAreaOsmMesh.vertices.constFirst().z() - 100.0F) < 0.01F,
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

    return 0;
}
