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
    bool enablePerspectiveFrustumCulling = true;
    bool usePerspectiveCamera = false;
    QVector3D cameraPosition;
    QVector3D cameraTarget;
    QVector3D cameraUp = QVector3D(0.0F, 0.0F, 1.0F);
    double fieldOfViewDegrees = 55.0;
    QVector3D lightDirection = QVector3D(-0.35F, -0.45F, 0.82F);
};

class SoftwareTerrainRenderer final {
public:
    // Deterministic CPU-only height-field renderer used for the initial
    // framebuffer prototype and golden-image tests.
    static QImage render(const TerrainMesh &mesh, const QSize &size,
                         const SoftwareRenderOptions &options = {});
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
