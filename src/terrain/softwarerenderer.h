#pragma once

#include "terrainmesh.h"

#include <QColor>
#include <QImage>
#include <QSize>
#include <QtGlobal>

namespace Terrain3D {

struct SoftwareRenderOptions {
    double yawDegrees = 35.0;
    double pitchDegrees = 55.0;
    double verticalScale = 1.0;
    int marginPixels = 16;
    QColor background = QColor(18, 24, 34);
    QColor lowland = QColor(73, 112, 82);
    QColor highland = QColor(151, 145, 112);
    QColor roadColor = QColor(68, 74, 82);
    QColor buildingLowland = QColor(145, 133, 120);
    QColor buildingHighland = QColor(180, 166, 150);
    QColor waterLowland = QColor(48, 112, 174);
    QColor waterHighland = QColor(75, 156, 210);
    QColor vegetationLowland = QColor(55, 112, 63);
    QColor vegetationHighland = QColor(91, 151, 83);
    QColor landmarkLowland = QColor(184, 137, 65);
    QColor landmarkHighland = QColor(226, 184, 104);
    QColor roadShoulderColor = QColor(126, 118, 98);
    QColor roadMarkingColor = QColor(232, 230, 218);
    QColor fieldLowland = QColor(118, 134, 66);
    QColor fieldHighland = QColor(156, 162, 82);
    QColor buildingRoofColor = QColor(152, 74, 54);
    QColor roadGravelColor = QColor(136, 126, 108);
    QColor roadDirtColor = QColor(112, 88, 60);
    QColor roadEdgeLineColor = QColor(238, 240, 242);
    QColor roadDitchColor = QColor(62, 74, 48);
    QColor treeTrunkColor = QColor(90, 64, 44);
    QColor treeConiferColor = QColor(38, 78, 44);
    QColor treeBroadleafColor = QColor(74, 118, 46);
    QColor bushColor = QColor(58, 98, 44);
    QColor rockColor = QColor(124, 122, 118);
    bool enableTextures = false;
    QString texturePackPath;
    bool enableAtmosphere = false;
    QColor skyZenith = QColor(68, 134, 212);
    QColor skyHorizon = QColor(206, 228, 246);
    QColor fogColor = QColor(196, 220, 238);
    double fogStartMeters = 350.0;
    double fogEndMeters = 2800.0;
    bool enablePerspectiveFrustumCulling = true;
    bool usePerspectiveCamera = false;
    QVector3D cameraPosition;
    QVector3D cameraTarget;
    QVector3D cameraUp = QVector3D(0.0F, 0.0F, 1.0F);
    double fieldOfViewDegrees = 55.0;
    QVector3D lightDirection = QVector3D(-0.35F, -0.45F, 0.82F);
};

struct SoftwareRenderStats {
    qint64 totalTriangles = 0;
    qint64 frustumCulledTriangles = 0;
    qint64 degenerateSkippedTriangles = 0;
    qint64 nearPlaneClips = 0;
    qint64 rasterizedTriangles = 0;
    qint64 renderTimeMs = 0;
};

// Reusable per-worker scratch buffers to eliminate per-frame depth/vertex heap allocations.
struct SoftwareRenderScratch {
    struct ProjectedVertex {
        double x = 0.0;
        double y = 0.0;
        double depth = 0.0;
        double elevation = 0.0;
        bool visible = true;
    };
    struct CameraVertex {
        double x = 0.0;
        double y = 0.0;
        double depth = 0.0;
        double elevation = 0.0;
        double u = 0.0;
        double v = 0.0;
    };

    QVector<float> depthBuffer;
    QVector<ProjectedVertex> projected;
    QVector<CameraVertex> cameraSpace;
};

// Lightweight texture store backed by bundled CC0/MIT PNGs (:/textures/*.png)
// with optional local folder override (e.g., user-supplied licensed packs).
struct TerrainTextureAtlas {
    QImage asphalt;
    QImage gravel;
    QImage dirt;
    QImage grass;
    QImage field;
    QImage forestFloor;
    QImage rock;
    QImage buildingFacade;
    QImage buildingRoof;
    QImage water;
    QImage treeBark;
    QImage foliageConifer;
    QImage foliageBroadleaf;
    QString loadedOverridePath;
    bool initialized = false;

    void ensureLoaded(const QString &overrideDirectory = {});
    int loadedCount() const;
    const QImage *forMaterial(MeshMaterial material, bool steepRock) const;
};

class SoftwareTerrainRenderer final {
public:
    // Deterministic CPU-only height-field renderer used for the initial
    // framebuffer prototype and golden-image tests.
    static QImage render(const TerrainMesh &mesh, const QSize &size,
                         const SoftwareRenderOptions &options = {},
                         SoftwareRenderScratch *scratch = nullptr,
                         SoftwareRenderStats *stats = nullptr);
};

// Small hysteretic controller for scaling the CPU framebuffer to the measured
// render cost. It never changes scene geometry or workout/route state.
class AdaptiveRenderQualityController final {
public:
    bool observeFrame(qint64 renderTimeMs);
    double resolutionScale() const { return m_resolutionScale; }
    double averageRenderTimeMs() const { return m_averageRenderTimeMs; }
    void reset();

private:
    double m_resolutionScale = 1.0;
    double m_averageRenderTimeMs = 0.0;
    int m_sampleCount = 0;
    int m_slowFrameCount = 0;
    int m_fastFrameCount = 0;
};

} // namespace Terrain3D
