#include "../src/terrain/elevationraster.h"
#include "../src/terrain/softwarerenderer.h"
#include "../src/terrain/terrainmesh.h"
#include "../src/terrain/terrariumprovider.h"

#include <QBuffer>

#include <QCoreApplication>
#include <QImage>
#include <QtGlobal>
#include <cmath>

namespace {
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

    noDataRaster.pixelSpacingMeters = 30.0;
    Terrain3D::TerrainMesh invalidMesh;
    check(!Terrain3D::TerrainMeshBuilder::build(noDataRaster, 1.0, 1, &invalidMesh, &error),
          "mesh builder rejects insufficient valid terrain cells");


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
              Terrain3D::GeographicBounds{-180.0, -90.0, 180.0, 90.0}, 18).isEmpty(),
          "oversized tile request is rejected");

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
    check(providerRaster.nativeResolutionMeters == 0.0,
          "native source resolution is not inferred from tile zoom");

    return 0;
}
